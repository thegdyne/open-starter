// SamplePLYR as the host has it.

#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>

namespace
{
juce::RangedAudioParameter& control (PluginProcessor& plugin, const char* id)
{
    for (auto* p : plugin.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}
}

TEST_CASE ("SamplePLYR: lets go of what is pressed, passes audio through, and a project comes back", "[sampleplyr][state]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> audio (2, 256);
    for (const auto* id : { "new", "back", "look" })
        control (plugin, id).setValueNotifyingHost (1.0f);
    control (plugin, "hear").setValueNotifyingHost (0.5f);
    control (plugin, "leave").setValueNotifyingHost (0.5f);
    control (plugin, "amount").setValueNotifyingHost (0.6f);
    for (int i = 0; i < 4; ++i)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (15, 9, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (16, 40, static_cast<juce::uint8> (1)), 0);
        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::fill (audio.getWritePointer (c), 0.25f, 256);
        plugin.processBlock (audio, midi);
        for (int c = 0; c < 2; ++c)
            CHECK (std::abs (audio.getSample (c, 200) - 0.25f) < 1.0e-6f);
    }
    for (const auto* id : { "new", "back", "look", "hear", "leave" })
        CHECK (control (plugin, id).getValue() < 1.0e-6f);

    juce::MemoryBlock state;
    plugin.getStateInformation (state);
    PluginProcessor other;
    other.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (std::abs (control (other, "amount").getValue() - 0.6f) < 1.0e-4f);
}
