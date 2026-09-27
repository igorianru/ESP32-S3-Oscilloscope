/*
 * ESP32-S3 Oscilloscope v2
 *
 * Arduino-ESP32 2.x
 *
 * Архитектура:
 * - Core 1: ADC capture + signal analysis
 * - Core 0: display rendering
 * - loop(): только кнопки/управление
 *
 * ВАЖНО:
 * Вход пока не имеет полноценной защиты.
 * Не подавать отрицательное напряжение и напряжение выше допустимого для ADC.
 */

#include <Arduino.h>
#include <esp_arduino_version.h>

#if ESP_ARDUINO_VERSION_MAJOR >= 3
#error "Этот проект рассчитан на Arduino-ESP32 2.x"
#endif

#include "./core/ScopeRuntime.h"

scope::ScopeRuntime runtime;

void setup()
{
    runtime.begin();
}

void loop()
{
    runtime.update();
}
