#pragma once

#include <Arduino.h>

namespace scope {

enum class ComponentType : uint8_t
{
    Unknown = 0,
    Open,
    Short,
    Resistor,
    Diode,
    NpnTransistor,
    PnpTransistor,
    NChannelMosfet,
    PChannelMosfet
};

struct ComponentResult
{
    ComponentType type = ComponentType::Unknown;

    float resistanceOhms = 0;

    uint32_t forwardVoltageMv = 0;

    int anode = -1;
    int cathode = -1;

    int base = -1;

    int transistorPin1 = -1;
    int transistorPin2 = -1;

    int gate = -1;
    int drain = -1;
    int source = -1;

    uint32_t channelOnMv = 0;
    bool mosfetPinoutAmbiguous = false;
};

class ComponentAnalyzer
{
public:
    void begin();
    ComponentResult test();
    static const char *typeName(ComponentType type);
    static const char *pinName(int index);

private:
    struct TestPins
    {
        int sense;
        int strong;
        int weak;
    };

    struct PairMeasurement
    {
        uint32_t highMv = 0;
        uint32_t lowMv = 0;
        uint32_t differenceMv = 0;
    };

    struct JunctionMeasurement
    {
        bool diode = false;
        uint32_t forwardMv = 0;
        uint32_t reverseMv = 0;
    };

    static constexpr int PIN_COUNT = 3;

    TestPins pins[PIN_COUNT] = {};

    void releasePin(int index);
    void releaseAll();
    void resetMosfetState();
    void driveStrong(int index, bool high);
    void driveWeak(int index, bool high);
    uint32_t readMillivolts(int index);

    PairMeasurement measurePair(int highPin, int lowPin, bool weak);
    PairMeasurement measurePairControlled(int highPin, int lowPin, int controlPin, bool controlHigh, bool weak);
    JunctionMeasurement measureJunction(int fromPin, int toPin);

    bool detectTransistor(ComponentResult &result);
    bool detectDiode(ComponentResult &result);
    bool detectResistance(ComponentResult &result);
    float calculateResistance(uint32_t differenceMv, float referenceResistance) const;
    uint32_t measureMosfetChannel(int gate, int drain, int source, bool pChannel, bool gateOn);
    bool detectMosfet(ComponentResult &result);
    bool detectMosfetFallback(ComponentResult &result);
    JunctionMeasurement measureMosfetBodyDiode(int gate, int drain, int source, bool pChannel);
    bool isMosfetGateIsolated(int gate, int first, int second);
    struct MosfetGateSourceProbe
    {
        uint32_t candidateMv = 0;
        uint32_t drainMv = 0;
        uint32_t otherMv = 0;
        uint32_t differenceMv = 0;
    };

    MosfetGateSourceProbe measureMosfetGateSourceProbe(
        int candidate,
        int drain,
        int other,
        bool pChannel
    );

    bool resolveMosfetGateSource(
        int first,
        int second,
        int drain,
        bool pChannel,
        int &gate,
        int &source
    );
};

} // namespace scope
