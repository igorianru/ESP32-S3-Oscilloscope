#pragma once

#include <Arduino.h>

namespace LogicAnalyzer
{

static constexpr uint8_t CHANNEL_COUNT = 8;
static constexpr uint32_t MAX_SAMPLES = 16384;

struct Capture
{
  uint32_t sampleRate = 0;
  uint32_t sampleCount = 0;
  uint8_t channelCount = 0;

  uint8_t triggerChannel = 0;
  bool triggerFalling = false;
  uint32_t triggerIndex = 0;

  uint8_t samples[MAX_SAMPLES];

  bool ready = false;
};

}
