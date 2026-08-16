/*
 * ESP32-S3 Oscilloscope
 *
 * Аналоговый вход:
 *   GPIO4 / ADC1_CHANNEL_3
 *
 * Кнопка:
 *   GPIO6 -> GND
 *   RUN / HOLD
 *
 * ADC работает в continuous/DMA режиме.
 *
 * Максимальная частота дискретизации (для используемого API):
 *
 *   83333 samples/s
 *
 * Диагностический режим:
 *
 * - только реальные RAW ADC samples;
 * - период определяется Schmitt-пересечениями с большим гистерезисом;
 * - ETS/autocorrelation временно удалены, чтобы не маскировать ошибку;
 * - Serial-диагностика печатается только после завершения DMA-захвата.
 *
 * ВАЖНО:
 * Вход пока не имеет защиты и делителя.
 * Не подавать отрицательное напряжение и напряжение выше допустимого для ADC.
 *
 * Arduino-ESP32 2.x
 */


#define LGFX_USE_V1


#include <LovyanGFX.hpp>

#include <esp_arduino_version.h>

#include <driver/adc.h>
#include <esp_adc_cal.h>

#include <soc/soc_caps.h>

#include <esp_err.h>

#include <algorithm>
#include <math.h>


#if ESP_ARDUINO_VERSION_MAJOR >= 3
#error "Этот скетч рассчитан на Arduino-ESP32 2.x"
#endif


// ------------------------------------------------------------
// Дисплей
// ------------------------------------------------------------

class LGFX : public lgfx::LGFX_Device
{
private:
    lgfx::Panel_ST7796 _panel;
    lgfx::Bus_SPI _bus;

public:
    LGFX()
    {
        {
            auto cfg =
                _bus.config();


            cfg.spi_host =
                SPI2_HOST;

            cfg.spi_mode =
                0;


            cfg.freq_write =
                40000000;

            cfg.freq_read =
                16000000;


            cfg.spi_3wire =
                false;

            cfg.use_lock =
                true;


            cfg.pin_sclk =
                12;

            cfg.pin_mosi =
                11;

            cfg.pin_miso =
                -1;

            cfg.pin_dc =
                13;


            _bus.config(
                cfg
            );


            _panel.setBus(
                &_bus
            );
        }


        {
            auto cfg =
                _panel.config();


            cfg.pin_cs =
                10;

            cfg.pin_rst =
                16;

            cfg.pin_busy =
                -1;


            _panel.config(
                cfg
            );
        }


        setPanel(
            &_panel
        );
    }
};


LGFX display;


// ------------------------------------------------------------
// ADC
// ------------------------------------------------------------

constexpr adc1_channel_t ADC_CHANNEL =
    ADC1_CHANNEL_3;


// ESP32-S3 continuous ADC.
//
// Это верхняя поддерживаемая частота
// для используемого API.

constexpr uint32_t ADC_SAMPLE_RATE =
    83333;


// Один результат ESP32-S3 ADC DMA
// занимает 4 байта.

constexpr int ADC_DMA_READ_BYTES =
    1024;


alignas(4)
uint8_t adcDmaBuffer[
    ADC_DMA_READ_BYTES
];


// ------------------------------------------------------------
// Буфер захвата
// ------------------------------------------------------------
//
// 4096 / 83333 = ~49 мс.
//
// То есть один кадр содержит примерно
// 49 миллисекунд непрерывного сигнала.
// ------------------------------------------------------------

constexpr int SAMPLE_COUNT =
    4096;


// Исходные отсчёты ADC.

uint16_t samples[
    SAMPLE_COUNT
];


// Массив, который реально используется
// анализом и отрисовкой.
//
// Сейчас всегда:
//
//   processedSamples = samples
//
// Диагностический режим: без FIR / ETS / autocorrelation.

uint16_t processedSamples[
    SAMPLE_COUNT
];


uint32_t captureTimeUs = 0;

uint32_t sampleRate =
    ADC_SAMPLE_RATE;


// Диагностика DMA. Значения обновляются внутри captureSamples(),
// но печатаются только после остановки ADC.
uint32_t captureBytesRead = 0;
uint32_t captureValidSamples = 0;
uint32_t captureInvalidResults = 0;
uint32_t captureChunkCount = 0;
uint32_t captureMisalignedReads = 0;
uint32_t captureOverflowCount = 0;


bool adcReady =
    false;


// ------------------------------------------------------------
// ADC calibration
// ------------------------------------------------------------

esp_adc_cal_characteristics_t
    adcCharacteristics;


// ------------------------------------------------------------
// Экран
// ------------------------------------------------------------

constexpr int GRAPH_X =
    10;

constexpr int GRAPH_Y =
    72;


constexpr int GRAPH_W =
    460;

constexpr int GRAPH_H =
    238;


// ------------------------------------------------------------
// HOLD
// ------------------------------------------------------------

constexpr int HOLD_BUTTON_PIN =
    6;


bool holdMode =
    false;


// ------------------------------------------------------------
// Параметры анализа
// ------------------------------------------------------------

constexpr int ADC_RAW_MAX =
    (
        1 <<
        SOC_ADC_DIGI_MAX_BITWIDTH
    ) -
    1;


// Минимальный разброс ADC,
// который считаем сигналом.

constexpr int MIN_SIGNAL_SPREAD =
    30;


// Сколько высоты графика желательно
// занимает сигнал.
//
// 0.64 = примерно 64%.

constexpr float GRAPH_SIGNAL_USAGE =
    0.64f;


// Минимальное вертикальное окно.

constexpr int MIN_VERTICAL_RAW_RANGE =
    256;


// Ниже пяти реальных отсчётов
// на период частоту уже не считаем
// надёжной для осциллографа.

