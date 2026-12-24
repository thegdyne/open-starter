#pragma once

#include <array>

// The parameter table types. A capsule declares its parameters with them, once, in lists
// (capsules/<name>/Parameters.h), and the processor, the editor, the MIDI map checks
// (MidiMap.h) and the state validation all read those lists. To add a parameter: declare
// it, add it to its list, and give it an entry in the capsule's midi-map.json.
namespace params
{
struct FloatParameter
{
    const char* id;
    const char* name;
    float minimum;
    float maximum;
    float defaultValue;
    float skew;
    const char* unit;
    int versionHint;
};

// A knob with named positions. Up to 24 labels; count says how many are used.
struct SteppedParameter
{
    const char* id;
    const char* name;
    std::array<const char*, 24> labels;
    int count;
    int defaultIndex;
    int versionHint;
};

struct BoolParameter
{
    const char* id;
    const char* name;
    bool defaultValue;
    int versionHint;
};
}
