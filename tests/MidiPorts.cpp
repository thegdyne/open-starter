#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>
#include <engine/MidiPorts.h>
#include <vector>

namespace
{
using Bytes = std::vector<std::uint8_t>;
struct Event
{
    int at = 0;
    Bytes bytes;
    bool operator== (const Event&) const = default;
};

Bytes longSysex()
{
    Bytes bytes { 0xf0, 0x7d };
    for (int i = 0; i < 1500; ++i)
        bytes.push_back (static_cast<std::uint8_t> (i & 0x7f));
    bytes.push_back (0xf7);
    return bytes;
}

struct Player
{
    std::vector<Event> plays;
    std::vector<std::pair<int, int>> notes;
    std::vector<Bytes> heard;
    template <typename Out>
    void sendMidi (Out&& out) const
    {
        for (const auto& e : plays)
            out (e.at, e.bytes.data(), static_cast<int> (e.bytes.size()));
    }
    void noteIn (int note, int velocity) { notes.emplace_back (note, velocity); }
    void sysexIn (std::span<const std::uint8_t> message) { heard.emplace_back (message.begin(), message.end()); }
};
struct Quiet
{
};

std::vector<Event> inside (const juce::MidiBuffer& midi)
{
    std::vector<Event> list;
    for (const auto meta : midi)
        list.push_back ({ meta.samplePosition, Bytes (meta.data, meta.data + meta.numBytes) });
    return list;
}

// A CLAP host: it copies each event before try_push returns, as hosts must.
struct Host
{
    std::vector<Event> got;
    std::vector<int> types;
    clap_output_events events { this, [] (const clap_output_events* list, const clap_event_header_t* e) {
                                   auto& host = *static_cast<Host*> (list->ctx);
                                   host.types.push_back (e->type);
                                   if (e->type == CLAP_EVENT_MIDI_SYSEX)
                                   {
                                       const auto& s = *reinterpret_cast<const clap_event_midi_sysex*> (e);
                                       host.got.push_back ({ static_cast<int> (e->time), Bytes (s.buffer, s.buffer + s.size) });
                                   }
                                   else
                                   {
                                       const auto& m = *reinterpret_cast<const clap_event_midi*> (e);
                                       host.got.push_back ({ static_cast<int> (e->time), Bytes (m.data, m.data + 3) });
                                   }
                                   return true;
                               } };
};
}

TEST_CASE ("MIDI out: what a capsule plays replaces what came in, SysEx and all", "[midi][ports]")
{
    Player player;
    player.plays = { { 0, { 0xc9, 85 } }, { 3, longSysex() }, { 3, { 0xb9, 24, 90 } }, { 500, { 0x99, 36, 100 } } };
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 5);
    engine::midi::passOut (player, midi, 128, false);
    auto wanted = player.plays;
    wanted.back().at = 127;   // kept inside the block
    CHECK (inside (midi) == wanted);

    engine::midi::passOut (player, midi, 128, true);
    CHECK (midi.isEmpty());   // bypassed
}

TEST_CASE ("MIDI out: a message that isn't whole is left out", "[midi][ports]")
{
    Player player;
    player.plays = { { 0, { 0xf0, 1, 2 } }, { 0, { 36, 100 } }, { 0, { 0x90, 36, 100, 1 } }, { 0, {} }, { 1, { 0x90, 36, 100 } } };
    juce::MidiBuffer midi;
    engine::midi::passOut (player, midi, 128, false);
    CHECK (inside (midi) == std::vector<Event> { { 1, { 0x90, 36, 100 } } });
}

TEST_CASE ("MIDI out: a CLAP host gets SysEx whole, in its place among the rest", "[midi][ports]")
{
    juce::MidiBuffer midi;
    const auto set = longSysex();
    const Bytes knob { 0xb9, 24, 90 }, program { 0xc9, 85 }, note { 0x99, 36, 100 };
    midi.addEvent (program.data(), 2, 0);
    midi.addEvent (set.data(), static_cast<int> (set.size()), 4);
    midi.addEvent (knob.data(), 3, 4);
    midi.addEvent (note.data(), 3, 9);
    Host host;
    engine::midi::pushToClap (&host.events, midi, 64);
    CHECK (host.types == std::vector<int> { CLAP_EVENT_MIDI, CLAP_EVENT_MIDI_SYSEX, CLAP_EVENT_MIDI, CLAP_EVENT_MIDI });
    CHECK (host.got == std::vector<Event> { { 64, { 0xc9, 85, 0 } }, { 68, set }, { 68, knob }, { 73, note } });
}

TEST_CASE ("MIDI in: notes and whole SysEx messages reach a capsule that wants them", "[midi][ports]")
{
    Player player;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (3, 60, static_cast<juce::uint8> (90)), 0);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 20, 64), 1);
    const auto set = longSysex();
    midi.addEvent (set.data(), static_cast<int> (set.size()), 2);
    midi.addEvent (juce::MidiMessage::noteOff (3, 60), 3);
    engine::midi::passIn (player, midi);
    CHECK (player.notes == std::vector<std::pair<int, int>> { { 60, 90 }, { 60, 0 } });
    CHECK (player.heard == std::vector<Bytes> { set });
}

TEST_CASE ("MIDI: a capsule with none of it changes nothing", "[midi][ports]")
{
    Quiet quiet;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 5);
    const auto before = inside (midi);
    engine::midi::passIn (quiet, midi);
    engine::midi::passOut (quiet, midi, 128, true);
    CHECK (inside (midi) == before);

    PluginProcessor processor;
    CHECK (processor.supportsOutboundEvents() == engine::midi::Sends<capsule::Capsule>);
    CHECK (processor.producesMidi() == engine::midi::Sends<capsule::Capsule>);
}

namespace
{
struct ByChannel
{
    std::vector<std::array<int, 3>> notes;
    void noteIn (int channel, int note, int velocity) { notes.push_back ({ channel, note, velocity }); }
};
}

TEST_CASE ("A capsule that takes three numbers is told each note's channel", "[midi]")
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (16, 97, static_cast<juce::uint8> (2)), 0);
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 3);
    ByChannel c;
    engine::midi::passIn (c, midi);
    REQUIRE (c.notes.size() == 2);
    CHECK (c.notes[0] == std::array { 16, 97, 2 });
    CHECK (c.notes[1] == std::array { 1, 60, 0 });
}
