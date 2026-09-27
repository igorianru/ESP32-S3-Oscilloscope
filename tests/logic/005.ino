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

static constexpr uint32_t SAMPLE_COUNT = 32768;
static constexpr uint32_t CAPTURE_TIMEOUT_MS = 3000;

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

static void stopCapture()
{
  pio_sm_set_enabled(pio, sm, false);
  dma_channel_abort(dmaChannel);
}

static uint32_t capture()
{
  pio_sm_set_enabled(pio, sm, false);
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

      stopCapture();

      return captured;
    }
  }

  pio_sm_set_enabled(pio, sm, false);

  return SAMPLE_COUNT;
}

static void printStats(uint32_t count)
{
  uint32_t high[INPUT_PIN_COUNT] = {};
  uint32_t edges[INPUT_PIN_COUNT] = {};

  if (count == 0) {
    Serial.println("No CLK edges captured.");
    return;
  }

  uint8_t previous = getSample(samples[0]);

  for (uint32_t i = 0; i < count; i++) {
    uint8_t current = getSample(samples[i]);

    for (uint8_t channel = 0; channel < INPUT_PIN_COUNT; channel++) {
      if (current & (1u << channel)) {
        high[channel]++;
      }

      if (i > 0 && ((current ^ previous) & (1u << channel))) {
        edges[channel]++;
      }
    }

    previous = current;
  }

  Serial.println();
  Serial.println("=== SD RAW CAPTURE ===");

  Serial.print("captured rising CLK edges: ");
  Serial.println(count);

  const char *names[INPUT_PIN_COUNT] = {
    "CMD",
    "CLK",
    "DAT0",
    "DAT1",
    "DAT2",
    "DAT3",
  };

  for (uint8_t channel = 0; channel < INPUT_PIN_COUNT; channel++) {
    Serial.print(names[channel]);
    Serial.print(": high=");
    Serial.print(high[channel]);
    Serial.print(" low=");
    Serial.print(count - high[channel]);
    Serial.print(" transitions=");
    Serial.println(edges[channel]);
  }

  Serial.println();
  Serial.println("First 256 CMD bits:");

  uint32_t printCount = min(count, (uint32_t) 256);

  for (uint32_t i = 0; i < printCount; i++) {
    Serial.print(getSample(samples[i]) & 0x01);

    if ((i + 1) % 64 == 0) {
      Serial.println();
    }
  }

  Serial.println();
  Serial.println("First 64 samples as DAT3 DAT2 DAT1 DAT0 CLK CMD:");

  printCount = min(count, (uint32_t) 64);

  for (uint32_t i = 0; i < printCount; i++) {
    uint8_t value = getSample(samples[i]);

    for (int bit = 5; bit >= 0; bit--) {
      Serial.print((value >> bit) & 0x01);
    }

    Serial.print(' ');

    if ((i + 1) % 8 == 0) {
      Serial.println();
    }
  }
}

static void waitForEnter()
{
  while (Serial.available()) {
    Serial.read();
  }

  Serial.println();
  Serial.println("Press ENTER to arm capture.");

  while (!Serial.available()) {
    delay(10);
  }

  while (Serial.available()) {
    Serial.read();
  }
}

void setup()
{
  Serial.begin(115200);

  while (!Serial) {
    delay(10);
  }

  delay(300);

  Serial.println();
  Serial.println("RP2040 SD Sniffer");
  Serial.println("CMD=GP10 CLK=GP11 DAT0=GP12 DAT1=GP13 DAT2=GP14 DAT3=GP15");

  initCapture();
}

void loop()
{
  waitForEnter();

  Serial.println("ARMED - start SD initialization now.");

  uint32_t captured = capture();

  if (captured < SAMPLE_COUNT) {
    Serial.print("Capture timeout. Samples captured: ");
    Serial.println(captured);
  }

  printStats(captured);
}

