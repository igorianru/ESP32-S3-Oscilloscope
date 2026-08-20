#include "ComponentAnalyzer.h"

#include <Arduino.h>

#include "../../config/ScopeConfig.h"

namespace scope {

namespace {

constexpr uint32_t SUPPLY_MV = 3300;

constexpr uint32_t DIODE_MIN_MV = 250;
constexpr uint32_t DIODE_MAX_MV = 1200;
constexpr uint32_t DIODE_REVERSE_MIN_MV = 2200;

constexpr uint32_t SHORT_MAX_MV = 80;

constexpr uint32_t RESISTANCE_MIN_MV = 100;
constexpr uint32_t RESISTANCE_MAX_MV = 2850;

constexpr int ADC_AVERAGE_COUNT = 8;

constexpr uint32_t MOSFET_OFF_MIN_MV = 1800;
constexpr uint32_t MOSFET_ON_MAX_MV = 900;
constexpr uint32_t MOSFET_MIN_CHANGE_MV = 700;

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
    pinMode(pins[index].strong, INPUT);
    pinMode(pins[index].weak, INPUT);
}

void ComponentAnalyzer::releaseAll()
{
    for (int index = 0; index < PIN_COUNT; index++) {
        releasePin(index);
    }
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

uint32_t ComponentAnalyzer::measureMosfetChannel(int gate, int drain, int source, bool pChannel, bool gateOn)
{
    releaseAll();

    if (pChannel) {
        driveStrong(source, true);
        driveStrong(drain, false);
        driveStrong(gate, gateOn ? false : true);
    }
    else {
        driveStrong(source, false);
        driveStrong(drain, true);
        driveStrong(gate, gateOn ? true : false);
    }

    delayMicroseconds(5000);

    const uint32_t drainMv = readMillivolts(drain);
    const uint32_t sourceMv = readMillivolts(source);

    releaseAll();

    return drainMv > sourceMv ? drainMv - sourceMv : sourceMv - drainMv;
}

uint32_t ComponentAnalyzer::measureMosfetBodyDiode(int gate, int drain, int source, bool pChannel)
{
    releaseAll();

    if (pChannel) {
        // P-MOSFET: body diode D -> S, Gate держим на уровне Source.
        driveStrong(drain, true);
        driveStrong(source, false);
        driveStrong(gate, false);
    }
    else {
        // N-MOSFET: body diode S -> D, Gate держим на уровне Source.
        driveStrong(source, true);
        driveStrong(drain, false);
        driveStrong(gate, true);
    }

    delayMicroseconds(5000);

    const uint32_t drainMv = readMillivolts(drain);
    const uint32_t sourceMv = readMillivolts(source);

    releaseAll();

    return drainMv > sourceMv ? drainMv - sourceMv : sourceMv - drainMv;
}

bool ComponentAnalyzer::detectMosfet(ComponentResult &result)
{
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

            // N-channel
            const uint32_t nOff = measureMosfetChannel(gate, drain, source, false, false);
            const uint32_t nOn = measureMosfetChannel(gate, drain, source, false, true);

            Serial.printf(
                "MOS TEST G=%s D=%s S=%s | N OFF=%lu ON=%lu\n",
                pinName(gate),
                pinName(drain),
                pinName(source),
                nOff,
                nOn
            );

            if (nOff >= 1200 && nOff > nOn + 600) {
                const uint32_t bodyVf = measureMosfetBodyDiode(gate, drain, source, false);

                Serial.printf("N BODY G=%s D=%s S=%s Vf=%lu\n", pinName(gate), pinName(drain), pinName(source), bodyVf);

                if (bodyVf >= DIODE_MIN_MV && bodyVf <= DIODE_MAX_MV) {
                    result.type = ComponentType::NChannelMosfet;
                    result.gate = gate;
                    result.drain = drain;
                    result.source = source;
                    result.channelOnMv = nOn;
                    result.forwardVoltageMv = bodyVf;
                    return true;
                }
            }

            // P-channel
            const uint32_t pOff = measureMosfetChannel(gate, drain, source, true, false);
            const uint32_t pOn = measureMosfetChannel(gate, drain, source, true, true);

            Serial.printf(
                "MOS TEST G=%s D=%s S=%s | P OFF=%lu ON=%lu\n",
                pinName(gate),
                pinName(drain),
                pinName(source),
                pOff,
                pOn
            );

            if (pOff >= 1200 && pOff > pOn + 600) {
                const uint32_t bodyVf = measureMosfetBodyDiode(gate, drain, source, true);

                Serial.printf("P BODY G=%s D=%s S=%s Vf=%lu\n", pinName(gate), pinName(drain), pinName(source), bodyVf);

                if (bodyVf >= DIODE_MIN_MV && bodyVf <= DIODE_MAX_MV) {
                    result.type = ComponentType::PChannelMosfet;
                    result.gate = gate;
                    result.drain = drain;
                    result.source = source;
                    result.channelOnMv = pOn;
                    result.forwardVoltageMv = bodyVf;
                    return true;
                }
            }
        }
    }

    return false;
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
    const PairMeasurement strongForward = measurePair(0, 1, false);
    const PairMeasurement strongReverse = measurePair(1, 0, false);
    const uint32_t strongDifference = (strongForward.differenceMv + strongReverse.differenceMv) / 2;

    if (strongDifference <= SHORT_MAX_MV) {
        result.type = ComponentType::Short;
        result.resistanceOhms = 0;

        return true;
    }

    if (strongDifference >= RESISTANCE_MIN_MV && strongDifference <= RESISTANCE_MAX_MV) {
        result.type =  ComponentType::Resistor;
        result.resistanceOhms = calculateResistance(strongDifference, config::COMPONENT_STRONG_RESISTOR);

        return true;
    }

    const PairMeasurement weakForward = measurePair( 0, 1, true);
    const PairMeasurement weakReverse = measurePair(1, 0, true);

    const uint32_t weakDifference = (weakForward.differenceMv + weakReverse.differenceMv) / 2;

    if (weakDifference >= RESISTANCE_MIN_MV && weakDifference <= RESISTANCE_MAX_MV) {
        result.type = ComponentType::Resistor;
        result.resistanceOhms = calculateResistance(weakDifference, config::COMPONENT_WEAK_RESISTOR);

        return true;
    }

    result.type = ComponentType::Open;

    return true;
}

ComponentResult ComponentAnalyzer::test()
{
    ComponentResult result;

    releaseAll();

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
