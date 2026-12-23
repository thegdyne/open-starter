#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

// Insert Check only: MIDI straight from the controllers, not through the host. An insert (aufx) gets no MIDI from Logic,
// so the plugin opens every MIDI input the computer has, while it is told to listen. CCs are queued for the audio thread.
namespace engine
{
class DirectMidi : private juce::MidiInputCallback
{
public:
    ~DirectMidi() override { inputs.clear(); }

    // Message thread, now and then: opens what is there, closes what has gone. Off closes them all.
    void listen (bool on)
    {
        if (!on)
        {
            inputs.clear();
            opened.clear();
            count.store (0, std::memory_order_relaxed);
            return;
        }
        if (looks++ % 20 != 0 && !inputs.empty())   // looks again every 2 seconds, for one plugged in later
            return;
        juce::Array<juce::MidiDeviceInfo> wanted;
        for (const auto& device : juce::MidiInput::getAvailableDevices())
            if (!device.name.containsIgnoreCase ("Logic"))   // Logic's own virtual ports
                wanted.add (device);
        if (wanted == opened)
            return;
        inputs.clear();
        for (const auto& device : wanted)
            if (auto input = juce::MidiInput::openDevice (device.identifier, this))
            {
                input->start();
                inputs.push_back (std::move (input));
            }
        opened = wanted;
        count.store (static_cast<int> (inputs.size()), std::memory_order_relaxed);
    }

    // Audio thread: every CC since last time, as channel (0 to 15), controller, value.
    template <typename Fn>
    void take (Fn&& fn) noexcept
    {
        const auto end = written.load (std::memory_order_acquire);
        if (end - read > queue.size())   // it wasn't run for a long time: only the newest still matter
            read = end - static_cast<std::uint32_t> (queue.size());
        for (; read != end; ++read)
        {
            const auto packed = queue[read % queue.size()].load (std::memory_order_relaxed);
            fn (static_cast<int> (packed >> 16), static_cast<int> ((packed >> 8) & 0x7f), static_cast<int> (packed & 0x7f));
        }
    }

    // Controllers open, CCs heard, the last CC and its value: counted as they arrive, whether or not the host is running
    // the plugin.
    std::vector<float> state() const
    {
        const auto packed = last.load (std::memory_order_relaxed);
        return { static_cast<float> (count.load (std::memory_order_relaxed)), static_cast<float> (heard.load (std::memory_order_relaxed)),
                 packed == none ? -1.0f : static_cast<float> ((packed >> 8) & 0x7f), packed == none ? -1.0f : static_cast<float> (packed & 0x7f) };
    }

    // Message thread.
    juce::String names() const
    {
        juce::StringArray list;
        for (const auto& input : inputs)
            list.add (input->getName());
        return list.joinIntoString ("; ");
    }

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message) override
    {
        if (!message.isController())
            return;
        const auto packed = (static_cast<std::uint32_t> (message.getChannel() - 1) << 16)
                            | (static_cast<std::uint32_t> (message.getControllerNumber()) << 8)
                            | static_cast<std::uint32_t> (message.getControllerValue());
        const juce::SpinLock::ScopedLockType lock (writing);   // between controllers; the audio thread never waits for it
        const auto at = written.load (std::memory_order_relaxed);
        queue[at % queue.size()].store (packed, std::memory_order_relaxed);
        written.store (at + 1, std::memory_order_release);
        last.store (packed, std::memory_order_relaxed);
        heard.fetch_add (1, std::memory_order_relaxed);
    }

    static constexpr std::uint32_t none = 0xffffffff;
    std::array<std::atomic<std::uint32_t>, 512> queue {};
    std::atomic<std::uint32_t> written { 0 }, last { none };
    std::atomic<int> count { 0 }, heard { 0 };
    std::uint32_t read = 0;
    int looks = 0;
    juce::SpinLock writing;
    juce::Array<juce::MidiDeviceInfo> opened;
    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
};
}
