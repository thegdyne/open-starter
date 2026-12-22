#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>
#include <engine/StateData.h>

// A capsule's own data (engine/StateData.h) rides after the parameters' XML, and a state without it
// still loads as before.

TEST_CASE ("A capsule's data comes back from after the state's XML, and a state without it has none", "[state]")
{
    juce::XmlElement xml ("PluginState");
    xml.setAttribute ("schemaVersion", 1);
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (xml, state);
    CHECK (engine::dataAfter (state.getData(), state.getSize()).empty());

    std::vector<std::uint8_t> data (200000);
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<std::uint8_t> ((i * 7) % 251);
    engine::appendData (state, data);
    CHECK (engine::dataAfter (state.getData(), state.getSize()) == data);
    CHECK (state.getSize() < data.size());   // compressed

    // The XML in front still reads as it did, so older builds load the parameters and skip the rest.
    auto back = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (back != nullptr);
    CHECK (back->getIntAttribute ("schemaVersion") == 1);

    // Cut short, it is loaded without its data rather than with part of it.
    CHECK (engine::dataAfter (state.getData(), state.getSize() - 100).empty());
}

TEST_CASE ("The plugin's state still saves and loads with the capsule's data", "[state]")
{
    PluginProcessor original;
    original.prepareToPlay (48000.0, 64);
    juce::MemoryBlock saved;
    original.getStateInformation (saved);
    PluginProcessor reloaded;
    reloaded.prepareToPlay (48000.0, 64);
    reloaded.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    juce::MemoryBlock again;
    reloaded.getStateInformation (again);
    CHECK (again == saved);
    original.releaseResources();
    reloaded.releaseResources();
}
