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

static constexpr uint32_t BLOCK_SAMPLES = 1024;
static constexpr uint32_t BLOCK_TIMEOUT_MS = 100;
static constexpr uint32_t ACTIVITY_END_MS = 250;

static uint32_t samples[BLOCK_SAMPLES];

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

static bool activityActive = false;
static uint32_t activityStarted = 0;
static uint32_t lastActivity = 0;
static uint32_t totalClocks = 0;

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

  dma_channel_configure(dmaChannel, &dmaConfig, samples, &pio->rxf[sm], BLOCK_SAMPLES, false);
}

static uint8_t getSample(uint32_t raw)
{
  return (raw >> INPUT_BASE_PIN) & 0x3F;
}

static uint32_t captureBlock()
{
  pio_sm_set_enabled(pio, sm, false);
  dma_channel_abort(dmaChannel);

  pio_sm_clear_fifos(pio, sm);
  pio_sm_restart(pio, sm);

  dma_channel_set_write_addr(dmaChannel, samples, false);
  dma_channel_set_trans_count(dmaChannel, BLOCK_SAMPLES, false);

  dma_start_channel_mask(1u << dmaChannel);
  pio_sm_set_enabled(pio, sm, true);

  uint32_t started = millis();

  while (dma_channel_is_busy(dmaChannel)) {
    if (millis() - started >= BLOCK_TIMEOUT_MS) {
      uint32_t remaining = dma_channel_hw_addr(dmaChannel)->transfer_count;
      uint32_t captured = BLOCK_SAMPLES - remaining;

      pio_sm_set_enabled(pio, sm, false);
      dma_channel_abort(dmaChannel);

      return captured;
    }
  }

  pio_sm_set_enabled(pio, sm, false);

  return BLOCK_SAMPLES;
}

static void printBlock(uint32_t count)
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

  Serial.print("CLK=");
  Serial.print(count);

  Serial.print(" CMD=");
  Serial.print(transitions[0]);

  Serial.print(" D0=");
  Serial.print(transitions[2]);

  Serial.print(" D1=");
  Serial.print(transitions[3]);

  Serial.print(" D2=");
  Serial.print(transitions[4]);

  Serial.print(" D3=");
  Serial.println(transitions[5]);
}

static void handleBlock(uint32_t count)
{
  if (count > 0) {
    if (!activityActive) {
      activityActive = true;
      activityStarted = millis();
      totalClocks = 0;

      Serial.println();
      Serial.println("[SD] ACTIVITY START");
    }

    lastActivity = millis();
    totalClocks += count;

    printBlock(count);

    return;
  }

  if (activityActive && millis() - lastActivity >= ACTIVITY_END_MS) {
    activityActive = false;

    Serial.println("[SD] ACTIVITY END");

    Serial.print("total clocks: ");
    Serial.println(totalClocks);

    Serial.print("duration: ");
    Serial.print(millis() - activityStarted);
    Serial.println(" ms");

    Serial.println();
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
  Serial.println("RP2040 SD Live Monitor");
  Serial.println("CMD=GP10 CLK=GP11 DAT0=GP12 DAT1=GP13 DAT2=GP14 DAT3=GP15");
  Serial.println("Listening...");

  initCapture();
}

void loop()
{
  uint32_t captured = captureBlock();

  handleBlock(captured);
}

