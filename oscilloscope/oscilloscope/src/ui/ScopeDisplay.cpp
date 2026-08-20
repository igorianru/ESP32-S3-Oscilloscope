#include "ScopeDisplay.h"

#include <Arduino.h>
#include <stdio.h>

#include "../config/ScopeConfig.h"
#include "../hardware/DisplayDevice.h"
#include "../config/Version.h"
#include "assets/LogoData.h"

namespace scope {
namespace {

constexpr uint8_t COLOR_BLACK = 0;
constexpr uint8_t COLOR_GREEN = 1;
constexpr uint8_t COLOR_GRID = 2;
constexpr uint8_t COLOR_WHITE = 3;
constexpr uint8_t COLOR_GREY = 4;
constexpr uint8_t COLOR_CYAN = 5;

}

ScopeDisplay::ScopeDisplay(): backBuffer(&display) {}

void ScopeDisplay::begin()
{
    display.init();
    display.setRotation(1);
    display.fillScreen(COLOR_BLACK);

    // Весь кадр сначала рисуем в памяти.
    backBuffer.setColorDepth(4);

    // Сначала пробуем разместить буфер в PSRAM.
    backBuffer.setPsram(true);
    backBufferReady = backBuffer.createSprite(config::DISPLAY_WIDTH, config::DISPLAY_HEIGHT) != nullptr;

    // Если PSRAM нет или выделение не удалось,
    // пробуем обычную RAM.
    if (!backBufferReady) {
        backBuffer.setPsram(false);
        backBufferReady = backBuffer.createSprite(config::DISPLAY_WIDTH, config::DISPLAY_HEIGHT) != nullptr;
    }

    if (backBufferReady) {
        backBuffer.setPaletteColor(COLOR_BLACK, TFT_BLACK);
        backBuffer.setPaletteColor(COLOR_GREEN, TFT_GREEN);
        backBuffer.setPaletteColor(COLOR_GRID, TFT_DARKGREY);
        backBuffer.setPaletteColor(COLOR_WHITE, TFT_WHITE);
        backBuffer.setPaletteColor(COLOR_GREY, TFT_LIGHTGREY);
        backBuffer.setPaletteColor(COLOR_CYAN, TFT_CYAN);
    }

    Serial.printf("DISPLAY BACK BUFFER: %s\n", backBufferReady ? "READY" : "FAILED");

    showSplash();

    delay(config::SPLASH_DURATION_MS);
}

void ScopeDisplay::showSplash()
{
    if (!backBufferReady) {
        display.fillScreen(COLOR_BLACK);
        display.setTextColor(COLOR_WHITE, COLOR_BLACK);
        display.setTextSize(2);

        const char *createdBy = "Created by IgoFT";
        const int createdByX =(config::DISPLAY_WIDTH - display.textWidth(createdBy)) / 2;

        display.setCursor( createdByX, config::DISPLAY_HEIGHT / 2);
        display.print(createdBy);

        return;
    }

    backBuffer.fillSprite(COLOR_BLACK);

    // ------------------------------------------------------------
    // Logo
    // ------------------------------------------------------------

    const int logoX = (config::DISPLAY_WIDTH - assets::LOGO_WIDTH) / 2;
    const int logoY = 38;

    backBuffer.drawPng(assets::LOGO_PNG, assets::LOGO_PNG_SIZE, logoX, logoY);

    // ------------------------------------------------------------
    // Created by
    // ------------------------------------------------------------

    backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
    backBuffer.setTextSize(2);

    const char *createdBy ="Created by IgoFT";
    const int createdByX = (config::DISPLAY_WIDTH - backBuffer.textWidth(createdBy)) / 2;

    backBuffer.setCursor(createdByX, 190);
    backBuffer.print(createdBy);

    // ------------------------------------------------------------
    // Version
    // ------------------------------------------------------------

    char versionText[32];

    snprintf(versionText, sizeof(versionText), "Oscilloscope v%s", version::APP_VERSION);
    backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
    backBuffer.setTextSize(1);

    const int versionX = (config::DISPLAY_WIDTH -backBuffer.textWidth(versionText)) / 2;

    backBuffer.setCursor(versionX, 225);
    backBuffer.print(versionText);

    // ------------------------------------------------------------
    // Ready frame -> TFT
    // ------------------------------------------------------------

    backBuffer.pushSprite(0, 0);
}

void ScopeDisplay::render(const ScopeFrame &frame, const AdcCapture &adc)
{
    if (!backBufferReady) {
        return;
    }

    // Новый кадр полностью рисуем в памяти.
    backBuffer.fillSprite(COLOR_BLACK);

    drawGrid();

    drawWaveform(
        frame.processedSamples,
        config::SAMPLE_COUNT,
        frame.startSample,
        frame.visibleSamples,
        frame.viewMin,
        frame.viewMax
    );

    drawStatus(frame, adc);

    // И только готовый кадр отправляем на TFT.
    backBuffer.pushSprite(0, 0);
}

int ScopeDisplay::rawToY(int raw, int viewMin, int viewMax) const
{
    if (viewMax <= viewMin) {
        return config::GRAPH_Y + config::GRAPH_H / 2;
    }

    const long value = (static_cast<long>(raw - viewMin) * (config::GRAPH_H - 2)) / (viewMax - viewMin);
    const int y = config::GRAPH_Y + config::GRAPH_H - 1 - value;

    return constrain(y, config::GRAPH_Y + 1, config::GRAPH_Y + config::GRAPH_H - 1);
}

void ScopeDisplay::drawGrid()
{
    backBuffer.fillRect(config::GRAPH_X, config::GRAPH_Y, config::GRAPH_W, config::GRAPH_H, COLOR_BLACK);

    for (int i = 0; i <= 10; i++) {
        const int x = config::GRAPH_X + i * config::GRAPH_W / 10;

        backBuffer.drawFastVLine(x, config::GRAPH_Y, config::GRAPH_H, COLOR_GRID);
    }

    for (int i = 0; i <= 5; i++) {
        const int y = config::GRAPH_Y + i * config::GRAPH_H / 5;

        backBuffer.drawFastHLine(config::GRAPH_X, y, config::GRAPH_W, COLOR_GRID);
    }

    backBuffer.drawRect(config::GRAPH_X, config::GRAPH_Y, config::GRAPH_W, config::GRAPH_H, COLOR_WHITE);
}

void ScopeDisplay::drawWaveform(
    const uint16_t *data,
    int dataCount,
    int startSample,
    int visibleSamples,
    int viewMin,
    int viewMax
)
{
    if (visibleSamples < 2) {
        return;
    }

    if (visibleSamples <= config::GRAPH_W) {
        for (int i = 1; i < visibleSamples; i++) {
            const int index1 = startSample + i - 1;
            const int index2 = startSample + i;

            if (index2 >= dataCount) {
                break;
            }

            const int x1 = config::GRAPH_X + ((i - 1) * (config::GRAPH_W - 1)) / (visibleSamples - 1);
            const int x2 = config::GRAPH_X + (i * (config::GRAPH_W - 1)) / (visibleSamples - 1);
            const int y1 = rawToY(data[index1], viewMin, viewMax);
            const int y2 = rawToY(data[index2], viewMin, viewMax);

            backBuffer.drawLine(x1, y1, x2, y2, COLOR_GREEN);
        }

        return;
    }

    for (int x = 0; x < config::GRAPH_W; x++) {
        const int sampleStart = startSample + (static_cast<int64_t>(x) * visibleSamples) / config::GRAPH_W;
        int sampleEnd = startSample + (static_cast<int64_t>(x + 1) * visibleSamples) / config::GRAPH_W;

        if (sampleEnd <= sampleStart) {
            sampleEnd = sampleStart + 1;
        }

        int maximumSample = startSample + visibleSamples;

        if (maximumSample > dataCount) {
            maximumSample = dataCount;
        }

        if (sampleEnd > maximumSample) {
            sampleEnd = maximumSample;
        }

        int localMin = 65535;
        int localMax = 0;

        for (int i = sampleStart; i < sampleEnd; i++) {
            const int value = data[i];

            if (value < localMin) {
                localMin = value;
            }

            if (value > localMax) {
                localMax = value;
            }
        }

        const int top = rawToY(localMax, viewMin, viewMax);
        const int bottom = rawToY(localMin, viewMin, viewMax);

        backBuffer.drawFastVLine(config::GRAPH_X + x, top, bottom - top + 1, COLOR_GREEN);
    }
}

void ScopeDisplay::formatFrequency(float frequency, char *buffer, size_t size) const
{
    if (frequency <= 0) {
        snprintf(buffer, size, "--");

        return;
    }

    if (frequency >= 1000000.0f) {
        snprintf(buffer, size, "%.2fMHz", frequency / 1000000.0f);
    }
    else if (frequency >= 1000.0f) {
        snprintf(buffer, size, "%.1fkHz", frequency / 1000.0f);
    }
    else {
        snprintf(buffer, size, "%.1fHz", frequency);
    }
}

void ScopeDisplay::formatSampleRate(uint32_t rate, char *buffer, size_t size) const
{
    snprintf(buffer, size, "%.0fkS/s", rate / 1000.0f);
}

void ScopeDisplay::formatTimeDiv(float seconds, char *buffer, size_t size) const
{
    if (seconds < 0.001f) {
        snprintf(buffer, size, "%.1fus/div", seconds * 1000000.0f);
    }
    else {
        snprintf( buffer, size, "%.2fms/div", seconds * 1000.0f);
    }
}

void ScopeDisplay::drawStatus(const ScopeFrame &frame,const AdcCapture &adc)
{
    const SignalInfo &info = frame.info;

    char frequencyText[20];
    char sampleRateText[20];
    char timeDivText[20];

    if (info.frequencyReliable) {
        formatFrequency(info.frequencyHz, frequencyText, sizeof(frequencyText));
    }
    else if (info.frequencyValid && info.periodSamples > 0) {
        snprintf(frequencyText, sizeof(frequencyText), "LIMIT");
    }
    else {
        snprintf(frequencyText, sizeof(frequencyText), "--");
    }

    formatSampleRate(frame.sampleRate, sampleRateText, sizeof(sampleRateText));

    float timeDiv = 0;

    if (info.etsUsed && info.frequencyHz > 0.0f && info.etsPeriodsShown > 0) {
        timeDiv = (static_cast<float>(info.etsPeriodsShown) / info.frequencyHz) / 10.0f;
    }
    else if (frame.sampleRate > 0) {
        timeDiv = (static_cast<float>(frame.visibleSamples) / static_cast<float>( frame.sampleRate)) / 10.0f;
    }

    formatTimeDiv(timeDiv, timeDivText, sizeof(timeDivText));

    const uint32_t minMv = adc.rawToMillivolts(info.minRaw);
    const uint32_t maxMv = adc.rawToMillivolts(info.maxRaw);

    float vpp = 0;

    if (maxMv >= minMv) {
        vpp = (maxMv - minMv) / 1000.0f;
    }

    float voltsPerDiv = 0;

    if (info.spread > 0) {
        const float rawViewRange = frame.viewMax - frame.viewMin;
        const float voltageViewRange = vpp * rawViewRange / info.spread;

        voltsPerDiv = voltageViewRange / 5.0f;
    }

    backBuffer.fillRect(0, 0, config::DISPLAY_WIDTH, config::GRAPH_Y - 2, COLOR_BLACK);
    backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
    backBuffer.setTextSize(2);
    backBuffer.setCursor(8, 4);
    backBuffer.printf("F:%s Vpp:%.2fV", frequencyText, vpp);
    backBuffer.setCursor(8, 26);

    if (info.periodSamples > 0) {
        backBuffer.printf("SR:%s P:%.1f %s", sampleRateText, info.periodSamples, info.etsUsed ? "ETS" : "RAW");
    }
    else {
        backBuffer.printf("SR:%s P:-- %s", sampleRateText, info.etsUsed ? "ETS" : "RAW");
    }

    backBuffer.setCursor(8, 48);

    if (info.etsUsed) {
        backBuffer.printf(
            "T:%s V:%.2fV/div ETS:%d/%d",
            timeDivText,
            voltsPerDiv,
            info.etsPeriodsShown,
            info.etsBinsPerPeriod
        );
    }
    else {
        backBuffer.printf("T:%s V:%.2fV/div TR:%s", timeDivText, voltsPerDiv,info.triggerFound ? "OK" : "--");
    }
}

void ScopeDisplay::renderModePlaceholder(OperatingMode mode)
{
    if (!backBufferReady) {
        return;
    }

    backBuffer.fillSprite(COLOR_BLACK);

    backBuffer.setTextColor(COLOR_CYAN, COLOR_BLACK);
    backBuffer.setTextSize(1);
    backBuffer.setCursor(16, 16);
    backBuffer.println("IGOFT SCOPE / MODE");

    backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
    backBuffer.setTextSize(2);
    backBuffer.setCursor(16, 48);
    backBuffer.println(operatingModeName(mode));

    backBuffer.drawFastHLine(16, 82, config::DISPLAY_WIDTH - 32, COLOR_GRID);

    if (mode == OperatingMode::ComponentAnalyzer) {
        backBuffer.setTextColor(COLOR_GREEN, COLOR_BLACK);
        backBuffer.setTextSize(2);
        backBuffer.setCursor(118, 110);
        backBuffer.println("READY TO TEST");

        const int y = 175;
        const int xs[] = {120, 240, 360};
        const char *labels[] = {"A", "B", "C"};

        for (int i = 0; i < 3; i++) {
            backBuffer.drawCircle(xs[i], y, 18, COLOR_CYAN);
            backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
            backBuffer.setTextSize(2);
            backBuffer.setCursor(xs[i] - 6, y - 8);
            backBuffer.print(labels[i]);
        }

        backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
        backBuffer.setTextSize(1);
        backBuffer.setCursor(92, 220);
        backBuffer.println("Connect component to A / B / C");

        backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
        backBuffer.setTextSize(2);
        backBuffer.setCursor(112, 255);
        backBuffer.println("PRESS TO TEST");

        backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
        backBuffer.setTextSize(1);
        backBuffer.setCursor(119, 292);
        backBuffer.println("R  DIODE  BJT  MOSFET");
    }
    else {
        backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
        backBuffer.setTextSize(1);
        backBuffer.setCursor(190, 125);
        backBuffer.println("THIS MODE");

        backBuffer.setTextColor(COLOR_CYAN, COLOR_BLACK);
        backBuffer.setTextSize(3);
        backBuffer.setCursor(115, 160);
        backBuffer.println("COMING SOON");

        backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
        backBuffer.setTextSize(1);
        backBuffer.setCursor(137, 225);
        backBuffer.println("Feature is under development");
    }

    backBuffer.pushSprite(0, 0);
}

void ScopeDisplay::drawAdcError()
{
    if (!backBufferReady) {
        display.fillScreen(COLOR_BLACK);
        display.setTextColor(COLOR_WHITE, COLOR_BLACK);
        display.setTextSize(2);
        display.setCursor(8, 8);
        display.println("ADC CAPTURE ERROR");

        return;
    }

    backBuffer.fillSprite(COLOR_BLACK);
    backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
    backBuffer.setTextSize(2);
    backBuffer.setCursor(8, 8);
    backBuffer.println("ADC CAPTURE ERROR");

    backBuffer.pushSprite(0, 0);
}

void ScopeDisplay::renderComponentResult(
    const ComponentResult &result
)
{
    if (!backBufferReady) {
        return;
    }

    backBuffer.fillSprite(COLOR_BLACK);
    backBuffer.setTextColor(COLOR_CYAN,COLOR_BLACK);
    backBuffer.setTextSize(1);
    backBuffer.setCursor(14, 12);
    backBuffer.println("COMPONENT ANALYZER");
    backBuffer.setTextColor(COLOR_WHITE, COLOR_BLACK);
    backBuffer.setTextSize(2);
    backBuffer.setCursor(14, 38);
    backBuffer.println(ComponentAnalyzer::typeName(result.type));

    // ------------------------------------------------------------
    // RESISTOR
    // ------------------------------------------------------------

    if (result.type == ComponentType::Resistor) {
        const int y = 130;

        backBuffer.drawFastHLine(75, y, 60, COLOR_WHITE);

        int x = 135;

        const int points[][2] = {
            {0, 0},
            {12, -14},
            {24, 14},
            {36, -14},
            {48, 14},
            {60, -14},
            {72, 14},
            {84, 0}
        };

        for (int i = 1; i < 8; i++) {
            backBuffer.drawLine(
                x + points[i - 1][0],
                y + points[i - 1][1],
                x + points[i][0],
                y + points[i][1],
                COLOR_GREEN
            );
        }

        backBuffer.drawFastHLine(x + 84, y, 60, COLOR_WHITE);
        backBuffer.setTextSize(3);
        backBuffer.setTextColor(COLOR_GREEN,COLOR_BLACK);
        backBuffer.setCursor(100, 185);

        if (result.resistanceOhms >= 1000000.0f) {
            backBuffer.printf("%.2f Mohm", result.resistanceOhms / 1000000.0f);
        }
        else if (result.resistanceOhms >= 1000.0f) {
            backBuffer.printf("%.2f kohm", result.resistanceOhms / 1000.0f);
        }
        else {
            backBuffer.printf("%.0f ohm", result.resistanceOhms);
        }
    }

    // ------------------------------------------------------------
    // DIODE
    // ------------------------------------------------------------

    else if (result.type == ComponentType::Diode) {
        const int cx = 240;
        const int cy = 130;

        backBuffer.drawFastHLine(cx - 100, cy, 65, COLOR_WHITE);
        backBuffer.drawLine(cx - 35, cy - 30, cx + 15, cy, COLOR_GREEN);
        backBuffer.drawLine(cx - 35, cy + 30, cx + 15, cy, COLOR_GREEN);
        backBuffer.drawFastVLine(cx + 22, cy - 34, 68, COLOR_GREEN);
        backBuffer.drawFastHLine(cx + 22, cy, 78, COLOR_WHITE);
        backBuffer.setTextSize(2);
        backBuffer.setCursor(125, 190);

        backBuffer.printf(
            "%s -> %s",
            ComponentAnalyzer::pinName(result.anode),
            ComponentAnalyzer::pinName(result.cathode)
        );

        backBuffer.setCursor(125, 225);
        backBuffer.printf("Vf: %.3f V", result.forwardVoltageMv / 1000.0f);
    }

    // ------------------------------------------------------------
    // MOSFET
    // ------------------------------------------------------------

    else if (result.type == ComponentType::NChannelMosfet || result.type == ComponentType::PChannelMosfet) {
        const int cx = 240;
        const int cy = 140;

        // Gate
        backBuffer.drawFastVLine(cx - 45, cy - 42, 84, COLOR_CYAN);
        backBuffer.drawFastHLine(cx - 105, cy, 60, COLOR_CYAN);

        // Channel
        backBuffer.drawFastVLine(cx + 5, cy - 46, 92, COLOR_GREEN);

        // Drain
        backBuffer.drawLine(cx + 5, cy - 46, cx + 65, cy - 80, COLOR_WHITE);

        // Source
        backBuffer.drawLine(cx + 5, cy + 46, cx + 65, cy + 80, COLOR_WHITE);
        backBuffer.setTextSize(1);
        backBuffer.setCursor(cx - 125, cy - 8);
        backBuffer.print("G");
        backBuffer.setCursor(cx + 75, cy - 88);
        backBuffer.print("D");
        backBuffer.setCursor(cx + 75, cy + 70);
        backBuffer.print("S");
        backBuffer.setTextSize(2);
        backBuffer.setCursor(75, 240);

        backBuffer.printf(
            "G:%s D:%s S:%s",
            ComponentAnalyzer::pinName(result.gate),
            ComponentAnalyzer::pinName(result.drain),
            ComponentAnalyzer::pinName(result.source)
        );

        backBuffer.setTextSize(1);
        backBuffer.setCursor(75, 280);
        backBuffer.printf("Body diode: %.3fV", result.forwardVoltageMv / 1000.0f);
    }

    // ------------------------------------------------------------
    // OPEN / SHORT / BJT
    // ------------------------------------------------------------

    else {
        backBuffer.setTextSize(2);
        backBuffer.setCursor(100, 145);

        if (result.type == ComponentType::Open) {
            backBuffer.println("No component");
        }
        else if (result.type == ComponentType::Short) {
            backBuffer.println("SHORT");
        }
        else {
            backBuffer.println("Component detected");
        }
    }

    backBuffer.setTextSize(1);
    backBuffer.setTextColor(COLOR_GREY, COLOR_BLACK);
    backBuffer.setCursor(14, 304);
    backBuffer.print("Press encoder to test again");
    backBuffer.pushSprite(0, 0);
}

} // namespace scope
