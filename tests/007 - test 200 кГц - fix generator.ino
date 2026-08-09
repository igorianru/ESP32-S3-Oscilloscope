#define LGFX_USE_V1

#include <LovyanGFX.hpp>
#include <esp_arduino_version.h>
#include <driver/adc.h>

extern "C" {
#include <hal/adc_hal.h>
}

class LGFX : public lgfx::LGFX_Device
{
private:
    lgfx::Panel_ST7796 _panel;
    lgfx::Bus_SPI _bus;

public:
    LGFX()
    {
        {
            auto cfg = _bus.config();

            cfg.spi_host = SPI2_HOST;
            cfg.spi_mode = 0;
            cfg.freq_write = 40000000;
            cfg.freq_read = 16000000;
            cfg.spi_3wire = false;
            cfg.use_lock = true;

            cfg.pin_sclk = 12;
            cfg.pin_mosi = 11;
            cfg.pin_miso = -1;
            cfg.pin_dc = 13;

            _bus.config(cfg);
            _panel.setBus(&_bus);
        }

        {
            auto cfg = _panel.config();

            cfg.pin_cs = 10;
            cfg.pin_rst = 16;
            cfg.pin_busy = -1;

            _panel.config(cfg);
        }

        setPanel(&_panel);
    }
};


LGFX display;


// ADC
constexpr int ADC_PIN = 4;


// Генератор тестового сигнала
constexpr int SIGNAL_PIN = 5;
constexpr int SIGNAL_FREQ = 200000;
constexpr int SIGNAL_RESOLUTION = 1;

#if ESP_ARDUINO_VERSION_MAJOR < 3
constexpr int SIGNAL_CHANNEL = 0;
#endif


// График
constexpr int GRAPH_X = 10;
constexpr int GRAPH_Y = 70;
constexpr int GRAPH_W = 460;
constexpr int GRAPH_H = 235;

constexpr int SAMPLE_COUNT = 4096;
constexpr int VISIBLE_SAMPLES = GRAPH_W;
constexpr int SAMPLE_INTERVAL_US = 0;

constexpr int TRIGGER_LEVEL = 2000;

bool triggerLocked = false;

uint32_t captureTimeUs = 0;

uint16_t samples[SAMPLE_COUNT];

inline uint16_t fastAdcRead()
{
    adc_ll_rtc_enable_channel(
        ADC_NUM_1,
        ADC1_CHANNEL_3
    );

    adc_ll_rtc_start_convert(
        ADC_NUM_1,
        ADC1_CHANNEL_3
    );

    while (!adc_ll_rtc_convert_is_done(ADC_NUM_1)) {
    }

    uint16_t value =
        adc_ll_rtc_get_convert_value(ADC_NUM_1);

    adc_ll_rtc_reset();

    return value;
}

void setupSignalGenerator()
{
    double realFreq = ledcSetup(
        SIGNAL_CHANNEL,
        SIGNAL_FREQ,
        SIGNAL_RESOLUTION
    );

    ledcAttachPin(
        SIGNAL_PIN,
        SIGNAL_CHANNEL
    );

    ledcWrite(
        SIGNAL_CHANNEL,
        1
    );

    Serial.printf(
        "PWM frequency: %.2f Hz\n",
        realFreq
    );
}


void drawGrid()
{
    display.fillRect(
        GRAPH_X,
        GRAPH_Y,
        GRAPH_W,
        GRAPH_H,
        TFT_BLACK
    );

    for (int x = GRAPH_X; x <= GRAPH_X + GRAPH_W; x += 46) {
        display.drawFastVLine(
            x,
            GRAPH_Y,
            GRAPH_H,
            TFT_DARKGREY
        );
    }

    for (int y = GRAPH_Y; y <= GRAPH_Y + GRAPH_H; y += 47) {
        display.drawFastHLine(
            GRAPH_X,
            y,
            GRAPH_W,
            TFT_DARKGREY
        );
    }

    display.drawRect(
        GRAPH_X,
        GRAPH_Y,
        GRAPH_W,
        GRAPH_H,
        TFT_WHITE
    );
}


