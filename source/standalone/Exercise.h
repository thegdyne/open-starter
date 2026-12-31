#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <cmath>
#include <vector>

// Plays the plugin and turns its knobs, for scripts/weight.sh: an idle plugin weighs next to nothing, and one passed that
// way that was far too heavy in use. Only in the Linux standalone app, and only with PLUGIN_EXERCISE=1 in its environment.
//
// It stands between the app's player and the plugin: a pluck and a note four times a second go in, with the song playing at
// 120 beats a minute, and what comes out is thrown away, so the speakers stay silent. Two knobs at a time go up and down
// for two seconds each, then back to where they were. Switches and buttons are left alone.
class Exercise final : public juce::AudioProcessor, private juce::AudioPlayHead, private juce::Timer
{
public:
    static bool wanted() { return juce::SystemStats::getEnvironmentVariable ("PLUGIN_EXERCISE", {}) == "1"; }

    Exercise (juce::AudioProcessor& toPlay, juce::AudioProcessorPlayer& from)
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo()).withOutput ("Output", juce::AudioChannelSet::stereo())),
          plugin (toPlay), player (from)
    {
        for (auto* p : plugin.getParameters())
            if (const auto* knob = dynamic_cast<juce::AudioParameterFloat*> (p); knob != nullptr && knob->getNormalisableRange().interval <= 0.0f)
                knobs.push_back (p);
        player.setProcessor (this);
        startTimerHz (30);
    }

    ~Exercise() override
    {
        stopTimer();
        player.setProcessor (nullptr);
        plugin.setPlayHead (nullptr);
        for (auto& hand : hands)
            letGo (hand);
    }

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        rate = sampleRate;
        sound.setSize (std::max ({ 2, plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels() }), blockSize);
        notes.ensureSize (256);
        plugin.setPlayHead (this);
        plugin.setRateAndBufferSizeDetails (sampleRate, blockSize);
        plugin.prepareToPlay (sampleRate, blockSize);
    }
    void releaseResources() override { plugin.releaseResources(); }

    void processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) override
    {
        const auto samples = std::min (out.getNumSamples(), sound.getNumSamples());
        const auto every = static_cast<juce::int64> (rate / 4.0);
        notes.clear();
        sound.clear();
        for (int i = 0; i < samples; ++i)
        {
            const auto at = (place + i) % every;
            const auto step = static_cast<std::size_t> ((place + i) / every % 8);
            const auto note = tune[step];
            if (at == 0)
                notes.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), i);
            if (at == every / 2)
                notes.addEvent (juce::MidiMessage::noteOff (1, note), i);
            const auto seconds = static_cast<double> (at) / rate;
            const auto pluck = std::sin (2.0 * juce::MathConstants<double>::pi * juce::MidiMessage::getMidiNoteInHertz (note) * seconds) + 0.3 * (random.nextDouble() - 0.5);
            const auto level = static_cast<float> (0.3 * std::exp (-6.0 * seconds) * pluck);
            sound.setSample (0, i, level);
            sound.setSample (1, i, 0.8f * level);
        }
        juce::AudioBuffer<float> block (sound.getArrayOfWritePointers(), sound.getNumChannels(), samples);
        plugin.processBlock (block, notes);
        place += samples;
        out.clear();
        midi.clear();
    }

    const juce::String getName() const override { return "Exercise"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    struct Hand
    {
        juce::AudioProcessorParameter* knob = nullptr;
        float was = 0.0f;
        int turns = 0;
    };

    juce::Optional<PositionInfo> getPosition() const override
    {
        const auto seconds = static_cast<double> (place) / rate;
        PositionInfo now;
        now.setIsPlaying (true);
        now.setBpm (120.0);
        now.setTimeInSamples (place);
        now.setTimeInSeconds (seconds);
        now.setPpqPosition (2.0 * seconds);
        now.setPpqPositionOfLastBarStart (4.0 * std::floor (0.5 * seconds));
        now.setTimeSignature (TimeSignature { 4, 4 });
        return now;
    }

    // As a hand on the page does it, with a gesture.
    static void letGo (Hand& hand)
    {
        if (hand.knob == nullptr)
            return;
        hand.knob->setValueNotifyingHost (hand.was);
        hand.knob->endChangeGesture();
        hand.knob = nullptr;
    }

    void timerCallback() override
    {
        if (knobs.empty())
            return;
        for (std::size_t k = 0; k < hands.size(); ++k)
        {
            auto& hand = hands[k];
            if (hand.knob != nullptr && ++hand.turns >= 60)
                letGo (hand);
            if (hand.knob == nullptr)
            {
                auto* next = knobs[nextKnob++ % knobs.size()];
                if (next == hands[1 - k].knob)
                    continue;
                hand = { next, next->getValue(), 0 };
                next->beginChangeGesture();
            }
            const auto swing = 0.25f * std::sin (6.2831853f * static_cast<float> (hand.turns) / 60.0f);
            hand.knob->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, hand.was + swing));
        }
    }

    static constexpr std::array<int, 8> tune { 48, 55, 60, 63, 67, 63, 60, 55 };

    juce::AudioProcessor& plugin;
    juce::AudioProcessorPlayer& player;
    juce::AudioBuffer<float> sound;
    juce::MidiBuffer notes;
    juce::Random random { 1 };
    double rate = 48000.0;
    juce::int64 place = 0;   // on the sound's thread only
    std::vector<juce::AudioProcessorParameter*> knobs;
    std::array<Hand, 2> hands;
    std::size_t nextKnob = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Exercise)
};