constexpr float MIN_RELIABLE_PERIOD_SAMPLES =
    5.0f;


// Если период вообще не удалось
// определить, показываем небольшой
// участок вместо прежних 1000 точек.

constexpr int DEFAULT_VISIBLE_SAMPLES =
    256;

// ------------------------------------------------------------
// ETS/AVG (equivalent-time / phase-aligned averaging)
// ------------------------------------------------------------
//
// Используется только когда:
// - сигнал устойчиво периодический
// - период достаточно мал, чтобы в кадре было много повторов
// - сигнал не похож на “цифровой” (square/PWM), чтобы не портить фронты
//
// ETS строится строго из реальных ADC данных (усреднение по фазе),
// без “рисования идеальной формы”.
// ------------------------------------------------------------

constexpr int ETS_MAX_BINS_PER_PERIOD =
    96;

constexpr int ETS_MIN_BINS_PER_PERIOD =
    48;

// Минимум повторов периода в одном кадре, чтобы усреднение имело смысл.
constexpr float ETS_MIN_CYCLES_IN_FRAME =
    12.0f;

// Для ETS предпочитаем довольно устойчивый период.
constexpr float ETS_MAX_PERIOD_JITTER =
    0.15f;

// Минимальная доля заполненных фазовых корзин.
constexpr float ETS_MIN_FILLED_BIN_RATIO =
    0.60f;


// ------------------------------------------------------------
// Определение цифрового сигнала
// ------------------------------------------------------------
//
// Square и pulse большую часть времени
// находятся около минимального или
// максимального уровня.
//
// Sine / triangle / saw распределены
// по всему диапазону.
//
// Это позволяет автоматически решить,
// нужно ли сглаживание.
// ------------------------------------------------------------

constexpr int DIGITAL_EDGE_BAND_PERCENT =
    15;


constexpr int DIGITAL_EXTREME_PERCENT =
    70;


// ------------------------------------------------------------
// Максимум периодов для анализа
// ------------------------------------------------------------

constexpr int MAX_PERIODS =
    256;


// ------------------------------------------------------------
// Информация о сигнале
// ------------------------------------------------------------

struct SignalInfo
{
    int minRaw = 0;
    int maxRaw = 0;
    int avgRaw = 0;

    // Абсолютные экстремумы кадра.
    //
    // minRaw/maxRaw — робастные квантили
    // (для масштаба и триггера), а Vpp
    // обязан считаться по настоящим
    // пикам, иначе короткий импульс
    // виден на экране, но отсутствует
    // в цифре.
    int absMinRaw = 0;
    int absMaxRaw = 0;

    int spread = 0;

    int middle = 0;

    int lowThreshold = 0;
    int highThreshold = 0;


    float periodSamples = 0;

    float frequencyHz = 0;

    float periodJitter = 0;

    int crossingCount = 0;
    int acceptedPeriodCount = 0;


    bool signalPresent = false;

    bool frequencyValid = false;

    bool frequencyReliable = false;

    bool triggerFound = false;

    bool filterApplied = false; // исторически, сейчас всегда false

    bool digitalLike = false;
    bool etsUsed = false;
    int etsBinsPerPeriod = 0;
    int etsPeriodsShown = 0;
    float etsFilledBinRatio = 0;
};

// ------------------------------------------------------------
// Инициализация ADC DMA
// ------------------------------------------------------------

bool initContinuousAdc()
{
    adc_digi_init_config_t
        dmaConfig = {};


    dmaConfig.max_store_buf_size =
        SAMPLE_COUNT *
        SOC_ADC_DIGI_RESULT_BYTES *
        2;


    dmaConfig.conv_num_each_intr =
        ADC_DMA_READ_BYTES;


    dmaConfig.adc1_chan_mask =
        BIT(
            ADC_CHANNEL
        );


    dmaConfig.adc2_chan_mask =
        0;


    esp_err_t result =
        adc_digi_initialize(
            &dmaConfig
        );


    Serial.printf(
        "adc_digi_initialize: %s\n",
        esp_err_to_name(
            result
        )
    );


    if (
        result !=
        ESP_OK
    ) {
        return false;
    }


    // --------------------------------------------------------
    // Один канал ADC1.
    // --------------------------------------------------------

    static adc_digi_pattern_config_t
        adcPattern[1];


    adcPattern[0].atten =
        ADC_ATTEN_DB_11;


    adcPattern[0].channel =
        ADC_CHANNEL;


    // В старом digital ADC API
    // здесь используется внутренний
    // индекс:
    //
    // 0 = ADC1
    // 1 = ADC2

    adcPattern[0].unit =
        0;


    adcPattern[0].bit_width =
        SOC_ADC_DIGI_MAX_BITWIDTH;


    // --------------------------------------------------------

    adc_digi_configuration_t
        config = {};


    config.conv_limit_en =
        false;

    config.conv_limit_num =
        0;


    config.pattern_num =
        1;

    config.adc_pattern =
        adcPattern;


    config.sample_freq_hz =
        ADC_SAMPLE_RATE;


    config.conv_mode =
        ADC_CONV_SINGLE_UNIT_1;


    // ESP32-S3 использует TYPE2.

    config.format =
        ADC_DIGI_OUTPUT_FORMAT_TYPE2;


    result =
        adc_digi_controller_configure(
            &config
        );


    Serial.printf(
        "adc_digi_controller_configure: %s\n",
        esp_err_to_name(
            result
        )
    );


    return
        result ==
        ESP_OK;
}


// ------------------------------------------------------------
// Захват ADC
// ------------------------------------------------------------
//
// Во время захвата:
//
// - ничего не рисуется
// - ничего не анализируется
// - дисплей не обновляется
//
// ADC непрерывно складывает данные
// через DMA.
// ------------------------------------------------------------

