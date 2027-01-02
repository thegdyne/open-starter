#pragma once

#include <algorithm>
#include <clap/events.h>
#include <cstdint>
#include <cstring>
#include <juce_audio_basics/juce_audio_basics.h>
#include <span>

// MIDI a capsule plays and hears besides the CCs that move its controls. Each hook is optional (the list is in
// PluginProcessor.cpp). Messages are whole and raw: a SysEx message runs from its f0 to its f7, and can be any length.
namespace engine::midi
{
inline constexpr std::uint8_t sysexStart = 0xf0, sysexEnd = 0xf7;

template <typename C>
concept Sends = requires (C& c) { c.sendMidi ([] (int, const std::uint8_t*, int) {}); };
template <typename C>
concept TakesNotes = requires (C& c) { c.noteIn (60, 100); };
template <typename C>
concept TakesNotesByChannel = requires (C& c) { c.noteIn (1, 60, 100); };
template <typename C>
concept TakesSysex = requires (C& c, std::span<const std::uint8_t> message) { c.sysexIn (message); };

// A message a host can be given: a whole SysEx, or one to three bytes that start with a status.
constexpr bool isWhole (const std::uint8_t* bytes, int size) noexcept
{
    if (bytes == nullptr || size < 1 || bytes[0] < 0x80)
        return false;
    return bytes[0] == sysexStart ? size > 2 && bytes[size - 1] == sysexEnd : size <= 3;
}

// What came in, before the capsule's process.
template <typename C>
void passIn (C& c, const juce::MidiBuffer& midi) noexcept
{
    if constexpr (TakesNotes<C> || TakesNotesByChannel<C> || TakesSysex<C>)
    {
        // Raw bytes, so nothing is built or allocated.
        for (const auto meta : midi)
        {
            const auto status = meta.data[0] & 0xf0;
            if constexpr (TakesNotes<C>)
                if (meta.numBytes >= 3 && (status == 0x90 || status == 0x80))
                    c.noteIn (meta.data[1] & 0x7f, status == 0x90 ? meta.data[2] & 0x7f : 0);
            if constexpr (TakesNotesByChannel<C>)
                if (meta.numBytes >= 3 && (status == 0x90 || status == 0x80))
                    c.noteIn ((meta.data[0] & 0x0f) + 1, meta.data[1] & 0x7f, status == 0x90 ? meta.data[2] & 0x7f : 0);
            if constexpr (TakesSysex<C>)
                if (meta.data[0] == sysexStart && isWhole (meta.data, meta.numBytes))
                    c.sysexIn (std::span<const std::uint8_t> (meta.data, static_cast<std::size_t> (meta.numBytes)));
        }
    }
    else
        juce::ignoreUnused (c, midi);
}

// What the capsule plays, after its process. The buffer is then what the host gets back: only what the capsule sends,
// without what came in, and nothing from one that is bypassed. A message that isn't whole is left out.
template <typename C>
void passOut (C& c, juce::MidiBuffer& midi, int samples, bool bypassed) noexcept
{
    if constexpr (Sends<C>)
    {
        midi.clear();
        midi.ensureSize (8192);   // room for a whole set-up by SysEx. Once there, it asks for no more memory
        if (! bypassed)
            c.sendMidi ([&] (int at, const std::uint8_t* bytes, int size) {
                if (isWhole (bytes, size))
                    midi.addEvent (bytes, size, std::clamp (at, 0, std::max (0, samples - 1)));
            });
    }
    else
        juce::ignoreUnused (c, midi, samples, bypassed);
}

// A CLAP host's own events. clap-juce-extensions sends only messages of two or three bytes and drops SysEx without a
// word, so a plugin that sends MIDI hands over its events itself. VST3 and AU go through JUCE.
inline void pushToClap (const clap_output_events* out, const juce::MidiBuffer& midi, int offset) noexcept
{
    if (out == nullptr)
        return;
    const auto header = [&] (auto& event, std::uint16_t type, int at) {
        event.header.size = sizeof (event);
        event.header.time = static_cast<std::uint32_t> (at + offset);
        event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        event.header.type = type;
        event.header.flags = 0;
        event.port_index = 0;
    };
    for (const auto meta : midi)
    {
        if (! isWhole (meta.data, meta.numBytes))
            continue;
        if (meta.data[0] == sysexStart)
        {
            clap_event_midi_sysex event {};
            header (event, CLAP_EVENT_MIDI_SYSEX, meta.samplePosition);
            event.buffer = meta.data;   // the host copies it before try_push returns
            event.size = static_cast<std::uint32_t> (meta.numBytes);
            out->try_push (out, &event.header);
        }
        else
        {
            clap_event_midi event {};
            header (event, CLAP_EVENT_MIDI, meta.samplePosition);
            std::memcpy (event.data, meta.data, static_cast<std::size_t> (meta.numBytes));
            out->try_push (out, &event.header);
        }
    }
}
}
