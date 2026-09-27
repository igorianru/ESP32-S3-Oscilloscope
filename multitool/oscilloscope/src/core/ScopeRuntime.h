#pragma once

#include <Arduino.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "../hardware/AdcCapture.h"
#include "../hardware/FrequencyCounter.h"
#include "../input/Controls.h"
#include "../model/ScopeTypes.h"
#include "../network/WebInterface.h"
#include "../storage/SettingsStore.h"
#include "../ui/ScopeDisplay.h"
#include "OperatingMode.h"
#include "../modes/component/ComponentAnalyzer.h"
#include "../modes/logic/LogicAnalyzer.h"

namespace scope {

class ScopeRuntime
{
public:
  void begin();
  void update();

private:
  static void captureTaskEntry(void *argument);
  static void renderTaskEntry(void *argument);
  static void webModeChanged(void *context, OperatingMode mode);
  static void webHoldChanged(void *context, bool hold);
  static void webActionRequested(void *context);

  static OperatingMode webReadMode(void *context);
  static bool webReadHold(void *context);

  void captureTask();
  void renderTask();
  void prepareFrame(ScopeFrame &frame);

  void setMode(OperatingMode mode);
  OperatingMode getMode() const;
  void setHold(bool hold);

  AdcCapture adc;
  FrequencyCounter frequencyCounter;
  ScopeDisplay screen;
  Controls controls;
  SettingsStore settings;
  WebInterface web;
  ComponentAnalyzer componentAnalyzer;
  LogicAnalyzerMode logicAnalyzer;

  ScopeFrame frames[config::FRAME_BUFFER_COUNT];

  QueueHandle_t freeFramesQueue = nullptr;
  QueueHandle_t readyFramesQueue = nullptr;

  TaskHandle_t captureTaskHandle = nullptr;
  TaskHandle_t renderTaskHandle = nullptr;

  std::atomic<OperatingMode> currentMode{OperatingMode::Oscilloscope};
  std::atomic<bool> webActionPending{false};
  std::atomic<bool> componentTestActive{false};
  std::atomic<bool> scopeAdcReleased{false};
  std::atomic<bool> scopeAdcNeedsRestore{false};

  bool componentTestPending = false;
  std::atomic<bool> logicViewMode{false};
  std::atomic<int32_t> logicViewOffsetSamples{0};
  std::atomic<bool> logicTriggerSetup{false};
  std::atomic<uint8_t> logicTriggerChannel{0};
  std::atomic<bool> logicTriggerFalling{false};
  std::atomic<bool> logicZoomMode{false};
  std::atomic<uint32_t> logicVisibleSamples{1024};
  uint32_t frameSequence = 0;
  bool started = false;
};

} // namespace scope
