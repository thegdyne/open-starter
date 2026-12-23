#pragma once

#include <Capsule.h>
#include "engine/DirectMidi.h"
#include "engine/DryDelay.h"
#include "engine/MidiLearn.h"
#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor : public juce::AudioProcessor,
                        private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) noexcept override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // MIDI learn (engine/MidiLearn.h). Message thread. Controls are named by parameter ID.
    void midiLearn (const juce::String& id);
    void midiCancelLearn();
    void midiForget (const juce::String& id);
    void midiForgetAll();
    // { learning: id or "", mappings: { id: [ "CC 21", "CC 7 ch 2" ] }, defaults: { id: "CC 14" } } for
    // the UI; defaults lists the default map's CC for controls with nothing learned.
    juce::var midiState() const;
    // Typed values (params/TypedValue.h). Message thread. The readout a control shows now
    // ("340 ms", "+6.0 dB", a step's name; the capsule's own text where it describes the
    // control), empty for an on/off control...
    juce::String describeParameter (const juce::String& id) const;
    // ...and the position (0..1) for a value typed in those terms: -1 if the text matches
    // nothing, void if the control has no readout.
    juce::var positionForText (const juce::String& id, const juce::String& text) const;
    // What the capsule shows on its page besides its controls (its live()): meters, a waveform,
    // playheads. Named lists of numbers. Message thread; the editor asks at the frame rate.
    using LiveValues = std::vector<std::pair<juce::String, std::vector<float>>>;
    LiveValues liveValues();
    // False for a control the capsule lists in notSaved: a project neither saves nor loads it.
    static bool isSaved (const juce::String& id);
    // Installs a mapping MIDI learn has caught. Message thread, on a 10 ms timer; public so
    // tests can call it without a message loop. (CCs themselves move controls on the audio
    // thread, in processBlock.)
    void applyMidi();

private:
    void timerCallback() override
    {
        applyMidi();
        checkDirect();
    }
    // Insert Check: opens or closes the controllers as its LISTEN control says, and writes the log. Message thread.
    void checkDirect();
    void receiveMidi (const juce::MidiBuffer& midi) noexcept;
    void receiveCc (int channel, int controller, int number) noexcept;
    // Keeps the input for bypass, as late as the capsule is; with `hear`, puts it in the buffer.
    void delayDry (juce::AudioBuffer<float>& buffer, bool hear) noexcept;
    int parameterIndex (const juce::String& id) const;

    // The readout of control `id` with values from `get` (as getter()).
    template <typename Get>
    std::string describe (std::string_view id, Get&& get) const;

    // Current value of a capsule parameter, read lock-free on any thread.
    float value (const void* parameter) const noexcept;
    auto getter() const noexcept
    {
        return [this] (const auto& parameter) { return value (&parameter); };
    }

    juce::AudioProcessorValueTreeState parameters;
    // (parameter table entry, its atomic value), built once in the constructor.
    std::vector<std::pair<const void*, const std::atomic<float>*>> values;
    // For each parameter, the ones a CC for it may move instead, by the selector's position (a
    // capsule's midiShared); empty for most.
    std::vector<std::vector<int>> sharedTargets;
    const void* sharedSelector = nullptr;
    capsule::Capsule dsp;
    engine::DryDelay dry;
    engine::MidiLearn learn;
    engine::DirectMidi direct;
    int checks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
