/*
 * Тестовый генератор ESP32-S3
 *
 * GPIO5 - выход сигнала
 *
 * GPIO4 - кнопка изменения частоты -> GND
 * GPIO6 - кнопка изменения формы -> GND
 *
 *
 * Формы:
 *
 * SQUARE
 *   - частота изменяется кнопкой GPIO4
 *   - выход RAW GPIO5
 *
 * SINE
 * TRIANGLE
 * SAW
 *   - всегда 5 кГц
 *   - выход после RC-фильтра
 *
 *
 * Arduino-ESP32 2.x
 *
 * Serial Monitor:
 * 115200 baud
 */


#include <Arduino.h>
#include <math.h>
#include <driver/sigmadelta.h>


// ------------------------------------------------------------
// Пины
// ------------------------------------------------------------

constexpr int SIGNAL_PIN = 5;

constexpr int FREQUENCY_BUTTON_PIN = 4;
constexpr int WAVE_BUTTON_PIN = 6;


// ------------------------------------------------------------
// SQUARE / LEDC
// ------------------------------------------------------------

constexpr int SIGNAL_CHANNEL = 0;

constexpr int SQUARE_RESOLUTION = 3;


// ------------------------------------------------------------
// Частоты SQUARE
// ------------------------------------------------------------

const uint32_t squareFrequencies[] = {
    1000,
    5000,
    10000,
    20000,
    50000,
    100000,
    150000,
    200000
};


constexpr int SQUARE_FREQUENCY_COUNT =
    sizeof(squareFrequencies) /
    sizeof(squareFrequencies[0]);


int frequencyIndex = 0;


// ------------------------------------------------------------
// Аналогоподобные формы
// ------------------------------------------------------------

constexpr uint32_t ANALOG_FREQUENCY =
    5000;


// ------------------------------------------------------------
// Количество точек одного периода
// ------------------------------------------------------------
//
// 20 точек * 5000 Гц =
//
// 100 000 обновлений формы в секунду.
//
// Для тестового генератора этого достаточно.
// После RC-фильтра ступеньки дополнительно
// сглаживаются.
// ------------------------------------------------------------

constexpr int WAVE_SAMPLE_COUNT = 20;

constexpr uint32_t WAVE_UPDATE_RATE =
    ANALOG_FREQUENCY *
    WAVE_SAMPLE_COUNT;


// ------------------------------------------------------------
// Sigma Delta
// ------------------------------------------------------------

constexpr sigmadelta_channel_t SD_CHANNEL =
    SIGMADELTA_CHANNEL_0;


// Не используем весь диапазон -128...127.
//
// Оставляем запас сверху и снизу.

constexpr int SD_AMPLITUDE = 80;


// ------------------------------------------------------------
// Формы
// ------------------------------------------------------------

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

    {
        "SQUARE",
        WAVE_SQUARE
    },

    {
        "SINE",
        WAVE_SINE
    },

    {
        "TRIANGLE",
        WAVE_TRIANGLE
    },

    {
        "SAW",
        WAVE_SAW
    }
};


constexpr int WAVEFORM_COUNT =
    sizeof(waveforms) /
    sizeof(waveforms[0]);


int waveformIndex = 0;


// ------------------------------------------------------------
// Таблица формы
// ------------------------------------------------------------

int8_t waveTable[
    WAVE_SAMPLE_COUNT
];


volatile int waveSampleIndex = 0;

volatile bool analogWaveRunning = false;


// ------------------------------------------------------------
// Hardware Timer
// ------------------------------------------------------------
//
// APB = 80 MHz.
//
// Делитель 8:
//
// 80 MHz / 8 = 10 MHz
//
// 1 tick = 0.1 мкс.
//
// Нам нужно 100 000 обновлений/сек:
//
// период = 10 мкс
//
// 10 мкс / 0.1 мкс = 100 ticks.
// ------------------------------------------------------------

