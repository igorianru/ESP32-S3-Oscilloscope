#include <Arduino.h>

#include "hardware/dma.h"
#include "hardware/pio.h"

static constexpr uint8_t CMD_PIN = 10;
static constexpr uint8_t CLK_PIN = 11;
static constexpr uint8_t DAT0_PIN = 12;
static constexpr uint8_t DAT1_PIN = 13;
static constexpr uint8_t DAT2_PIN = 14;
static constexpr uint8_t DAT3_PIN = 15;

static constexpr uint8_t INPUT_BASE_PIN = CMD_PIN;
static constexpr uint8_t INPUT_PIN_COUNT = 6;

static constexpr uint32_t SAMPLE_COUNT = 8192;
static constexpr uint32_t CAPTURE_TIMEOUT_MS = 6000;

static uint32_t samples[SAMPLE_COUNT];

static const uint16_t captureInstructions[] = {
  pio_encode_wait_gpio(false, CLK_PIN),
  pio_encode_wait_gpio(true, CLK_PIN),
  pio_encode_mov(pio_isr, pio_pins),
  pio_encode_push(false, true),
};

static const pio_program captureProgram = {
  .instructions = captureInstructions,
  .length = 4,
  .origin = -1,
};

static PIO pio = pio0;
static uint sm;
static uint programOffset;
static int dmaChannel;

static void initCapture()
{
  for (uint8_t pin = INPUT_BASE_PIN; pin < INPUT_BASE_PIN + INPUT_PIN_COUNT; pin++) {
    pio_gpio_init(pio, pin);
    gpio_disable_pulls(pin);
  }

  programOffset = pio_add_program(pio, &captureProgram);
  sm = pio_claim_unused_sm(pio, true);

  pio_sm_config config = pio_get_default_sm_config();
  sm_config_set_wrap(&config, programOffset, programOffset + captureProgram.length - 1);

  pio_sm_set_consecutive_pindirs(pio, sm, INPUT_BASE_PIN, INPUT_PIN_COUNT, false);
  pio_sm_init(pio, sm, programOffset, &config);

  dmaChannel = dma_claim_unused_channel(true);

  dma_channel_config dmaConfig = dma_channel_get_default_config(dmaChannel);

  channel_config_set_transfer_data_size(&dmaConfig, DMA_SIZE_32);
  channel_config_set_read_increment(&dmaConfig, false);
  channel_config_set_write_increment(&dmaConfig, true);
  channel_config_set_dreq(&dmaConfig, pio_get_dreq(pio, sm, false));

  dma_channel_configure(dmaChannel, &dmaConfig, samples, &pio->rxf[sm], SAMPLE_COUNT, false);
}

static uint8_t getSample(uint32_t raw)
{
  return (raw >> INPUT_BASE_PIN) & 0x3F;
}

static bool getCmdBit(uint32_t index)
{
  return getSample(samples[index]) & 0x01;
}

static uint8_t crc7(const bool *bits, uint32_t count)
{
  uint8_t crc = 0;

  for (uint32_t i = 0; i < count; i++) {
    bool invert = bits[i] ^ ((crc >> 6) & 0x01);

    crc = (crc << 1) & 0x7F;

    if (invert) {
      crc ^= 0x09;
    }
  }

  return crc & 0x7F;
}

static uint32_t capture()
{
  pio_sm_set_enabled(pio, sm, false);
  dma_channel_abort(dmaChannel);

  pio_sm_clear_fifos(pio, sm);
  pio_sm_restart(pio, sm);

  dma_channel_set_write_addr(dmaChannel, samples, false);
  dma_channel_set_trans_count(dmaChannel, SAMPLE_COUNT, false);

  dma_start_channel_mask(1u << dmaChannel);
  pio_sm_set_enabled(pio, sm, true);

  uint32_t started = millis();

  while (dma_channel_is_busy(dmaChannel)) {
    if (millis() - started >= CAPTURE_TIMEOUT_MS) {
      uint32_t remaining = dma_channel_hw_addr(dmaChannel)->transfer_count;
      uint32_t captured = SAMPLE_COUNT - remaining;

      pio_sm_set_enabled(pio, sm, false);
      dma_channel_abort(dmaChannel);

      return captured;
    }
  }

  pio_sm_set_enabled(pio, sm, false);

  return SAMPLE_COUNT;
}

