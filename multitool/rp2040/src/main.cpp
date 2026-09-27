#include <Arduino.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"

static constexpr uint8_t INPUT_BASE_PIN = 10;
static constexpr uint8_t CHANNEL_COUNT = 8;

static constexpr uint32_t DEFAULT_SAMPLE_RATE = 10000000;

static constexpr uint32_t SAMPLE_COUNT = 16384;
static constexpr uint32_t PRE_TRIGGER_SAMPLES = SAMPLE_COUNT / 4;
static constexpr uint32_t POST_TRIGGER_SAMPLES = SAMPLE_COUNT - PRE_TRIGGER_SAMPLES;

static constexpr uint32_t UART_BAUD = 2000000;

static constexpr bool PRINT_CAPTURE_RESULTS = true;

static uint32_t sampleRate = DEFAULT_SAMPLE_RATE;

static uint8_t triggerChannel = 0;
static bool triggerFalling = false;

alignas(SAMPLE_COUNT) static uint8_t samples[SAMPLE_COUNT];
static uint8_t orderedSamples[SAMPLE_COUNT];

static const uint16_t captureInstructions[] = {
    pio_encode_in(pio_pins, CHANNEL_COUNT),
};

static const pio_program captureProgram = {
    .instructions = captureInstructions,
    .length = 1,
    .origin = -1,
};

static PIO pio = pio0;

static uint sm;
static uint programOffset;
static int dmaChannel;

static void initCapture()
{
  for (uint8_t pin = INPUT_BASE_PIN; pin < INPUT_BASE_PIN + CHANNEL_COUNT; pin++) {
    pio_gpio_init(pio, pin);
    gpio_disable_pulls(pin);
  }

  programOffset = pio_add_program(pio, &captureProgram);
  sm = pio_claim_unused_sm(pio, true);

  pio_sm_config config = pio_get_default_sm_config();

  sm_config_set_wrap(&config, programOffset, programOffset);
  sm_config_set_in_pins(&config, INPUT_BASE_PIN);
  sm_config_set_in_shift(&config, false, true, 8);
  sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_RX);

  const float divider =
      static_cast<float>(clock_get_hz(clk_sys)) /
      static_cast<float>(sampleRate);

  sm_config_set_clkdiv(&config, divider);

  pio_sm_set_consecutive_pindirs(
      pio,
      sm,
      INPUT_BASE_PIN,
      CHANNEL_COUNT,
      false
  );

  pio_sm_init(pio, sm, programOffset, &config);

  dmaChannel = dma_claim_unused_channel(true);

  dma_channel_config dmaConfig =
      dma_channel_get_default_config(dmaChannel);

  channel_config_set_transfer_data_size(&dmaConfig, DMA_SIZE_8);
  channel_config_set_read_increment(&dmaConfig, false);
  channel_config_set_write_increment(&dmaConfig, true);

  // SAMPLE_COUNT = 16384 = 2^14 bytes.
  channel_config_set_ring(&dmaConfig, true, 14);

  channel_config_set_dreq(
      &dmaConfig,
      pio_get_dreq(pio, sm, false)
  );

  dma_channel_configure(
      dmaChannel,
      &dmaConfig,
      samples,
      &pio->rxf[sm],
      0xFFFFFFFF,
      false
  );
}

