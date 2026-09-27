#pragma once

#include <Arduino.h>

#include "../model/LogicAnalyzerTypes.h"

class LogicAnalyzerTransport
{
public:
  void begin(uint8_t rxPin, uint8_t txPin, uint32_t baudRate);
  void update(LogicAnalyzer::Capture &capture);
  void requestCapture();
  void setSampleRate(uint32_t sampleRate);
  void setTrigger(uint8_t channel, bool falling);

private:
  enum class ReceiveState
  {
    WaitHeader,
    SampleRate,
    SampleCount,
    ChannelCount,
    TriggerChannel,
    TriggerEdge,
    TriggerIndex,
    Data,
    Footer
  };

  HardwareSerial uart{1};

  ReceiveState state = ReceiveState::WaitHeader;

  uint8_t headerIndex = 0;
  uint8_t footerIndex = 0;

  uint8_t fieldBuffer[4] = {};
  uint8_t fieldIndex = 0;

  uint32_t dataIndex = 0;

  void resetReceiver();
  void startPacket(LogicAnalyzer::Capture &capture);
  void handleHeader(uint8_t value, LogicAnalyzer::Capture &capture);
  void handleByte(uint8_t value, LogicAnalyzer::Capture &capture);

  bool readUint32Field(uint8_t value, uint32_t &result);

  static uint32_t readUint32Le(const uint8_t *data);
};
