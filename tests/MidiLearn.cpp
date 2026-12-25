// MIDI learn (docs/SPEC.md "MIDI control"): right-click a control, move a hardware control,
// mapped. One armed at a time, first CC wins, cancel, re-learn replaces, forget and forget
// all, saved with the project, controls jump to the hardware after a load (no pickup), and
// safe under a CC flood and while mappings change.
//
// Run on the capsule's first knob, learning CCs its default map leaves free. The control kinds
// a capsule may not have (toggle, momentary, 3-way switch, choice, trigger, one CC on several
// controls) are tested on the engine (engine/MidiLearn.h) with a stand-in control table.

#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <atomic>
#include <iterator>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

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

void setValue (PluginProcessor& processor, const char* id, float normalised)
{
    parameter (processor, id).setValueNotifyingHost (normalised);
}

// One host block carrying the CCs, then the message thread's look.
void send (PluginProcessor& processor, const std::vector<Cc>& ccs, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    int position = 0;
    for (const auto& cc : ccs)
        midi.addEvent (juce::MidiMessage::controllerEvent (cc.channel, cc.controller, cc.value), std::min (position++, 63));
    if (bypassed)
        processor.processBlockBypassed (audio, midi);
    else
        processor.processBlock (audio, midi);
    processor.applyMidi();
}

juce::var mappingsOf (PluginProcessor& processor, const char* id)
{
    return processor.midiState()["mappings"][id];
}

struct Fixture
{
    Fixture() { test::knob(); processor.prepareToPlay (48000.0, 64); }
    PluginProcessor processor;
    const std::array<int, 8> cc = test::freeCcs();   // CCs to learn
};

// The engine on its own, with one control of each kind and their values 0..1.
struct Engine
{
    Engine (std::initializer_list<engine::MidiControl> controls)
        : learn (std::make_unique<engine::MidiLearn> (std::vector (controls))), values (controls.size(), 0.0f) {}

    // channel 1..16, as people count them
    void cc (int channel, int controller, int v)
    {
        learn->handle (channel - 1, controller, v,
                       [this] (int target) { return values[static_cast<std::size_t> (target)]; },
                       [this] (int target, float value) { values[static_cast<std::size_t> (target)] = value; }, {}, fine,
                       [this] (int) { return finer; });
    }
    void teach (int target, int channel, int controller, int v)
    {
        learn->arm (target);
        cc (channel, controller, v);
        REQUIRE (learn->takeLearned());
    }
    float operator[] (int target) const { return values[static_cast<std::size_t> (target)]; }

    std::unique_ptr<engine::MidiLearn> learn;
    std::vector<float> values;
    bool fine = false;
    float finer = engine::MidiLearn::fineBy;   // what the plugin says for this control
};
}

TEST_CASE ("MIDI learn: arm a control, move a hardware control, mapped", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = f.cc[0];
    p.midiLearn (knobId);
    CHECK (p.midiState()["learning"].toString() == knobId);
    const auto before = value (p, knobId);
    send (p, { { 1, cc, 40 } });
    CHECK (p.midiState()["learning"].toString().isEmpty());
    REQUIRE (mappingsOf (p, knobId).size() == 1);
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (cc));
    CHECK (value (p, knobId) == Catch::Approx (before));   // the teaching move doesn't count

    send (p, { { 1, cc, 127 } });
    CHECK (value (p, knobId) == Catch::Approx (1.0f));
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, knobId) == Catch::Approx (0.0f));
    // Another channel is another control.
    send (p, { { 2, cc, 127 } });
    CHECK (value (p, knobId) == Catch::Approx (0.0f));
}

TEST_CASE ("MIDI learn: first CC wins, cancel, re-learn replaces, forget", "[midi]")
{
    Fixture f;
    auto& p = f.processor;

    p.midiLearn (knobId);
    send (p, { { 3, f.cc[0], 10 }, { 1, f.cc[1], 10 } });
    REQUIRE (mappingsOf (p, knobId).size() == 1);
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (f.cc[0]) + " ch 3");

    p.midiLearn (knobId);
    send (p, { { 1, f.cc[2], 10 } });
    REQUIRE (mappingsOf (p, knobId).size() == 1);
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (f.cc[2]));

    // Cancel disarms: the next CC teaches nothing.
    p.midiLearn (knobId);
    p.midiCancelLearn();
    send (p, { { 1, f.cc[3], 10 } });
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (f.cc[2]));

    p.midiForget (knobId);
    CHECK (mappingsOf (p, knobId).isVoid());
    p.midiLearn (knobId);
    send (p, { { 1, f.cc[4], 10 } });
    CHECK (mappingsOf (p, knobId).size() == 1);
    p.midiForgetAll();
    CHECK (mappingsOf (p, knobId).isVoid());
}