static void printResults()
{
  uint32_t high[CHANNEL_COUNT] = {};
  uint32_t transitions[CHANNEL_COUNT] = {};

  uint8_t previous = samples[0];

  for (uint32_t i = 0; i < SAMPLE_COUNT; i++) {
    const uint8_t current = samples[i];

    for (uint8_t channel = 0; channel < CHANNEL_COUNT; channel++) {
      if (current & (1u << channel)) {
        high[channel]++;
      }

      if (i > 0 && ((current ^ previous) & (1u << channel))) {
        transitions[channel]++;
      }
    }

    previous = current;
  }

  Serial.println();
  Serial.println("=== 8-BIT LOGIC ANALYZER CAPTURE ===");

  Serial.print("sample rate: ");
  Serial.println(sampleRate);

  Serial.print("samples: ");
  Serial.println(SAMPLE_COUNT);

  Serial.print("buffer size: ");
  Serial.print(sizeof(samples));
  Serial.println(" bytes");

  Serial.print("capture time: ");
  Serial.print((SAMPLE_COUNT * 1000.0) / sampleRate, 3);
  Serial.println(" ms");

  Serial.print("trigger: CH");
  Serial.print(triggerChannel);
  Serial.print(' ');
  Serial.println(triggerFalling ? "FALLING" : "RISING");

  Serial.println();

  for (uint8_t channel = 0; channel < CHANNEL_COUNT; channel++) {
    Serial.print("CH");
    Serial.print(channel);
    Serial.print(": high=");
    Serial.print(high[channel]);
    Serial.print(" transitions=");
    Serial.println(transitions[channel]);
  }

  Serial.println();
}

static void waitForCaptureCommand()
{
  Serial.println("Waiting for capture command...");

  while (true) {
    if (Serial.available()) {
      while (Serial.available()) {
        Serial.read();
      }

      Serial.println("Capture requested from USB");

      return;
    }

    if (!Serial1.available()) {
      delay(1);

      continue;
    }

    const uint8_t command = Serial1.read();

    if (command == 'C') {
      Serial.println("Capture requested from ESP32");

      return;
    }

    if (command == 'R') {
      while (Serial1.available() < 4) {
        delayMicroseconds(10);
      }

      const uint32_t requestedSampleRate =
          static_cast<uint32_t>(Serial1.read()) |
          (static_cast<uint32_t>(Serial1.read()) << 8) |
          (static_cast<uint32_t>(Serial1.read()) << 16) |
          (static_cast<uint32_t>(Serial1.read()) << 24);

      if (requestedSampleRate > 0) {
        sampleRate = requestedSampleRate;

        Serial.print("Sample rate set to: ");
        Serial.println(sampleRate);
      }
      else {
        Serial.println("Invalid sample rate");
      }

      continue;
    }

    if (command == 'T') {
      while (Serial1.available() < 2) {
        delayMicroseconds(10);
      }

      const uint8_t channel = Serial1.read();
      const uint8_t edge = Serial1.read();

      if (channel < CHANNEL_COUNT && edge <= 1) {
        triggerChannel = channel;
        triggerFalling = edge == 1;

        Serial.print("Trigger set: CH");
        Serial.print(triggerChannel);
        Serial.print(' ');
        Serial.println(
            triggerFalling ? "FALLING" : "RISING"
        );
      }
      else {
        Serial.println("Invalid trigger configuration");
      }
    }
  }
}

static void sendCaptureToEsp()
{
  static constexpr uint8_t HEADER[] = {
      'L',
      'A',
      '0',
      '1'
  };

  static constexpr uint8_t FOOTER[] = {
      'E',
      'N',
      'D',
      '!'
  };

  const uint32_t currentSampleRate = sampleRate;
  const uint32_t sampleCount = SAMPLE_COUNT;
  const uint8_t channelCount = CHANNEL_COUNT;

  const uint8_t currentTriggerChannel = triggerChannel;
  const uint8_t currentTriggerFalling = triggerFalling ? 1 : 0;
  const uint32_t triggerIndex = PRE_TRIGGER_SAMPLES;

  Serial1.write(HEADER, sizeof(HEADER));

  Serial1.write(
      reinterpret_cast<const uint8_t *>(&currentSampleRate),
      sizeof(currentSampleRate)
  );

  Serial1.write(
      reinterpret_cast<const uint8_t *>(&sampleCount),
      sizeof(sampleCount)
  );

  Serial1.write(
      &channelCount,
      sizeof(channelCount)
  );

  Serial1.write(
      &currentTriggerChannel,
      sizeof(currentTriggerChannel)
  );

  Serial1.write(
      &currentTriggerFalling,
      sizeof(currentTriggerFalling)
  );

  Serial1.write(
      reinterpret_cast<const uint8_t *>(&triggerIndex),
      sizeof(triggerIndex)
  );

  Serial1.write(samples, SAMPLE_COUNT);

  Serial1.write(FOOTER, sizeof(FOOTER));
  Serial1.flush();

  Serial.println("Capture sent to ESP32.");
}

