#pragma once

#include <Preferences.h>

#include "../core/OperatingMode.h"

namespace scope {

class SettingsStore
{
public:
    bool begin();

    OperatingMode loadMode();
    bool saveMode(OperatingMode mode);

private:
    Preferences preferences;
    bool ready = false;
    OperatingMode savedMode = OperatingMode::Oscilloscope;
};

} // namespace scope
