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
  bool takeEncoderDoubleClick();
  bool takeEncoderLongPress();

private:
  static constexpr uint32_t ENCODER_DOUBLE_CLICK_MS = 320;

  std::atomic_bool holdMode{false};

  bool previous = true;
  unsigned long lastChange = 0;

  static void encoderInterrupt(void *arg);

  volatile uint8_t encoderPreviousState = 0;
  volatile int8_t encoderAccumulator = 0;
  volatile int8_t pendingEncoderSteps = 0;

  bool encoderKeyPrevious = true;
  uint32_t encoderKeyLastChange = 0;

  bool encoderClickWaiting = false;
  uint32_t encoderFirstClickMs = 0;

  bool pendingEncoderClick = false;
  bool pendingEncoderDoubleClick = false;
  static constexpr uint32_t ENCODER_LONG_PRESS_MS = 600;

  bool encoderKeyPressed = false;
  bool encoderLongPressHandled = false;
  uint32_t encoderKeyPressedMs = 0;

  bool pendingEncoderLongPress = false;
};

}// namespace scope
