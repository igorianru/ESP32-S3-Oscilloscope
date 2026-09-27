#pragma once

#include <Arduino.h>

#include "../../hardware/LogicAnalyzerTransport.h"
#include "../../model/LogicAnalyzerTypes.h"

class LogicAnalyzerMode
{
public:
  void begin(uint8_t rxPin, uint8_t txPin, uint32_t baudRate);
  void update();

  bool hasCapture() const;
  bool takeNewCapture();
  const LogicAnalyzer::Capture &getCapture() const;

  void clearCapture();
  void requestCapture();
  void setSampleRate(uint32_t sampleRate);
  void setTrigger(uint8_t channel, bool falling);

private:
  LogicAnalyzerTransport transport;
  LogicAnalyzer::Capture capture;

  bool captureReported = false;

  void printCaptureInfo();
};
