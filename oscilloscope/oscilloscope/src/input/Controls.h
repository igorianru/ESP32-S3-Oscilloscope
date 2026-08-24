#pragma once

#include <atomic>

namespace scope {

class Controls
{
public:
    void begin();
    bool update();
    bool isHold() const;
    void setHold(bool hold);
    int8_t takeEncoderStep();
    bool takeEncoderClick();

private:
    std::atomic_bool holdMode{false};

    bool previous = true;
    unsigned long lastChange = 0;

    static void encoderInterrupt(void *arg);

    volatile uint8_t encoderPreviousState = 0;
    volatile int8_t encoderAccumulator = 0;
    volatile int8_t pendingEncoderSteps = 0;

    bool encoderKeyPrevious = true;
    uint32_t encoderKeyLastChange = 0;

    bool pendingEncoderClick = false;
};

} // namespace scope
