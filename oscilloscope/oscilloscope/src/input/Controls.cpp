#include "Controls.h"
#include <Arduino.h>
#include "../config/ScopeConfig.h"
#include <soc/gpio_reg.h>
#include <soc/soc.h>

namespace scope {

const int8_t DRAM_ATTR ENCODER_TRANSITION_TABLE[16] = {
    0, -1, 1, 0,
    1, 0, 0, -1,
    -1, 0, 0, 1,
    0, 1, -1, 0
};

void Controls::begin()
{
    pinMode(config::HOLD_BUTTON_PIN, INPUT_PULLUP);
    pinMode(config::ENCODER_S1_PIN, INPUT_PULLUP);
    pinMode(config::ENCODER_S2_PIN, INPUT_PULLUP);
    pinMode(config::ENCODER_KEY_PIN, INPUT_PULLUP);

    encoderPreviousState = (digitalRead(config::ENCODER_S1_PIN) << 1) | digitalRead(config::ENCODER_S2_PIN);
    encoderKeyPrevious = digitalRead(config::ENCODER_KEY_PIN);

    attachInterruptArg(config::ENCODER_S1_PIN, encoderInterrupt, this, CHANGE);
    attachInterruptArg(config::ENCODER_S2_PIN, encoderInterrupt, this, CHANGE);
}

void ARDUINO_ISR_ATTR Controls::encoderInterrupt(void *arg)
{
    auto *controls = static_cast<Controls *>(arg);

    const uint32_t levels = REG_READ(GPIO_IN_REG);

    const uint8_t currentState =
      (((levels >> config::ENCODER_S1_PIN) & 1U) << 1) | ((levels >> config::ENCODER_S2_PIN) & 1U);

    if (currentState != controls->encoderPreviousState) {
        const uint8_t transition = (controls->encoderPreviousState << 2) | currentState;

        controls->encoderAccumulator += ENCODER_TRANSITION_TABLE[transition];
        controls->encoderPreviousState = currentState;

        if (controls->encoderAccumulator >= 4) {
            controls->encoderAccumulator = 0;

            if (controls->pendingEncoderSteps < 8) {
                controls->pendingEncoderSteps++;
            }
        }
        else if (controls->encoderAccumulator <= -4) {
            controls->encoderAccumulator = 0;

            if (controls->pendingEncoderSteps > -8) {
                controls->pendingEncoderSteps--;
            }
        }
    }
}

bool Controls::update()
{
    const bool current = digitalRead(config::HOLD_BUTTON_PIN);

    if (previous == HIGH && current == LOW && millis() - lastChange > config::BUTTON_DEBOUNCE_MS) {
        lastChange = millis();
        holdMode.store( !holdMode.load(std::memory_order_relaxed), std::memory_order_relaxed);

        previous = current;

        return true;
    }

    previous = current;

    // ------------------------------------------------------------
    // Encoder button
    // ------------------------------------------------------------

    const bool encoderKeyCurrent = digitalRead(config::ENCODER_KEY_PIN);

    if (
        encoderKeyPrevious == HIGH &&
        encoderKeyCurrent == LOW &&
        millis() - encoderKeyLastChange > config::ENCODER_BUTTON_DEBOUNCE_MS
    ) {
        encoderKeyLastChange = millis();
        pendingEncoderClick = true;

        Serial.println("ENCODER: CLICK");
    }

    encoderKeyPrevious = encoderKeyCurrent;

    return false;
}

bool Controls::isHold() const
{
    return holdMode.load(std::memory_order_relaxed);
}

void Controls::setHold(bool hold)
{
    holdMode.store(hold, std::memory_order_relaxed);
}

int8_t Controls::takeEncoderStep()
{
    int8_t step = 0;

    if (pendingEncoderSteps > 0) {
        pendingEncoderSteps--;
        step = 1;
    }
    else if (pendingEncoderSteps < 0) {
        pendingEncoderSteps++;
        step = -1;
    }

    if (step > 0) {
        Serial.println("ENCODER: RIGHT");
    }
    else if (step < 0) {
        Serial.println("ENCODER: LEFT");
    }

    return step;
}

bool Controls::takeEncoderClick()
{
    const bool clicked = pendingEncoderClick;

    pendingEncoderClick = false;

    return clicked;
}

} // namespace scope
