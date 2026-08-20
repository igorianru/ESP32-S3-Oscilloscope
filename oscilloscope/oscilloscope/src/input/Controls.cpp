#include "Controls.h"

#include <Arduino.h>

#include "../config/ScopeConfig.h"

namespace scope {

void Controls::begin()
{
    pinMode(config::HOLD_BUTTON_PIN, INPUT_PULLUP);
    pinMode(config::ENCODER_S1_PIN,INPUT_PULLUP);
    pinMode(config::ENCODER_S2_PIN,INPUT_PULLUP);
    pinMode(config::ENCODER_KEY_PIN, INPUT_PULLUP);

    encoderPreviousState = (digitalRead(config::ENCODER_S1_PIN) << 1) | digitalRead(config::ENCODER_S2_PIN);
    encoderKeyPrevious = digitalRead(config::ENCODER_KEY_PIN);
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
    // Encoder rotation
    // ------------------------------------------------------------

    const uint8_t encoderCurrentState = (digitalRead(config::ENCODER_S1_PIN) << 1) |
        digitalRead(config::ENCODER_S2_PIN);

    if (encoderCurrentState != encoderPreviousState) {
        static constexpr int8_t transitionTable[16] = {
            0, -1,  1,  0,
            1,  0,  0, -1,
            -1,  0,  0,  1,
            0,  1, -1,  0
        };

        const uint8_t transition = (encoderPreviousState << 2) | encoderCurrentState;

        encoderAccumulator += transitionTable[transition];
        encoderPreviousState = encoderCurrentState;

        if (encoderAccumulator >= 4) {
            encoderAccumulator = 0;
            pendingEncoderStep = 1;

            Serial.println("ENCODER: RIGHT");
        }
        else if (encoderAccumulator <= -4) {
            encoderAccumulator = 0;
            pendingEncoderStep = -1;

            Serial.println("ENCODER: LEFT");
        }
    }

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
    const int8_t step = pendingEncoderStep;

    pendingEncoderStep = 0;

    return step;
}

bool Controls::takeEncoderClick()
{
    const bool clicked = pendingEncoderClick;

    pendingEncoderClick = false;

    return clicked;
}

} // namespace scope