bool captureSamples()
{
    int sampleIndex =
        0;

    esp_err_t readResult =
        ESP_OK;

    captureBytesRead =
        0;

    captureValidSamples =
        0;

    captureInvalidResults =
        0;

    captureChunkCount =
        0;

    captureMisalignedReads =
        0;

    captureOverflowCount =
        0;


    esp_err_t startResult =
        adc_digi_start();


    if (
        startResult !=
        ESP_OK
    ) {
        Serial.printf(
            "adc_digi_start: %s\n",
            esp_err_to_name(
                startResult
            )
        );


        return false;
    }


    uint32_t dataStartTime =
        micros();


    while (
        sampleIndex <
        SAMPLE_COUNT
    ) {
        uint32_t bytesRead =
            0;


        readResult =
            adc_digi_read_bytes(
                adcDmaBuffer,
                sizeof(
                    adcDmaBuffer
                ),
                &bytesRead,
                100
            );


        if (
            readResult ==
            ESP_ERR_INVALID_STATE
        ) {
            // ----------------------------------------------------
            // Внутренний ringbuffer драйвера переполнился,
            // часть отсчётов потеряна.
            //
            // Кадр с дыркой во времени для измерения
            // периода не годится: заполняем его заново.
            // ----------------------------------------------------

            captureOverflowCount++;


            sampleIndex =
                0;


            continue;
        }


        if (
            readResult !=
            ESP_OK
        ) {
            Serial.printf(
                "adc_digi_read_bytes: %s\n",
                esp_err_to_name(readResult)
            );

            break;
        }


        if (
            bytesRead %
                SOC_ADC_DIGI_RESULT_BYTES !=
            0
        ) {
            captureMisalignedReads++;
        }


        captureBytesRead +=
            bytesRead;

        captureChunkCount++;


        for (
            uint32_t offset = 0;

            offset +
                SOC_ADC_DIGI_RESULT_BYTES <=
                bytesRead &&
            sampleIndex <
                SAMPLE_COUNT;

            offset +=
                SOC_ADC_DIGI_RESULT_BYTES
        ) {
            adc_digi_output_data_t *data =
                reinterpret_cast<
                    adc_digi_output_data_t *
                >(
                    &adcDmaBuffer[
                        offset
                    ]
                );


            if (
                data->type2.unit !=
                    0 ||
                data->type2.channel !=
                    ADC_CHANNEL
            ) {
                captureInvalidResults++;

                continue;
            }


            samples[
                sampleIndex
            ] =
                data->type2.data;


            sampleIndex++;
        }
    }


    uint32_t dataEndTime =
        micros();


    esp_err_t stopResult =
        adc_digi_stop();


    // --------------------------------------------------------
    // Дренаж ringbuffer драйвера.
    //
    // Пока мы дочитывали кадр, DMA продолжал
    // складывать новые отсчёты, а adc_digi_stop()
    // внутренний буфер НЕ очищает.
    //
    // Без дренажа следующий кадр начинался бы
    // с хвоста ПРЕДЫДУЩЕГО захвата, снятого
    // на десятки миллисекунд раньше, —
    // скрытый временной шов внутри кадра,
    // фантомный фазовый скачок и лишний
    // "период" в измерении.
    // --------------------------------------------------------

    for (;;) {
        uint32_t drainedBytes =
            0;


        esp_err_t drainResult =
            adc_digi_read_bytes(
                adcDmaBuffer,
                sizeof(
                    adcDmaBuffer
                ),
                &drainedBytes,
                0
            );


        if (
            drainResult ==
                ESP_ERR_TIMEOUT ||
            drainedBytes ==
                0
        ) {
            break;
        }
    }


    captureTimeUs =
        dataEndTime -
        dataStartTime;


    captureValidSamples =
        sampleIndex;


    // Не подменяем фактическую временную шкалу результатом micros().
    // Пока сохраняем заданную частоту и отдельно печатаем оценку capture rate.
    sampleRate =
        ADC_SAMPLE_RATE;


    if (
        stopResult !=
        ESP_OK
    ) {
        Serial.printf(
            "adc_digi_stop: %s\n",
            esp_err_to_name(
                stopResult
            )
        );

        return false;
    }


    if (
        sampleIndex !=
        SAMPLE_COUNT
    ) {
        Serial.printf(
            "ADC PARTIAL FRAME: %d/%d\n",
            sampleIndex,
            SAMPLE_COUNT
        );

        return false;
    }


    return true;
}



// ------------------------------------------------------------
// Устойчивый min/max
// ------------------------------------------------------------
//
// Обычный абсолютный min/max очень
// чувствителен к одиночному выбросу ADC.
//
// Здесь игнорируется примерно 0.5%
// крайних значений.
//
// Это используется только для:
//
// - AUTO scale
// - trigger
// - определения формы
//
// Сам массив сигнала при этом
// не обрезается.
// ------------------------------------------------------------

void calculateRobustRange(
    const uint16_t *data,
    int &minimum,
    int &maximum
)
{
    // Не предполагаем заранее 12/13 bit формат DMA-данных.
    // Берём реальные 0.5%/99.5% квантили из текущего кадра.
    static uint16_t sortedSamples[SAMPLE_COUNT];

    for (
        int i = 0;
        i < SAMPLE_COUNT;
        i++
    ) {
        sortedSamples[i] =
            data[i];
    }

    std::sort(
        sortedSamples,
        sortedSamples + SAMPLE_COUNT
    );

    constexpr int OUTLIER_COUNT =
        SAMPLE_COUNT /
        200;

    minimum =
        sortedSamples[
            OUTLIER_COUNT
        ];

    maximum =
        sortedSamples[
            SAMPLE_COUNT -
            1 -
            OUTLIER_COUNT
        ];

    if (
        maximum <
        minimum
    ) {
        maximum =
            minimum;
    }
}


