#pragma once

#include <Arduino.h>

namespace scope {

enum class OperatingMode : uint8_t
{
    Oscilloscope = 0,
    ComponentAnalyzer,
    SignatureAnalyzer,
    LogicAnalyzer
};

inline bool isValidOperatingMode(uint8_t value)
{
    return value <= static_cast<uint8_t>(OperatingMode::LogicAnalyzer);
}

inline const char *operatingModeName(OperatingMode mode)
{
    switch (mode) {
        case OperatingMode::Oscilloscope:
            return "Oscilloscope";

        case OperatingMode::ComponentAnalyzer:
            return "Component Analyzer";

        case OperatingMode::SignatureAnalyzer:
            return "Signature Analyzer";

        case OperatingMode::LogicAnalyzer:
            return "Logic Analyzer";
    }

    return "Oscilloscope";
}

inline const char *operatingModeWebId(OperatingMode mode)
{
    switch (mode) {
        case OperatingMode::Oscilloscope:
            return "oscilloscope";

        case OperatingMode::ComponentAnalyzer:
            return "component";

        case OperatingMode::SignatureAnalyzer:
            return "signature";

        case OperatingMode::LogicAnalyzer:
            return "logic";
    }

    return "oscilloscope";
}

inline bool operatingModeFromWebId(const char *value, OperatingMode &mode)
{
    if (value == nullptr) {
        return false;
    }

    if (strcmp(value, "oscilloscope") == 0) {
        mode = OperatingMode::Oscilloscope;
        return true;
    }

    if (strcmp(value, "component") == 0) {
        mode = OperatingMode::ComponentAnalyzer;
        return true;
    }

    if (strcmp(value, "signature") == 0) {
        mode = OperatingMode::SignatureAnalyzer;
        return true;
    }

    if (strcmp(value, "logic") == 0) {
        mode = OperatingMode::LogicAnalyzer;
        return true;
    }

    return false;
}

} // namespace scope
