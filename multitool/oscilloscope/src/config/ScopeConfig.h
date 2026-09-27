#pragma once

#include <Arduino.h>
#include <driver/adc.h>
#include <soc/soc_caps.h>
#include <freertos/FreeRTOS.h>

namespace scope {
namespace config {

// ------------------------------------------------------------
// ADC
// ------------------------------------------------------------

constexpr adc1_channel_t ADC_CHANNEL = ADC1_CHANNEL_3; // GPIO4
constexpr uint32_t ADC_SAMPLE_RATE = 80645;
constexpr int ADC_DMA_READ_BYTES = 1024;
constexpr int SAMPLE_COUNT = 4096;

constexpr int ADC_RAW_MAX = (1 << SOC_ADC_DIGI_MAX_BITWIDTH) - 1;

// ------------------------------------------------------------
// Display ST7796
// ------------------------------------------------------------

constexpr int DISPLAY_WIDTH = 480;
constexpr int DISPLAY_HEIGHT = 320;

constexpr int DISPLAY_PIN_SCLK = 12;
constexpr int DISPLAY_PIN_MOSI = 11;
constexpr int DISPLAY_PIN_MISO = -1;
constexpr int DISPLAY_PIN_DC = 13;
constexpr int DISPLAY_PIN_CS = 10;
constexpr int DISPLAY_PIN_RST = 16;

constexpr int GRAPH_X = 10;
constexpr int GRAPH_Y = 72;
constexpr int GRAPH_W = 460;
constexpr int GRAPH_H = 238;

constexpr uint32_t SPLASH_DURATION_MS = 1300;

// ------------------------------------------------------------
// Controls
// ------------------------------------------------------------

constexpr int HOLD_BUTTON_PIN = 6;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 150;

constexpr int ENCODER_S1_PIN = 17;
constexpr int ENCODER_S2_PIN = 18;
constexpr int ENCODER_KEY_PIN = 21;

constexpr uint32_t ENCODER_BUTTON_DEBOUNCE_MS = 120;

// ------------------------------------------------------------
// High frequency reference input
// ------------------------------------------------------------

constexpr int FREQUENCY_REF_PIN = 7;
constexpr uint32_t FREQUENCY_REF_PUBLISH_US = 1000000;
constexpr int16_t FREQUENCY_REF_FLUSH_COUNT = 24000;
constexpr float FREQUENCY_REF_MAX_HZ = 220000.0f;

// ------------------------------------------------------------
// Signal analysis
// ------------------------------------------------------------

constexpr int MIN_SIGNAL_SPREAD = 30;
constexpr float GRAPH_SIGNAL_USAGE = 0.64f;
constexpr int MIN_VERTICAL_RAW_RANGE = 256;
constexpr float MIN_RELIABLE_PERIOD_SAMPLES = 5.0f;
constexpr int DEFAULT_VISIBLE_SAMPLES = 256;

constexpr int DIGITAL_EDGE_BAND_PERCENT = 15;
constexpr int DIGITAL_EXTREME_PERCENT = 70;
constexpr int MAX_PERIODS = 256;

constexpr float ETS_AUTO_START_HZ = 19000.0f;

constexpr int ETS_BINS_PER_PERIOD = 64;
constexpr int ETS_PERIODS_SHOWN = 3;

constexpr int ETS_MIN_FILLED_BINS = 12;

// ------------------------------------------------------------
// Tasks
// ------------------------------------------------------------

// ADC/DMA и анализ отдельно от отрисовки.
constexpr BaseType_t CAPTURE_TASK_CORE = 1;
constexpr BaseType_t RENDER_TASK_CORE = 0;

constexpr UBaseType_t CAPTURE_TASK_PRIORITY = 2;
constexpr UBaseType_t RENDER_TASK_PRIORITY = 1;

constexpr uint32_t CAPTURE_TASK_STACK = 8192;
constexpr uint32_t RENDER_TASK_STACK = 6144;

constexpr int FRAME_BUFFER_COUNT = 2;

// ------------------------------------------------------------
// Component Analyzer
// ------------------------------------------------------------

constexpr int COMPONENT_SENSE_A_PIN = 1;
constexpr int COMPONENT_SENSE_B_PIN = 2;
constexpr int COMPONENT_SENSE_C_PIN = 5;

constexpr int COMPONENT_STRONG_A_PIN = 8;
constexpr int COMPONENT_STRONG_B_PIN = 9;
constexpr int COMPONENT_STRONG_C_PIN = 14;

constexpr int COMPONENT_WEAK_A_PIN = 38;
constexpr int COMPONENT_WEAK_B_PIN = 39;
constexpr int COMPONENT_WEAK_C_PIN = 40;

constexpr float COMPONENT_STRONG_RESISTOR = 1000.0f;
constexpr float COMPONENT_WEAK_RESISTOR = 470000.0f;

constexpr uint32_t COMPONENT_SETTLE_US = 3000;

} // namespace config
} // namespace scope