// ------------------------------------------------------------
// Цифровой ли это сигнал
// ------------------------------------------------------------

bool isDigitalLikeSignal(
    int minimum,
    int maximum
)
{
    int spread =
        maximum -
        minimum;


    if (
        spread <
        MIN_SIGNAL_SPREAD
    ) {
        return false;
    }


    int edgeBand =
        (
            spread *
            DIGITAL_EDGE_BAND_PERCENT
        ) /
        100;


    if (
        edgeBand <
        16
    ) {
        edgeBand =
            16;
    }


    int lowLimit =
        minimum +
        edgeBand;


    int highLimit =
        maximum -
        edgeBand;


    int extremeCount =
        0;


    for (
        int i = 0;
        i < SAMPLE_COUNT;
        i++
    ) {
        uint16_t value =
            samples[i];


        if (
            value <=
                lowLimit ||
            value >=
                highLimit
        ) {
            extremeCount++;
        }
    }


    int extremePercent =
        (
            extremeCount *
            100
        ) /
        SAMPLE_COUNT;


    return
        extremePercent >=
        DIGITAL_EXTREME_PERCENT;
}


// ------------------------------------------------------------
// Подготовка массива для анализа/триггера/отрисовки
// ------------------------------------------------------------
//
// Рисуем и анализируем только реальные ADC данные.
//
// Для цифровых сигналов (square/PWM) намеренно не применяем
// простые FIR/скользящие средние, чтобы не портить фронты.
//
// Для периодических аналоговых сигналов улучшение качества
// выполняется отдельным ETS/AVG режимом при отрисовке.
// ------------------------------------------------------------

bool prepareProcessedSamples(
    bool digitalLike
)
{
    // Пока ничего не фильтруем.
    //
    // Сначала правильно определяем
    // реальный период сигнала.
    //
    // Иначе фильтрация только маскирует
    // основную проблему.

    for (
        int i = 0;
        i < SAMPLE_COUNT;
        i++
    ) {
        processedSamples[i] =
            samples[i];
    }


    return false;
}


// ------------------------------------------------------------
// Интерполяция момента пересечения
// ------------------------------------------------------------

float interpolateCrossing(
    int index,
    int previous,
    int current,
    int level
)
{
    int delta =
        current -
        previous;


    if (
        delta ==
        0
    ) {
        return
            (float)index;
    }


    float fraction =
        (float)(
            level -
            previous
        ) /
        (float)delta;


    if (
        fraction <
        0.0f
    ) {
        fraction =
            0.0f;
    }


    if (
        fraction >
        1.0f
    ) {
        fraction =
            1.0f;
    }


    return
        (float)(
            index -
            1
        ) +
        fraction;
}

// ------------------------------------------------------------
// Анализ сигнала
// ------------------------------------------------------------
//
// Анализ работает уже с processedSamples.
//
// Для цифрового сигнала это исходные
// отсчёты.
//
// Сейчас для всех типов сигнала
// processedSamples содержит реальные
// отсчёты без FIR.
// ------------------------------------------------------------

SignalInfo analyzeSamples(
    bool filterApplied
)
{
    SignalInfo info;


    info.filterApplied =
        filterApplied;


    calculateRobustRange(
        processedSamples,
        info.minRaw,
        info.maxRaw
    );


    uint32_t sum =
        0;


    int absMin =
        65535;

    int absMax =
        0;


    for (
        int i = 0;
        i < SAMPLE_COUNT;
        i++
    ) {
        int value =
            processedSamples[i];


        sum +=
            value;


        if (
            value <
            absMin
        ) {
            absMin =
                value;
        }


        if (
            value >
            absMax
        ) {
            absMax =
                value;
        }
    }


    info.absMinRaw =
        absMin;

    info.absMaxRaw =
        absMax;


    info.avgRaw =
        sum /
        SAMPLE_COUNT;


    info.spread =
        info.maxRaw -
        info.minRaw;


    info.signalPresent =
        info.spread >=
        MIN_SIGNAL_SPREAD;


    if (
        !info.signalPresent
    ) {
        return info;
    }


    info.middle =
        info.minRaw +
        info.spread /
        2;


    // Настоящий Schmitt-триггер для измерения периода:
    // новый rising edge разрешается только после ухода ниже 30% диапазона,
    // а фиксируется на пересечении 70% диапазона.
    // Рябь около середины больше не может создать второй "период".
    info.lowThreshold =
        info.minRaw +
        (
            info.spread *
            30
        ) /
        100;


    info.highThreshold =
        info.minRaw +
        (
            info.spread *
            70
        ) /
        100;


    float crossingPositions[
        MAX_PERIODS +
        1
    ];


    int crossingCount =
        0;


    bool armed =
        processedSamples[0] <=
        info.lowThreshold;


    for (
        int i = 1;
        i < SAMPLE_COUNT;
        i++
    ) {
        int previous =
            processedSamples[
                i - 1
            ];


        int current =
            processedSamples[i];


        if (
            current <=
            info.lowThreshold
        ) {
            armed =
                true;
        }


        if (
            armed &&
            previous <
                info.highThreshold &&
            current >=
                info.highThreshold
        ) {
            crossingPositions[
                crossingCount
            ] =
                interpolateCrossing(
                    i,
                    previous,
                    current,
                    info.highThreshold
                );


            crossingCount++;


            armed =
                false;


            if (
                crossingCount >=
                MAX_PERIODS +
                1
            ) {
                break;
            }
        }
    }


    info.crossingCount =
        crossingCount;


    info.triggerFound =
        crossingCount >
        0;


    if (
        crossingCount <
            3 ||
        sampleRate ==
            0
    ) {
        return info;
    }


    float periods[
        MAX_PERIODS
    ];


    int periodCount =
        0;


    for (
        int i = 1;
        i < crossingCount;
        i++
    ) {
        float period =
            crossingPositions[i] -
            crossingPositions[
                i - 1
            ];


        if (
            period >=
            2.0f
        ) {
            periods[
                periodCount++
            ] =
                period;
        }
    }


    if (
        periodCount <
        2
    ) {
        return info;
    }


    float sortedPeriods[
        MAX_PERIODS
    ];


    for (
        int i = 0;
        i < periodCount;
        i++
    ) {
        sortedPeriods[i] =
            periods[i];
    }


    std::sort(
        sortedPeriods,
        sortedPeriods +
        periodCount
    );


    float median;


    if (
        periodCount %
            2 ==
        0
    ) {
        median =
            (
                sortedPeriods[
                    periodCount /
                    2 -
                    1
                ] +
                sortedPeriods[
                    periodCount /
                    2
                ]
            ) /
            2.0f;
    }
    else {
        median =
            sortedPeriods[
                periodCount /
                2
            ];
    }


    float minAccepted =
        median *
        0.75f;


    float maxAccepted =
        median *
        1.25f;


    float periodSum =
        0.0f;


    int acceptedCount =
        0;


    for (
        int i = 0;
        i < periodCount;
        i++
    ) {
        float period =
            periods[i];


        if (
            period >=
                minAccepted &&
            period <=
                maxAccepted
        ) {
            periodSum +=
                period;

            acceptedCount++;
        }
    }


    info.acceptedPeriodCount =
        acceptedCount;


    if (
        acceptedCount <
        2
    ) {
        return info;
    }


    float averagePeriod =
        periodSum /
        acceptedCount;


    float errorSum =
        0.0f;


    for (
        int i = 0;
        i < periodCount;
        i++
    ) {
        float period =
            periods[i];


        if (
            period >=
                minAccepted &&
            period <=
                maxAccepted
        ) {
            float error =
                period -
                averagePeriod;


            errorSum +=
                error *
                error;
        }
    }


    float deviation =
        sqrtf(
            errorSum /
            acceptedCount
        );


    info.periodSamples =
        averagePeriod;


    info.periodJitter =
        deviation /
        averagePeriod;


    info.frequencyHz =
        (float)sampleRate /
        averagePeriod;


    info.frequencyValid =
        info.periodJitter <
        0.20f;


    info.frequencyReliable =
        info.frequencyValid &&
        info.periodSamples >=
            MIN_RELIABLE_PERIOD_SAMPLES;


    return info;
}