TEST_CASE ("MIDI learn: works while the plugin is bypassed", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn (knobId);
    send (p, { { 1, f.cc[0], 3 } }, true);
    send (p, { { 1, f.cc[0], 127 } }, true);
    CHECK (value (p, knobId) == Catch::Approx (1.0f));
}

TEST_CASE ("MIDI learn: a CC flood keeps the latest value and never blocks", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn (knobId);
    send (p, { { 1, f.cc[0], 1 } });
    std::vector<Cc> flood;
    for (int i = 0; i < 20000; ++i)
    {
        // Not a mode's CC: it could hand the knob's CC to another parameter (Capsule's midiShared).
        const auto steps = std::any_of (std::begin (midimap::entries), std::end (midimap::entries), [&] (const auto& e) { return e.cc == i % 128 && e.kind != midimap::MapKind::continuous; });
        if (!steps)
            flood.push_back ({ 1 + i % 16, i % 128, i % 128 });
    }
    flood.push_back ({ 1, f.cc[0], 99 });
    send (p, flood);
    CHECK (value (p, knobId) == Catch::Approx (99.0f / 127.0f));
}

TEST_CASE ("MIDI learn: changing mappings while CCs arrive is safe", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    std::atomic<bool> running { true };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buffer (2, 64);
        int n = 0;
        while (running.load())
        {
            juce::MidiBuffer midi;
            for (int i = 0; i < 32; ++i, ++n)
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 20 + n % 8, n % 128), i);
            buffer.clear();
            p.processBlock (buffer, midi);
        }
    });
    for (int i = 0; i < 2000; ++i)
    {
        switch (i % 5)
        {
            case 0: p.midiLearn (knobId); break;
            case 1: p.midiForget (knobId); break;
            case 2: p.midiCancelLearn(); break;
            case 3: if (i % 50 == 3) p.midiForgetAll(); break;
            default: break;
        }
        p.applyMidi();
        juce::ignoreUnused (p.midiState());
    }
    running = false;
    audio.join();
    // Every parameter is still in range.
    for (auto* parameter : p.getParameters())
    {
        CHECK (parameter->getValue() >= 0.0f);
        CHECK (parameter->getValue() <= 1.0f);
    }
}

TEST_CASE ("MIDI learn: mappings are saved with the project, and controls jump to the hardware after a load", "[midi][state]")
{
    juce::MemoryBlock state;
    {
        Fixture f;
        auto& p = f.processor;
        p.midiLearn (knobId);
        send (p, { { 4, f.cc[0], 1 } });
        setValue (p, knobId, 0.5f);
        p.getStateInformation (state);
    }

    Fixture f;
    auto& p = f.processor;
    p.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (f.cc[0]) + " ch 4");
    REQUIRE (value (p, knobId) == Catch::Approx (0.5f));

    // No pickup: the knob at 50% jumps to the hardware's 10% at once, and follows it.
    send (p, { { 4, f.cc[0], 13 } });
    CHECK (value (p, knobId) == Catch::Approx (13.0f / 127.0f));
    send (p, { { 4, f.cc[0], 70 } });
    CHECK (value (p, knobId) == Catch::Approx (70.0f / 127.0f));

    // A project saved with no mappings loads with none.
    juce::MemoryBlock empty;
    {
        Fixture clean;
        clean.processor.getStateInformation (empty);
    }
    p.setStateInformation (empty.getData(), static_cast<int> (empty.getSize()));
    CHECK (mappingsOf (p, knobId).isVoid());
}