void captureSamples()
{
    uint32_t startTime = micros();

    for (int i = 0; i < SAMPLE_COUNT; i++) {
        samples[i] = fastAdcRead();
    }

    captureTimeUs = micros() - startTime;

    triggerLocked = false;

    for (int i = 1; i < SAMPLE_COUNT; i++) {
        if (
            samples[i - 1] < TRIGGER_LEVEL &&
            samples[i] >= TRIGGER_LEVEL
        ) {
            triggerLocked = true;
            break;
        }
    }
}

void drawSamples()
{
    int minValue = 4095;
    int maxValue = 0;
    uint32_t sum = 0;

    for (int i = 0; i < SAMPLE_COUNT; i++) {
        minValue = min(
            minValue,
            (int)samples[i]
        );

        maxValue = max(
            maxValue,
            (int)samples[i]
        );

        sum += samples[i];
    }

    int average = sum / SAMPLE_COUNT;
    int spread = maxValue - minValue;


    // Фиксированный масштаб с запасом сверху и снизу
    const int viewMin = -600;
    const int viewMax = 4700;


    drawGrid();


    // Осциллограмма:
    // одно измерение = один пиксель по горизонтали
    for (int i = 1; i < VISIBLE_SAMPLES; i++) {
        int y1 = map(
            samples[i - 1],
            viewMin,
            viewMax,
            GRAPH_Y + GRAPH_H - 1,
            GRAPH_Y + 1
        );

        int y2 = map(
            samples[i],
            viewMin,
            viewMax,
            GRAPH_Y + GRAPH_H - 1,
            GRAPH_Y + 1
        );

        y1 = constrain(
            y1,
            GRAPH_Y + 1,
            GRAPH_Y + GRAPH_H - 1
        );

        y2 = constrain(
            y2,
            GRAPH_Y + 1,
            GRAPH_Y + GRAPH_H - 1
        );

        display.drawLine(
            GRAPH_X + i - 1,
            y1,
            GRAPH_X + i,
            y2,
            TFT_GREEN
        );
    }


    // Реальная скорость чтения ADC
    uint32_t sampleRate =
        (uint32_t)SAMPLE_COUNT * 1000000UL / captureTimeUs;


    // Верхняя информация
    display.fillRect(
        0,
        0,
        480,
        65,
        TFT_BLACK
    );

    display.setTextColor(
        TFT_WHITE,
        TFT_BLACK
    );

    display.setTextSize(2);


    display.setCursor(10, 5);

    display.printf(
        "AVG:%d MIN:%d MAX:%d",
        average,
        minValue,
        maxValue
    );


    display.setCursor(10, 32);

    display.printf(
        "PWM:%dHz  %luS/s TRIG:%s",
        SIGNAL_FREQ,
        sampleRate,
        triggerLocked ? "OK" : "NO"
    );
}


void setup()
{
    Serial.begin(115200);

    display.init();
    display.setRotation(1);

    display.fillScreen(TFT_BLACK);


    // Встроенный ADC
    adc1_config_width(ADC_WIDTH_BIT_12);

    adc1_config_channel_atten(
        ADC1_CHANNEL_3,
        ADC_ATTEN_DB_11
    );

    adc_power_acquire();

    adc_ll_set_controller(
        ADC_NUM_1,
        ADC_LL_CTRL_RTC
    );

    adc_ll_rtc_enable_channel(
        ADC_NUM_1,
        ADC1_CHANNEL_3
    );

    // Генератор прямоугольника
    setupSignalGenerator();


    display.setTextColor(
        TFT_WHITE,
        TFT_BLACK
    );

    display.setTextSize(2);

    display.setCursor(10, 10);
    display.println("Starting PWM test...");

    delay(500);
}


void loop()
{
    captureSamples();
    drawSamples();
}
