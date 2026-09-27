#pragma once

#include "../model/ScopeTypes.h"

namespace scope {
namespace analysis {

bool prepareProcessedSamples(
    const uint16_t *samples,
    uint16_t *processedSamples
);

SignalInfo analyzeSamples(
    const uint16_t *processedSamples,
    uint32_t sampleRate,
    bool filterApplied
);

bool isDigitalLikeSignal(
    const uint16_t *samples,
    int minimum,
    int maximum
);

int getVisibleSampleCount(const SignalInfo &info);

int findTriggerStart(
    const uint16_t *processedSamples,
    const SignalInfo &info,
    int visibleSamples
);

void calculateVerticalRange(
    const SignalInfo &info,
    int &viewMin,
    int &viewMax
);

bool buildEquivalentTimeSamples(
    const uint16_t *samples,
    uint16_t *outputSamples,
    float sampleRate,
    float signalFrequency,
    int &binsPerPeriod,
    int &periodsShown,
    float &filledBinRatio
);

} // namespace analysis
} // namespace scope