hw_timer_t *waveTimer = nullptr;

constexpr uint64_t WAVE_TIMER_ALARM =
    100;


// ------------------------------------------------------------
// Кнопки
// ------------------------------------------------------------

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


// ------------------------------------------------------------
// Диагностика
// ------------------------------------------------------------

uint32_t lastStatusLog = 0;

double lastSquareFrequency = 0;


// ------------------------------------------------------------
// Текущая форма аналоговая?
// ------------------------------------------------------------

bool isAnalogWave()
{
    return
        waveforms[
            waveformIndex
        ].type !=
        WAVE_SQUARE;
}


// ------------------------------------------------------------
// Построение таблицы
// ------------------------------------------------------------

void buildWaveTable()
{
    WaveformType type =
        waveforms[
            waveformIndex
        ].type;


    for (
        int i = 0;
        i < WAVE_SAMPLE_COUNT;
        i++
    ) {
        float phase =
            (float)i /
            (float)WAVE_SAMPLE_COUNT;


        float value = 0;


        // ----------------------------------------------------
        // SINE
        //
        // -1 ... +1
        // ----------------------------------------------------

        if (
            type ==
            WAVE_SINE
        ) {
            value =
                sinf(
                    phase *
                    2.0f *
                    PI
                );
        }


        // ----------------------------------------------------
        // TRIANGLE
        //
        // -1 -> +1 -> -1
        // ----------------------------------------------------

        else if (
            type ==
            WAVE_TRIANGLE
        ) {
            if (
                phase <
                0.5f
            ) {
                value =
                    -1.0f +
                    phase *
                    4.0f;
            }
            else {
                value =
                    3.0f -
                    phase *
                    4.0f;
            }
        }


        // ----------------------------------------------------
        // SAW
        //
        // -1 -> +1
        // затем резкий сброс
        // ----------------------------------------------------

        else if (
            type ==
            WAVE_SAW
        ) {
            value =
                -1.0f +
                phase *
                2.0f;
        }


        int duty =
            roundf(
                value *
                SD_AMPLITUDE
            );


        duty =
            constrain(
                duty,
                -SD_AMPLITUDE,
                SD_AMPLITUDE
            );


        waveTable[i] =
            (int8_t)duty;
    }
}


// ------------------------------------------------------------
// Timer ISR
// ------------------------------------------------------------

void IRAM_ATTR onWaveTimer()
{
    if (
        !analogWaveRunning
    ) {
        return;
    }


    sigmadelta_set_duty(
        SD_CHANNEL,
        waveTable[
            waveSampleIndex
        ]
    );


    waveSampleIndex++;


    if (
        waveSampleIndex >=
        WAVE_SAMPLE_COUNT
    ) {
        waveSampleIndex = 0;
    }
}


// ------------------------------------------------------------
// Остановить аналоговую форму
// ------------------------------------------------------------

void stopAnalogWave()
{
    analogWaveRunning =
        false;


    if (
        waveTimer != nullptr
    ) {
        timerAlarmDisable(
            waveTimer
        );
    }
}


// ------------------------------------------------------------
// Запустить SINE / TRIANGLE / SAW
// ------------------------------------------------------------

void startAnalogWave()
{
    stopAnalogWave();


    // --------------------------------------------------------
    // Убираем LEDC с GPIO5
    // --------------------------------------------------------

    ledcWrite(
        SIGNAL_CHANNEL,
        0
    );


    ledcDetachPin(
        SIGNAL_PIN
    );


    // --------------------------------------------------------
    // Строим нужную форму
    // --------------------------------------------------------

    buildWaveTable();


    // --------------------------------------------------------
    // Sigma Delta
    // --------------------------------------------------------
    //
    // prescale = 1
    //
    // Модулятор работает от быстрого
    // внутреннего источника.
    // --------------------------------------------------------

    sigmadelta_config_t config = {};


    config.channel =
        SD_CHANNEL;

    config.sigmadelta_duty =
        waveTable[0];

    config.sigmadelta_prescale =
        1;

    config.sigmadelta_gpio =
        SIGNAL_PIN;


    esp_err_t result =
        sigmadelta_config(
            &config
        );


    Serial.printf(
        "sigmadelta_config: %s\n",
        esp_err_to_name(
            result
        )
    );


    waveSampleIndex = 0;


    timerWrite(
        waveTimer,
        0
    );


    analogWaveRunning =
        true;


    timerAlarmEnable(
        waveTimer
    );
}