TEST_CASE ("MIDI learn: bad mapping entries in a saved state are skipped", "[midi][state]")
{
    Fixture f;
    auto& p = f.processor;
    juce::MemoryBlock state;
    p.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    auto* map = xml->getChildByName ("MIDI_MAP");
    REQUIRE (map != nullptr);
    const auto add = [&] (const char* param, int channel, int cc) {
        auto* e = map->createNewChildElement ("MAP");
        e->setAttribute ("param", param);
        e->setAttribute ("channel", channel);
        e->setAttribute ("cc", cc);
    };
    add ("no_such_param", 1, 10);
    add (knobId, 0, 10);
    add (knobId, 17, 10);
    add (knobId, 1, 128);
    add (knobId, 1, f.cc[0]);
    juce::MemoryBlock edited;
    juce::AudioProcessor::copyXmlToBinary (*xml, edited);
    p.setStateInformation (edited.getData(), static_cast<int> (edited.getSize()));
    REQUIRE (mappingsOf (p, knobId).size() == 1);
    CHECK (mappingsOf (p, knobId)[0].toString() == "CC " + juce::String (f.cc[0]));
}

//==============================================================================
// The engine, for the control kinds the plugin does not use yet.

TEST_CASE ("MIDI learn engine: one CC can drive several controls", "[midi][engine]")
{
    Engine e { {}, {} };
    e.teach (0, 1, 30, 1);
    e.teach (1, 1, 30, 1);
    e.cc (1, 30, 127);
    CHECK (e[0] == Catch::Approx (1.0f));
    CHECK (e[1] == Catch::Approx (1.0f));
}

TEST_CASE ("MIDI learn engine: a control can be finer than a twelfth, never coarser", "[midi][engine]")
{
    constexpr auto step = 1.0f / 127.0f;
    Engine e { { engine::MidiTarget::continuous, 0, 30 } };
    e.cc (1, 30, 64);
    e.fine = true;
    e.finer = 100.0f;
    e.cc (1, 30, 74);
    CHECK (e[0] == Catch::Approx (64.0f * step + 10.0f * step / 100.0f));
    e.finer = 2.0f;   // asked for coarser: still a twelfth
    e.cc (1, 30, 86);
    CHECK (e[0] == Catch::Approx (64.0f * step + 10.0f * step / 100.0f + 12.0f * step / 12.0f));
}

TEST_CASE ("MIDI learn engine: fine moves a knob a twelfth as far, and letting go jumps nothing", "[midi][engine]")
{
    constexpr auto step = 1.0f / 127.0f;
    Engine e { { engine::MidiTarget::continuous, 0, 30 } };
    e.cc (1, 30, 64);
    CHECK (e[0] == Catch::Approx (64.0f * step));

    e.fine = true;
    e.cc (1, 30, 76);
    CHECK (e[0] == Catch::Approx (65.0f * step));
    e.cc (1, 30, 70);
    CHECK (e[0] == Catch::Approx (64.5f * step));

    // Let go: on from there at full speed, and in line again at the end.
    e.fine = false;
    e.cc (1, 30, 71);
    CHECK (e[0] == Catch::Approx (65.5f * step));
    e.cc (1, 30, 127);
    CHECK (e[0] == Catch::Approx (1.0f));
    e.cc (1, 30, 100);
    CHECK (e[0] == Catch::Approx (100.0f * step));

    // A knob not heard from yet only says where it is.
    Engine fresh { { engine::MidiTarget::continuous, 0, 30 } };
    fresh.values[0] = 0.5f;
    fresh.fine = true;
    fresh.cc (1, 30, 127);
    CHECK (fresh[0] == Catch::Approx (0.5f));
    fresh.cc (1, 30, 115);
    CHECK (fresh[0] == Catch::Approx (0.5f - step));
}

TEST_CASE ("MIDI learn engine: arming another control disarms the first", "[midi][engine]")
{
    Engine e { {}, {} };
    e.learn->arm (0);
    e.learn->arm (1);
    CHECK (e.learn->armed() == 1);
    e.cc (1, 8, 10);
    REQUIRE (e.learn->takeLearned());
    CHECK_FALSE (e.learn->learned (0));
    CHECK (e.learn->learned (1));
}

