#pragma once

#include <Capsule.h>
#include "engine/ControlValues.h"
#include "engine/DebugLog.h"
#include "engine/DryDelay.h"
#include "engine/MidiLearn.h"
#include <clap-juce-extensions/clap-juce-extensions.h>
#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor : public juce::AudioProcessor,
                        public clap_juce_extensions::clap_juce_audio_processor_capabilities,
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
    // As a CLAP, a plugin that sends MIDI hands the host its events itself (engine/MidiPorts.h).
    bool supportsOutboundEvents() override;
    void addOutboundEventsToQueue (const clap_output_events* out, const juce::MidiBuffer& midi, int offset) override;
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
    // The one channel the default CCs are heard on, 1 to 16, or 0 for all of them. Saved with the project.
    void midiChannel (int channel);
    // { learning: id or "", mappings: { id: [ "CC 21", "CC 7 ch 2" ] }, defaults: { id: "CC 14" }, channel: 0 } for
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
    // The page has started, or stopped, taking them: passed on to a capsule that wants to know (its pageOpen()). Message thread.
    void pageOpen (bool open);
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
    }
    void receiveMidi (const juce::MidiBuffer& midi) noexcept;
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
    // Each parameter table entry's atomic value, built once in the constructor.
    engine::ControlValues values;
    // For each parameter, the ones a CC for it may move instead, by the selector's position (a
    // capsule's midiShared); empty for most.
    std::vector<std::vector<int>> sharedTargets;
    const void* sharedSelector = nullptr;
    capsule::Capsule dsp;
    engine::DryDelay dry;
    engine::MidiLearn learn;
#ifdef PLUGIN_DEBUG_LOG
    std::unique_ptr<engine::DebugLog> debugLog;   // last, so it goes before what it reads
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
