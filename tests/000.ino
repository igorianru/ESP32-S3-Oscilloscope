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


void setup()
{
    Serial.begin(115200);

    display.init();
    display.setRotation(1); // 480 x 320

    // Быстрая проверка основных цветов
    display.fillScreen(TFT_RED);
    delay(500);

    display.fillScreen(TFT_GREEN);
    delay(500);

    display.fillScreen(TFT_BLUE);
    delay(500);

    display.fillScreen(TFT_BLACK);

    // Рамка
    display.drawRect(
        0,
        0,
        display.width(),
        display.height(),
        TFT_WHITE
    );

    // Несколько линий для проверки геометрии
    display.drawLine(
        0,
        0,
        display.width() - 1,
        display.height() - 1,
        TFT_RED
    );

    display.drawLine(
        display.width() - 1,
        0,
        0,
        display.height() - 1,
        TFT_GREEN
    );

    // Текст
    display.setTextColor(TFT_WHITE);
    display.setTextSize(2);
    display.setCursor(20, 20);
    display.println("ESP32-S3");

    display.setCursor(20, 50);
    display.println("TFT 480x320");

    display.setCursor(20, 80);
    display.println("Display test OK");

    Serial.printf(
        "Display: %d x %d\n",
        display.width(),
        display.height()
    );
}


void loop()
{
}
