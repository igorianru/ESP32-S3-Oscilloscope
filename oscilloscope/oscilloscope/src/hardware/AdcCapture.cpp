#include "AdcCapture.h"

#include <esp_err.h>
#include <soc/soc_caps.h>

#include "../config/ScopeConfig.h"

namespace scope {

bool AdcCapture::begin()
{
    adc_digi_init_config_t dmaConfig = {};

    dmaConfig.max_store_buf_size = config::SAMPLE_COUNT * SOC_ADC_DIGI_RESULT_BYTES * 2;
    dmaConfig.conv_num_each_intr = config::ADC_DMA_READ_BYTES;
    dmaConfig.adc1_chan_mask = BIT(config::ADC_CHANNEL);
    dmaConfig.adc2_chan_mask = 0;

    const esp_err_t result = adc_digi_initialize(&dmaConfig);

    Serial.printf("adc_digi_initialize: %s\n", esp_err_to_name(result));

    if (result != ESP_OK) {
        ready = false;

        return false;
    }

    if (!configureController()) {
        adc_digi_deinitialize();

        ready = false;

        return false;
    }

    esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &adcCharacteristics);

    ready = true;

    return true;
}

bool AdcCapture::configureController()
{
    static adc_digi_pattern_config_t adcPattern[1];

    adcPattern[0].atten = ADC_ATTEN_DB_11;
    adcPattern[0].channel = config::ADC_CHANNEL;
    adcPattern[0].unit = 0;
    adcPattern[0].bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;

    adc_digi_configuration_t adcConfig = {};

    adcConfig.conv_limit_en = false;
    adcConfig.conv_limit_num = 0;
    adcConfig.pattern_num = 1;
    adcConfig.adc_pattern = adcPattern;
    adcConfig.sample_freq_hz = config::ADC_SAMPLE_RATE;
    adcConfig.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    adcConfig.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;

    const esp_err_t result = adc_digi_controller_configure(&adcConfig);

    Serial.printf("adc_digi_controller_configure: %s\n", esp_err_to_name(result));

    return result == ESP_OK;
}

void AdcCapture::end()
{
    if (!ready) {
        return;
    }

    const esp_err_t result = adc_digi_deinitialize();

    Serial.printf(
        "adc_digi_deinitialize: %s\n",
        esp_err_to_name(result)
    );

    if (result == ESP_OK) {
        ready = false;
    }
}

bool AdcCapture::restoreConfiguration()
{
    if (!ready) {
        return false;
    }

    return configureController();
}

bool AdcCapture::capture(uint16_t *samples, CaptureDiagnostics &diagnostics)
{
    diagnostics = {};

    if (!ready || samples == nullptr) {
        return false;
    }

    auto drainRingBuffer = [this]() {
        for (;;) {
            uint32_t drainedBytes = 0;
            const esp_err_t drainResult = adc_digi_read_bytes(dmaBuffer, sizeof(dmaBuffer), &drainedBytes, 0 );

            if (drainResult == ESP_ERR_TIMEOUT || drainedBytes == 0) {
                break;
            }

            if (drainResult != ESP_OK && drainResult != ESP_ERR_INVALID_STATE) {
                Serial.printf("adc_digi_read_bytes drain: %s\n", esp_err_to_name(drainResult));

                break;
            }
        }
    };

    int sampleIndex = 0;

    esp_err_t startResult = adc_digi_start();

    if (startResult != ESP_OK) {
        Serial.printf("adc_digi_start: %s\n", esp_err_to_name(startResult));

        return false;
    }

    uint32_t dataStartTime = micros();

    while (sampleIndex < config::SAMPLE_COUNT) {
        uint32_t bytesRead = 0;
        const esp_err_t readResult = adc_digi_read_bytes(dmaBuffer, sizeof(dmaBuffer), &bytesRead, 100);

        if (readResult == ESP_ERR_INVALID_STATE) {
            diagnostics.overflowCount++;

            const esp_err_t stopResult = adc_digi_stop();

            if (stopResult != ESP_OK) {
                Serial.printf("adc_digi_stop after overflow: %s\n", esp_err_to_name(stopResult));

                return false;
            }

            drainRingBuffer();

            startResult = adc_digi_start();

            if (startResult != ESP_OK) {
                Serial.printf("adc_digi_start after overflow: %s\n", esp_err_to_name(startResult));

                return false;
            }

            // Начинаем полностью новый кадр.
            sampleIndex = 0;

            diagnostics.bytesRead = 0;
            diagnostics.chunkCount = 0;
            diagnostics.invalidResults = 0;
            diagnostics.misalignedReads = 0;

            dataStartTime = micros();

            continue;
        }

        if (readResult != ESP_OK) {
            Serial.printf("adc_digi_read_bytes: %s\n", esp_err_to_name(readResult));

            break;
        }

        if (bytesRead % SOC_ADC_DIGI_RESULT_BYTES != 0) {
            diagnostics.misalignedReads++;
        }

        diagnostics.bytesRead += bytesRead;
        diagnostics.chunkCount++;

        for (
            uint32_t offset = 0;
            offset + SOC_ADC_DIGI_RESULT_BYTES <= bytesRead && sampleIndex < config::SAMPLE_COUNT;
            offset += SOC_ADC_DIGI_RESULT_BYTES
        ) {
            auto *data = reinterpret_cast<adc_digi_output_data_t *>(&dmaBuffer[offset]);

            if (data->type2.unit != 0 || data->type2.channel != config::ADC_CHANNEL) {
                diagnostics.invalidResults++;

                continue;
            }

            samples[sampleIndex] = data->type2.data;
            sampleIndex++;
        }
    }

    const uint32_t dataEndTime = micros();
    const esp_err_t stopResult = adc_digi_stop();

    if (stopResult != ESP_OK) {
        Serial.printf("adc_digi_stop: %s\n", esp_err_to_name(stopResult));

        return false;
    }

    // adc_digi_stop() не гарантирует очистку внутреннего ringbuffer.
    // Убираем остаток данных, чтобы следующий кадр не начинался
    // с отсчётов предыдущего захвата.
    drainRingBuffer();

    diagnostics.captureTimeUs = dataEndTime - dataStartTime;
    diagnostics.validSamples = sampleIndex;

    if (sampleIndex != config::SAMPLE_COUNT) {
        Serial.printf("ADC PARTIAL FRAME: %d/%d\n", sampleIndex, config::SAMPLE_COUNT);

        return false;
    }

    return true;
}

bool AdcCapture::isReady() const
{
    return ready;
}

uint32_t AdcCapture::sampleRate() const
{
    return config::ADC_SAMPLE_RATE;
}

uint32_t AdcCapture::rawToMillivolts(uint16_t raw) const
{
    return esp_adc_cal_raw_to_voltage(raw, &adcCharacteristics);
}

} // namespace scope
