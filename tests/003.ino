#define LGFX_USE_V1

#include <LovyanGFX.hpp>
#include <esp_arduino_version.h>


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
constexpr int SIGNAL_FREQ = 10;
constexpr int SIGNAL_RESOLUTION = 14;

#if ESP_ARDUINO_VERSION_MAJOR < 3
constexpr int SIGNAL_CHANNEL = 0;
#endif


// График
constexpr int GRAPH_X = 10;
constexpr int GRAPH_Y = 70;
constexpr int GRAPH_W = 460;
constexpr int GRAPH_H = 235;

constexpr int SAMPLE_COUNT = GRAPH_W;
constexpr int SAMPLE_INTERVAL_US = 2000;

uint16_t samples[SAMPLE_COUNT];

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

    // 50% duty при 14 битах: диапазон 0...16383
    ledcWrite(
        SIGNAL_CHANNEL,
        8192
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
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        samples[i] = analogRead(ADC_PIN);

        delayMicroseconds(SAMPLE_INTERVAL_US);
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


// Немного расширяем отображаемый диапазон,
// чтобы 0 и 3.3 В не упирались в края экрана.
const int viewMin = -600;
const int viewMax = 4700;

    // if (spread < 150) {
    //     viewMin = average - 75;
    //     viewMax = average + 75;
    // } else {
    //     int margin = max(20, spread / 10);

    //     viewMin = minValue - margin;
    //     viewMax = maxValue + margin;
    // }

    // viewMin = max(0, viewMin);
    // viewMax = min(4095, viewMax);

    // if (viewMax <= viewMin) {
    //     viewMax = viewMin + 1;
    // }


    drawGrid();


    // Осциллограмма
    for (int i = 1; i < SAMPLE_COUNT; i++) {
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
        "AVG:%d  MIN:%d MAX:%d",
        average,
        minValue,
        maxValue
    );


    display.setCursor(10, 32);

    display.printf(
        "PWM:%dHz  2ms/point SP:%d",
        SIGNAL_FREQ,
        spread
    );
}


void setup()
{
    Serial.begin(115200);

    display.init();
    display.setRotation(1);

    display.fillScreen(TFT_BLACK);


    // Встроенный ADC
    analogReadResolution(12);

    analogSetPinAttenuation(
        ADC_PIN,
        ADC_11db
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