TEST_CASE ("MIDI learn engine: on/off controls flip on each press", "[midi][engine]")
{
    Engine e { { engine::MidiTarget::toggle } };
    e.teach (0, 1, 40, 127);
    e.cc (1, 40, 0);   // the teaching press's release
    CHECK (e[0] < 0.5f);

    e.cc (1, 40, 127);
    CHECK (e[0] > 0.5f);
    e.cc (1, 40, 0);   // release: stays on
    CHECK (e[0] > 0.5f);
    e.cc (1, 40, 127);
    e.cc (1, 40, 0);
    CHECK (e[0] < 0.5f);
}

TEST_CASE ("MIDI learn engine: a momentary control follows the button while held", "[midi][engine]")
{
    Engine e { { engine::MidiTarget::momentary } };
    e.teach (0, 1, 41, 127);
    e.cc (1, 41, 0);
    e.cc (1, 41, 127);
    CHECK (e[0] > 0.5f);
    e.cc (1, 41, 0);
    CHECK (e[0] < 0.5f);
}

TEST_CASE ("MIDI learn engine: a trigger fires on 64 and up and ignores the release", "[midi][engine]")
{
    Engine e { { engine::MidiTarget::trigger } };
    e.teach (0, 1, 42, 0);
    e.cc (1, 42, 63);
    CHECK (e[0] == 0.0f);
    e.cc (1, 42, 64);
    CHECK (e[0] == 1.0f);
    e.values[0] = 0.0f;   // the plugin turns it off again once it has acted
    e.cc (1, 42, 0);
    CHECK (e[0] == 0.0f);
}

TEST_CASE ("MIDI learn engine: 3-way switches take 0-1 / 2 / above 2, or step on a button", "[midi][engine]")
{
    Engine e { { engine::MidiTarget::switch3, 3 } };
    e.teach (0, 1, 21, 1);

    for (const auto& [cc, position] : { std::pair { 0, 0.0f }, std::pair { 2, 0.5f }, std::pair { 3, 1.0f }, std::pair { 1, 0.0f }, std::pair { 90, 1.0f } })
    {
        e.cc (1, 21, cc);
        CAPTURE (cc);
        CHECK (e[0] == Catch::Approx (position));
    }

    // A button (127 from 0, then 0) steps to the next position and wraps.
    e.cc (1, 21, 0);
    REQUIRE (e[0] == Catch::Approx (0.0f));
    for (const auto position : { 0.5f, 1.0f, 0.0f, 0.5f })
    {
        e.cc (1, 21, 127);
        CHECK (e[0] == Catch::Approx (position));
        e.cc (1, 21, 0);   // release: stays
        CHECK (e[0] == Catch::Approx (position));
    }
}

TEST_CASE ("MIDI learn engine: a button steps a pedal choice of any size; values split evenly past 3", "[midi][engine]")
{
    for (const auto positions : { 2, 4, 5 })
    {
        CAPTURE (positions);
        Engine e { { engine::MidiTarget::switch3, positions } };
        e.teach (0, 1, 21, 0);
        const auto top = static_cast<float> (positions - 1);

        // A button (0, then 127, then 0) steps through every position and wraps.
        e.cc (1, 21, 0);
        REQUIRE (e[0] == Catch::Approx (0.0f));
        for (int press = 1; press <= positions + 1; ++press)
        {
            e.cc (1, 21, 127);
            CHECK (e[0] == Catch::Approx (static_cast<float> (press % positions) / top));
            e.cc (1, 21, 0);   // release: stays
            CHECK (e[0] == Catch::Approx (static_cast<float> (press % positions) / top));
        }

        // Values split 0-127 evenly, as a plain choice does.
        e.cc (1, 21, 127);
        e.cc (1, 21, 126);
        CHECK (e[0] == Catch::Approx (1.0f));
        e.cc (1, 21, 5);
        CHECK (e[0] == Catch::Approx (0.0f));
    }
}

TEST_CASE ("MIDI learn engine: a choice splits 0-127 evenly between its positions", "[midi][engine]")
{
    Engine e { { engine::MidiTarget::choice, 4 } };
    e.teach (0, 1, 22, 0);
    for (const auto& [cc, position] : { std::pair { 0, 0.0f }, std::pair { 31, 0.0f }, std::pair { 32, 1.0f / 3.0f },
                                        std::pair { 64, 2.0f / 3.0f }, std::pair { 96, 1.0f }, std::pair { 127, 1.0f } })
    {
        e.cc (1, 22, cc);
        CAPTURE (cc);
        CHECK (e[0] == Catch::Approx (position));
    }
}

