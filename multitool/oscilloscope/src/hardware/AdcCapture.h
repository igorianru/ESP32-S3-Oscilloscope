#pragma once

#include <Arduino.h>
#include <driver/adc.h>
#include <esp_adc_cal.h>

#include "../model/ScopeTypes.h"

namespace scope {

class AdcCapture
{
public:
    bool begin();
    void end();
    bool restoreConfiguration();
    bool capture(uint16_t *samples, CaptureDiagnostics &diagnostics);

    bool isReady() const;
    uint32_t sampleRate() const;
    uint32_t rawToMillivolts(uint16_t raw) const;

private:
    alignas(4) uint8_t dmaBuffer[config::ADC_DMA_READ_BYTES] = {};
    esp_adc_cal_characteristics_t adcCharacteristics = {};
    bool configureController();
    bool ready = false;
};

} // namespace scope