// ------------------------------------------------------------
// Запустить SQUARE
// ------------------------------------------------------------

void startSquare()
{
    stopAnalogWave();


    uint32_t frequency =
        squareFrequencies[
            frequencyIndex
        ];


    // GPIO снова подключаем к LEDC.

    lastSquareFrequency =
        ledcSetup(
            SIGNAL_CHANNEL,
            frequency,
            SQUARE_RESOLUTION
        );


    ledcAttachPin(
        SIGNAL_PIN,
        SIGNAL_CHANNEL
    );


    // 4 / 8 = 50%

    ledcWrite(
        SIGNAL_CHANNEL,
        4
    );
}


// ------------------------------------------------------------
// Применение текущей формы
// ------------------------------------------------------------

void applyGeneratorSettings(
    const char *reason
)
{
    Serial.println();

    Serial.println(
        ">>> APPLY GENERATOR SETTINGS"
    );


    Serial.printf(
        "Wave: %s\n",
        waveforms[
            waveformIndex
        ].name
    );


    if (
        isAnalogWave()
    ) {
        Serial.printf(
            "Frequency: %lu Hz FIXED\n",
            ANALOG_FREQUENCY
        );


        startAnalogWave();
    }
    else {
        Serial.printf(
            "Frequency: %lu Hz\n",
            squareFrequencies[
                frequencyIndex
            ]
        );


        startSquare();
    }


    Serial.printf(
        "Reason: %s\n",
        reason
    );
}


// ------------------------------------------------------------
// Вывод состояния
// ------------------------------------------------------------

void printGeneratorStatus(
    const char *reason
)
{
    Serial.println();

    Serial.println(
        "================================================"
    );


    Serial.printf(
        "EVENT: %s\n",
        reason
    );


    Serial.println(
        "------------------------------------------------"
    );


    Serial.printf(
        "GPIO: %d\n",
        SIGNAL_PIN
    );


    Serial.printf(
        "Wave: %s\n",
        waveforms[
            waveformIndex
        ].name
    );


    if (
        isAnalogWave()
    ) {
        Serial.printf(
            "Frequency: %lu Hz\n",
            ANALOG_FREQUENCY
        );


        Serial.printf(
            "Wave samples: %d\n",
            WAVE_SAMPLE_COUNT
        );


        Serial.printf(
            "Update rate: %lu S/s\n",
            WAVE_UPDATE_RATE
        );


        Serial.println(
            "Output: FILTERED"
        );
    }
    else {
        Serial.printf(
            "Requested frequency: %lu Hz\n",
            squareFrequencies[
                frequencyIndex
            ]
        );


        Serial.printf(
            "Real LEDC frequency: %.2f Hz\n",
            lastSquareFrequency
        );


        Serial.println(
            "Duty: 50%"
        );


        Serial.println(
            "Output: RAW GPIO5"
        );
    }


    Serial.println(
        "================================================"
    );
}


// ------------------------------------------------------------
// Кнопка
// ------------------------------------------------------------

bool buttonPressed(
    Button &button
)
{
    bool rawState =
        digitalRead(
            button.pin
        );


    if (
        rawState !=
        button.lastRawState
    ) {
        button.lastRawState =
            rawState;

        button.changedAt =
            millis();
    }


    if (
        millis() -
        button.changedAt <
        30
    ) {
        return false;
    }


    if (
        rawState !=
        button.stableState
    ) {
        button.stableState =
            rawState;


        if (
            rawState ==
            LOW
        ) {
            return true;
        }
    }


    return false;
}


