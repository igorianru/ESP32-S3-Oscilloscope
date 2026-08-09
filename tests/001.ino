#define LGFX_USE_V1

#include <LovyanGFX.hpp>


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

constexpr int ADC_PIN = 4;
constexpr int SAMPLE_COUNT = 256;

unsigned long lastDraw = 0;


void drawStaticUi()
{
    display.fillScreen(TFT_BLACK);

    display.setTextColor(TFT_WHITE, TFT_BLACK);
    display.setTextSize(2);

    display.setCursor(15, 15);
    display.println("ESP32-S3 ADC TEST");

    display.drawFastHLine(15, 45, 450, TFT_DARKGREY);

    display.setCursor(15, 65);
    display.println("RAW:");

    display.setCursor(15, 100);
    display.println("AVG:");

    display.setCursor(15, 135);
    display.println("Voltage:");

    display.setCursor(15, 170);
    display.println("MIN:");

    display.setCursor(240, 170);
    display.println("MAX:");

    display.setCursor(15, 205);
    display.println("Spread:");

    display.drawRect(15, 265, 450, 25, TFT_WHITE);
}


void drawValue(int x, int y, const String &value)
{
    display.fillRect(x, y, 210, 24, TFT_BLACK);
    display.setCursor(x, y);
    display.print(value);
}


void setup()
{
    Serial.begin(115200);

    display.init();
    display.setRotation(1);

    analogReadResolution(12);
    analogSetPinAttenuation(ADC_PIN, ADC_11db);

    drawStaticUi();
}


void loop()
{
    if (millis() - lastDraw < 100) {
        return;
    }

    lastDraw = millis();

    int minValue = 4095;
    int maxValue = 0;
    uint32_t sum = 0;
    int raw = 0;

    for (int i = 0; i < SAMPLE_COUNT; i++) {
        raw = analogRead(ADC_PIN);

        minValue = min(minValue, raw);
        maxValue = max(maxValue, raw);

        sum += raw;
    }

    int average = sum / SAMPLE_COUNT;
    int spread = maxValue - minValue;

    uint32_t millivolts = analogReadMilliVolts(ADC_PIN);

    drawValue(130, 65, String(raw));
    drawValue(130, 100, String(average));
    drawValue(130, 135, String(millivolts) + " mV");

    drawValue(80, 170, String(minValue));
    drawValue(305, 170, String(maxValue));

    drawValue(130, 205, String(spread));

    int barWidth = map(average, 0, 4095, 0, 446);
    barWidth = constrain(barWidth, 0, 446);

    display.fillRect(17, 267, 446, 21, TFT_BLACK);

    if (barWidth > 0) {
        display.fillRect(17, 267, barWidth, 21, TFT_GREEN);
    }
}
