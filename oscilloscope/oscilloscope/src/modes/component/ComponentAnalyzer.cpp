#include "ComponentAnalyzer.h"

#include <Arduino.h>

#include "../../config/ScopeConfig.h"

namespace scope {

namespace {

constexpr uint32_t SUPPLY_MV = 3300;

constexpr uint32_t DIODE_MIN_MV = 250;
constexpr uint32_t DIODE_MAX_MV = 1200;
constexpr uint32_t DIODE_REVERSE_MIN_MV = 1800;

constexpr uint32_t SHORT_MAX_MV = 80;

constexpr uint32_t RESISTANCE_MIN_MV = 100;
constexpr uint32_t RESISTANCE_MAX_MV = 2850;

constexpr int ADC_AVERAGE_COUNT = 8;

constexpr uint32_t MOSFET_WEAK_MIN_CHANGE_MV = 500;
constexpr uint32_t MOSFET_WEAK_MIN_CHANGE_PERCENT = 30;
constexpr uint32_t MOSFET_OFF_REPEAT_MAX_MV = 300;
constexpr uint32_t MOSFET_SETTLE_US = 5000;

constexpr uint32_t MOSFET_BODY_REVERSE_MIN_MV = 700;
constexpr uint32_t MOSFET_BODY_REVERSE_MARGIN_MV = 250;

constexpr uint32_t MOSFET_FALLBACK_MIN_CHANGE_MV = 250;
constexpr uint32_t MOSFET_FALLBACK_MIN_CHANGE_PERCENT = 12;

constexpr uint32_t RESISTANCE_DIRECTION_TOLERANCE_MV = 250;
constexpr uint32_t RESISTANCE_CONTROL_TOLERANCE_MV = 200;
constexpr uint32_t RESISTANCE_OPEN_MIN_MV = 1800;


} // namespace

void ComponentAnalyzer::begin()
{
    pins[0] = {
        config::COMPONENT_SENSE_A_PIN,
        config::COMPONENT_STRONG_A_PIN,
        config::COMPONENT_WEAK_A_PIN
    };

    pins[1] = {
        config::COMPONENT_SENSE_B_PIN,
        config::COMPONENT_STRONG_B_PIN,
        config::COMPONENT_WEAK_B_PIN
    };

    pins[2] = {
        config::COMPONENT_SENSE_C_PIN,
        config::COMPONENT_STRONG_C_PIN,
        config::COMPONENT_WEAK_C_PIN
    };

    for (int index = 0; index < PIN_COUNT; index++) {
        pinMode(pins[index].sense, INPUT);
        releasePin(index);
    }

    Serial.println("COMPONENT ANALYZER READY");
}

void ComponentAnalyzer::releasePin(int index)
{
    pinMode(pins[index].sense, INPUT);
    pinMode(pins[index].strong, INPUT);
    pinMode(pins[index].weak, INPUT);
}

void ComponentAnalyzer::releaseAll()
{
    for (int index = 0; index < PIN_COUNT; index++) {
        releasePin(index);
    }
}

void ComponentAnalyzer::resetMosfetState()
{
    releaseAll();

    for (int pin = 0; pin < PIN_COUNT; pin++) {
        driveStrong(pin, false);
    }

    delayMicroseconds(5000);

    releaseAll();

    delayMicroseconds(500);
}

void ComponentAnalyzer::driveStrong(int index, bool high)
{
    pinMode(pins[index].weak, INPUT);
    digitalWrite(pins[index].strong, high ? HIGH : LOW);
    pinMode(pins[index].strong, OUTPUT);
}

void ComponentAnalyzer::driveWeak(int index, bool high)
{
    pinMode(pins[index].strong, INPUT);
    digitalWrite(pins[index].weak, high ? HIGH : LOW);
    pinMode(pins[index].weak, OUTPUT);
}

uint32_t ComponentAnalyzer::readMillivolts(int index)
{
    uint32_t sum = 0;

    for (int sample = 0; sample < ADC_AVERAGE_COUNT; sample++) {
        sum += analogReadMilliVolts(pins[index].sense);
        delayMicroseconds(100);
    }

    return sum / ADC_AVERAGE_COUNT;
}

ComponentAnalyzer::PairMeasurement

ComponentAnalyzer::measurePair( int highPin, int lowPin, bool weak)
{
    releaseAll();

    if (weak) {
        driveWeak(highPin, true);
        driveWeak(lowPin, false);
    }
    else {
        driveStrong(highPin, true);
        driveStrong(lowPin, false);
    }

    delayMicroseconds(config::COMPONENT_SETTLE_US);

    PairMeasurement measurement;

    measurement.highMv = readMillivolts(highPin);
    measurement.lowMv = readMillivolts(lowPin);

    if (measurement.highMv > measurement.lowMv) {
        measurement.differenceMv = measurement.highMv - measurement.lowMv;
    }
    else {
        measurement.differenceMv = measurement.lowMv - measurement.highMv;
    }

    releaseAll();

    return measurement;
}

ComponentAnalyzer::PairMeasurement ComponentAnalyzer::measurePairControlled(
    int highPin,
    int lowPin,
    int controlPin,
    bool controlHigh,
    bool weak
)
{
    releaseAll();

    if (weak) {
        driveWeak(highPin, true);
        driveWeak(lowPin, false);
    }
    else {
        driveStrong(highPin, true);
        driveStrong(lowPin, false);
    }

    driveStrong(controlPin, controlHigh);
    delayMicroseconds(config::COMPONENT_SETTLE_US);

    PairMeasurement measurement;

    measurement.highMv = readMillivolts(highPin);
    measurement.lowMv = readMillivolts(lowPin);
    measurement.differenceMv = measurement.highMv > measurement.lowMv
        ? measurement.highMv - measurement.lowMv
        : measurement.lowMv - measurement.highMv;

    releaseAll();

    return measurement;
}

ComponentAnalyzer::JunctionMeasurement

ComponentAnalyzer::measureJunction(int fromPin, int toPin
 )
{
    const PairMeasurement forward = measurePair(fromPin, toPin, false);
    const PairMeasurement reverse = measurePair( toPin, fromPin, false);

    JunctionMeasurement result;

    result.forwardMv = forward.differenceMv;
    result.reverseMv = reverse.differenceMv;

    result.diode = result.forwardMv >= DIODE_MIN_MV &&
        result.forwardMv <= DIODE_MAX_MV &&
        result.reverseMv >= DIODE_REVERSE_MIN_MV;

    return result;
}

uint32_t ComponentAnalyzer::measureMosfetChannel(
    int gate,
    int drain,
    int source,
    bool pChannel,
    bool gateOn
)
{
    releaseAll();

    if (pChannel) {
        // P-MOSFET.
        // Correct orientation:
        // Source HIGH, Drain LOW.
        // Gate HIGH = OFF, LOW = ON.
        driveStrong(source, true);
        driveStrong(drain, false);
        driveStrong(gate, !gateOn);
    }
    else {
        // N-MOSFET.
        // Correct orientation:
        // Drain HIGH, Source LOW.
        // Gate LOW = OFF, HIGH = ON.
        driveStrong(drain, true);
        driveStrong(source, false);
        driveStrong(gate, gateOn);
    }

    delayMicroseconds(MOSFET_SETTLE_US);

    const uint32_t gateMv = readMillivolts(gate);
    const uint32_t drainMv = readMillivolts(drain);
    const uint32_t sourceMv = readMillivolts(source);

    const uint32_t differenceMv = drainMv > sourceMv
        ? drainMv - sourceMv
        : sourceMv - drainMv;

    Serial.printf(
        "MOS RAW %s G=%s D=%s S=%s %s | G=%lu D=%lu S=%lu VDS=%lu\n",
        pChannel ? "P" : "N",
        pinName(gate),
        pinName(drain),
        pinName(source),
        gateOn ? "ON" : "OFF",
        gateMv,
        drainMv,
        sourceMv,
        differenceMv
    );

    releaseAll();

    return differenceMv;
}

ComponentAnalyzer::JunctionMeasurement ComponentAnalyzer::measureMosfetBodyDiode(
    int gate,
    int drain,
    int source,
    bool pChannel
)
{
    JunctionMeasurement result;

    /*
     * Нельзя пытаться получить Vgs=0, просто подав одинаковый GPIO level
     * на Gate и Source: каждый вывод подключён через отдельный 1 kΩ.
     *
     * Source может просесть под током body diode, а Gate останется у rail.
     * В результате канал сам откроется.
     *
     * Поэтому Gate принудительно держим в гарантированно выключенном
     * состоянии независимо от напряжения Source:
     *
     * N-MOSFET: Gate LOW.
     * P-MOSFET: Gate HIGH.
     */

    releaseAll();

    if (pChannel) {
        /*
         * P-MOSFET body diode: Drain -> Source.
         *
         * Forward:
         * Drain HIGH, Source LOW.
         * Gate HIGH гарантированно выключает канал.
         */
        driveStrong(drain, true);
        driveStrong(source, false);
        driveStrong(gate, true);
    }
    else {
        /*
         * N-MOSFET body diode: Source -> Drain.
         *
         * Forward:
         * Source HIGH, Drain LOW.
         * Gate LOW гарантированно выключает канал.
         */
        driveStrong(source, true);
        driveStrong(drain, false);
        driveStrong(gate, false);
    }

    delayMicroseconds(MOSFET_SETTLE_US);

    const uint32_t forwardDrainMv = readMillivolts(drain);
    const uint32_t forwardSourceMv = readMillivolts(source);

    result.forwardMv = forwardDrainMv > forwardSourceMv
        ? forwardDrainMv - forwardSourceMv
        : forwardSourceMv - forwardDrainMv;

    releaseAll();

    if (pChannel) {
        /*
         * Reverse:
         * Source HIGH, Drain LOW.
         * Gate всё равно HIGH.
         */
        driveStrong(source, true);
        driveStrong(drain, false);
        driveStrong(gate, true);
    }
    else {
        /*
         * Reverse:
         * Drain HIGH, Source LOW.
         * Gate всё равно LOW.
         */
        driveStrong(drain, true);
        driveStrong(source, false);
        driveStrong(gate, false);
    }

    delayMicroseconds(MOSFET_SETTLE_US);

    const uint32_t reverseDrainMv = readMillivolts(drain);
    const uint32_t reverseSourceMv = readMillivolts(source);

    result.reverseMv = reverseDrainMv > reverseSourceMv
        ? reverseDrainMv - reverseSourceMv
        : reverseSourceMv - reverseDrainMv;

    releaseAll();

    result.diode =
        result.forwardMv >= DIODE_MIN_MV &&
        result.forwardMv <= DIODE_MAX_MV &&
        result.reverseMv >= MOSFET_BODY_REVERSE_MIN_MV &&
        result.reverseMv >= result.forwardMv + MOSFET_BODY_REVERSE_MARGIN_MV;

    return result;
}

ComponentAnalyzer::MosfetGateSourceProbe ComponentAnalyzer::measureMosfetGateSourceProbe(
    int candidate,
    int drain,
    int other,
    bool pChannel
)
{
    resetMosfetState();

    if (pChannel) {
        /*
         * P-MOSFET:
         *
         * Drain = HIGH.
         * Второй неизвестный вывод = HIGH.
         * Проверяемый вывод = LOW.
         *
         * candidate = Gate:
         * Gate изолирован, поэтому между candidate и Drain остаётся большой перепад.
         *
         * candidate = Source:
         * body diode D -> S открывается и зажимает перепад примерно до Vf диода.
         */
        driveStrong(drain, true);
        driveStrong(other, true);
        driveStrong(candidate, false);
    }
    else {
        /*
         * N-MOSFET:
         *
         * Drain = LOW.
         * Второй неизвестный вывод = LOW.
         * Проверяемый вывод = HIGH.
         *
         * candidate = Gate:
         * Gate изолирован, поэтому между candidate и Drain остаётся большой перепад.
         *
         * candidate = Source:
         * body diode S -> D открывается и зажимает перепад примерно до Vf диода.
         */
        driveStrong(drain, false);
        driveStrong(other, false);
        driveStrong(candidate, true);
    }

    delayMicroseconds(MOSFET_SETTLE_US);

    MosfetGateSourceProbe probe;

    probe.candidateMv = readMillivolts(candidate);
    probe.drainMv = readMillivolts(drain);
    probe.otherMv = readMillivolts(other);

    probe.differenceMv = probe.candidateMv > probe.drainMv
        ? probe.candidateMv - probe.drainMv
        : probe.drainMv - probe.candidateMv;

    Serial.printf(
        "MOS G/S PROBE %s X=%s D=%s O=%s | X=%lu D=%lu O=%lu DIFF=%lu\n",
        pChannel ? "P" : "N",
        pinName(candidate),
        pinName(drain),
        pinName(other),
        probe.candidateMv,
        probe.drainMv,
        probe.otherMv,
        probe.differenceMv
    );

    releaseAll();

    return probe;
}

bool ComponentAnalyzer::resolveMosfetGateSource(
    int first,
    int second,
    int drain,
    bool pChannel,
    int &gate,
    int &source
)
{
    const MosfetGateSourceProbe firstProbe = measureMosfetGateSourceProbe(
        first,
        drain,
        second,
        pChannel
    );

    const MosfetGateSourceProbe secondProbe = measureMosfetGateSourceProbe(
        second,
        drain,
        first,
        pChannel
    );

    const bool firstDiode =
        firstProbe.differenceMv >= DIODE_MIN_MV &&
        firstProbe.differenceMv <= DIODE_MAX_MV;

    const bool secondDiode =
        secondProbe.differenceMv >= DIODE_MIN_MV &&
        secondProbe.differenceMv <= DIODE_MAX_MV;

    const bool firstIsSource =
        firstDiode &&
        !secondDiode &&
        secondProbe.differenceMv >= firstProbe.differenceMv + MOSFET_BODY_REVERSE_MARGIN_MV;

    const bool secondIsSource =
        secondDiode &&
        !firstDiode &&
        firstProbe.differenceMv >= secondProbe.differenceMv + MOSFET_BODY_REVERSE_MARGIN_MV;

    if (firstIsSource == secondIsSource) {
        Serial.printf(
            "MOS G/S RESOLVE %s | %s=%lu(%d) %s=%lu(%d) -> AMBIGUOUS\n",
            pChannel ? "P" : "N",
            pinName(first),
            firstProbe.differenceMv,
            firstDiode,
            pinName(second),
            secondProbe.differenceMv,
            secondDiode
        );

        return false;
    }

    if (firstIsSource) {
        source = first;
        gate = second;
    }
    else {
        source = second;
        gate = first;
    }

    Serial.printf(
        "MOS G/S RESOLVE %s | %s=%lu %s=%lu -> G=%s S=%s\n",
        pChannel ? "P" : "N",
        pinName(first),
        firstProbe.differenceMv,
        pinName(second),
        secondProbe.differenceMv,
        pinName(gate),
        pinName(source)
    );

    return true;
}

bool ComponentAnalyzer::detectMosfet(ComponentResult &result)
{
    bool found = false;

    ComponentType bestType = ComponentType::Unknown;

    int bestGate = -1;
    int bestDrain = -1;
    int bestSource = -1;

    uint32_t bestChange = 0;
    uint32_t bestChannelOnMv = 0;
    uint32_t bestBodyVf = 0;
    bool bestPinoutAmbiguous = false;
    bool mosfetPinoutAmbiguous = false;

    for (int gate = 0; gate < PIN_COUNT; gate++) {
        int pinsLeft[2];
        int index = 0;

        for (int pin = 0; pin < PIN_COUNT; pin++) {
            if (pin != gate) {
                pinsLeft[index++] = pin;
            }
        }

        for (int orientation = 0; orientation < 2; orientation++) {
            const int drain = pinsLeft[orientation];
            const int source = pinsLeft[1 - orientation];

            // ------------------------------------------------------------
            // N-channel
            // ------------------------------------------------------------

            const uint32_t nOffBefore = measureMosfetChannel(gate, drain, source, false, false);
            const uint32_t nOnBefore = measureMosfetChannel(gate, drain, source, false, true);
            const uint32_t nOffAfter = measureMosfetChannel(gate, drain, source, false, false);
            const uint32_t nOnAfter = measureMosfetChannel(gate, drain, source, false, true);

            const uint32_t nOff = (nOffBefore + nOffAfter) / 2;
            const uint32_t nOn = (nOnBefore + nOnAfter) / 2;
            const uint32_t nChange = nOff > nOn ? nOff - nOn : 0;
            const uint32_t nReference = nOff > nOn ? nOff : nOn;

            const uint32_t nOffRepeat =
                nOffBefore > nOffAfter ? nOffBefore - nOffAfter : nOffAfter - nOffBefore;

            const uint32_t nOnRepeat =
                nOnBefore > nOnAfter ? nOnBefore - nOnAfter : nOnAfter - nOnBefore;

            const bool nStable =
                nOffRepeat <= MOSFET_OFF_REPEAT_MAX_MV &&
                nOnRepeat <= MOSFET_OFF_REPEAT_MAX_MV;

            const bool nControlled =
                nChange >= MOSFET_WEAK_MIN_CHANGE_MV &&
                nChange * 100 >= nReference * MOSFET_WEAK_MIN_CHANGE_PERCENT;

            JunctionMeasurement nBody = {};

            if (nStable && nControlled) {
                nBody = measureMosfetBodyDiode(gate, drain, source, false);
            }

            const bool nValid = nStable && nControlled && nBody.diode;

            Serial.printf(
                "MOS N G=%s D=%s S=%s | OFF=%lu/%lu ON=%lu/%lu CHANGE=%lu BODY=%lu/%lu VALID=%d\n",
                pinName(gate),
                pinName(drain),
                pinName(source),
                nOffBefore,
                nOffAfter,
                nOnBefore,
                nOnAfter,
                nChange,
                nBody.forwardMv,
                nBody.reverseMv,
                nValid
            );

            if (nValid) {
                bool chooseCandidate = !found || nChange > bestChange;
                bool candidatePinoutAmbiguous = false;

                const bool swappedGateSource =
                    found &&
                    bestType == ComponentType::NChannelMosfet &&
                    bestDrain == drain &&
                    bestGate == source &&
                    bestSource == gate;

                if (swappedGateSource) {
                    int resolvedGate = -1;
                    int resolvedSource = -1;

                    const bool resolved = resolveMosfetGateSource(
                        bestGate,
                        bestSource,
                        drain,
                        false,
                        resolvedGate,
                        resolvedSource
                    );

                    if (resolved) {
                        chooseCandidate = resolvedGate == gate;
                        bestPinoutAmbiguous = false;
                    }
                    else {
                        /*
                        * Оба G/S варианта валидны, а независимый тест
                        * не смог установить, какой вывод является Gate.
                        *
                        * Оба кандидата считаем неоднозначными независимо
                        * от того, какой останется best.
                        */
                        bestPinoutAmbiguous = true;
                        candidatePinoutAmbiguous = true;

                        chooseCandidate = nChange > bestChange;

                        Serial.printf(
                            "MOS G/S AMBIGUOUS N | D=%s | CHECK MOSFET\n",
                            pinName(drain)
                        );
                    }
                }

                if (chooseCandidate) {
                    found = true;
                    bestType = ComponentType::NChannelMosfet;
                    bestGate = gate;
                    bestDrain = drain;
                    bestSource = source;
                    bestChange = nChange;
                    bestChannelOnMv = nOn;
                    bestBodyVf = nBody.forwardMv;

                    /*
                    * Если это обычный новый кандидат, старый AMBIGUOUS
                    * не должен к нему прилипнуть.
                    */
                    if (!swappedGateSource) {
                        bestPinoutAmbiguous = candidatePinoutAmbiguous;
                    }
                    else if (candidatePinoutAmbiguous) {
                        bestPinoutAmbiguous = true;
                    }
                }
            }
            // ------------------------------------------------------------
            // P-channel
            // ------------------------------------------------------------

            const uint32_t pOffBefore = measureMosfetChannel(gate, drain, source, true, false);
            const uint32_t pOnBefore = measureMosfetChannel(gate, drain, source, true, true);
            const uint32_t pOffAfter = measureMosfetChannel(gate, drain, source, true, false);
            const uint32_t pOnAfter = measureMosfetChannel(gate, drain, source, true, true);

            const uint32_t pOff = (pOffBefore + pOffAfter) / 2;
            const uint32_t pOn = (pOnBefore + pOnAfter) / 2;
            const uint32_t pChange = pOff > pOn ? pOff - pOn : 0;
            const uint32_t pReference = pOff > pOn ? pOff : pOn;

            const uint32_t pOffRepeat = pOffBefore > pOffAfter ? pOffBefore - pOffAfter : pOffAfter - pOffBefore;
            const uint32_t pOnRepeat = pOnBefore > pOnAfter ? pOnBefore - pOnAfter : pOnAfter - pOnBefore;

            const bool pStable = pOffRepeat <= MOSFET_OFF_REPEAT_MAX_MV && pOnRepeat <= MOSFET_OFF_REPEAT_MAX_MV;

            const bool pControlled = pChange >= MOSFET_WEAK_MIN_CHANGE_MV &&
             pChange * 100 >= pReference * MOSFET_WEAK_MIN_CHANGE_PERCENT;

            JunctionMeasurement pBody = {};

            if (pStable && pControlled) {
                pBody = measureMosfetBodyDiode(gate, drain, source, true);
            }

            const bool pValid = pStable && pControlled && pBody.diode;

            Serial.printf(
                "MOS P G=%s D=%s S=%s | OFF=%lu/%lu ON=%lu/%lu CHANGE=%lu BODY=%lu/%lu VALID=%d\n",
                pinName(gate),
                pinName(drain),
                pinName(source),
                pOffBefore,
                pOffAfter,
                pOnBefore,
                pOnAfter,
                pChange,
                pBody.forwardMv,
                pBody.reverseMv,
                pValid
            );

            if (pValid) {
                bool chooseCandidate = !found || pChange > bestChange;
                bool candidatePinoutAmbiguous = false;

                const bool swappedGateSource =
                    found &&
                    bestType == ComponentType::PChannelMosfet &&
                    bestDrain == drain &&
                    bestGate == source &&
                    bestSource == gate;

                if (swappedGateSource) {
                    int resolvedGate = -1;
                    int resolvedSource = -1;

                    const bool resolved = resolveMosfetGateSource(
                        bestGate,
                        bestSource,
                        drain,
                        true,
                        resolvedGate,
                        resolvedSource
                    );

                    if (resolved) {
                        chooseCandidate = resolvedGate == gate;
                        bestPinoutAmbiguous = false;
                    }
                    else {
                        bestPinoutAmbiguous = true;
                        candidatePinoutAmbiguous = true;

                        chooseCandidate = pChange > bestChange;

                        Serial.printf(
                            "MOS G/S AMBIGUOUS P | D=%s | CHECK MOSFET\n",
                            pinName(drain)
                        );
                    }
                }

                if (chooseCandidate) {
                    found = true;
                    bestType = ComponentType::PChannelMosfet;
                    bestGate = gate;
                    bestDrain = drain;
                    bestSource = source;
                    bestChange = pChange;
                    bestChannelOnMv = pOn;
                    bestBodyVf = pBody.forwardMv;

                    if (!swappedGateSource) {
                        bestPinoutAmbiguous = candidatePinoutAmbiguous;
                    }
                    else if (candidatePinoutAmbiguous) {
                        bestPinoutAmbiguous = true;
                    }
                }
            }
        }
    }

    if (!found) {
        return detectMosfetFallback(result);
    }

    result.type = bestType;
    result.drain = bestDrain;
    result.mosfetPinoutAmbiguous = bestPinoutAmbiguous;

    if (bestPinoutAmbiguous) {
        result.gate = -1;
        result.source = -1;
        result.channelOnMv = 0;
        result.forwardVoltageMv = 0;
    }
    else {
        result.gate = bestGate;
        result.source = bestSource;
        result.channelOnMv = bestChannelOnMv;
        result.forwardVoltageMv = bestBodyVf;
    }

if (bestPinoutAmbiguous) {
    Serial.printf(
        "MOS BEST %s G=? D=%s S=? | CHANGE=%lu | CHECK MOSFET\n",
        typeName(bestType),
        pinName(bestDrain),
        bestChange
    );
}
    else {
        Serial.printf(
            "MOS BEST %s G=%s D=%s S=%s | CHANGE=%lu\n",
            typeName(bestType),
            pinName(bestGate),
            pinName(bestDrain),
            pinName(bestSource),
            bestChange
        );
    }

    return true;
}

bool ComponentAnalyzer::detectMosfetFallback(ComponentResult &result)
{
    bool found = false;
    bool bestPinoutAmbiguous = false;

    ComponentType bestType = ComponentType::Unknown;

    int bestGate = -1;
    int bestDrain = -1;
    int bestSource = -1;

    uint32_t bestChange = 0;
    uint32_t bestChannelOnMv = 0;
    uint32_t bestBodyVf = 0;

    /*
     * В fallback не ищем body diode через measureJunction().
     *
     * После предыдущих MOSFET-тестов Gate может сохранять заряд.
     * Если оставить третий вывод floating, канал может случайно
     * оставаться открытым и body diode перестаёт определяться стабильно.
     *
     * Поэтому для каждой гипотезы G/D/S используем
     * measureMosfetBodyDiode(), где Gate принудительно равен Source.
     */
    for (int gate = 0; gate < PIN_COUNT; gate++) {
        int pinsLeft[2];
        int index = 0;

        for (int pin = 0; pin < PIN_COUNT; pin++) {
            if (pin != gate) {
                pinsLeft[index++] = pin;
            }
        }

        for (int orientation = 0; orientation < 2; orientation++) {
            const int drain = pinsLeft[orientation];
            const int source = pinsLeft[1 - orientation];

            // ------------------------------------------------------------
            // N-channel
            // ------------------------------------------------------------

            const JunctionMeasurement nBody = measureMosfetBodyDiode(
                gate,
                drain,
                source,
                false
            );

            if (nBody.diode) {
                const uint32_t nOffBefore = measureMosfetChannel(gate, drain, source, false, false);
                const uint32_t nOnBefore = measureMosfetChannel(gate, drain, source, false, true);
                const uint32_t nOffAfter = measureMosfetChannel(gate, drain, source, false, false);
                const uint32_t nOnAfter = measureMosfetChannel(gate, drain, source, false, true);

                const uint32_t nOff = (nOffBefore + nOffAfter) / 2;
                const uint32_t nOn = (nOnBefore + nOnAfter) / 2;
                const uint32_t nChange = nOff > nOn ? nOff - nOn : 0;

                const uint32_t nOffRepeat =
                    nOffBefore > nOffAfter ? nOffBefore - nOffAfter : nOffAfter - nOffBefore;

                const uint32_t nOnRepeat =
                    nOnBefore > nOnAfter ? nOnBefore - nOnAfter : nOnAfter - nOnBefore;

                const bool nStable =
                    nOffRepeat <= MOSFET_OFF_REPEAT_MAX_MV &&
                    nOnRepeat <= MOSFET_OFF_REPEAT_MAX_MV;

                const bool nControlled =
                    nChange >= MOSFET_FALLBACK_MIN_CHANGE_MV &&
                    nChange * 100 >= nOff * MOSFET_FALLBACK_MIN_CHANGE_PERCENT;

                const bool nValid = nStable && nControlled;

                Serial.printf(
                    "MOS FALLBACK N G=%s D=%s S=%s | BODY=%lu/%lu "
                    "OFF=%lu/%lu ON=%lu/%lu CHANGE=%lu VALID=%d\n",
                    pinName(gate),
                    pinName(drain),
                    pinName(source),
                    nBody.forwardMv,
                    nBody.reverseMv,
                    nOffBefore,
                    nOffAfter,
                    nOnBefore,
                    nOnAfter,
                    nChange,
                    nValid
                );

                if (nValid) {
                    bool chooseCandidate = !found || nChange > bestChange;
                    bool candidatePinoutAmbiguous = false;

                    const bool swappedGateSource =
                        found &&
                        bestType == ComponentType::NChannelMosfet &&
                        bestDrain == drain &&
                        bestGate == source &&
                        bestSource == gate;

                    if (swappedGateSource) {
                        int resolvedGate = -1;
                        int resolvedSource = -1;

                        const bool resolved = resolveMosfetGateSource(
                            bestGate,
                            bestSource,
                            drain,
                            false,
                            resolvedGate,
                            resolvedSource
                        );

                        if (resolved) {
                            chooseCandidate = resolvedGate == gate;
                            bestPinoutAmbiguous = false;
                        }
                        else {
                            bestPinoutAmbiguous = true;
                            candidatePinoutAmbiguous = true;
                            chooseCandidate = nChange > bestChange;

                            Serial.printf(
                                "MOS FALLBACK G/S AMBIGUOUS N | D=%s\n",
                                pinName(drain)
                            );
                        }
                    }

                    if (chooseCandidate) {
                        found = true;
                        bestType = ComponentType::NChannelMosfet;
                        bestGate = gate;
                        bestDrain = drain;
                        bestSource = source;
                        bestChange = nChange;
                        bestChannelOnMv = nOn;
                        bestBodyVf = nBody.forwardMv;

                        if (!swappedGateSource) {
                            bestPinoutAmbiguous = candidatePinoutAmbiguous;
                        }
                        else if (candidatePinoutAmbiguous) {
                            bestPinoutAmbiguous = true;
                        }
                    }
                }
            }

            // ------------------------------------------------------------
            // P-channel
            // ------------------------------------------------------------

            const JunctionMeasurement pBody = measureMosfetBodyDiode(
                gate,
                drain,
                source,
                true
            );

            if (pBody.diode) {
                const uint32_t pOffBefore = measureMosfetChannel(gate, drain, source, true, false);
                const uint32_t pOnBefore = measureMosfetChannel(gate, drain, source, true, true);
                const uint32_t pOffAfter = measureMosfetChannel(gate, drain, source, true, false);
                const uint32_t pOnAfter = measureMosfetChannel(gate, drain, source, true, true);

                const uint32_t pOff = (pOffBefore + pOffAfter) / 2;
                const uint32_t pOn = (pOnBefore + pOnAfter) / 2;
                const uint32_t pChange = pOff > pOn ? pOff - pOn : 0;

                const uint32_t pOffRepeat =
                    pOffBefore > pOffAfter ? pOffBefore - pOffAfter : pOffAfter - pOffBefore;

                const uint32_t pOnRepeat =
                    pOnBefore > pOnAfter ? pOnBefore - pOnAfter : pOnAfter - pOnBefore;

                const bool pStable =
                    pOffRepeat <= MOSFET_OFF_REPEAT_MAX_MV &&
                    pOnRepeat <= MOSFET_OFF_REPEAT_MAX_MV;

                const bool pControlled =
                    pChange >= MOSFET_FALLBACK_MIN_CHANGE_MV &&
                    pChange * 100 >= pOff * MOSFET_FALLBACK_MIN_CHANGE_PERCENT;

                const bool pValid = pStable && pControlled;

                Serial.printf(
                    "MOS FALLBACK P G=%s D=%s S=%s | BODY=%lu/%lu "
                    "OFF=%lu/%lu ON=%lu/%lu CHANGE=%lu VALID=%d\n",
                    pinName(gate),
                    pinName(drain),
                    pinName(source),
                    pBody.forwardMv,
                    pBody.reverseMv,
                    pOffBefore,
                    pOffAfter,
                    pOnBefore,
                    pOnAfter,
                    pChange,
                    pValid
                );

                if (pValid) {
                    bool chooseCandidate = !found || pChange > bestChange;
                    bool candidatePinoutAmbiguous = false;

                    const bool swappedGateSource =
                        found &&
                        bestType == ComponentType::PChannelMosfet &&
                        bestDrain == drain &&
                        bestGate == source &&
                        bestSource == gate;

                    if (swappedGateSource) {
                        int resolvedGate = -1;
                        int resolvedSource = -1;

                        const bool resolved = resolveMosfetGateSource(
                            bestGate,
                            bestSource,
                            drain,
                            true,
                            resolvedGate,
                            resolvedSource
                        );

                        if (resolved) {
                            chooseCandidate = resolvedGate == gate;
                            bestPinoutAmbiguous = false;
                        }
                        else {
                            bestPinoutAmbiguous = true;
                            candidatePinoutAmbiguous = true;
                            chooseCandidate = pChange > bestChange;

                            Serial.printf(
                                "MOS FALLBACK G/S AMBIGUOUS P | D=%s\n",
                                pinName(drain)
                            );
                        }
                    }

                    if (chooseCandidate) {
                        found = true;
                        bestType = ComponentType::PChannelMosfet;
                        bestGate = gate;
                        bestDrain = drain;
                        bestSource = source;
                        bestChange = pChange;
                        bestChannelOnMv = pOn;
                        bestBodyVf = pBody.forwardMv;

                        if (!swappedGateSource) {
                            bestPinoutAmbiguous = candidatePinoutAmbiguous;
                        }
                        else if (candidatePinoutAmbiguous) {
                            bestPinoutAmbiguous = true;
                        }
                    }
                }
            }
        }
    }

    if (!found) {
        return false;
    }

    result.type = bestType;
    result.drain = bestDrain;
    result.mosfetPinoutAmbiguous = bestPinoutAmbiguous;

    if (bestPinoutAmbiguous) {
        result.gate = -1;
        result.source = -1;
        result.channelOnMv = 0;
        result.forwardVoltageMv = 0;

        Serial.printf(
            "MOS FALLBACK BEST %s G=? D=%s S=? | CHANGE=%lu | CHECK MOSFET\n",
            typeName(bestType),
            pinName(bestDrain),
            bestChange
        );
    }
    else {
        result.gate = bestGate;
        result.source = bestSource;
        result.channelOnMv = bestChannelOnMv;
        result.forwardVoltageMv = bestBodyVf;

        Serial.printf(
            "MOS FALLBACK BEST %s G=%s D=%s S=%s | CHANGE=%lu\n",
            typeName(bestType),
            pinName(bestGate),
            pinName(bestDrain),
            pinName(bestSource),
            bestChange
        );
    }

    return true;
}

bool ComponentAnalyzer::detectTransistor(ComponentResult &result)
{
    for (int base = 0; base < PIN_COUNT; base++) {
        const int first = (base + 1) % PIN_COUNT;
        const int second = (base + 2) % PIN_COUNT;

        const JunctionMeasurement baseToFirst = measureJunction(base, first);
        const JunctionMeasurement baseToSecond = measureJunction(base, second);

        if (baseToFirst.diode && baseToSecond.diode) {
            result.type = ComponentType::NpnTransistor;
            result.base = base;
            result.transistorPin1 = first;
            result.transistorPin2 = second;
            result.forwardVoltageMv = (baseToFirst.forwardMv + baseToSecond.forwardMv) / 2;

            return true;
        }

        const JunctionMeasurement firstToBase = measureJunction(first, base);
        const JunctionMeasurement secondToBase = measureJunction(second, base);

        if (firstToBase.diode && secondToBase.diode) {
            result.type = ComponentType::PnpTransistor;
            result.base = base;
            result.transistorPin1 = first;
            result.transistorPin2 = second;
            result.forwardVoltageMv = (firstToBase.forwardMv + secondToBase.forwardMv) /2;

            return true;
        }
    }

    return false;
}

bool ComponentAnalyzer::detectDiode(ComponentResult &result)
{
    constexpr int pairs[][2] = {
        {0, 1},
        {0, 2},
        {1, 2}
    };

    for (const auto &pair : pairs) {
        const int first = pair[0];
        const int second = pair[1];

        const JunctionMeasurement forward = measureJunction(first,second);

        if (forward.diode) {
            result.type = ComponentType::Diode;
            result.anode = first;
            result.cathode = second;
            result.forwardVoltageMv = forward.forwardMv;

            return true;
        }

        const JunctionMeasurement reverse = measureJunction(second, first);

        if (reverse.diode) {
            result.type = ComponentType::Diode;
            result.anode = second;
            result.cathode = first;
            result.forwardVoltageMv = reverse.forwardMv;

            return true;
        }
    }

    return false;
}

float ComponentAnalyzer::calculateResistance(uint32_t differenceMv, float referenceResistance) const
{
    if (differenceMv >= SUPPLY_MV - 10) {
        return 0;
    }

    return (2.0f * referenceResistance * static_cast<float>(differenceMv)) /
        (static_cast<float>(SUPPLY_MV - differenceMv));
}

bool ComponentAnalyzer::detectResistance(ComponentResult &result)
{
    constexpr int pairs[][3] = {
        {0, 1, 2},
        {0, 2, 1},
        {1, 2, 0}
    };

    const auto isOpenPair = [this](int first, int second) {
        const PairMeasurement forward = measurePair(first, second, false);
        const PairMeasurement reverse = measurePair(second, first, false);

        return forward.differenceMv >= RESISTANCE_OPEN_MIN_MV && reverse.differenceMv >= RESISTANCE_OPEN_MIN_MV;
    };

    for (const auto &pair : pairs) {
        const int first = pair[0];
        const int second = pair[1];
        const int third = pair[2];

        const PairMeasurement strongForward = measurePair(first, second, false);
        const PairMeasurement strongReverse = measurePair(second, first, false);
        const uint32_t strongDifference = (strongForward.differenceMv + strongReverse.differenceMv) / 2;

        const uint32_t strongDirectionDifference = strongForward.differenceMv > strongReverse.differenceMv
            ? strongForward.differenceMv - strongReverse.differenceMv
            : strongReverse.differenceMv - strongForward.differenceMv;

        const bool thirdIsolated = isOpenPair(third, first) && isOpenPair(third, second);

        if (!thirdIsolated) {
            continue;
        }

        if (strongForward.differenceMv <= SHORT_MAX_MV && strongReverse.differenceMv <= SHORT_MAX_MV) {
            result.type = ComponentType::Short;
            result.resistanceOhms = 0;

            return true;
        }

        if (strongDirectionDifference <= RESISTANCE_DIRECTION_TOLERANCE_MV &&
            strongDifference >= RESISTANCE_MIN_MV && strongDifference <= RESISTANCE_MAX_MV) {
            const PairMeasurement controlLow = measurePairControlled(first, second, third, false, false);
            const PairMeasurement controlHigh = measurePairControlled(first, second, third, true, false);

            const uint32_t controlDifference = controlLow.differenceMv > controlHigh.differenceMv
                ? controlLow.differenceMv - controlHigh.differenceMv
                : controlHigh.differenceMv - controlLow.differenceMv;

            if (controlDifference <= RESISTANCE_CONTROL_TOLERANCE_MV) {
                result.type = ComponentType::Resistor;
                result.resistanceOhms = calculateResistance(strongDifference, config::COMPONENT_STRONG_RESISTOR);

                return true;
            }
        }

        const PairMeasurement weakForward = measurePair(first, second, true);
        const PairMeasurement weakReverse = measurePair(second, first, true);
        const uint32_t weakDifference = (weakForward.differenceMv + weakReverse.differenceMv) / 2;

        const uint32_t weakDirectionDifference = weakForward.differenceMv > weakReverse.differenceMv
            ? weakForward.differenceMv - weakReverse.differenceMv
            : weakReverse.differenceMv - weakForward.differenceMv;

        if (weakDirectionDifference <= RESISTANCE_DIRECTION_TOLERANCE_MV &&
            weakDifference >= RESISTANCE_MIN_MV && weakDifference <= RESISTANCE_MAX_MV) {
            const PairMeasurement controlLow = measurePairControlled(first, second, third, false, true);
            const PairMeasurement controlHigh = measurePairControlled(first, second, third, true, true);

            const uint32_t controlDifference = controlLow.differenceMv > controlHigh.differenceMv
                ? controlLow.differenceMv - controlHigh.differenceMv
                : controlHigh.differenceMv - controlLow.differenceMv;

            if (controlDifference <= RESISTANCE_CONTROL_TOLERANCE_MV) {
                result.type = ComponentType::Resistor;
                result.resistanceOhms = calculateResistance(weakDifference, config::COMPONENT_WEAK_RESISTOR);

                return true;
            }
        }
    }

    result.type = ComponentType::Open;

    return true;
}

ComponentResult ComponentAnalyzer::test()
{
    ComponentResult result;

    resetMosfetState();

    Serial.println();
    Serial.println("=== COMPONENT TEST ===");

    if (detectTransistor(result)) {
        releaseAll();

        return result;
    }

    if (detectMosfet(result)) {
        releaseAll();

        return result;
    }

    if (detectDiode(result)) {
        releaseAll();

        return result;
    }

    detectResistance(result);

    releaseAll();

    return result;
}

const char *ComponentAnalyzer::typeName(ComponentType type)
{
    switch (type) {
        case ComponentType::Open:
            return "OPEN";

        case ComponentType::Short:
            return "SHORT";

        case ComponentType::Resistor:
            return "RESISTOR";

        case ComponentType::Diode:
            return "DIODE";

        case ComponentType::NpnTransistor:
            return "NPN";

        case ComponentType::PnpTransistor:
            return "PNP";

        case ComponentType::NChannelMosfet:
            return "N-MOSFET";

        case ComponentType::PChannelMosfet:
            return "P-MOSFET";

        default:
            return "UNKNOWN";
    }
}

const char *ComponentAnalyzer::pinName(
    int index
)
{
    switch (index) {
        case 0:
            return "A";

        case 1:
            return "B";

        case 2:
            return "C";
    }

    return "?";
}

} // namespace scope
