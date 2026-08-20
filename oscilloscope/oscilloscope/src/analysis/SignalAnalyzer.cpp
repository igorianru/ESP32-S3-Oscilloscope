#include "SignalAnalyzer.h"

#include <algorithm>
#include <math.h>

#include "../config/ScopeConfig.h"

namespace scope {
namespace analysis {
namespace {

void calculateRobustRange(const uint16_t *data, int &minimum, int &maximum)
{
    static uint16_t sortedSamples[config::SAMPLE_COUNT];

    for (int i = 0; i < config::SAMPLE_COUNT; i++) {
        sortedSamples[i] = data[i];
    }

    std::sort(sortedSamples, sortedSamples + config::SAMPLE_COUNT);

    constexpr int OUTLIER_COUNT = config::SAMPLE_COUNT / 200;

    minimum = sortedSamples[OUTLIER_COUNT];
    maximum = sortedSamples[config::SAMPLE_COUNT - 1 - OUTLIER_COUNT];

    if (maximum < minimum) {
        maximum = minimum;
    }
}

float interpolateCrossing(int index, int previous, int current, int level)
{
    const int delta = current - previous;

    if (delta == 0) {
        return static_cast<float>(index);
    }

    float fraction = static_cast<float>(level - previous) / static_cast<float>(delta);

    if (fraction < 0.0f) {
        fraction = 0.0f;
    }

    if (fraction > 1.0f) {
        fraction = 1.0f;
    }

    return static_cast<float>(index - 1) + fraction;
}

} // namespace

bool prepareProcessedSamples(const uint16_t *samples, uint16_t *processedSamples)
{
    for (int i = 0; i < config::SAMPLE_COUNT; i++) {
        processedSamples[i] = samples[i];
    }

    return false;
}

bool isDigitalLikeSignal(const uint16_t *samples, int minimum, int maximum)
{
    const int spread = maximum - minimum;

    if (spread < config::MIN_SIGNAL_SPREAD) {
        return false;
    }

    int edgeBand = (spread * config::DIGITAL_EDGE_BAND_PERCENT) / 100;

    if (edgeBand < 16) {

        edgeBand = 16;
    }
    const int lowLimit = minimum + edgeBand;
    const int highLimit = maximum - edgeBand;
    int extremeCount = 0;

    for (int i = 0; i < config::SAMPLE_COUNT; i++) {
        const uint16_t value = samples[i];

        if (value <= lowLimit || value >= highLimit) {
            extremeCount++;
        }
    }

    const int extremePercent = (extremeCount * 100) / config::SAMPLE_COUNT;

    return extremePercent >= config::DIGITAL_EXTREME_PERCENT;
}

SignalInfo analyzeSamples(const uint16_t *processedSamples, uint32_t sampleRate, bool filterApplied)
{
    SignalInfo info;
    info.filterApplied = filterApplied;

    calculateRobustRange(processedSamples, info.minRaw, info.maxRaw);

    uint32_t sum = 0;

    for (int i = 0; i < config::SAMPLE_COUNT; i++) {
        sum += processedSamples[i];
    }

    info.avgRaw = sum / config::SAMPLE_COUNT;
    info.spread = info.maxRaw - info.minRaw;
    info.signalPresent = info.spread >= config::MIN_SIGNAL_SPREAD;

    if (!info.signalPresent) {
        return info;
    }

    info.middle = info.minRaw + info.spread / 2;
    info.lowThreshold = info.minRaw + (info.spread * 30) / 100;
    info.highThreshold = info.minRaw + (info.spread * 70) / 100;

    float crossingPositions[config::MAX_PERIODS + 1];
    int crossingCount = 0;
    bool armed = processedSamples[0] <= info.lowThreshold;

    for (int i = 1; i < config::SAMPLE_COUNT; i++) {
        const int previous = processedSamples[i - 1];
        const int current = processedSamples[i];

        if (current <= info.lowThreshold) {
            armed = true;
        }

        if (armed && previous < info.highThreshold && current >= info.highThreshold) {
            crossingPositions[crossingCount] = interpolateCrossing(i, previous, current, info.highThreshold);
            crossingCount++;
            armed = false;

            if (crossingCount >= config::MAX_PERIODS + 1) {
                break;
            }
        }
    }
    info.crossingCount = crossingCount;
    info.triggerFound = crossingCount > 0;

    if (crossingCount < 3 || sampleRate == 0) {
        return info;
    }

    float periods[config::MAX_PERIODS];
    int periodCount = 0;

    for (int i = 1; i < crossingCount; i++) {
        const float period = crossingPositions[i] - crossingPositions[i - 1];

        if (period >= 2.0f) {
            periods[periodCount++] = period;
        }
    }

    if (periodCount < 2) {
        return info;
    }

    float sortedPeriods[config::MAX_PERIODS];

    for (int i = 0; i < periodCount; i++) {
        sortedPeriods[i] = periods[i];
    }

    std::sort(sortedPeriods, sortedPeriods + periodCount);
    float median = 0.0f;

    if (periodCount % 2 == 0) {
        median = (sortedPeriods[periodCount / 2 - 1] + sortedPeriods[periodCount / 2]) / 2.0f;
    }
    else {
        median = sortedPeriods[periodCount / 2];
    }

    const float minAccepted = median * 0.75f;
    const float maxAccepted = median * 1.25f;
    float periodSum = 0.0f;
    int acceptedCount = 0;

    for (int i = 0; i < periodCount; i++) {
        const float period = periods[i];

        if (period >= minAccepted && period <= maxAccepted) {
            periodSum += period;
            acceptedCount++;
        }
    }

    info.acceptedPeriodCount = acceptedCount;

    if (acceptedCount < 2) {
        return info;
    }

    const float averagePeriod = periodSum / acceptedCount;
    float errorSum = 0.0f;

    for (int i = 0; i < periodCount; i++) {
        const float period = periods[i];

        if (period >= minAccepted && period <= maxAccepted) {
            const float error = period - averagePeriod;

            errorSum += error * error;
        }
    }

    const float deviation = sqrtf(errorSum / acceptedCount);

    info.periodSamples = averagePeriod;
    info.periodJitter = deviation / averagePeriod;
    info.frequencyHz = static_cast<float>(sampleRate) / averagePeriod;
    info.frequencyValid = info.periodJitter < 0.20f;
    info.frequencyReliable = info.frequencyValid && info.periodSamples >= config::MIN_RELIABLE_PERIOD_SAMPLES;

    return info;
}

bool buildEquivalentTimeSamples(const uint16_t *samples, uint16_t *outputSamples, float sampleRate,
    float signalFrequency, int &binsPerPeriod, int &periodsShown, float &filledBinRatio)
{
    binsPerPeriod = 0;
    periodsShown = 0;
    filledBinRatio = 0.0f;

    if (samples == nullptr || outputSamples == nullptr || sampleRate <= 0.0f || signalFrequency <= 0.0f) {
        return false;
    }

    constexpr int BIN_COUNT = config::ETS_BINS_PER_PERIOD;
    uint32_t binSum[BIN_COUNT] = {};
    uint16_t binCount[BIN_COUNT] = {};
    uint16_t binValue[BIN_COUNT] = {};
    const float phaseStep = signalFrequency / sampleRate;

    for (int i = 0; i < config::SAMPLE_COUNT; i++) {
        float phase = fmodf(static_cast<float>(i) * phaseStep, 1.0f);

        if (phase < 0.0f) {
            phase += 1.0f;
        }

        int bin = static_cast<int>(phase * BIN_COUNT);

        if (bin < 0) {
            bin = 0;
        }

        if (bin >= BIN_COUNT) {
            bin = BIN_COUNT - 1;
        }

        binSum[bin] += samples[i];
        binCount[bin]++;
    }
    int filledBins = 0;

    for (int bin = 0; bin < BIN_COUNT; bin++) {
        if (binCount[bin] == 0) {
            continue;
        }

        binValue[bin] = static_cast<uint16_t>(binSum[bin] / binCount[bin]);
        filledBins++;
    }

    filledBinRatio = static_cast<float>(filledBins) / static_cast<float>(BIN_COUNT);

    if (filledBins < config::ETS_MIN_FILLED_BINS) {
        return false;
    }

    // Linear interpolation of empty ETS bins
    for (int bin = 0; bin < BIN_COUNT; bin++) {
        if (binCount[bin] != 0) {
            continue;
        }

        int previous = bin;
        int next = bin;

        do {
            previous--;
            if (previous < 0) {
                previous = BIN_COUNT - 1;
            }
        }

        while (previous != bin && binCount[previous] == 0);
        do {
            next++;
            if (next >= BIN_COUNT) {
                next = 0;
            }
        }

        while (next != bin && binCount[next] == 0);

        if (previous == bin || next == bin) {
            return false;
        }

        const int previousDistance = (bin - previous + BIN_COUNT) % BIN_COUNT;
        const int nextDistance = (next - bin + BIN_COUNT) % BIN_COUNT;
        const int totalDistance = previousDistance + nextDistance;

        if (totalDistance <= 0) {
            return false;
        }

        const uint32_t interpolated = (static_cast<uint32_t>(binValue[previous]) * nextDistance) + (
                static_cast<uint32_t>(binValue[next]) * previousDistance);
        binValue[bin] = static_cast<uint16_t>(interpolated / totalDistance);
    }

    // ETS phase alignment by rising edge
    uint16_t etsMinimum = binValue[0];
    uint16_t etsMaximum = binValue[0];

    for (int bin = 1; bin < BIN_COUNT; bin++) {
        if (binValue[bin] < etsMinimum) {
            etsMinimum = binValue[bin];
        }

        if (binValue[bin] > etsMaximum) {
            etsMaximum = binValue[bin];
        }
    }

    const int etsSpread = static_cast<int>(etsMaximum) - static_cast<int>(etsMinimum);
    int triggerBin = 0;

    if (etsSpread >= config::MIN_SIGNAL_SPREAD) {
        const int triggerLevel = static_cast<int>(etsMinimum) + etsSpread / 2;
        for (int bin = 0; bin < BIN_COUNT; bin++) {
            const int previousBin = (bin - 1 + BIN_COUNT) % BIN_COUNT;
            const int previousValue = binValue[previousBin];
            const int currentValue = binValue[bin];

            if (previousValue < triggerLevel && currentValue >= triggerLevel) {
                triggerBin = bin;

                break;
            }
        }
    }

    // 12.5% pre-trigger
    constexpr int ETS_PRE_TRIGGER_BINS = BIN_COUNT / 8;
    int rotation = triggerBin - ETS_PRE_TRIGGER_BINS;

    while (rotation < 0) {
        rotation += BIN_COUNT;
    }

    uint16_t alignedBinValue[BIN_COUNT] = {};

    for (int bin = 0; bin < BIN_COUNT; bin++) {
        const int sourceBin = (bin + rotation) % BIN_COUNT;
        alignedBinValue[bin] = binValue[sourceBin];
    }

    int outputIndex = 0;

    for (int period = 0; period < config::ETS_PERIODS_SHOWN; period++) {
        for (int bin = 0; bin < BIN_COUNT; bin++) {
            outputSamples[outputIndex++] = alignedBinValue[bin];
        }
    }

    binsPerPeriod = BIN_COUNT;
    periodsShown = config::ETS_PERIODS_SHOWN;

    return true;
}

int getVisibleSampleCount(const SignalInfo &info)
{
    if (info.periodSamples >= 2.0f && info.periodSamples < config::SAMPLE_COUNT / 2) {
        int count = static_cast<int>(roundf(info.periodSamples * 3.0f));

        if (count < 24) {
            count = 24;
        }

        if (count > config::SAMPLE_COUNT) {
            count = config::SAMPLE_COUNT;
        }

        return count;
    }

    return config::DEFAULT_VISIBLE_SAMPLES;
}

int findTriggerStart(const uint16_t *processedSamples, const SignalInfo &info, int visibleSamples)
{
    if (!info.signalPresent) {
        return 0;
    }

    bool armed = processedSamples[0] <= info.lowThreshold;
    const int preTrigger = visibleSamples / 10;

    for (int i = 1; i < config::SAMPLE_COUNT; i++) {
        const int previous = processedSamples[i - 1];
        const int current = processedSamples[i];

        if (current <= info.lowThreshold) {
            armed = true;
        }

        if (armed && previous < info.highThreshold && current >= info.highThreshold) {
            const int start = i - preTrigger;

            if (start >= 0 && start + visibleSamples <= config::SAMPLE_COUNT) {
                return start;
            }

            armed = false;
        }
    }

    return 0;
}

void calculateVerticalRange(const SignalInfo &info, int &viewMin, int &viewMax)
{
    if (!info.signalPresent) {
        viewMin = 0;
        viewMax = config::ADC_RAW_MAX;

        return;
    }

    int desiredRange = static_cast<int>(ceilf(static_cast<float>(info.spread) / config::GRAPH_SIGNAL_USAGE));

    if (desiredRange < config::MIN_VERTICAL_RAW_RANGE) {
        desiredRange = config::MIN_VERTICAL_RAW_RANGE;
    }

    const int center = (info.minRaw + info.maxRaw) / 2;

    viewMin = center - desiredRange / 2;
    viewMax = viewMin + desiredRange;
}

} // namespace analysis
} // namespace scope
