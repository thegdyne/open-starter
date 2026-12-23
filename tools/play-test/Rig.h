#pragma once

#include "Song.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

// A plugin in a host: plays the song through it, from an audio thread, with the host's own thread left running as a
// DAW's is, and keeps what went in and came out.
namespace playtest
{
struct Problem : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Faults the host puts in itself, on the way out of the plugin, to prove that a test catches them (Main.cpp, --prove).
enum class Fault
{
    none,
    silent,             // nothing comes out
    silentAt96,         // nothing at 96 kHz
    brokenInCycle,      // not a number while the song cycles
    loudAtTop,          // far too loud while the plugin's last control is at the top
    brokenLater,        // not a number after ten seconds
    forgets,            // a project comes back with its first control somewhere else
    movesWhenLoaded,    // a project loaded while it plays comes back with its first control somewhere else
    clicks,             // a jump of 0.01 every 0.37 s, so not on the beat: 28 dB under the tone
};

class Rig
{
public:
    Fault fault = Fault::none;

    // Louder than this and it has run away. A plugin whose controls ask for more says so ("loudest 40 dB", Script.h).
    static inline float loudestDb = 24.0f;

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
        const auto saved = save();
        close();
        open (saved);
        if (fault == Fault::forgets && ! plugin->getParameters().isEmpty())
        {
            auto& p = *plugin->getParameters().getFirst();
            p.setValue (p.getValue() > 0.5f ? 0.1f : 0.9f);
        }
    }

    // What a project would save now.
    juce::MemoryBlock save()
    {
        letHostRun (300);
        juce::MemoryBlock saved;
        plugin->getStateInformation (saved);
        return saved;
    }

    // A project or setting loaded into the plugin as it is, half way through a second of playing at normal speed: what it was
    // doing (recording, playing) is still going on.
    void loadWhilePlaying (const juce::MemoryBlock& saved)
    {
        const auto speed = std::exchange (normalSpeed, true);
        render (static_cast<std::int64_t> (song.rate), [&] {
            plugin->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
            if (fault == Fault::movesWhenLoaded && ! plugin->getParameters().isEmpty())
            {
                auto& p = *plugin->getParameters().getFirst();
                p.setValue (p.getValue() > 0.5f ? 0.1f : 0.9f);
            }
        });
        normalSpeed = speed;
        letHostRun (300);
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

    // `halfway` runs on the host's own thread, as a DAW loads a project, while the audio thread plays on.
    void render (std::int64_t samples, std::function<void()> halfway = {})
    {
        std::atomic<bool> done { false }, half { false };
        std::thread audio ([&] {
            const auto began = std::chrono::steady_clock::now();
            for (std::int64_t at = 0; at < samples;)
            {
                auto n = static_cast<int> (std::min<std::int64_t> (blockSize, samples - at));
                if (uneven)
                    n = std::min (n, 1 + random.nextInt (blockSize));
                block (n);
                at += n;
                half = at >= samples / 2;
                if (normalSpeed)
                    std::this_thread::sleep_until (began + std::chrono::duration_cast<std::chrono::steady_clock::duration> (
                                                               std::chrono::duration<double> (static_cast<double> (at) / song.rate)));
            }
            done = true;
        });
        const auto due = [&] {
            if (halfway && half)
                std::exchange (halfway, nullptr)();
        };
        while (! done)
        {
            letHostRun (2);
            due();
        }
        audio.join();
        due();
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
        if (fault != Fault::none)
            spoil (part);
        for (int i = 0; i < n; ++i)
        {
            const auto l = part.getSample (0, i), r = part.getSample (1, i);
            if (trouble.isEmpty() && ! (std::isfinite (l) && std::isfinite (r)))
                trouble = "the sound broke (not a number)";
            else if (trouble.isEmpty() && std::max (std::abs (l), std::abs (r)) > juce::Decibels::decibelsToGain (loudestDb))
                trouble = "the sound blew up (over +" + juce::String (juce::roundToInt (loudestDb)) + " dB)";
            left.push_back (l);
            right.push_back (r);
            heard.push_back (0.5f * (l + r));
            song.step();
        }
    }

    void spoil (juce::AudioBuffer<float>& part)
    {
        const auto played = static_cast<double> (heard.size()) / song.rate;
        const auto& all = plugin->getParameters();
        if (fault == Fault::silent || (fault == Fault::silentAt96 && song.rate > 90000.0))
            part.clear();
        else if ((fault == Fault::brokenInCycle && song.cycle) || (fault == Fault::brokenLater && played > 10.0))
            part.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
        else if (fault == Fault::loudAtTop && ! all.isEmpty() && all.getLast()->getValue() > 0.999f)
            part.setSample (0, 0, 100.0f);
        else if (fault == Fault::clicks)
            for (int i = 0; i < part.getNumSamples(); ++i)
            {
                const auto since = std::fmod (played + i / song.rate, 0.37);
                const auto click = static_cast<float> (0.01 * std::exp (-since / 0.002));
                part.addSample (0, i, click);
                part.addSample (1, i, click);
            }
    }


    juce::AudioPluginFormat& format;
    juce::PluginDescription description;
    bool normalSpeed;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> buffer;
    juce::Random random { 1 };
};
}
