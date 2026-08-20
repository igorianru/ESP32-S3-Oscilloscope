#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace scope {

class DisplayDevice : public lgfx::LGFX_Device
{
private:
    lgfx::Panel_ST7796 panel;
    lgfx::Bus_SPI bus;

public:
    DisplayDevice();
};

extern DisplayDevice display;

} // namespace scope
