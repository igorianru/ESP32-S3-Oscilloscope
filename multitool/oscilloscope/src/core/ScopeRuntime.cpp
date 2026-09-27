#include "ScopeRuntime.h"

#include "../analysis/SignalAnalyzer.h"
#include "../config/ScopeConfig.h"
#include "../debug/Diagnostics.h"

namespace scope {

void ScopeRuntime::begin()
{
    Serial.begin(115200);

    settings.begin();

    currentMode.store(settings.loadMode(), std::memory_order_relaxed);
    controls.begin();
    componentAnalyzer.begin();
    logicAnalyzer.begin(41, 42, 2000000);
    const bool frequencyCounterReady = frequencyCounter.begin();

    Serial.printf("FREQUENCY COUNTER READY: %s\n", frequencyCounterReady ? "YES" : "NO");

    // ------------------------------------------------------------
    // 1. Сначала ADC/DMA
    // ------------------------------------------------------------

    const bool adcReady = adc.begin();

    Serial.printf("ADC READY: %s\n", adcReady ? "YES" : "NO");

    if (!adcReady) {
        screen.begin();
        screen.drawAdcError();

        return;
    }

    // ------------------------------------------------------------
    // 2. Очереди кадров
    // ------------------------------------------------------------

    freeFramesQueue = xQueueCreate(config::FRAME_BUFFER_COUNT, sizeof(ScopeFrame *));
    readyFramesQueue = xQueueCreate(config::FRAME_BUFFER_COUNT, sizeof(ScopeFrame *));

    if (freeFramesQueue == nullptr || readyFramesQueue == nullptr) {
        Serial.println("FRAME QUEUE CREATE ERROR");

        screen.begin();
        screen.drawAdcError();

        return;
    }

    for (int i = 0; i < config::FRAME_BUFFER_COUNT; i++) {
        ScopeFrame *frame = &frames[i];

        xQueueSend(freeFramesQueue, &frame, portMAX_DELAY);
    }

    // ------------------------------------------------------------
    // 3 резервируем память под задачи
    //
    // Сами задачи пока будут ждать notification.
    // ------------------------------------------------------------

    const BaseType_t captureCreated =
        xTaskCreatePinnedToCore(
            captureTaskEntry,
            "ScopeCapture",
            config::CAPTURE_TASK_STACK,
            this,
            config::CAPTURE_TASK_PRIORITY,
            &captureTaskHandle,
            config::CAPTURE_TASK_CORE
        );

    const BaseType_t renderCreated =
        xTaskCreatePinnedToCore(
            renderTaskEntry,
            "ScopeRender",
            config::RENDER_TASK_STACK,
            this,
            config::RENDER_TASK_PRIORITY,
            &renderTaskHandle,
            config::RENDER_TASK_CORE
        );

    if (captureCreated != pdPASS || renderCreated != pdPASS) {
        Serial.printf(
            "TASK CREATE ERROR capture=%ld render=%ld\n",
            static_cast<long>(captureCreated),
            static_cast<long>(renderCreated)
        );

        screen.begin();
        screen.drawAdcError();

        return;
    }

    Serial.println("SCOPE TASK MEMORY RESERVED");

    // ------------------------------------------------------------
    // 4. Теперь Wi-Fi / HTTP
    // ------------------------------------------------------------

    const bool webReady = web.begin(
        this,
        webModeChanged,
        webHoldChanged,
        webActionRequested,
        webReadMode,
        webReadHold
    );

    Serial.printf("WEB UI READY: %s\n", webReady ? "YES" : "NO");

    // ------------------------------------------------------------
    // 5. Потом дисплей / sprite
    // ------------------------------------------------------------

    screen.begin();

    // ------------------------------------------------------------
    // 6. Всё готово — запускаем задачи
    // ------------------------------------------------------------

    started = true;

    xTaskNotifyGive(captureTaskHandle);
    xTaskNotifyGive(renderTaskHandle);

    Serial.printf("TASKS READY: capture=core%d render=core%d\n", config::CAPTURE_TASK_CORE, config::RENDER_TASK_CORE);
    Serial.printf("CURRENT MODE: %s\n", operatingModeName( getMode()));

    web.publishState(getMode(), controls.isHold());
}

void ScopeRuntime::update()
{
    logicAnalyzer.update();

    if (logicAnalyzer.takeNewCapture()) {
        web.publishLogicAnalyzer(logicAnalyzer.getCapture());
    }

    bool holdChanged = controls.update();

    const bool encoderLongPress = controls.takeEncoderLongPress();
    const bool encoderDoubleClick = controls.takeEncoderDoubleClick();
    const bool encoderClick = controls.takeEncoderClick();
    const int8_t encoderStep = controls.takeEncoderStep();

    OperatingMode mode = getMode();

    if (encoderLongPress && mode == OperatingMode::LogicAnalyzer) {
        if (logicViewMode.load(std::memory_order_relaxed)) {
            const bool zoomMode = !logicZoomMode.load(std::memory_order_relaxed);

            logicZoomMode.store(zoomMode, std::memory_order_relaxed);

            Serial.printf("LOGIC VIEW CONTROL: %s\n", zoomMode ? "ZOOM" : "PAN");
        }
        else {
            const bool setupMode = !logicTriggerSetup.load(std::memory_order_relaxed);

            logicTriggerSetup.store(setupMode, std::memory_order_relaxed);

            Serial.printf("LOGIC TRIGGER SETUP: %s\n", setupMode ? "ON" : "OFF");
        }
    }

    if (
        encoderDoubleClick &&
        mode == OperatingMode::LogicAnalyzer &&
        !logicTriggerSetup.load(std::memory_order_relaxed)
    ) {
    const bool viewMode = !logicViewMode.load(std::memory_order_relaxed);

    logicViewMode.store(viewMode, std::memory_order_relaxed);

    if (!viewMode) {
        logicViewOffsetSamples.store(0, std::memory_order_relaxed);
        logicZoomMode.store(false, std::memory_order_relaxed);
    }

    Serial.printf("LOGIC ANALYZER VIEW: %s\n", viewMode ? "ON" : "OFF");
    }

    if (encoderStep != 0) {
        if (
            mode == OperatingMode::LogicAnalyzer &&
            logicTriggerSetup.load(std::memory_order_relaxed)
        ) {
            int channel = logicTriggerChannel.load(std::memory_order_relaxed);

            channel += encoderStep;

            if (channel < 0) {
            channel = LogicAnalyzer::CHANNEL_COUNT - 1;
            }

            if (channel >= LogicAnalyzer::CHANNEL_COUNT) {
            channel = 0;
            }

            logicTriggerChannel.store(channel, std::memory_order_relaxed);

            const bool falling = logicTriggerFalling.load(std::memory_order_relaxed);

            logicAnalyzer.setTrigger(channel, falling);

            Serial.printf(
                "LOGIC TRIGGER: CH%d %s\n",
                channel,
                falling ? "FALLING" : "RISING"
            );
        }
        else if (
            mode == OperatingMode::LogicAnalyzer &&
            logicViewMode.load(std::memory_order_relaxed)
        ) {
            if (logicZoomMode.load(std::memory_order_relaxed)) {
                static constexpr uint32_t ZOOM_LEVELS[] = {
                    16384,
                    8192,
                    4096,
                    2048,
                    1024,
                    512,
                    256,
                    128
                };

                constexpr int ZOOM_LEVEL_COUNT = sizeof(ZOOM_LEVELS) / sizeof(ZOOM_LEVELS[0]);

                uint32_t visibleSamples =
                    logicVisibleSamples.load(std::memory_order_relaxed);

                int zoomIndex = 0;

                for (int i = 0; i < ZOOM_LEVEL_COUNT; i++) {
                    if (ZOOM_LEVELS[i] == visibleSamples) {
                        zoomIndex = i;
                        break;
                    }
                }

                zoomIndex += encoderStep;

                if (zoomIndex < 0) {
                    zoomIndex = 0;
                }

                if (zoomIndex >= ZOOM_LEVEL_COUNT) {
                    zoomIndex = ZOOM_LEVEL_COUNT - 1;
                }

                visibleSamples = ZOOM_LEVELS[zoomIndex];

                logicVisibleSamples.store(visibleSamples, std::memory_order_relaxed);

                Serial.printf(
                    "LOGIC ZOOM: %lu samples\n",
                    static_cast<unsigned long>(visibleSamples)
                );
            }
            else {
                const uint32_t visibleSamples = logicVisibleSamples.load(std::memory_order_relaxed);

                int32_t scrollStep = static_cast<int32_t>(visibleSamples / 4);

                if (scrollStep < 16) {
                    scrollStep = 16;
                }

                int32_t offset = logicViewOffsetSamples.load(std::memory_order_relaxed);

                offset += static_cast<int32_t>(encoderStep) * scrollStep;

                offset = constrain(
                    offset,
                    -static_cast<int32_t>(LogicAnalyzer::MAX_SAMPLES),
                    static_cast<int32_t>(LogicAnalyzer::MAX_SAMPLES)
                );

                Serial.printf(
                    "LOGIC VIEW OFFSET: %ld step=%ld\n",
                    static_cast<long>(offset),
                    static_cast<long>(scrollStep)
                );

                logicViewOffsetSamples.store(offset, std::memory_order_relaxed);

            }
        }
        else {
            int modeIndex = static_cast<int>(mode);

            modeIndex += encoderStep;

            constexpr int MODE_COUNT = 4;

            if (modeIndex < 0) {
            modeIndex = MODE_COUNT - 1;
            }

            if (modeIndex >= MODE_COUNT) {
            modeIndex = 0;
            }

            setMode(static_cast<OperatingMode>(modeIndex));
            mode = getMode();
        }
    }

  mode = getMode();
  const bool scopeRunning = mode == OperatingMode::Oscilloscope && !controls.isHold();

    /*
     * PCNT нужен только работающему осциллографу.
     */
    frequencyCounter.setEnabled(scopeRunning);

    if (scopeRunning) {
        frequencyCounter.update();
    }

    if (holdChanged) {
        Serial.printf("HOLD: %s\n", controls.isHold() ? "ON" : "OFF");
        web.publishState(mode, controls.isHold());
    }

    const bool webActionRequested =
        webActionPending.exchange(false, std::memory_order_relaxed);

    if (
        encoderClick &&
        mode == OperatingMode::LogicAnalyzer &&
        logicTriggerSetup.load(std::memory_order_relaxed)
    ) {
        const bool falling = !logicTriggerFalling.load(std::memory_order_relaxed);

        logicTriggerFalling.store(falling, std::memory_order_relaxed);

        const uint8_t channel = logicTriggerChannel.load(std::memory_order_relaxed);

        logicAnalyzer.setTrigger(channel, falling);

        Serial.printf(
            "LOGIC TRIGGER: CH%u %s\n",
            channel,
            falling ? "FALLING" : "RISING"
        );
    }

    const bool actionRequested = (encoderClick && !logicTriggerSetup.load(std::memory_order_relaxed)) ||
        webActionRequested;

    if (actionRequested) {
        if (mode == OperatingMode::ComponentAnalyzer) {
            componentTestPending = true;
        }
        else if (mode == OperatingMode::LogicAnalyzer) {
            Serial.println("LOGIC ANALYZER: CAPTURE REQUEST");

            logicViewOffsetSamples.store(0, std::memory_order_relaxed);

            logicAnalyzer.setSampleRate(10000000);

            logicAnalyzer.setTrigger(
                logicTriggerChannel.load(std::memory_order_relaxed),
                logicTriggerFalling.load(std::memory_order_relaxed)
            );

            logicAnalyzer.requestCapture();
        }
        else {
            Serial.printf("ENCODER CLICK IN MODE: %s\n", operatingModeName(mode));
        }
    }

    if (mode != OperatingMode::ComponentAnalyzer) {
        componentTestPending = false;
    }

    if (componentTestPending && scopeAdcReleased.load(std::memory_order_acquire)) {
        componentTestPending = false;
        componentTestActive.store(true, std::memory_order_release);

        const ComponentResult result = componentAnalyzer.test();

        scopeAdcNeedsRestore.store(true, std::memory_order_release);
        componentTestActive.store(false, std::memory_order_release);

        screen.renderComponentResult(result);
        web.publishComponentResult(result);

        Serial.printf("COMPONENT: %s\n", ComponentAnalyzer::typeName(result.type));

        if (result.type == ComponentType::Resistor) {
            Serial.printf("R: %.1f ohm\n", result.resistanceOhms);
        }

        if (result.type == ComponentType::Diode) {
            Serial.printf(
                "DIODE: %s -> %s  Vf=%lumV\n",
                ComponentAnalyzer::pinName(result.anode),
                ComponentAnalyzer::pinName(result.cathode),
                result.forwardVoltageMv
            );
        }

        if (result.type == ComponentType::NpnTransistor || result.type == ComponentType::PnpTransistor) {
            Serial.printf("BASE: %s\n", ComponentAnalyzer::pinName(result.base));

            Serial.printf(
                "C/E candidates: %s / %s\n",
                ComponentAnalyzer::pinName(result.transistorPin1),
                ComponentAnalyzer::pinName(result.transistorPin2)
            );

            Serial.printf("Junction Vf: %lumV\n", result.forwardVoltageMv);
        }

        if (result.type == ComponentType::NChannelMosfet || result.type == ComponentType::PChannelMosfet) {
            Serial.printf(
                "G=%s D=%s S=%s\n",
                ComponentAnalyzer::pinName(result.gate),
                ComponentAnalyzer::pinName(result.drain),
                ComponentAnalyzer::pinName(result.source)
            );

            Serial.printf(
                "Body diode Vf=%lumV Channel ON=%lumV\n",
                result.forwardVoltageMv,
                result.channelOnMv
            );
        }
    }

    delay(started ? 5 : 250);
}

void ScopeRuntime::captureTaskEntry(void *argument)
{
    auto *runtime = static_cast<ScopeRuntime *>(argument);

    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    runtime->captureTask();
}

void ScopeRuntime::renderTaskEntry(void *argument)
{
    auto *runtime = static_cast<ScopeRuntime *>(argument);

    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    runtime->renderTask();
}

void ScopeRuntime::webModeChanged(void *context, OperatingMode mode)
{
    auto *runtime = static_cast<ScopeRuntime *>(context);

    if (runtime != nullptr) {
        runtime->setMode(mode);
    }
}

void ScopeRuntime::webHoldChanged(void *context, bool hold)
{
    auto *runtime = static_cast<ScopeRuntime *>(context);

    if (runtime != nullptr) {
        runtime->setHold(hold);
    }
}

void ScopeRuntime::webActionRequested(void *context)
{
    auto *runtime = static_cast<ScopeRuntime *>(context);

    if (runtime != nullptr) {
        runtime->webActionPending.store(true, std::memory_order_relaxed);
    }
}

OperatingMode ScopeRuntime::webReadMode(void *context)
{
    auto *runtime = static_cast<ScopeRuntime *>(context);

    if (runtime == nullptr) {
        return OperatingMode::Oscilloscope;
    }

    return runtime->getMode();
}

bool ScopeRuntime::webReadHold(void *context)
{
    auto *runtime = static_cast<ScopeRuntime *>(context);

    if (runtime == nullptr) {
        return false;
    }

    if (runtime->getMode() != OperatingMode::Oscilloscope) {
        return true;
    }

    return runtime->controls.isHold();
}

void ScopeRuntime::captureTask()
{
    while (true) {
        const OperatingMode mode = getMode();
        const bool componentBusy = componentTestActive.load(std::memory_order_acquire);

        /*
         * Вне Oscilloscope ничего не захватываем.
         *
         * Сам ADC/DMA driver НЕ уничтожаем. capture() после каждого
         * кадра самостоятельно вызывает adc_digi_stop().
         */
        if (mode != OperatingMode::Oscilloscope || componentBusy) {
            scopeAdcReleased.store(true, std::memory_order_release);

            vTaskDelay(pdMS_TO_TICKS(20));

            continue;
        }

        scopeAdcReleased.store(false, std::memory_order_release);

        if (!adc.isReady()) {
            vTaskDelay(pdMS_TO_TICKS(200));

            continue;
        }

        /*
         * Component Analyzer использует ADC1 через analogReadMilliVolts().
         * Перед следующим кадром возвращаем конфигурацию digital ADC.
         *
         * DMA при этом не пересоздаётся.
         */
        if (scopeAdcNeedsRestore.exchange(false, std::memory_order_acq_rel)) {
            if (!adc.restoreConfiguration()) {
                scopeAdcNeedsRestore.store(true, std::memory_order_release);

                Serial.println("ADC CONFIG RESTORE FAILED");

                vTaskDelay(pdMS_TO_TICKS(200));

                continue;
            }

            Serial.println("ADC CONFIG RESTORED");
        }

        if (controls.isHold()) {
            vTaskDelay(pdMS_TO_TICKS(10));

            continue;
        }

        ScopeFrame *frame = nullptr;

        if (xQueueReceive(freeFramesQueue, &frame, portMAX_DELAY) != pdTRUE || frame == nullptr) {
            continue;
        }

        /*
         * Пока ждали свободный frame, режим мог измениться.
         * В таком случае capture уже не запускаем.
         */
        if (
            getMode() != OperatingMode::Oscilloscope ||
            controls.isHold() ||
            componentTestActive.load(std::memory_order_acquire)
        ) {
            xQueueSend(freeFramesQueue, &frame, portMAX_DELAY);

            continue;
        }

        frame->sequence = ++frameSequence;
        frame->sampleRate = adc.sampleRate();
        frame->captureOk = adc.capture(frame->samples, frame->diagnostics);

        if (frame->captureOk) {
            prepareFrame(*frame);
        }

        xQueueSend(readyFramesQueue, &frame, portMAX_DELAY);

        taskYIELD();
    }
}

void ScopeRuntime::renderTask()
{
    OperatingMode renderedMode = OperatingMode::Oscilloscope;
    bool placeholderDrawn = false;

    while (true) {
        const OperatingMode mode = getMode();

        if (mode != OperatingMode::Oscilloscope) {
            if (mode == OperatingMode::LogicAnalyzer) {
                if (logicAnalyzer.hasCapture()) {
                    screen.renderLogicAnalyzer(
                        logicAnalyzer.getCapture(),
                        logicViewOffsetSamples.load(std::memory_order_relaxed),
                        logicViewMode.load(std::memory_order_relaxed),
                        logicTriggerSetup.load(std::memory_order_relaxed),
                        logicTriggerChannel.load(std::memory_order_relaxed),
                        logicTriggerFalling.load(std::memory_order_relaxed),
                        logicVisibleSamples.load(std::memory_order_relaxed),
                        logicZoomMode.load(std::memory_order_relaxed)
                    );

                    renderedMode = mode;
                    placeholderDrawn = false;
                }
                else if (!placeholderDrawn || renderedMode != mode) {
                    screen.renderModePlaceholder(mode);

                    renderedMode = mode;
                    placeholderDrawn = true;
                }
            }
            else if (!placeholderDrawn || renderedMode != mode) {
                screen.renderModePlaceholder(mode);

                renderedMode = mode;
                placeholderDrawn = true;
            }

            // Возвращаем кадр, который мог успеть захватиться прямо перед
            // переключением режима, чтобы оба frame buffer не зависли.
            ScopeFrame *staleFrame = nullptr;

            if (xQueueReceive( readyFramesQueue, &staleFrame, pdMS_TO_TICKS(20)) == pdTRUE && staleFrame != nullptr) {
                xQueueSend(freeFramesQueue, &staleFrame, portMAX_DELAY);
            }

            vTaskDelay(pdMS_TO_TICKS(10));

            continue;
        }

        placeholderDrawn = false;
        renderedMode = mode;

        ScopeFrame *frame = nullptr;

        if (xQueueReceive(readyFramesQueue, &frame, pdMS_TO_TICKS(50)) != pdTRUE || frame == nullptr) {
            continue;
        }

        // Режим мог измениться, пока этот кадр ждал в очереди.
        if (getMode() == OperatingMode::Oscilloscope) {
            if (frame->captureOk) {
                screen.render(*frame, adc);
                web.publishFrame(*frame, adc, OperatingMode::Oscilloscope, controls.isHold());
            }
            else {
                screen.drawAdcError();
                vTaskDelay(pdMS_TO_TICKS(200));
            }
        }

        xQueueSend(freeFramesQueue, &frame, portMAX_DELAY);

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void ScopeRuntime::prepareFrame(ScopeFrame &frame)
{
    const bool filterApplied = analysis::prepareProcessedSamples(frame.samples, frame.processedSamples);

    frame.info = analysis::analyzeSamples( frame.processedSamples, frame.sampleRate, filterApplied);
    frame.info.digitalLike = analysis::isDigitalLikeSignal(frame.samples, frame.info.minRaw, frame.info.maxRaw);
    frame.info.etsUsed = false;

    const float referenceFrequency = frequencyCounter.hasSignal() ? frequencyCounter.frequencyHz() : 0.0f;

    if (referenceFrequency >= config::ETS_AUTO_START_HZ) {
        int etsBinsPerPeriod = 0;
        int etsPeriodsShown = 0;
        float etsFilledBinRatio = 0.0f;

        const bool etsReady =
            analysis::buildEquivalentTimeSamples(
                frame.samples,
                frame.processedSamples,
                static_cast<float>(frame.sampleRate),
                referenceFrequency,
                etsBinsPerPeriod,
                etsPeriodsShown,
                etsFilledBinRatio
            );

        if (etsReady) {
            frame.info.etsUsed = true;
            frame.info.frequencyHz = referenceFrequency;
            frame.info.frequencyValid = true;
            frame.info.frequencyReliable = true;
            frame.info.etsBinsPerPeriod = etsBinsPerPeriod;
            frame.info.etsPeriodsShown = etsPeriodsShown;
            frame.info.etsFilledBinRatio = etsFilledBinRatio;
            frame.visibleSamples = etsBinsPerPeriod *  etsPeriodsShown;
            frame.startSample = 0;

            analysis::calculateVerticalRange(frame.info, frame.viewMin, frame.viewMax);

            static uint32_t lastEtsPrintMs = 0;

            if (millis() - lastEtsPrintMs >= 500) {
                lastEtsPrintMs = millis();

                Serial.printf(
                    "ETS ACTIVE F=%.1fHz "
                    "bins=%d periods=%d "
                    "fill=%.1f%%\n",
                    referenceFrequency,
                    etsBinsPerPeriod,
                    etsPeriodsShown,
                    etsFilledBinRatio * 100.0f
                );
            }

            return;
        }

        static uint32_t lastEtsFailPrintMs = 0;

        if (millis() - lastEtsFailPrintMs >= 500) {
            lastEtsFailPrintMs = millis();

            Serial.printf("ETS NOT READY F=%.1fHz ""fill=%.1f%%\n", referenceFrequency, etsFilledBinRatio * 100.0f);
        }
    }

    frame.visibleSamples = analysis::getVisibleSampleCount(frame.info);
    frame.startSample = analysis::findTriggerStart( frame.processedSamples, frame.info, frame.visibleSamples);

    analysis::calculateVerticalRange(frame.info, frame.viewMin, frame.viewMax);
}

void ScopeRuntime::setMode(OperatingMode mode)
{
    const OperatingMode previous = getMode();

    if (previous == mode) {
        return;
    }

    currentMode.store(mode, std::memory_order_relaxed);
    settings.saveMode(mode);

    if (mode != OperatingMode::LogicAnalyzer) {
        logicTriggerSetup.store(false, std::memory_order_relaxed);
        logicViewMode.store(false, std::memory_order_relaxed);
        logicViewOffsetSamples.store(0, std::memory_order_relaxed);
    }

    Serial.printf("MODE: %s -> %s\n", operatingModeName(previous), operatingModeName(mode));

    /*
     * Вне Oscilloscope UI считает прибор остановленным,
     * но реальный пользовательский HOLD не меняем.
     */
    const bool effectiveHold =
        mode != OperatingMode::Oscilloscope ||
        controls.isHold();

    web.publishState(mode, effectiveHold);
}

OperatingMode ScopeRuntime::getMode() const
{
    return currentMode.load(std::memory_order_relaxed);
}

void ScopeRuntime::setHold(bool hold)
{
    /*
     * HOLD относится только к Oscilloscope.
     * В других режимах измерительный движок и так остановлен.
     */
    if (getMode() != OperatingMode::Oscilloscope) {
        web.publishState(getMode(), true);
        return;
    }

    if (controls.isHold() == hold) {
        return;
    }

    controls.setHold(hold);

    Serial.printf("HOLD: %s (WEB)\n", hold ? "ON" : "OFF");

    web.publishState(getMode(), hold);
}

} // namespace scope