TEST_CASE ("MIDI learn engine: a learned CC is taken over on its channel; the default still works on others", "[midi][engine]")
{
    // Control 0 has CC 14 in the default map; control 1 learns CC 14 on channel 16.
    Engine e { { engine::MidiTarget::continuous, 0, 14 }, {} };
    e.teach (1, 16, 14, 1);

    e.cc (16, 14, 127);
    CHECK (e[1] == Catch::Approx (1.0f));
    CHECK (e[0] == 0.0f);                    // the default control does not move

    e.cc (1, 14, 127);
    CHECK (e[0] == Catch::Approx (1.0f));    // channel 1 is still its default

    // Clear all gives the default back on channel 16.
    e.learn->forgetAll();
    e.cc (16, 14, 0);
    CHECK (e[0] == Catch::Approx (0.0f));
}

TEST_CASE ("MIDI learn engine: controls past the first 64 learn, share a CC and keep their defaults", "[midi][engine]")
{
    engine::MidiLearn learn ([] {
        std::vector<engine::MidiControl> controls (200);
        controls[150].defaultCc = 70;
        return controls;
    }());
    std::vector<float> values (200, 0.0f);
    const auto cc = [&] (int controller, int v) {
        learn.handle (0, controller, v,
                      [&] (int target) { return values[static_cast<std::size_t> (target)]; },
                      [&] (int target, float value) { values[static_cast<std::size_t> (target)] = value; });
    };
    // The same bit in different words: 1, 65, 129 and 193.
    for (const auto target : { 1, 65, 129, 193 })
        learn.learn (engine::midiSlot (0, 30), target);
    cc (30, 127);
    for (int i = 0; i < 200; ++i)
    {
        INFO (i);
        CHECK (values[static_cast<std::size_t> (i)] == Catch::Approx (i % 64 == 1 ? 1.0f : 0.0f));
    }
    cc (70, 127);
    CHECK (values[150] == Catch::Approx (1.0f));
    learn.learn (engine::midiSlot (0, 31), 150);
    cc (70, 0);   // the default is off while a mapping is learned
    CHECK (values[150] == Catch::Approx (1.0f));
    learn.forget (150);
    cc (70, 0);
    CHECK (values[150] == Catch::Approx (0.0f));
}

TEST_CASE ("The default CCs are heard on the channel chosen, and what is learned on its own", "[midi]")
{
    Fixture f;
    const auto cc = [&] {
        const auto text = f.processor.midiState()["defaults"][knobId].toString();
        return text.isEmpty() ? -1 : text.fromFirstOccurrenceOf ("CC ", false, false).getIntValue();
    }();
    if (cc < 0)
        SKIP ("the knob has no default CC");

    // All of them, until one is chosen.
    CHECK (static_cast<int> (f.processor.midiState()["channel"]) == 0);
    send (f.processor, { { 13, cc, 127 } });
    CHECK (value (f.processor, knobId) > 0.99f);

    f.processor.midiChannel (8);
    send (f.processor, { { 13, cc, 0 } });
    CHECK (value (f.processor, knobId) > 0.99f);
    send (f.processor, { { 8, cc, 0 } });
    CHECK (value (f.processor, knobId) < 0.01f);

    // Learned on channel 3, it answers there.
    f.processor.midiLearn (knobId);
    send (f.processor, { { 3, f.cc[0], 64 } });
    send (f.processor, { { 3, f.cc[0], 127 } });
    CHECK (value (f.processor, knobId) > 0.99f);

    // Saved with the project. One that says nothing about it hears them all.
    juce::MemoryBlock state;
    f.processor.getStateInformation (state);
    PluginProcessor other;
    other.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (static_cast<int> (other.midiState()["channel"]) == 8);
    f.processor.midiChannel (0);
    f.processor.getStateInformation (state);
    other.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (static_cast<int> (other.midiState()["channel"]) == 0);
    f.processor.midiChannel (17);
    CHECK (static_cast<int> (f.processor.midiState()["channel"]) == 0);
}