// ------------------------------------------------------------
// Следующая частота
// ------------------------------------------------------------

void nextFrequency()
{
    // Для SINE / TRIANGLE / SAW
    // частота специально фиксирована.

    if (
        isAnalogWave()
    ) {
        Serial.println(
            "Frequency fixed at 5 kHz"
        );

        return;
    }


    frequencyIndex++;


    if (
        frequencyIndex >=
        SQUARE_FREQUENCY_COUNT
    ) {
        frequencyIndex = 0;
    }


    applyGeneratorSettings(
        "FREQUENCY CHANGED"
    );
}


// ------------------------------------------------------------
// Следующая форма
// ------------------------------------------------------------

void nextWaveform()
{
    waveformIndex++;


    if (
        waveformIndex >=
        WAVEFORM_COUNT
    ) {
        waveformIndex = 0;
    }


    applyGeneratorSettings(
        "WAVE CHANGED"
    );
}


// ------------------------------------------------------------
// SETUP
// ------------------------------------------------------------

void setup()
{
    Serial.begin(
        115200
    );


    delay(
        1000
    );


    Serial.println();
    Serial.println();

    Serial.println(
        "###############################################"
    );


    Serial.println(
        "ESP32-S3 TEST SIGNAL GENERATOR"
    );


    Serial.println(
        "###############################################"
    );


    // --------------------------------------------------------
    // Кнопки
    // --------------------------------------------------------

    pinMode(
        FREQUENCY_BUTTON_PIN,
        INPUT_PULLUP
    );


    pinMode(
        WAVE_BUTTON_PIN,
        INPUT_PULLUP
    );


    // --------------------------------------------------------
    // LEDC
    // --------------------------------------------------------

    ledcSetup(
        SIGNAL_CHANNEL,
        squareFrequencies[0],
        SQUARE_RESOLUTION
    );


    ledcAttachPin(
        SIGNAL_PIN,
        SIGNAL_CHANNEL
    );


    // --------------------------------------------------------
    // Hardware Timer
    //
    // 80 MHz / 8 = 10 MHz
    //
    // 100 ticks = 10 мкс
    //
    // 100 000 обновлений в секунду.
    // --------------------------------------------------------

    waveTimer =
        timerBegin(
            0,
            8,
            true
        );


    timerAttachInterrupt(
        waveTimer,
        &onWaveTimer,
        true
    );


    timerAlarmWrite(
        waveTimer,
        WAVE_TIMER_ALARM,
        true
    );


    // Пока таймер выключен.

    timerAlarmDisable(
        waveTimer
    );


    // --------------------------------------------------------
    // Первый сигнал
    // --------------------------------------------------------

    applyGeneratorSettings(
        "BOOT"
    );


    printGeneratorStatus(
        "BOOT"
    );


    Serial.println();

    Serial.println(
        "GPIO4 = next SQUARE frequency"
    );


    Serial.println(
        "GPIO6 = next waveform"
    );
}


// ------------------------------------------------------------
// LOOP
// ------------------------------------------------------------

void loop()
{
    // Сам сигнал здесь НЕ генерируется.
    //
    // SQUARE делает LEDC.
    //
    // SINE / TRIANGLE / SAW
    // делает Hardware Timer + Sigma Delta.


    if (
        buttonPressed(
            frequencyButton
        )
    ) {
        nextFrequency();
    }


    if (
        buttonPressed(
            waveButton
        )
    ) {
        nextWaveform();
    }


    if (
        millis() -
        lastStatusLog >=
        2000
    ) {
        lastStatusLog =
            millis();


        printGeneratorStatus(
            "HEARTBEAT"
        );
    }


    delay(
        2
    );
}