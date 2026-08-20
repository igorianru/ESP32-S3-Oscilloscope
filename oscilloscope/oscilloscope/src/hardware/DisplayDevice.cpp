#include "DisplayDevice.h"

#include "../config/ScopeConfig.h"

namespace scope {

DisplayDevice display;

DisplayDevice::DisplayDevice()
{
    {
        auto cfg = bus.config();

        cfg.spi_host = SPI2_HOST;
        cfg.spi_mode = 0;
        cfg.freq_write = 40000000;
        cfg.freq_read = 16000000;
        cfg.spi_3wire = false;
        cfg.use_lock = true;
        cfg.pin_sclk = config::DISPLAY_PIN_SCLK;
        cfg.pin_mosi = config::DISPLAY_PIN_MOSI;
        cfg.pin_miso = config::DISPLAY_PIN_MISO;
        cfg.pin_dc = config::DISPLAY_PIN_DC;

        bus.config(cfg);
        panel.setBus(&bus);
    }

    {
        auto cfg = panel.config();

        cfg.pin_cs = config::DISPLAY_PIN_CS;
        cfg.pin_rst = config::DISPLAY_PIN_RST;
        cfg.pin_busy = -1;

        panel.config(cfg);
    }

    setPanel(&panel);
}

} // namespace scope