static void decodeCommands(uint32_t count)
{
  Serial.println();
  Serial.println("=== SD COMMANDS ===");

  uint32_t found = 0;

  for (uint32_t start = 0; start + 48 <= count; start++) {
    if (getCmdBit(start) != 0) {
      continue;
    }

    if (getCmdBit(start + 1) != 1) {
      continue;
    }

    if (getCmdBit(start + 47) != 1) {
      continue;
    }

    bool frame[48];

    for (uint32_t i = 0; i < 48; i++) {
      frame[i] = getCmdBit(start + i);
    }

    uint8_t command = 0;

    for (uint32_t i = 2; i < 8; i++) {
      command = (command << 1) | frame[i];
    }

    if (command > 63) {
      continue;
    }

    uint32_t argument = 0;

    for (uint32_t i = 8; i < 40; i++) {
      argument = (argument << 1) | frame[i];
    }

    uint8_t receivedCrc = 0;

    for (uint32_t i = 40; i < 47; i++) {
      receivedCrc = (receivedCrc << 1) | frame[i];
    }

    uint8_t calculatedCrc = crc7(frame, 40);

    if (receivedCrc != calculatedCrc) {
      continue;
    }

    Serial.print("#");
    Serial.print(start);

    Serial.print(" CMD");
    Serial.print(command);

    Serial.print(" arg=0x");

    if (argument < 0x10000000) {
      Serial.print("0");
    }

    if (argument < 0x01000000) {
      Serial.print("0");
    }

    if (argument < 0x00100000) {
      Serial.print("0");
    }

    if (argument < 0x00010000) {
      Serial.print("0");
    }

    if (argument < 0x00001000) {
      Serial.print("0");
    }

    if (argument < 0x00000100) {
      Serial.print("0");
    }

    if (argument < 0x00000010) {
      Serial.print("0");
    }

    Serial.print(argument, HEX);

    Serial.print(" CRC=0x");
    Serial.print(receivedCrc, HEX);

    Serial.println(" OK");

    found++;

    start += 47;
  }

  if (found == 0) {
    Serial.println("No valid host command frames found.");
  }

  Serial.print("commands found: ");
  Serial.println(found);
}

static void printStats(uint32_t count)
{
  uint32_t transitions[INPUT_PIN_COUNT] = {};

  if (count < 2) {
    return;
  }

  uint8_t previous = getSample(samples[0]);

  for (uint32_t i = 1; i < count; i++) {
    uint8_t current = getSample(samples[i]);
    uint8_t changed = current ^ previous;

    for (uint8_t channel = 0; channel < INPUT_PIN_COUNT; channel++) {
      if (changed & (1u << channel)) {
        transitions[channel]++;
      }
    }

    previous = current;
  }

  Serial.println();
  Serial.println("=== CAPTURE STATS ===");

  Serial.print("CLK rising edges: ");
  Serial.println(count);

  Serial.print("CMD transitions: ");
  Serial.println(transitions[0]);

  Serial.print("DAT0 transitions: ");
  Serial.println(transitions[2]);

  Serial.print("DAT1 transitions: ");
  Serial.println(transitions[3]);

  Serial.print("DAT2 transitions: ");
  Serial.println(transitions[4]);

  Serial.print("DAT3 transitions: ");
  Serial.println(transitions[5]);
}

void setup()
{
  Serial.begin(115200);

  while (!Serial) {
    delay(10);
  }

  delay(300);

  Serial.println();
  Serial.println("RP2040 SD Command Sniffer");
  Serial.println("CMD=GP10 CLK=GP11 DAT0=GP12 DAT1=GP13 DAT2=GP14 DAT3=GP15");

  initCapture();

  Serial.println();
  Serial.println("Listening continuously...");
}

void loop()
{
  uint32_t captured = capture();

  if (captured == 0) {
    delay(50);
    return;
  }

  Serial.println();
  Serial.print("Capture finished. Samples: ");
  Serial.println(captured);

  printStats(captured);
  decodeCommands(captured);

  Serial.println();
  Serial.println("Waiting for next SD activity...");

  delay(100);
}

