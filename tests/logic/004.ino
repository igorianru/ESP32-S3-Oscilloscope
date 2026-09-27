#include <Arduino.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"

static constexpr uint8_t TEST_CLK_PIN = 2;
static constexpr uint8_t TEST_CMD_PIN = 4;

static constexpr uint8_t CMD_PIN = 10;
static constexpr uint8_t CLK_PIN = 11;
static constexpr uint8_t INPUT_BASE_PIN = 10;
static constexpr uint8_t INPUT_PIN_COUNT = 6;

static constexpr uint32_t SAMPLE_COUNT = 1024;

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

static void startPwm(uint8_t pin, uint32_t frequency)
{
  gpio_set_function(pin, GPIO_FUNC_PWM);

  uint slice = pwm_gpio_to_slice_num(pin);
  uint channel = pwm_gpio_to_channel(pin);

  uint32_t sysClock = clock_get_hz(clk_sys);
  uint32_t wrap = (sysClock / frequency) - 1;

  pwm_set_clkdiv(slice, 1.0f);
  pwm_set_wrap(slice, wrap);
  pwm_set_chan_level(slice, channel, (wrap + 1) / 2);
  pwm_set_enabled(slice, true);
}

static void initTestSignals()
{
  startPwm(TEST_CLK_PIN, 100000);
  startPwm(TEST_CMD_PIN, 25000);
}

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

static void capture()
{
  pio_sm_set_enabled(pio, sm, false);
  pio_sm_clear_fifos(pio, sm);
  pio_sm_restart(pio, sm);

  dma_channel_set_write_addr(dmaChannel, samples, false);
  dma_channel_set_trans_count(dmaChannel, SAMPLE_COUNT, false);

  dma_start_channel_mask(1u << dmaChannel);
  pio_sm_set_enabled(pio, sm, true);

  dma_channel_wait_for_finish_blocking(dmaChannel);

  pio_sm_set_enabled(pio, sm, false);
}

static uint8_t getSample(uint32_t raw)
{
  return (raw >> INPUT_BASE_PIN) & 0x3F;
}

static void printBinary6(uint8_t value)
{
  for (int bit = 5; bit >= 0; bit--) {
    Serial.print((value >> bit) & 0x01);
  }
}

static void printResult()
{
  uint32_t cmdHigh = 0;

  Serial.println();
  Serial.println("=== CLK STROBED CAPTURE ===");
  Serial.print("clock rising edges captured: ");
  Serial.println(SAMPLE_COUNT);

  for (uint32_t i = 0; i < SAMPLE_COUNT; i++) {
    if (getSample(samples[i]) & 0x01) {
      cmdHigh++;
    }
  }

  Serial.print("CMD high samples: ");
  Serial.println(cmdHigh);

  Serial.print("CMD low samples: ");
  Serial.println(SAMPLE_COUNT - cmdHigh);

  Serial.println();
  Serial.println("first 64 samples: GP15..GP10");

  for (uint32_t i = 0; i < 64; i++) {
    printBinary6(getSample(samples[i]));
    Serial.print(' ');

    if ((i + 1) % 8 == 0) {
      Serial.println();
    }
  }

  Serial.println();
  Serial.println("CMD only:");

  for (uint32_t i = 0; i < 64; i++) {
    Serial.print(getSample(samples[i]) & 0x01);
  }

  Serial.println();
}

void setup()
{
  Serial.begin(115200);

  while (!Serial) {
    delay(10);
  }

  delay(300);

  Serial.println();
  Serial.println("RP2040 Logic Analyzer - external CLK");

  initTestSignals();
  initCapture();

  delay(100);

  capture();
  printResult();
}


void loop()
{
}