// ------------------------------------------------------------
// AUTO горизонтальный масштаб
// ------------------------------------------------------------

int getVisibleSampleCount(
    const SignalInfo &info
)
{
    // --------------------------------------------------------
    // Важно:
    //
    // Для масштаба нам не требуется,
    // чтобы частота уже была признана
    // полностью надёжной.
    //
    // Если период найден, используем его.
    //
    // Раньше здесь проверялось
    // frequencyValid.
    //
    // Из-за этого при небольшом jitter
    // программа сразу переходила на
    // 1000 точек и сжимала десятки
    // периодов в один экран.
    // --------------------------------------------------------

    if (
        info.periodSamples >=
            2.0f &&
        info.periodSamples <
            SAMPLE_COUNT /
            2
    ) {
        int count =
            (int)roundf(
                info.periodSamples *
                3.0f
            );


        // Высокие частоты всё равно
        // должны иметь какое-то
        // горизонтальное окно.

        if (
            count <
            24
        ) {
            count =
                24;
        }


        if (
            count >
            SAMPLE_COUNT
        ) {
            count =
                SAMPLE_COUNT;
        }


        return
            count;
    }


    return
        DEFAULT_VISIBLE_SAMPLES;
}


// ------------------------------------------------------------
// Триггер отображения
// ------------------------------------------------------------

int findTriggerStart(
    const SignalInfo &info,
    int visibleSamples
)
{
    if (
        !info.signalPresent
    ) {
        return
            0;
    }


    bool armed =
        processedSamples[0] <=
        info.lowThreshold;


    int preTrigger =
        visibleSamples /
        10;


    for (
        int i = 1;
        i < SAMPLE_COUNT;
        i++
    ) {
        int previous =
            processedSamples[
                i - 1
            ];


        int current =
            processedSamples[i];


        if (
            current <=
            info.lowThreshold
        ) {
            armed =
                true;
        }


        if (
            armed &&
            previous <
                info.highThreshold &&
            current >=
                info.highThreshold
        ) {
            int start =
                i -
                preTrigger;


            if (
                start >=
                    0 &&
                start +
                    visibleSamples <=
                    SAMPLE_COUNT
            ) {
                return
                    start;
            }


            armed =
                false;
        }
    }


    return
        0;
}



// ------------------------------------------------------------
// AUTO вертикальный масштаб
// ------------------------------------------------------------

void calculateVerticalRange(
    const SignalInfo &info,
    int &viewMin,
    int &viewMax
)
{
    if (
        !info.signalPresent
    ) {
        viewMin =
            0;


        viewMax =
            ADC_RAW_MAX;


        return;
    }


    int desiredRange =
        (int)ceilf(
            (float)info.spread /
            GRAPH_SIGNAL_USAGE
        );


    if (
        desiredRange <
        MIN_VERTICAL_RAW_RANGE
    ) {
        desiredRange =
            MIN_VERTICAL_RAW_RANGE;
    }


    int center =
        (
            info.minRaw +
            info.maxRaw
        ) /
        2;


    // Не ограничиваем окно значениями
    // 0...4095.
    //
    // Это позволяет оставить визуальный
    // запас сверху и снизу даже если
    // сам сигнал почти упирается
    // в предел ADC.

    viewMin =
        center -
        desiredRange /
        2;


    viewMax =
        viewMin +
        desiredRange;
}


