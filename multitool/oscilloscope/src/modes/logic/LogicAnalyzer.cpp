#include "LogicAnalyzer.h"

void LogicAnalyzerMode::begin(uint8_t rxPin, uint8_t txPin, uint32_t baudRate)
{
  transport.begin(rxPin, txPin, baudRate);
}

void LogicAnalyzerMode::update()
{
  bool wasReady = capture.ready;

  transport.update(capture);

  if (!wasReady && capture.ready) {
    captureReported = true;
    printCaptureInfo();
  }
}

bool LogicAnalyzerMode::hasCapture() const
{
  return capture.ready;
}

bool LogicAnalyzerMode::takeNewCapture()
{
  const bool ready = captureReported;

  captureReported = false;

  return ready;
}

const LogicAnalyzer::Capture &LogicAnalyzerMode::getCapture() const
{
  return capture;
}

void LogicAnalyzerMode::clearCapture()
{
  capture.ready = false;
  captureReported = false;
}

void LogicAnalyzerMode::requestCapture()
{
  capture.ready = false;
  transport.requestCapture();
}

void LogicAnalyzerMode::setSampleRate(uint32_t sampleRate)
{
  transport.setSampleRate(sampleRate);
}

void LogicAnalyzerMode::setTrigger(uint8_t channel, bool falling)
{
  transport.setTrigger(channel, falling);
}

void LogicAnalyzerMode::printCaptureInfo()
{
  Serial.println();
  Serial.println("=== LOGIC ANALYZER RX ===");

  Serial.print("sample rate: ");
  Serial.println(capture.sampleRate);

  Serial.print("samples: ");
  Serial.println(capture.sampleCount);

  Serial.print("channels: ");
  Serial.println(capture.channelCount);

  if (capture.sampleCount < 2) {
    return;
  }

  uint32_t transitions[LogicAnalyzer::CHANNEL_COUNT] = {};
  uint8_t previous = capture.samples[0];

  for (uint32_t i = 1; i < capture.sampleCount; i++) {
    uint8_t current = capture.samples[i];
    uint8_t changed = current ^ previous;

    for (uint8_t channel = 0; channel < capture.channelCount; channel++) {
      if (changed & (1u << channel)) {
        transitions[channel]++;
      }
    }

    previous = current;
  }

  for (uint8_t channel = 0; channel < capture.channelCount; channel++) {
    Serial.print("CH");
    Serial.print(channel);
    Serial.print(" transitions: ");
    Serial.println(transitions[channel]);
  }
}
