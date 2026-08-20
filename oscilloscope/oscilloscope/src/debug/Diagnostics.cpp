#include "Diagnostics.h"

#include <Arduino.h>

#include "../config/ScopeConfig.h"

namespace scope {
namespace debug {

void printFrame(const ScopeFrame &frame)
{
    static uint32_t lastPrintMs = 0;
    const uint32_t now = millis();

    if (now - lastPrintMs < 500) {
        return;
    }

    lastPrintMs = now;

    float estimatedCaptureRate = 0.0f;

    if (frame.diagnostics.captureTimeUs > 0) {
        estimatedCaptureRate = (
            static_cast<float>(frame.diagnostics.validSamples) *
            1000000.0f
        ) / static_cast<float>(frame.diagnostics.captureTimeUs);
    }

    const SignalInfo &info = frame.info;

    Serial.printf(
        "ADC cfgSR=%lu estSR=%.0f cap=%luus bytes=%lu chunks=%lu valid=%lu invalid=%lu align=%lu "
        "min=%d max=%d avg=%d spread=%d low=%d high=%d crossings=%d accepted=%d "
        "P=%.2f F=%.1fHz jitter=%.3f digital=%d frame=%lu\n",
        static_cast<unsigned long>(frame.sampleRate),
        estimatedCaptureRate,
        static_cast<unsigned long>(frame.diagnostics.captureTimeUs),
        static_cast<unsigned long>(frame.diagnostics.bytesRead),
        static_cast<unsigned long>(frame.diagnostics.chunkCount),
        static_cast<unsigned long>(frame.diagnostics.validSamples),
        static_cast<unsigned long>(frame.diagnostics.invalidResults),
        static_cast<unsigned long>(frame.diagnostics.misalignedReads),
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
        info.digitalLike ? 1 : 0,
        static_cast<unsigned long>(frame.sequence)
    );
}

void printRawDump(const ScopeFrame &frame)
{
    static uint32_t lastDumpMs = 0;

    if (millis() - lastDumpMs <= 1000) {
        return;
    }

    lastDumpMs = millis();

    Serial.print("RAW:");

    for (int i = 0; i < 100; i++) {
        Serial.print(' ');
        Serial.print(frame.samples[i]);
    }

    Serial.println();
}

} // namespace debug
} // namespace scope
