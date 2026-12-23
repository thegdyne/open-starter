#pragma once

#include <Parameters.h>
#include <string_view>

// The default MIDI CC map. The table comes from the capsule's midi-map.json, the only copy, which a
// controller setup tool can also read, so the two cannot drift. midi/MidiMap.cmake turns
// the JSON into MidiMapData.inc at configure time; the checks below stop the build if the
// map and the parameter list disagree.
namespace midimap
{
enum class MapKind
{
    continuous,   // a knob: 0-127 across the whole range
    toggle,       // on/off following the value: 64 and up on, below 64 off
    trigger,      // fires on 64 and up; the release is ignored
    choice        // named positions, read as below
};

enum class MapValues
{
    even,   // 0-127 split evenly between the positions
    pedal   // the pedal's 3-way values 0-1 / 2 / above 2, and a button press steps
};

// What the plugin does with the CC, when that differs from the kind (which is how a
// controller lays the control out).
enum class MapReaction
{
    kind,         // as the kind says
    continuous,   // 0-127 across the full range, for a choice the plugin rounds itself
    momentary     // on only while held: 64 and up on, below 64 off
};

struct Entry
{
    const char* id;
    int cc;        // -1: no default CC, MIDI learn only
    MapKind kind;
    int options;   // positions, for a choice
    MapValues values;
    MapReaction reaction;
};

inline constexpr Entry entries[] = {
#include "MidiMapData.inc"
};

// Plain character loops, not std::string_view: a compiler allows only so many steps for these checks, and a
// capsule with a few hundred parameters (Hold Music) runs out with string_view's strlen on every comparison.
constexpr bool sameId (const char* a, const char* b)
{
    while (*a != '\0' && *a == *b)
    {
        ++a;
        ++b;
    }
    return *a == *b;
}

constexpr const Entry* find (const char* id)
{
    for (const auto& e : entries)
        if (sameId (id, e.id))
            return &e;
    return nullptr;
}

// The same, for an id held as a string (the plugin's, at run time).
constexpr const Entry* find (std::string_view id)
{
    for (const auto& e : entries)
        if (id == e.id)
            return &e;
    return nullptr;
}

namespace check
{
    constexpr bool fits (const params::FloatParameter* p)
    {
        const auto* e = find (p->id);
        return e != nullptr && e->kind == MapKind::continuous;
    }
    constexpr bool fits (const params::SteppedParameter* p)
    {
        const auto* e = find (p->id);
        return e != nullptr && e->kind == MapKind::choice && e->options == p->count;
    }
    constexpr bool fits (const params::BoolParameter* p)
    {
        const auto* e = find (p->id);
        return e != nullptr && (e->kind == MapKind::toggle || e->kind == MapKind::trigger);
    }
    constexpr bool allFit (const auto& list)
    {
        for (const auto* p : list)
            if (!fits (p))
                return false;
        return true;
    }
    // CCs only: an id listed twice is stopped at configure (midi/MidiMap.cmake), and would leave a parameter
    // without an entry here.
    constexpr bool distinct()
    {
        for (std::size_t i = 0; i < std::size (entries); ++i)
            for (std::size_t j = i + 1; j < std::size (entries); ++j)
                if (entries[i].cc >= 0 && entries[i].cc == entries[j].cc)
                    return false;
        return true;
    }
    constexpr bool inRange()
    {
        for (const auto& e : entries)
            if (e.cc < -1 || e.cc > 127)
                return false;
        return true;
    }
    inline constexpr std::size_t hostParameters = capsule::param::floats.size() + capsule::param::stepped.size() + capsule::param::bools.size();
}

static_assert (check::allFit (capsule::param::floats), "midi-map.json: a knob is missing from the map, or is not continuous");
static_assert (check::allFit (capsule::param::stepped), "midi-map.json: a stepped control is missing, is not a choice, or has the wrong number of options");
static_assert (check::allFit (capsule::param::bools), "midi-map.json: an on/off control is missing from the map, or is not a toggle or trigger");
static_assert (check::distinct(), "midi-map.json: a CC or an id is used twice");
static_assert (check::inRange(), "midi-map.json: a CC is outside 0-127");
// Every parameter has an entry and none repeats, so equal counts mean no entry is left over
// (an id that names no parameter).
static_assert (std::size (entries) == check::hostParameters, "midi-map.json: an entry names no host parameter in this build");
}
