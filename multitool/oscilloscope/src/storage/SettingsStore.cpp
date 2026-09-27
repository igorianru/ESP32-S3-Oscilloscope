#include "SettingsStore.h"

#include "../config/StorageConfig.h"

namespace scope {

bool SettingsStore::begin()
{
    ready = preferences.begin(storage_config::NVS_NAMESPACE, false);
    Serial.printf("NVS READY: %s\n", ready ? "YES" : "NO");

    return ready;
}

OperatingMode SettingsStore::loadMode()
{
    if (!ready) {
        savedMode = OperatingMode::Oscilloscope;

        return savedMode;
    }

    const uint8_t stored = preferences.getUChar(
        storage_config::MODE_KEY,
        static_cast<uint8_t>(OperatingMode::Oscilloscope)
    );

    if (!isValidOperatingMode(stored)) {
        savedMode = OperatingMode::Oscilloscope;
        preferences.putUChar(storage_config::MODE_KEY, static_cast<uint8_t>(savedMode));
    }
    else {
        savedMode = static_cast<OperatingMode>(stored);
    }

    Serial.printf("RESTORED MODE: %s\n", operatingModeName(savedMode));

    return savedMode;
}

bool SettingsStore::saveMode(OperatingMode mode)
{
    if (!ready) {
        return false;
    }

    // Не пишем Flash повторно, если режим и так уже сохранён.
    if (mode == savedMode) {
        return true;
    }

    const size_t written = preferences.putUChar(storage_config::MODE_KEY, static_cast<uint8_t>(mode));

    if (written != sizeof(uint8_t)) {
        Serial.println("NVS MODE SAVE ERROR");

        return false;
    }

    savedMode = mode;
    Serial.printf("MODE SAVED: %s\n", operatingModeName(savedMode));

    return true;
}

} // namespace scope