static void waitForTriggerEdge()
{
  const uint8_t pin = INPUT_BASE_PIN + triggerChannel;

  Serial.print("Waiting for CH");
  Serial.print(triggerChannel);
  Serial.print(' ');
  Serial.print(triggerFalling ? "falling" : "rising");
  Serial.println(" edge...");

  if (triggerFalling) {
    while (!gpio_get(pin)) {
      tight_loop_contents();
    }

    while (gpio_get(pin)) {
      tight_loop_contents();
    }
  }
  else {
    while (gpio_get(pin)) {
      tight_loop_contents();
    }

    while (!gpio_get(pin)) {
      tight_loop_contents();
    }
  }

  Serial.println("Trigger!");
}

static void captureTriggered()
{
  pio_sm_set_enabled(pio, sm, false);
  dma_channel_abort(dmaChannel);

  const float divider =
      static_cast<float>(clock_get_hz(clk_sys)) /
      static_cast<float>(sampleRate);

  pio_sm_set_clkdiv(pio, sm, divider);
  pio_sm_clkdiv_restart(pio, sm);

  pio_sm_clear_fifos(pio, sm);
  pio_sm_restart(pio, sm);

  dma_channel_set_write_addr(
      dmaChannel,
      samples,
      false
  );

  dma_channel_set_trans_count(
      dmaChannel,
      0xFFFFFFFF,
      false
  );

  const uint32_t initialRemaining =
      dma_hw->ch[dmaChannel].transfer_count;

  dma_start_channel_mask(1u << dmaChannel);
  pio_sm_set_enabled(pio, sm, true);

  Serial.println("Filling pre-trigger buffer...");

  while (
      initialRemaining -
      dma_hw->ch[dmaChannel].transfer_count <
      PRE_TRIGGER_SAMPLES
  ) {
    tight_loop_contents();
  }

  waitForTriggerEdge();

  const uint32_t triggerRemaining =
      dma_hw->ch[dmaChannel].transfer_count;

  while (
      triggerRemaining -
      dma_hw->ch[dmaChannel].transfer_count <
      POST_TRIGGER_SAMPLES
  ) {
    tight_loop_contents();
  }

  pio_sm_set_enabled(pio, sm, false);
  dma_channel_abort(dmaChannel);

  const uintptr_t writeAddress =
      dma_hw->ch[dmaChannel].write_addr;

  const uint32_t ringStart =
      (
          writeAddress -
          reinterpret_cast<uintptr_t>(samples)
      ) &
      (SAMPLE_COUNT - 1);

  for (uint32_t i = 0; i < SAMPLE_COUNT; i++) {
    orderedSamples[i] =
        samples[(ringStart + i) & (SAMPLE_COUNT - 1)];
  }

  memcpy(
      samples,
      orderedSamples,
      SAMPLE_COUNT
  );
}

void setup()
{
  Serial.begin(115200);

  const uint32_t serialWaitStart = millis();

  while (!Serial && millis() - serialWaitStart < 1500) {
    delay(10);
  }

  Serial1.begin(UART_BAUD);

  Serial.println();
  Serial.println("RP2040 8-bit Logic Analyzer");
  Serial.println("CH0=GP10 CH1=GP11 CH2=GP12 CH3=GP13");
  Serial.println("CH4=GP14 CH5=GP15 CH6=GP16 CH7=GP17");
  Serial.println();

  initCapture();
}

void loop()
{
  waitForCaptureCommand();

  Serial.println("Capturing with 25% pre-trigger...");

  captureTriggered();

  Serial.println("Capture complete.");

  if (PRINT_CAPTURE_RESULTS) {
    printResults();
  }

  sendCaptureToEsp();
}
