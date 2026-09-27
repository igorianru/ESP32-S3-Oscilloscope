#include <Arduino.h>

static constexpr uint8_t LED_PIN = LED_BUILTIN;

void setup()
{
  pinMode(LED_PIN, OUTPUT);

  Serial.begin(115200);

  delay(1500);

  Serial.println("RP2040 acquisition module started");
}

void loop()
{
  digitalWrite(LED_PIN, HIGH);
  delay(250);

  digitalWrite(LED_PIN, LOW);
  delay(250);

  Serial.println("RP2040 alive");
}

