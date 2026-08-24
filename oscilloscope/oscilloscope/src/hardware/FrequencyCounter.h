#pragma once

#include <Arduino.h>

namespace scope {

class FrequencyCounter
{
public:
    bool begin();
    void setEnabled(bool enabled);
    void update();

    bool isReady() const;
    bool hasSignal() const;

    float frequencyHz() const;

private:
    bool ready = false;
    bool enabled = false;
    bool signalPresent = false;
    bool measurementStarted = false;

    uint32_t measurementStartUs = 0;
    uint32_t pausedTimeUs = 0;
    uint32_t pulseAccumulator = 0;
    uint32_t lastValidMeasurementMs = 0;

    float lastFrequencyHz = 0;
};

} // namespace scope
