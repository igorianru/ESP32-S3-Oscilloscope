#include "LogicAnalyzerTransport.h"

static constexpr uint8_t HEADER[] = {'L', 'A', '0', '1'};
static constexpr uint8_t FOOTER[] = {'E', 'N', 'D', '!'};

void LogicAnalyzerTransport::begin(uint8_t rxPin, uint8_t txPin, uint32_t baudRate)
{
  uart.setRxBufferSize(32768);
  uart.begin(baudRate, SERIAL_8N1, rxPin, txPin);
}

uint32_t LogicAnalyzerTransport::readUint32Le(const uint8_t *data)
{
  return static_cast<uint32_t>(data[0]) |
         (static_cast<uint32_t>(data[1]) << 8) |
         (static_cast<uint32_t>(data[2]) << 16) |
         (static_cast<uint32_t>(data[3]) << 24);
}

void LogicAnalyzerTransport::resetReceiver()
{
  state = ReceiveState::WaitHeader;

  headerIndex = 0;
  footerIndex = 0;
  fieldIndex = 0;
  dataIndex = 0;
}

void LogicAnalyzerTransport::startPacket(LogicAnalyzer::Capture &capture)
{
  capture.ready = false;
  capture.sampleRate = 0;
  capture.sampleCount = 0;
  capture.channelCount = 0;
  capture.triggerChannel = 0;
  capture.triggerFalling = false;
  capture.triggerIndex = 0;

  fieldIndex = 0;
  dataIndex = 0;

  state = ReceiveState::SampleRate;
}

bool LogicAnalyzerTransport::readUint32Field(uint8_t value, uint32_t &result)
{
  fieldBuffer[fieldIndex++] = value;

  if (fieldIndex < sizeof(fieldBuffer)) {
    return false;
  }

  result = readUint32Le(fieldBuffer);
  fieldIndex = 0;

  return true;
}

void LogicAnalyzerTransport::handleHeader(uint8_t value, LogicAnalyzer::Capture &capture)
{
  if (value == HEADER[headerIndex]) {
    headerIndex++;

    if (headerIndex == sizeof(HEADER)) {
      headerIndex = 0;
      startPacket(capture);
    }

    return;
  }

  headerIndex = value == HEADER[0] ? 1 : 0;
}

void LogicAnalyzerTransport::handleByte(uint8_t value, LogicAnalyzer::Capture &capture)
{
  switch (state) {
    case ReceiveState::WaitHeader:
      handleHeader(value, capture);
      break;

    case ReceiveState::SampleRate:
      if (readUint32Field(value, capture.sampleRate)) {
        state = ReceiveState::SampleCount;
      }
      break;

    case ReceiveState::SampleCount:
      if (!readUint32Field(value, capture.sampleCount)) {
        break;
      }

      if (capture.sampleCount == 0 || capture.sampleCount > LogicAnalyzer::MAX_SAMPLES) {
        resetReceiver();
        break;
      }

      state = ReceiveState::ChannelCount;
      break;

case ReceiveState::ChannelCount:
  capture.channelCount = value;

  if (capture.channelCount == 0 || capture.channelCount > LogicAnalyzer::CHANNEL_COUNT) {
    resetReceiver();
    break;
  }

  state = ReceiveState::TriggerChannel;
  break;

case ReceiveState::TriggerChannel:
  capture.triggerChannel = value;

  if (capture.triggerChannel >= capture.channelCount) {
    resetReceiver();
    break;
  }

  state = ReceiveState::TriggerEdge;
  break;

  case ReceiveState::TriggerEdge:
    if (value > 1) {
        resetReceiver();
        break;
  }

  capture.triggerFalling = value == 1;
  state = ReceiveState::TriggerIndex;
  break;

  case ReceiveState::TriggerIndex:

  if (!readUint32Field(value, capture.triggerIndex)) {
    break;
  }

  if (capture.triggerIndex >= capture.sampleCount) {
    resetReceiver();
    break;
  }

  dataIndex = 0;
  state = ReceiveState::Data;
  break;

    case ReceiveState::Data:
      capture.samples[dataIndex++] = value;

      if (dataIndex >= capture.sampleCount) {
        footerIndex = 0;
        state = ReceiveState::Footer;
      }
      break;

    case ReceiveState::Footer:
      if (value != FOOTER[footerIndex]) {
        resetReceiver();
        break;
      }

      footerIndex++;

      if (footerIndex == sizeof(FOOTER)) {
        capture.ready = true;
        Serial.printf(
            "LA trigger: CH%u %s index=%lu\n",
            capture.triggerChannel,
            capture.triggerFalling ? "FALLING" : "RISING",
            static_cast<unsigned long>(capture.triggerIndex)
        );
        resetReceiver();
      }
      break;
  }
}

void LogicAnalyzerTransport::update(LogicAnalyzer::Capture &capture)
{
  while (uart.available()) {
    handleByte(uart.read(), capture);
  }
}

void LogicAnalyzerTransport::requestCapture()
{
  uart.write('C');
}

void LogicAnalyzerTransport::setSampleRate(uint32_t sampleRate)
{
  uart.write('R');

  uart.write(static_cast<uint8_t>(sampleRate));
  uart.write(static_cast<uint8_t>(sampleRate >> 8));
  uart.write(static_cast<uint8_t>(sampleRate >> 16));
  uart.write(static_cast<uint8_t>(sampleRate >> 24));
}

void LogicAnalyzerTransport::setTrigger(uint8_t channel, bool falling)
{
  uart.write('T');
  uart.write(channel);
  uart.write(falling ? 1 : 0);
}
