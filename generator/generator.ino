/*
 * Тестовый генератор ESP32-S3
 *
 * GPIO5 - выход сигнала
 * GPIO4 - следующая частота -> GND
 * GPIO6 - следующая форма -> GND
 *
 * SQUARE: 2 / 5 / 10 / 20 / 50 / 100 / 150 / 200 кГц
 * SINE / TRIANGLE / SAW: 2 / 5 / 10 / 20 кГц
 *
 * Arduino-ESP32 2.x
 * Serial Monitor: 115200 baud
 */

#include <Arduino.h>
#include <math.h>
#include <driver/sigmadelta.h>

// Пины
constexpr int SIGNAL_PIN = 5;
constexpr int FREQUENCY_BUTTON_PIN = 4;
constexpr int WAVE_BUTTON_PIN = 6;

// SQUARE / LEDC
constexpr int SIGNAL_CHANNEL = 0;
constexpr int SQUARE_RESOLUTION = 3;

const uint32_t squareFrequencies[] = {
    2000,
    5000,
    10000,
    20000,
    50000,
    100000,
    150000,
    200000
};

constexpr int SQUARE_FREQUENCY_COUNT = sizeof(squareFrequencies) / sizeof(squareFrequencies[0]);

// SINE / TRIANGLE / SAW
const uint32_t analogFrequencies[] = {
    2000,
    5000,
    10000,
    20000
};

constexpr int ANALOG_FREQUENCY_COUNT = sizeof(analogFrequencies) / sizeof(analogFrequencies[0]);
constexpr int WAVE_SAMPLE_COUNT = 20;

// Sigma Delta
constexpr sigmadelta_channel_t SD_CHANNEL = SIGMADELTA_CHANNEL_0;
constexpr int SD_AMPLITUDE = 80;

// Hardware Timer
constexpr uint32_t WAVE_TIMER_TICK_RATE = 10000000;

// Формы
enum WaveformType
{
    WAVE_SQUARE,
    WAVE_SINE,
    WAVE_TRIANGLE,
    WAVE_SAW
};

struct Waveform
{
    const char *name;
    WaveformType type;
};

const Waveform waveforms[] = {
    {"SQUARE", WAVE_SQUARE},
    {"SINE", WAVE_SINE},
    {"TRIANGLE", WAVE_TRIANGLE},
    {"SAW", WAVE_SAW}
};

constexpr int WAVEFORM_COUNT = sizeof(waveforms) / sizeof(waveforms[0]);

int waveformIndex = 0;
int squareFrequencyIndex = 0;
int analogFrequencyIndex = 1;

// Таблица формы
int8_t waveTable[WAVE_SAMPLE_COUNT];

volatile int waveSampleIndex = 0;
volatile bool analogWaveRunning = false;

// Timer
hw_timer_t *waveTimer = nullptr;

// Кнопки
struct Button
{
    int pin;
    bool lastRawState;
    bool stableState;
    uint32_t changedAt;
};

Button frequencyButton = {
    FREQUENCY_BUTTON_PIN,
    HIGH,
    HIGH,
    0
};

Button waveButton = {
    WAVE_BUTTON_PIN,
    HIGH,
    HIGH,
    0
};

// Диагностика
uint32_t lastStatusLog = 0;
double lastSquareFrequency = 0;
double lastAnalogFrequency = 0;

bool isAnalogWave()
{
    return waveforms[waveformIndex].type != WAVE_SQUARE;
}

uint32_t currentFrequency()
{
    return isAnalogWave() ? analogFrequencies[analogFrequencyIndex] : squareFrequencies[squareFrequencyIndex];
}

void buildWaveTable()
{
    const WaveformType type = waveforms[waveformIndex].type;

    for (int i = 0; i < WAVE_SAMPLE_COUNT; i++) {
        const float phase = (float)i / (float)WAVE_SAMPLE_COUNT;
        float value = 0;

        if (type == WAVE_SINE) {
            value = sinf(phase * 2.0f * PI);
        }
        else if (type == WAVE_TRIANGLE) {
            value = phase < 0.5f ? -1.0f + phase * 4.0f : 3.0f - phase * 4.0f;
        }
        else if (type == WAVE_SAW) {
            value = -1.0f + phase * 2.0f;
        }

        int duty = roundf(value * SD_AMPLITUDE);
        duty = constrain(duty, -SD_AMPLITUDE, SD_AMPLITUDE);
        waveTable[i] = (int8_t)duty;
    }
}

void IRAM_ATTR onWaveTimer()
{
    if (!analogWaveRunning) {
        return;
    }

    sigmadelta_set_duty(SD_CHANNEL, waveTable[waveSampleIndex]);

    waveSampleIndex++;

    if (waveSampleIndex >= WAVE_SAMPLE_COUNT) {
        waveSampleIndex = 0;
    }
}

void stopAnalogWave()
{
    analogWaveRunning = false;

    if (waveTimer != nullptr) {
        timerAlarmDisable(waveTimer);
    }
}

