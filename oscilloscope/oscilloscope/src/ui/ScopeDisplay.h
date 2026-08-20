#pragma once

#include <LovyanGFX.hpp>

#include "../core/OperatingMode.h"
#include "../hardware/AdcCapture.h"
#include "../model/ScopeTypes.h"
#include "../modes/component/ComponentAnalyzer.h"

namespace scope {

class ScopeDisplay
{
public:
    ScopeDisplay();

    void begin();
    void render(const ScopeFrame &frame, const AdcCapture &adc);
    void drawAdcError();
    void renderModePlaceholder(OperatingMode mode);
    void renderComponentResult(const ComponentResult &result);

private:
    LGFX_Sprite backBuffer;
    bool backBufferReady = false;

    int rawToY(int raw, int viewMin, int viewMax) const;

    void drawGrid();

    void drawWaveform(
        const uint16_t *data,
        int dataCount,
        int startSample,
        int visibleSamples,
        int viewMin,
        int viewMax
    );

    void drawStatus(
        const ScopeFrame &frame,
        const AdcCapture &adc
    );

    void formatFrequency(
        float frequency,
        char *buffer,
        size_t size
    ) const;

    void formatSampleRate(
        uint32_t rate,
        char *buffer,
        size_t size
    ) const;

    void formatTimeDiv(
        float seconds,
        char *buffer,
        size_t size
    ) const;

    void showSplash();
};

} // namespace scope