// ------------------------------------------------------------
// ADC -> Y
// ------------------------------------------------------------

int rawToY(
    int raw,
    int viewMin,
    int viewMax
)
{
    if (
        viewMax <=
        viewMin
    ) {
        return
            GRAPH_Y +
            GRAPH_H /
            2;
    }


    long value =
        (
            (long)(
                raw -
                viewMin
            ) *
            (
                GRAPH_H -
                2
            )
        ) /
        (
            viewMax -
            viewMin
        );


    int y =
        GRAPH_Y +
        GRAPH_H -
        1 -
        value;


    return
        constrain(
            y,
            GRAPH_Y +
                1,
            GRAPH_Y +
                GRAPH_H -
                1
        );
}


// ------------------------------------------------------------
// Сетка
// ------------------------------------------------------------

void drawGrid()
{
    display.fillRect(
        GRAPH_X,
        GRAPH_Y,
        GRAPH_W,
        GRAPH_H,
        TFT_BLACK
    );


    // 10 горизонтальных делений.

    for (
        int i = 0;
        i <= 10;
        i++
    ) {
        int x =
            GRAPH_X +
            i *
            GRAPH_W /
            10;


        display.drawFastVLine(
            x,
            GRAPH_Y,
            GRAPH_H,
            TFT_DARKGREY
        );
    }


    // 5 вертикальных делений.

    for (
        int i = 0;
        i <= 5;
        i++
    ) {
        int y =
            GRAPH_Y +
            i *
            GRAPH_H /
            5;


        display.drawFastHLine(
            GRAPH_X,
            y,
            GRAPH_W,
            TFT_DARKGREY
        );
    }


    display.drawRect(
        GRAPH_X,
        GRAPH_Y,
        GRAPH_W,
        GRAPH_H,
        TFT_WHITE
    );
}


// ------------------------------------------------------------
// Осциллограмма
// ------------------------------------------------------------

void drawWaveform(
    const uint16_t *data,
    int dataCount,
    int startSample,
    int visibleSamples,
    int viewMin,
    int viewMax
)
{
    if (
        visibleSamples <
        2
    ) {
        return;
    }


    // --------------------------------------------------------
    // Если отсчётов меньше ширины экрана,
    // соединяем реальные точки линиями.
    // --------------------------------------------------------

    if (
        visibleSamples <=
        GRAPH_W
    ) {
        for (
            int i = 1;
            i < visibleSamples;
            i++
        ) {
            int index1 =
                startSample +
                i -
                1;


            int index2 =
                startSample +
                i;

            if (
                index2 >=
                dataCount
            ) {
                break;
            }


            int x1 =
                GRAPH_X +
                (
                    (i - 1) *
                    (
                        GRAPH_W -
                        1
                    )
                ) /
                (
                    visibleSamples -
                    1
                );


            int x2 =
                GRAPH_X +
                (
                    i *
                    (
                        GRAPH_W -
                        1
                    )
                ) /
                (
                    visibleSamples -
                    1
                );


            int y1 =
                rawToY(
                    data[index1],
                    viewMin,
                    viewMax
                );


            int y2 =
                rawToY(
                    data[index2],
                    viewMin,
                    viewMax
                );


            display.drawLine(
                x1,
                y1,
                x2,
                y2,
                TFT_GREEN
            );
        }


        return;
    }


    // --------------------------------------------------------
    // Если точек больше пикселей,
    // для каждого столбца выводим
    // диапазон min/max.
    //
    // Это позволяет не потерять
    // короткий импульс при уменьшении.
    // --------------------------------------------------------

    for (
        int x = 0;
        x < GRAPH_W;
        x++
    ) {
        int sampleStart =
            startSample +
            (
                (int64_t)x *
                visibleSamples
            ) /
            GRAPH_W;


        int sampleEnd =
            startSample +
            (
                (int64_t)(
                    x +
                    1
                ) *
                visibleSamples
            ) /
            GRAPH_W;


        if (
            sampleEnd <=
            sampleStart
        ) {
            sampleEnd =
                sampleStart +
                1;
        }


        int maximumSample =
            startSample +
            visibleSamples;

        if (
            maximumSample >
            dataCount
        ) {
            maximumSample =
                dataCount;
        }


        if (
            sampleEnd >
            maximumSample
        ) {
            sampleEnd =
                maximumSample;
        }


        int localMin =
            65535;


        int localMax =
            0;


        for (
            int i =
                sampleStart;

            i <
                sampleEnd;

            i++
        ) {
            int value =
                data[i];


            if (
                value <
                localMin
            ) {
                localMin =
                    value;
            }


            if (
                value >
                localMax
            ) {
                localMax =
                    value;
            }
        }


        int top =
            rawToY(
                localMax,
                viewMin,
                viewMax
            );


        int bottom =
            rawToY(
                localMin,
                viewMin,
                viewMax
            );


        display.drawFastVLine(
            GRAPH_X +
            x,
            top,
            bottom -
            top +
            1,
            TFT_GREEN
        );
    }
}


// ------------------------------------------------------------
// RAW -> millivolts
// ------------------------------------------------------------

uint32_t rawToMillivolts(
    uint16_t raw
)
{
    return
        esp_adc_cal_raw_to_voltage(
            raw,
            &adcCharacteristics
        );
}


// ------------------------------------------------------------
// Форматирование частоты
// ------------------------------------------------------------