void startAnalogWave()
{
    stopAnalogWave();

    ledcWrite(SIGNAL_CHANNEL, 0);
    ledcDetachPin(SIGNAL_PIN);

    buildWaveTable();

    sigmadelta_config_t config = {};
    config.channel = SD_CHANNEL;
    config.sigmadelta_duty = waveTable[0];
    config.sigmadelta_prescale = 1;
    config.sigmadelta_gpio = SIGNAL_PIN;

    const esp_err_t result = sigmadelta_config(&config);
    Serial.printf("sigmadelta_config: %s\n", esp_err_to_name(result));

    const uint32_t frequency = analogFrequencies[analogFrequencyIndex];
    const uint32_t updateRate = frequency * WAVE_SAMPLE_COUNT;

    uint64_t timerAlarm = WAVE_TIMER_TICK_RATE / updateRate;

    if (timerAlarm == 0) {
        timerAlarm = 1;
    }

    lastAnalogFrequency = (double)WAVE_TIMER_TICK_RATE / ((double)timerAlarm * WAVE_SAMPLE_COUNT);

    waveSampleIndex = 0;
    timerWrite(waveTimer, 0);
    timerAlarmWrite(waveTimer, timerAlarm, true);

    analogWaveRunning = true;
    timerAlarmEnable(waveTimer);
}

void startSquare()
{
    stopAnalogWave();

    const uint32_t frequency = squareFrequencies[squareFrequencyIndex];

    lastSquareFrequency = ledcSetup(SIGNAL_CHANNEL, frequency, SQUARE_RESOLUTION);
    ledcAttachPin(SIGNAL_PIN, SIGNAL_CHANNEL);
    ledcWrite(SIGNAL_CHANNEL, 4);
}

void applyGeneratorSettings(const char *reason)
{
    Serial.println();
    Serial.println(">>> APPLY GENERATOR SETTINGS");
    Serial.printf("Wave: %s\n", waveforms[waveformIndex].name);
    Serial.printf("Frequency: %lu Hz\n", currentFrequency());

    if (isAnalogWave()) {
        startAnalogWave();
    }
    else {
        startSquare();
    }

    Serial.printf("Reason: %s\n", reason);
}

void printGeneratorStatus(const char *reason)
{
    Serial.println();
    Serial.println("================================================");
    Serial.printf("EVENT: %s\n", reason);
    Serial.println("------------------------------------------------");
    Serial.printf("GPIO: %d\n", SIGNAL_PIN);
    Serial.printf("Wave: %s\n", waveforms[waveformIndex].name);

    if (isAnalogWave()) {
        const uint32_t requestedFrequency = analogFrequencies[analogFrequencyIndex];
        const uint32_t updateRate = requestedFrequency * WAVE_SAMPLE_COUNT;

        Serial.printf("Requested frequency: %lu Hz\n", requestedFrequency);
        Serial.printf("Real frequency: %.2f Hz\n", lastAnalogFrequency);
        Serial.printf("Wave samples: %d\n", WAVE_SAMPLE_COUNT);
        Serial.printf("Update rate: %lu S/s\n", updateRate);
        Serial.println("Output: FILTERED GPIO5");
    }
    else {
        Serial.printf("Requested frequency: %lu Hz\n", squareFrequencies[squareFrequencyIndex]);
        Serial.printf("Real LEDC frequency: %.2f Hz\n", lastSquareFrequency);
        Serial.println("Duty: 50%");
        Serial.println("Output: RAW GPIO5");
    }

    Serial.println("================================================");
}

bool buttonPressed(Button &button)
{
    const bool rawState = digitalRead(button.pin);

    if (rawState != button.lastRawState) {
        button.lastRawState = rawState;
        button.changedAt = millis();
    }

    if (millis() - button.changedAt < 30) {
        return false;
    }

    if (rawState != button.stableState) {
        button.stableState = rawState;

        if (rawState == LOW) {
            return true;
        }
    }

    return false;
}

void nextFrequency()
{
    if (isAnalogWave()) {
        analogFrequencyIndex++;

        if (analogFrequencyIndex >= ANALOG_FREQUENCY_COUNT) {
            analogFrequencyIndex = 0;
        }
    }
    else {
        squareFrequencyIndex++;

        if (squareFrequencyIndex >= SQUARE_FREQUENCY_COUNT) {
            squareFrequencyIndex = 0;
        }
    }

    applyGeneratorSettings("FREQUENCY CHANGED");
}

void nextWaveform()
{
    waveformIndex++;

    if (waveformIndex >= WAVEFORM_COUNT) {
        waveformIndex = 0;
    }

    applyGeneratorSettings("WAVE CHANGED");
}

void setup()
{
    Serial.begin(115200);
    delay(1000);

    Serial.println();
    Serial.println();
    Serial.println("###############################################");
    Serial.println("ESP32-S3 TEST SIGNAL GENERATOR");
    Serial.println("###############################################");

    // Кнопки
    pinMode(FREQUENCY_BUTTON_PIN, INPUT_PULLUP);
    pinMode(WAVE_BUTTON_PIN, INPUT_PULLUP);

    // LEDC
    ledcSetup(SIGNAL_CHANNEL, squareFrequencies[0], SQUARE_RESOLUTION);
    ledcAttachPin(SIGNAL_PIN, SIGNAL_CHANNEL);

    // Hardware Timer
    waveTimer = timerBegin(0, 8, true);
    timerAttachInterrupt(waveTimer, &onWaveTimer, true);
    timerAlarmWrite(waveTimer, 100, true);
    timerAlarmDisable(waveTimer);

    // Первый сигнал
    applyGeneratorSettings("BOOT");
    printGeneratorStatus("BOOT");

    Serial.println();
    Serial.println("GPIO4 = next frequency");
    Serial.println("GPIO6 = next waveform");
}

void loop()
{
    if (buttonPressed(frequencyButton)) {
        nextFrequency();
    }

    if (buttonPressed(waveButton)) {
        nextWaveform();
    }

    if (millis() - lastStatusLog >= 2000) {
        lastStatusLog = millis();
        printGeneratorStatus("HEARTBEAT");
    }

    delay(2);
}
