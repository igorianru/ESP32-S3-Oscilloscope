#include "FrequencyCounter.h"

#include <driver/pcnt.h>
#include <esp_err.h>

#include "../config/ScopeConfig.h"

namespace scope {
namespace {

constexpr pcnt_unit_t PCNT_UNIT = PCNT_UNIT_0;
constexpr pcnt_channel_t PCNT_CHANNEL = PCNT_CHANNEL_0;

}

bool FrequencyCounter::begin()
{
    pcnt_config_t pcntConfig = {};

    pcntConfig.pulse_gpio_num = config::FREQUENCY_REF_PIN;
    pcntConfig.ctrl_gpio_num = PCNT_PIN_NOT_USED;

    pcntConfig.lctrl_mode = PCNT_MODE_KEEP;
    pcntConfig.hctrl_mode = PCNT_MODE_KEEP;

    pcntConfig.pos_mode = PCNT_COUNT_INC;
    pcntConfig.neg_mode = PCNT_COUNT_DIS;

    pcntConfig.counter_h_lim = 32767;
    pcntConfig.counter_l_lim = -1;

    pcntConfig.unit = PCNT_UNIT;
    pcntConfig.channel = PCNT_CHANNEL;

    const esp_err_t result = pcnt_unit_config(
        &pcntConfig
    );

    Serial.printf("PCNT INIT: %s\n", esp_err_to_name(result));

    if (result != ESP_OK) {
        ready = false;

        return false;
    }

    // Фильтр пока не включаем.
    // На первом тесте хотим увидеть реальную верхнюю границу.
    pcnt_set_filter_value(PCNT_UNIT, 40);
    pcnt_filter_enable(PCNT_UNIT);
    pcnt_counter_pause(PCNT_UNIT);
    pcnt_counter_clear(PCNT_UNIT);

    measurementStarted = false;
    measurementStartUs = 0;
    pulseAccumulator = 0;
    pausedTimeUs = 0;

    ready = true;

    Serial.printf("FREQUENCY REF READY: GPIO%d\n", config::FREQUENCY_REF_PIN);

    return true;
}

void FrequencyCounter::setEnabled(bool value)
{
    if (!ready || enabled == value) {
        return;
    }

    enabled = value;

    pcnt_counter_pause(PCNT_UNIT);
    pcnt_counter_clear(PCNT_UNIT);

    measurementStarted = false;
    measurementStartUs = 0;
    pulseAccumulator = 0;
    pausedTimeUs = 0;
    lastValidMeasurementMs = 0;
    lastFrequencyHz = 0.0f;
    signalPresent = false;
}

void FrequencyCounter::update()
{
    if (!ready || !enabled) {
        return;
    }

    if (!measurementStarted) {
        pcnt_counter_pause(PCNT_UNIT);
        pcnt_counter_clear(PCNT_UNIT);

        pulseAccumulator = 0;
        pausedTimeUs = 0;

        pcnt_counter_resume(PCNT_UNIT);

        measurementStartUs = micros();
        measurementStarted = true;
        Serial.println("FREQUENCY MEASUREMENT STARTED");

        return;
    }

    int16_t currentCount = 0;
    esp_err_t result = pcnt_get_counter_value(PCNT_UNIT, &currentCount);

    if (result != ESP_OK) {
        return;
    }

    /*
     * Аппаратный PCNT 16-битный.
     * До верхнего лимита не доходим:
     * периодически переносим накопленное
     * количество импульсов в uint32_t.
     */
    if (currentCount >= config::FREQUENCY_REF_FLUSH_COUNT) {
        pcnt_counter_pause(PCNT_UNIT);

        const uint32_t pausedAtUs = micros();
        int16_t finalCount = 0;

        result = pcnt_get_counter_value(PCNT_UNIT, &finalCount);

        if (result == ESP_OK && finalCount > 0) {
            pulseAccumulator += static_cast<uint32_t>(finalCount);
        }

        pcnt_counter_clear(PCNT_UNIT);
        pcnt_counter_resume(PCNT_UNIT);

        const uint32_t resumedAtUs = micros();

        pausedTimeUs += resumedAtUs - pausedAtUs;
    }

    const uint32_t now = micros();

    if (now - measurementStartUs < config::FREQUENCY_REF_PUBLISH_US) {
        return;
    }

    /*
     * Закрываем измерительное окно.
     */
    pcnt_counter_pause(PCNT_UNIT);

    const uint32_t pausedAtUs = micros();
    int16_t finalCount = 0;

    result = pcnt_get_counter_value(PCNT_UNIT, &finalCount);

    if (result == ESP_OK && finalCount > 0) {
        pulseAccumulator += static_cast<uint32_t>(finalCount);
    }

    pcnt_counter_clear(PCNT_UNIT);

    uint32_t elapsedUs = pausedAtUs - measurementStartUs;

    if (elapsedUs > pausedTimeUs) {
        elapsedUs -= pausedTimeUs;
    }
    else {
        elapsedUs = 0;
    }

    if (result == ESP_OK && elapsedUs > 0 && pulseAccumulator > 0) {
        const float measuredFrequency = static_cast<float>(pulseAccumulator) * 1000000.0f / static_cast<float>(elapsedUs);

        if (measuredFrequency <= config::FREQUENCY_REF_MAX_HZ) {
            lastFrequencyHz = measuredFrequency;
            lastValidMeasurementMs = millis();
            signalPresent = true;
        }
        else {
            lastFrequencyHz = 0.0f;
            signalPresent = false;
        }
    }
    else if (millis() - lastValidMeasurementMs > 2500) {
        lastFrequencyHz = 0.0f;
        signalPresent = false;
    }

    // Serial.printf(
    //     "REF AVG pin=%d pulses=%lu "
    //     "time=%luus F=%.3fHz\n",
    //     config::FREQUENCY_REF_PIN,
    //     static_cast<unsigned long>(
    //         pulseAccumulator
    //     ),
    //     static_cast<unsigned long>(
    //         elapsedUs
    //     ),
    //     lastFrequencyHz
    // );

    /*
     * Начинаем новое секундное окно.
     */
    pulseAccumulator = 0;
    pausedTimeUs = 0;
    pcnt_counter_resume(PCNT_UNIT);
    measurementStartUs = micros();
}

bool FrequencyCounter::isReady() const
{
    return ready;
}

bool FrequencyCounter::hasSignal() const
{
    return signalPresent;
}

float FrequencyCounter::frequencyHz() const
{
    return lastFrequencyHz;
}

} // namespace scope
