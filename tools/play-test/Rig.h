#pragma once

#include "Song.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

// A plugin in a host: plays the song through it, from an audio thread, with the host's own thread left running as a
// DAW's is, and keeps what went in and came out.
namespace playtest
{
struct Problem : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

class Rig
{
public:
    Rig (juce::AudioPluginFormat& f, const juce::PluginDescription& d, bool atNormalSpeed) : format (f), description (d), normalSpeed (atNormalSpeed)
    {
        open ({});
    }
    ~Rig() { close(); }

    Song song;
    Input input;
    std::vector<float> in, left, right, heard;   // heard: both sides together
    std::vector<double> beats;                   // where the song was at each sample
    juce::String trouble;                        // the first thing no test should see
    int blockSize = 512;
    bool uneven = false;                         // blocks of any size up to blockSize

    juce::AudioPluginInstance& get() noexcept { return *plugin; }
    int latency() const noexcept { return plugin->getLatencySamples(); }

    // Another sample rate or largest block, as when they are changed in a DAW's settings.
    void prepare (double rate, int largestBlock)
    {
        plugin->releaseResources();
        song.rate = rate;
        blockSize = largestBlock;
        start();
    }

    // Closed and opened again with what the project saved.
    void reopen()
    {
        letHostRun (300);
        juce::MemoryBlock saved;
        plugin->getStateInformation (saved);
        close();
        open (saved);
    }

    // Lets the plugin's window thread catch up: values the plugin changed itself reach the host here.
    static void letHostRun (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    void play (double seconds) { render (static_cast<std::int64_t> (std::llround (seconds * song.rate))); }
    void playOldPlace (double beat)
    {
        song.playing = true;
        song.oldPlace = beat;
        render (blockSize);
        song.oldPlace.reset();
    }

    juce::AudioProcessorParameter& control (const juce::String& name) const
    {
        for (auto* p : plugin->getParameters())
            if (p->getName (256).equalsIgnoreCase (name))
                return *p;
        // Or its id in Parameters.h, which a JUCE plugin gives the host as a number.
        const auto number = juce::String (static_cast<juce::uint32> (name.hashCode()) & 0x7fffffffu);
        for (auto* p : plugin->getParameters())
            if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (p); hosted != nullptr && hosted->getParameterID() == number)
                return *p;
        throw Problem ("the plugin has no control called " + name.toStdString());
    }

    // In the control's own terms, as typed: 0.5, On, Hall.
    void set (const juce::String& name, const juce::String& text)
    {
        auto& p = control (name);
        const auto on = text.equalsIgnoreCase ("on"), off = text.equalsIgnoreCase ("off");
        p.setValue (on ? 1.0f : off ? 0.0f : juce::jlimit (0.0f, 1.0f, p.getValueForText (text)));
    }

private:
    void open (const juce::MemoryBlock& saved)
    {
        juce::String error;
        plugin = format.createInstanceFromDescription (description, song.rate, blockSize, error);
        if (plugin == nullptr)
            throw Problem ("it doesn't open: " + error.toStdString());
        plugin->setPlayHead (&song);
        plugin->enableAllBuses();
        if (! saved.isEmpty())
            plugin->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        start();
        letHostRun (100);
    }

    void close()
    {
        if (plugin == nullptr)
            return;
        plugin->releaseResources();
        plugin->setPlayHead (nullptr);
        plugin.reset();
    }

    void start()
    {
        plugin->setRateAndBufferSizeDetails (song.rate, blockSize);
        plugin->prepareToPlay (song.rate, blockSize);
        buffer.setSize (std::max ({ 2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels() }), blockSize);
    }

    void render (std::int64_t samples)
    {
        std::atomic<bool> done { false };
        std::thread audio ([&] {
            const auto began = std::chrono::steady_clock::now();
            for (std::int64_t at = 0; at < samples;)
            {
                auto n = static_cast<int> (std::min<std::int64_t> (blockSize, samples - at));
                if (uneven)
                    n = std::min (n, 1 + random.nextInt (blockSize));
                block (n);
                at += n;
                if (normalSpeed)
                    std::this_thread::sleep_until (began + std::chrono::duration_cast<std::chrono::steady_clock::duration> (
                                                               std::chrono::duration<double> (static_cast<double> (at) / song.rate)));
            }
            done = true;
        });
        while (! done)
            letHostRun (2);
        audio.join();
    }

    void block (int n)
    {
        buffer.clear();
        // The plugin asks where the song is while it plays the block: that is its first sample, so the song moves after.
        auto ahead = song;
        for (int i = 0; i < n; ++i)
        {
            const auto x = input.next (ahead);
            buffer.setSample (0, i, x);
            buffer.setSample (1, i, x);
            in.push_back (x);
            beats.push_back (ahead.oldPlace ? -1.0 : ahead.beat);
            ahead.step();
        }
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
        plugin->processBlock (part, midi);
        for (int i = 0; i < n; ++i)
        {
            const auto l = part.getSample (0, i), r = part.getSample (1, i);
            if (trouble.isEmpty() && ! (std::isfinite (l) && std::isfinite (r)))
                trouble = "the sound broke (not a number)";
            else if (trouble.isEmpty() && std::max (std::abs (l), std::abs (r)) > tooLoud)
                trouble = "the sound blew up (over +24 dB)";
            left.push_back (l);
            right.push_back (r);
            heard.push_back (0.5f * (l + r));
            song.step();
        }
    }

    static constexpr float tooLoud = 15.85f;   // +24 dB

    juce::AudioPluginFormat& format;
    juce::PluginDescription description;
    bool normalSpeed;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> buffer;
    juce::Random random { 1 };
};
}
