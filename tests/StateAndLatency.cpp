#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

// The host is told the capsule's latency, and every setting survives save and reload.

namespace
{
// How late the capsule's sound is: its latencySamples, or 0 if it has none.
template <typename C = capsule::Capsule>
constexpr int capsuleLatency()
{
    if constexpr (requires { C::latencySamples; })
        return C::latencySamples;
    else
        return 0;
}
}

TEST_CASE ("The host is told the latency the capsule has", "[latency]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 64);
    CHECK (plugin.getLatencySamples() == capsuleLatency());
    plugin.releaseResources();
}

TEST_CASE ("Every parameter survives save and reload", "[state]")
{
    PluginProcessor original;

    // Move every parameter away from its default, to a value that differs per parameter
    const auto& params = original.getParameters();
    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        if (!PluginProcessor::isSaved (dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID()))
            continue;   // the test below
        // On/off switches only take 0 or 1 (a host can't set 0.8 on one), the rest take 0.8 or 0.2
        const auto isSwitch = dynamic_cast<juce::AudioParameterBool*> (p) != nullptr;
        const auto flipped = p->getDefaultValue() < 0.5f;
        p->setValueNotifyingHost (isSwitch ? (flipped ? 1.0f : 0.0f) : (flipped ? 0.8f : 0.2f));
    }

    juce::MemoryBlock state;
    original.getStateInformation (state);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));

    const auto& restoredParams = restored.getParameters();
    REQUIRE (restoredParams.size() == params.size());

    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        if (!PluginProcessor::isSaved (dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID()))
            continue;
        INFO ("parameter " << p->getName (64).toStdString());
        CHECK_FALSE (p->getValue() == Catch::Approx (p->getDefaultValue()).margin (1e-4));
        CHECK (restoredParams[i]->getValue() == Catch::Approx (p->getValue()).margin (1e-4));
    }
}

TEST_CASE ("A control the capsule doesn't save is left alone by a project", "[state]")
{
    const auto idOf = [] (juce::AudioProcessorParameter* p) { return dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID(); };
    PluginProcessor original, restored;
    for (auto* p : original.getParameters())
        if (!PluginProcessor::isSaved (idOf (p)))
            p->setValueNotifyingHost (1.0f);
    juce::MemoryBlock state;
    original.getStateInformation (state);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    for (const auto* child : xml->getChildWithTagNameIterator ("PARAM"))
        CHECK (PluginProcessor::isSaved (child->getStringAttribute ("id")));

    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    for (auto* p : restored.getParameters())
        if (!PluginProcessor::isSaved (idOf (p)))
            CHECK (p->getValue() == Catch::Approx (p->getDefaultValue()).margin (1e-4));
}