void formatFrequency(
    float frequency,
    char *buffer,
    size_t size
)
{
    if (
        frequency <=
        0
    ) {
        snprintf(
            buffer,
            size,
            "--"
        );


        return;
    }


    if (
        frequency >=
        1000000.0f
    ) {
        snprintf(
            buffer,
            size,
            "%.2fMHz",
            frequency /
            1000000.0f
        );
    }
    else if (
        frequency >=
        1000.0f
    ) {
        snprintf(
            buffer,
            size,
            "%.1fkHz",
            frequency /
            1000.0f
        );
    }
    else {
        snprintf(
            buffer,
            size,
            "%.1fHz",
            frequency
        );
    }
}


// ------------------------------------------------------------
// Форматирование sample rate
// ------------------------------------------------------------

void formatSampleRate(
    uint32_t rate,
    char *buffer,
    size_t size
)
{
    snprintf(
        buffer,
        size,
        "%.0fkS/s",
        rate /
        1000.0f
    );
}


// ------------------------------------------------------------
// Форматирование time/div
// ------------------------------------------------------------

void formatTimeDiv(
    float seconds,
    char *buffer,
    size_t size
)
{
    if (
        seconds <
        0.001f
    ) {
        snprintf(
            buffer,
            size,
            "%.1fus/div",
            seconds *
            1000000.0f
        );
    }
    else {
        snprintf(
            buffer,
            size,
            "%.2fms/div",
            seconds *
            1000.0f
        );
    }
}


// ------------------------------------------------------------
// Верхняя панель
// ------------------------------------------------------------

void drawStatus(
    const SignalInfo &info,
    int visibleSamples,
    int viewMin,
    int viewMax
)
{
    char frequencyText[20];

    char sampleRateText[20];

    char timeDivText[20];


    // --------------------------------------------------------
    // Частота
    // --------------------------------------------------------

    if (
        info.frequencyReliable
    ) {
        formatFrequency(
            info.frequencyHz,
            frequencyText,
            sizeof(
                frequencyText
            )
        );
    }
    else if (
        info.frequencyValid &&
        info.periodSamples >
            0
    ) {
        snprintf(
            frequencyText,
            sizeof(
                frequencyText
            ),
            "LIMIT"
        );
    }
    else {
        snprintf(
            frequencyText,
            sizeof(
                frequencyText
            ),
            "--"
        );
    }


    // --------------------------------------------------------
    // Sample rate
    // --------------------------------------------------------

    formatSampleRate(
        sampleRate,
        sampleRateText,
        sizeof(
            sampleRateText
        )
    );


    // --------------------------------------------------------
    // Time/div
    // --------------------------------------------------------

    float timeDiv =
        0;


    if (
        sampleRate >
        0
    ) {
        timeDiv =
            (
                (float)visibleSamples /
                (float)sampleRate
            ) /
            10.0f;
    }


    formatTimeDiv(
        timeDiv,
        timeDivText,
        sizeof(
            timeDivText
        )
    );


    // --------------------------------------------------------
    // Напряжение
    // --------------------------------------------------------

    // Vpp — по абсолютным экстремумам кадра,
    // а не по робастным квантилям:
    // квантили выкидывают ~0.5% отсчётов,
    // и импульс с малой скважностью
    // исчезал из цифры Vpp, оставаясь
    // видимым на экране.

    uint32_t minMv =
        rawToMillivolts(
            info.absMinRaw
        );


    uint32_t maxMv =
        rawToMillivolts(
            info.absMaxRaw
        );


    float vpp =
        0;


    if (
        maxMv >=
        minMv
    ) {
        vpp =
            (
                maxMv -
                minMv
            ) /
            1000.0f;
    }


    // --------------------------------------------------------
    // V/div
    // --------------------------------------------------------

    float voltsPerDiv =
        0;


    int absSpread =
        info.absMaxRaw -
        info.absMinRaw;


    if (
        absSpread >
        0
    ) {
        float rawViewRange =
            viewMax -
            viewMin;


        float voltageViewRange =
            vpp *
            rawViewRange /
            absSpread;


        voltsPerDiv =
            voltageViewRange /
            5.0f;
    }


    // --------------------------------------------------------
    // Очистка панели
    // --------------------------------------------------------

    display.fillRect(
        0,
        0,
        480,
        GRAPH_Y -
        2,
        TFT_BLACK
    );


    display.setTextColor(
        TFT_WHITE,
        TFT_BLACK
    );


    display.setTextSize(
        2
    );


    // --------------------------------------------------------
    // Строка 1
    // --------------------------------------------------------

    display.setCursor(
        8,
        4
    );


    display.printf(
        "F:%s Vpp:%.2fV",
        frequencyText,
        vpp
    );


    // --------------------------------------------------------
    // Строка 2
    // --------------------------------------------------------

    display.setCursor(
        8,
        26
    );

    if (
        info.periodSamples >
        0
    ) {
        display.printf(
            "SR:%s P:%.1f %s",
            sampleRateText,
            info.periodSamples,
            info.etsUsed
                ? "ETS"
                : "RAW"
        );
    }
    else {
        display.printf(
            "SR:%s P:-- %s",
            sampleRateText,
            info.etsUsed
                ? "ETS"
                : "RAW"
        );
    }


    // --------------------------------------------------------
    // Строка 3
    // --------------------------------------------------------

    display.setCursor(
        8,
        48
    );

    if (
        info.etsUsed
    ) {
        display.printf(
            "T:%s V:%.2fV/div ETS:%d/%d",
            timeDivText,
            voltsPerDiv,
            info.etsPeriodsShown,
            info.etsBinsPerPeriod
        );
    }
    else {
        display.printf(
            "T:%s V:%.2fV/div TR:%s",
            timeDivText,
            voltsPerDiv,
            info.triggerFound
                ? "OK"
                : "--"
        );
    }
}


// ------------------------------------------------------------
// Ошибка ADC
// ------------------------------------------------------------

