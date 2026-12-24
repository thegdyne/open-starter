// The default CC map (the capsule's midi-map.json, docs/SPEC.md "MIDI control"): one entry per host
// parameter, no CC twice, every channel, and learned mappings overriding the default until
// forgotten. How each kind of control reacts is tested on the engine in MidiLearn.cpp.

#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <params/MidiMap.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <set>

namespace
{
using test::knobId;

struct Cc
{
    int channel;   // 1..16
    int controller;
    int value;
};

juce::RangedAudioParameter& parameter (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw std::logic_error ("unreachable");
}

float value (PluginProcessor& processor, const char* id) { return parameter (processor, id).getValue(); }

void send (PluginProcessor& processor, const std::vector<Cc>& ccs)
{
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    int position = 0;
    for (const auto& cc : ccs)
        midi.addEvent (juce::MidiMessage::controllerEvent (cc.channel, cc.controller, cc.value), std::min (position++, 63));
    processor.processBlock (audio, midi);
    processor.applyMidi();
}

int ccOf (const char* id)
{
    const auto* entry = midimap::find (id);
    REQUIRE (entry != nullptr);
    return entry->cc;
}

struct Fixture
{
    Fixture() { test::knob(); processor.prepareToPlay (48000.0, 64); }
    PluginProcessor processor;
    const std::array<int, 8> cc = test::freeCcs();   // CCs to learn
};

// The capsule's map, as CMakeLists.txt built it (CAPSULE_MIDI_MAP). juce::File, not
// std::filesystem: Apple marks std::filesystem unavailable below macOS 10.15.
const auto mapFile = juce::File (CAPSULE_MIDI_MAP);
}

TEST_CASE ("MIDI map: every host parameter has exactly one entry, and every entry is a host parameter", "[midi][midimap]")
{
    Fixture f;
    std::set<std::string> host;
    for (auto* p : f.processor.getParameters())
    {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        REQUIRE (ranged != nullptr);
        host.insert (ranged->getParameterID().toStdString());
    }
    std::multiset<std::string> mapped;
    for (const auto& e : midimap::entries)
        mapped.insert (e.id);
    for (const auto& id : host)
    {
        INFO (id);
        CHECK (mapped.count (id) == 1);
    }
    for (const auto& id : mapped)
    {
        INFO (id);
        CHECK (host.contains (id));
    }

    // The table the plugin was built with is the file in the repo: same entries, same CCs.
    const auto json = juce::JSON::parse (mapFile);
    const auto* list = json["parameters"].getArray();
    REQUIRE (list != nullptr);
    for (const auto& entry : *list)
    {
        const auto id = entry["id"].toString().toStdString();
        INFO (id);
        CHECK (host.contains (id));
        CHECK ((entry["cc"].isVoid() ? -1 : static_cast<int> (entry["cc"])) == ccOf (id.c_str()));
    }
    CHECK (list->size() == static_cast<int> (std::size (midimap::entries)));
}

TEST_CASE ("MIDI map: no CC is used twice, and every CC is 0-127", "[midi][midimap]")
{
    std::set<int> seen;
    for (const auto& e : midimap::entries)
    {
        if (e.cc == -1)
            continue;   // no default CC: MIDI learn only
        INFO (e.id << " CC " << e.cc);
        CHECK (e.cc >= 0);
        CHECK (e.cc <= 127);
        CHECK (seen.insert (e.cc).second);
    }
}

TEST_CASE ("MIDI map: continuous controls follow 0-127 across the range", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = test::knobCc();
    for (const auto v : { 0, 64, 127, 1 })
    {
        send (p, { { 1, cc, v } });
        CAPTURE (v);
        // Within a fiftieth of a step: near the bottom of a steeply curved knob, a float can't hold its value any closer.
        CHECK (value (p, knobId) == Catch::Approx (static_cast<float> (v) / 127.0f).margin (0.02 / 127.0));
    }
}

TEST_CASE ("MIDI map: a CC on any channel reaches the mapped parameter", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = test::knobCc();
    send (p, { { 16, cc, 127 } });
    CHECK (value (p, knobId) == Catch::Approx (1.0f));
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, knobId) == Catch::Approx (0.0f));
    send (p, { { 9, cc, 64 } });
    CHECK (value (p, knobId) == Catch::Approx (64.0f / 127.0f));
}

TEST_CASE ("MIDI map: a learned mapping overrides the default, and forgetting brings it back", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = test::knobCc();
    CHECK (p.midiState()["defaults"][knobId].toString() == "CC " + juce::String (cc));

    p.midiLearn (knobId);
    send (p, { { 1, f.cc[0], 10 } });
    CHECK (p.midiState()["defaults"][knobId].isVoid());
    send (p, { { 1, f.cc[0], 0 } });
    send (p, { { 1, cc, 127 } });   // the default no longer moves it
    CHECK (value (p, knobId) == Catch::Approx (0.0f));

    p.midiForget (knobId);
    send (p, { { 1, cc, 127 } });
    CHECK (value (p, knobId) == Catch::Approx (1.0f));

    p.midiLearn (knobId);
    send (p, { { 1, f.cc[0], 10 } });
    p.midiForgetAll();   // "clear all" restores every default
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, knobId) == Catch::Approx (0.0f));
    CHECK (p.midiState()["defaults"][knobId].toString() == "CC " + juce::String (cc));
}

TEST_CASE ("MIDI map: Note messages are not part of the map", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto before = value (p, knobId);
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, test::knobCc(), static_cast<juce::uint8> (127)), 0);
    p.processBlock (audio, midi);
    p.applyMidi();
    CHECK (value (p, knobId) == Catch::Approx (before));
}
