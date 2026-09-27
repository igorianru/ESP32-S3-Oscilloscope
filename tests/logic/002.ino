#include <Arduino.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"

static constexpr uint8_t TEST_PIN = 2;
static constexpr uint8_t INPUT_PIN = 10;

static constexpr uint32_t SAMPLE_RATE = 1000000;
static constexpr uint32_t TEST_FREQUENCY = 100000;

static constexpr uint32_t SAMPLE_COUNT = 4096;

static uint32_t samples[SAMPLE_COUNT];

static const uint16_t captureInstructions[] = {
  pio_encode_mov(pio_isr, pio_pins),
  pio_encode_push(false, true),
};

static const pio_program captureProgram = {
  .instructions = captureInstructions,
  .length = 2,
  .origin = -1,
};

static PIO pio = pio0;

static uint sm;
static uint programOffset;

static int dmaChannel;

static void initTestSignal()
{
  gpio_set_function(TEST_PIN, GPIO_FUNC_PWM);

  uint slice = pwm_gpio_to_slice_num(TEST_PIN);
  uint channel = pwm_gpio_to_channel(TEST_PIN);

  uint32_t sysClock = clock_get_hz(clk_sys);

  uint32_t wrap = (sysClock / TEST_FREQUENCY) - 1;

  pwm_set_clkdiv(slice, 1.0f);
  pwm_set_wrap(slice, wrap);

  pwm_set_chan_level(
    slice,
    channel,
    (wrap + 1) / 2
  );

  pwm_set_enabled(slice, true);
}

static void initCapture()
{
  pio_gpio_init(pio, INPUT_PIN);

  gpio_disable_pulls(INPUT_PIN);

  programOffset = pio_add_program(
    pio,
    &captureProgram
  );

  sm = pio_claim_unused_sm(
    pio,
    true
  );

  pio_sm_config config =
    pio_get_default_sm_config();

  sm_config_set_wrap(
    &config,
    programOffset,
    programOffset + 1
  );

  sm_config_set_in_pins(
    &config,
    INPUT_PIN
  );

  /*
   * Две инструкции на одну выборку:
   *
   * MOV ISR, PINS
   * PUSH
   *
   * Поэтому PIO должна работать в 2 раза быстрее,
   * чем требуемая частота выборки.
   */
  float divider =
    (float) clock_get_hz(clk_sys) /
    (SAMPLE_RATE * 2.0f);

  sm_config_set_clkdiv(
    &config,
    divider
  );

  pio_sm_set_consecutive_pindirs(
    pio,
    sm,
    INPUT_PIN,
    1,
    false
  );

  pio_sm_init(
    pio,
    sm,
    programOffset,
    &config
  );

  dmaChannel =
    dma_claim_unused_channel(true);

  dma_channel_config dmaConfig =
    dma_channel_get_default_config(
      dmaChannel
    );

  channel_config_set_transfer_data_size(
    &dmaConfig,
    DMA_SIZE_32
  );

  channel_config_set_read_increment(
    &dmaConfig,
    false
  );

  channel_config_set_write_increment(
    &dmaConfig,
    true
  );

  channel_config_set_dreq(
    &dmaConfig,
    pio_get_dreq(
      pio,
      sm,
      false
    )
  );

  dma_channel_configure(
    dmaChannel,
    &dmaConfig,
    samples,
    &pio->rxf[sm],
    SAMPLE_COUNT,
    false
  );
}

static void capture()
{
  pio_sm_set_enabled(
    pio,
    sm,
    false
  );

  pio_sm_clear_fifos(
    pio,
    sm
  );

  pio_sm_restart(
    pio,
    sm
  );

  dma_channel_set_write_addr(
    dmaChannel,
    samples,
    false
  );

  dma_channel_set_trans_count(
    dmaChannel,
    SAMPLE_COUNT,
    false
  );

  dma_start_channel_mask(
    1u << dmaChannel
  );

  pio_sm_set_enabled(
    pio,
    sm,
    true
  );

  dma_channel_wait_for_finish_blocking(
    dmaChannel
  );

  pio_sm_set_enabled(
    pio,
    sm,
    false
  );
}

static void printResult()
{
  uint32_t edges = 0;
  uint32_t highSamples = 0;

  bool previous =
    samples[0] & 0x01;

  for (uint32_t i = 0; i < SAMPLE_COUNT; i++) {
    bool current =
      samples[i] & 0x01;

    if (current) {
      highSamples++;
    }

    if (i > 0 && current != previous) {
      edges++;
    }

    previous = current;
  }

  Serial.println();
  Serial.println("=== CAPTURE ===");

  Serial.print("samples: ");
  Serial.println(SAMPLE_COUNT);

  Serial.print("sample rate: ");
  Serial.println(SAMPLE_RATE);

  Serial.print("edges: ");
  Serial.println(edges);

  Serial.print("high: ");
  Serial.println(highSamples);

  Serial.print("low: ");
  Serial.println(SAMPLE_COUNT - highSamples);

  Serial.println();
  Serial.println("first 100 samples:");

  for (uint32_t i = 0; i < 100; i++) {
    Serial.print(
      samples[i] & 0x01
    );

    if ((i + 1) % 50 == 0) {
      Serial.println();
    }
  }
}

void setup()
{
  Serial.begin(115200);

  delay(1500);

  Serial.println();
  Serial.println("RP2040 Logic Analyzer");

  initTestSignal();
  initCapture();

  delay(100);

  capture();
  printResult();
}

void loop()
{
}

