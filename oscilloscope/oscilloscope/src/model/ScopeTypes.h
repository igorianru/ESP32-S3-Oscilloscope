#pragma once

#include <Arduino.h>

#include "../config/ScopeConfig.h"

namespace scope {

struct SignalInfo
{
    int minRaw = 0;
    int maxRaw = 0;
    int avgRaw = 0;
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
    bool filterApplied = false;
    bool digitalLike = false;

    // Оставлены в модели, потому что позже сюда можно вернуть ETS/AVG,
    // не меняя UI и формат кадра.
    bool etsUsed = false;
    int etsBinsPerPeriod = 0;
    int etsPeriodsShown = 0;
    float etsFilledBinRatio = 0;
};

struct CaptureDiagnostics
{
    uint32_t captureTimeUs = 0;
    uint32_t bytesRead = 0;
    uint32_t validSamples = 0;
    uint32_t invalidResults = 0;
    uint32_t chunkCount = 0;
    uint32_t misalignedReads = 0;
    uint32_t overflowCount = 0;
};

struct ScopeFrame
{
    uint16_t samples[config::SAMPLE_COUNT] = {};
    uint16_t processedSamples[config::SAMPLE_COUNT] = {};

    CaptureDiagnostics diagnostics;
    SignalInfo info;

    uint32_t sampleRate = config::ADC_SAMPLE_RATE;
    uint32_t sequence = 0;

    int visibleSamples = config::DEFAULT_VISIBLE_SAMPLES;
    int startSample = 0;
    int viewMin = 0;
    int viewMax = config::ADC_RAW_MAX;

    bool captureOk = false;
};

} // namespace scope