void drawAdcError()
{
    display.fillRect(
        0,
        0,
        480,
        70,
        TFT_BLACK
    );


    display.setTextColor(
        TFT_WHITE,
        TFT_BLACK
    );


    display.setTextSize(
        2
    );


    display.setCursor(
        8,
        8
    );


    display.println(
        "ADC CAPTURE ERROR"
    );
}


// ------------------------------------------------------------
// HOLD
// ------------------------------------------------------------

bool updateHoldButton()
{
    static bool previous =
        HIGH;


    static uint32_t lastChange =
        0;


    bool current =
        digitalRead(
            HOLD_BUTTON_PIN
        );


    if (
        previous ==
            HIGH &&
        current ==
            LOW &&
        millis() -
            lastChange >
            150
    ) {
        lastChange =
            millis();


        holdMode =
            !holdMode;


        previous =
            current;


        return true;
    }


    previous =
        current;


    return false;
}


// ------------------------------------------------------------
// Serial diagnostics
// ------------------------------------------------------------

void printDiagnostics(
    const SignalInfo &info
)
{
    static uint32_t lastPrintMs =
        0;


    uint32_t now =
        millis();


    if (
        now -
            lastPrintMs <
        500
    ) {
        return;
    }


    lastPrintMs =
        now;


    float estimatedCaptureRate =
        0.0f;


    if (
        captureTimeUs >
        0
    ) {
        estimatedCaptureRate =
            (
                (float)captureValidSamples *
                1000000.0f
            ) /
            (float)captureTimeUs;
    }


    Serial.printf(
        "ADC cfgSR=%lu estSR=%.0f cap=%luus bytes=%lu chunks=%lu valid=%lu invalid=%lu align=%lu ovf=%lu "
        "min=%d max=%d avg=%d spread=%d low=%d high=%d crossings=%d accepted=%d "
        "P=%.2f F=%.1fHz jitter=%.3f digital=%d\n",
        (unsigned long)ADC_SAMPLE_RATE,
        estimatedCaptureRate,
        (unsigned long)captureTimeUs,
        (unsigned long)captureBytesRead,
        (unsigned long)captureChunkCount,
        (unsigned long)captureValidSamples,
        (unsigned long)captureInvalidResults,
        (unsigned long)captureMisalignedReads,
        (unsigned long)captureOverflowCount,
        info.minRaw,
        info.maxRaw,
        info.avgRaw,
        info.spread,
        info.lowThreshold,
        info.highThreshold,
        info.crossingCount,
        info.acceptedPeriodCount,
        info.periodSamples,
        info.frequencyHz,
        info.periodJitter,
        info.digitalLike
            ? 1
            : 0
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


    // --------------------------------------------------------
    // Display
    // --------------------------------------------------------

    display.init();


    display.setRotation(
        1
    );


    display.fillScreen(
        TFT_BLACK
    );


    display.setTextColor(
        TFT_WHITE,
        TFT_BLACK
    );


    display.setTextSize(
        2
    );


    display.setCursor(
        10,
        10
    );


    display.println(
        "ESP32-S3 Oscilloscope"
    );


    // --------------------------------------------------------
    // HOLD
    // --------------------------------------------------------

    pinMode(
        HOLD_BUTTON_PIN,
        INPUT_PULLUP
    );


    // --------------------------------------------------------
    // ADC
    // --------------------------------------------------------

    adcReady =
        initContinuousAdc();


    Serial.printf(
        "ADC READY: %s\n",
        adcReady
            ? "YES"
            : "NO"
    );


    // --------------------------------------------------------
    // ADC voltage calibration
    // --------------------------------------------------------

    esp_adc_cal_characterize(
        ADC_UNIT_1,
        ADC_ATTEN_DB_11,
        ADC_WIDTH_BIT_12,
        1100,
        &adcCharacteristics
    );


    delay(
        500
    );
}


// ------------------------------------------------------------
// LOOP
// ------------------------------------------------------------

void loop()
{
    if (
        !adcReady
    ) {
        delay(
            1000
        );

        return;
    }


    updateHoldButton();


    if (
        holdMode
    ) {
        delay(
            10
        );

        return;
    }


    if (
        !captureSamples()
    ) {
        drawAdcError();

        delay(
            200
        );

        return;
    }
    


    // RAW копируется без фильтрации. Тип сигнала определяем уже после
    // единственного расчёта robust min/max внутри analyzeSamples().
    bool filterApplied =
        prepareProcessedSamples(
            false
        );


    SignalInfo info =
        analyzeSamples(
            filterApplied
        );


    static uint32_t lastDump = 0;

    if (
        millis() - lastDump >
        1000
    ) {
        lastDump =
            millis();

        Serial.print("RAW:");

        for (
            int i = 0;
            i < 100;
            i++
        ) {
            Serial.print(' ');
            Serial.print(
                samples[i]
            );
        }

        Serial.println();
    }

    info.digitalLike =
        isDigitalLikeSignal(
            info.minRaw,
            info.maxRaw
        );


    // На этапе диагностики никаких autocorrelation / ETS.
    // Период, trigger и изображение идут из одного RAW массива.
    info.etsUsed =
        false;


    printDiagnostics(
        info
    );


    int visibleSamples =
        getVisibleSampleCount(
            info
        );


    int startSample =
        findTriggerStart(
            info,
            visibleSamples
        );


    int viewMin;
    int viewMax;


    calculateVerticalRange(
        info,
        viewMin,
        viewMax
    );


    display.startWrite();


    drawGrid();


    drawWaveform(
        processedSamples,
        SAMPLE_COUNT,
        startSample,
        visibleSamples,
        viewMin,
        viewMax
    );


    drawStatus(
        info,
        visibleSamples,
        viewMin,
        viewMax
    );


    display.endWrite();


    delay(
        10
    );
}
