// The framework around any capsule: bus layouts, bypass, and the versioned, validated state.
// Nothing here depends on the capsule's DSP; the parameter used is the capsule's first knob.
// The capsule's own tests are in its folder (CAPSULE_DIR/tests).

#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{
using Catch::Approx;

juce::RangedAudioParameter& getParameter (PluginProcessor& processor, const char* id)
{
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}
}

TEST_CASE ("Stereo out, from a mono or stereo input", "[buses]")
{
    PluginProcessor processor;
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();

    CHECK (processor.getMainBusNumInputChannels() == 2);
    CHECK (processor.getMainBusNumOutputChannels() == 2);
    CHECK (processor.isBusesLayoutSupported ({ { stereo }, { stereo } }));
    CHECK (processor.isBusesLayoutSupported ({ { mono }, { stereo } }));
    CHECK_FALSE (processor.isBusesLayoutSupported ({ { stereo }, { mono } }));
    CHECK_FALSE (processor.isBusesLayoutSupported ({ { mono }, { mono } }));
    REQUIRE (processor.setBusesLayout ({ { mono }, { stereo } }));
    CHECK (processor.getMainBusNumInputChannels() == 1);
}

TEST_CASE ("Bypassed, the plugin passes the dry input and duplicates mono", "[buses]")
{
    PluginProcessor processor;
    bool mono = false;
    SECTION ("stereo input") {}
    SECTION ("mono input")
    {
        mono = true;
        REQUIRE (processor.setBusesLayout ({ { juce::AudioChannelSet::mono() }, { juce::AudioChannelSet::stereo() } }));
    }

    processor.prepareToPlay (48000.0, 960);
    juce::AudioBuffer<float> audio (2, 960);
    juce::MidiBuffer midi;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        audio.setSample (0, i, 0.5f);
        audio.setSample (1, i, -0.25f);
    }
    processor.processBlockBypassed (audio, midi);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        // As late as the plugin says it is, so silent until then.
        const auto heard = i >= processor.getLatencySamples();
        CHECK (audio.getSample (0, i) == Approx (heard ? 0.5f : 0.0f));
        CHECK (audio.getSample (1, i) == Approx (! heard ? 0.0f : mono ? 0.5f : -0.25f));
    }
}

TEST_CASE ("An automatable parameter roundtrips in versioned processor state", "[state]")
{
    const auto& knob = test::knob();
    PluginProcessor original;
    auto& parameter = getParameter (original, knob.id);
    CHECK (parameter.isAutomatable());
    CHECK (parameter.convertFrom0to1 (parameter.getDefaultValue()) == Approx (knob.defaultValue).margin (1e-4));

    const auto moved = parameter.getDefaultValue() < 0.5f ? 0.75f : 0.25f;
    parameter.setValueNotifyingHost (moved);

    juce::MemoryBlock state;
    original.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("schemaVersion") == 1);
    REQUIRE (xml->getChildByAttribute ("id", knob.id) != nullptr);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto& restoredParameter = getParameter (restored, knob.id);
    CHECK (restoredParameter.getValue() == Approx (parameter.getValue()));

    // Another schema version is rejected whole.
    xml->setAttribute ("schemaVersion", 99);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    restoredParameter.setValueNotifyingHost (restoredParameter.getDefaultValue());
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restoredParameter.getValue() == Approx (restoredParameter.getDefaultValue()));
}

TEST_CASE ("Corrupt or non-finite state preserves the current values", "[state]")
{
    const auto& knob = test::knob();
    PluginProcessor processor;
    auto& parameter = getParameter (processor, knob.id);
    parameter.setValueNotifyingHost (parameter.getDefaultValue() < 0.5f ? 0.75f : 0.25f);
    const auto before = parameter.getValue();

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    auto* saved = xml->getChildByAttribute ("id", knob.id);
    REQUIRE (saved != nullptr);

    const auto range = knob.maximum - knob.minimum;
    for (const auto& invalid : { juce::String(), juce::String ("NaN"), juce::String ("inf"), juce::String ("-inf"),
                                 juce::String ("1e999"), juce::String (knob.minimum) + "dB",
                                 juce::String (knob.minimum - range), juce::String (knob.maximum + range) })
    {
        CAPTURE (invalid);
        saved->setAttribute ("value", invalid);
        juce::AudioProcessor::copyXmlToBinary (*xml, state);
        processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK (parameter.getValue() == Approx (before));
    }

    const std::array<char, 12> corrupt {};
    processor.setStateInformation (corrupt.data(), static_cast<int> (corrupt.size()));
    processor.setStateInformation (nullptr, 12);
    CHECK (parameter.getValue() == Approx (before));
}
