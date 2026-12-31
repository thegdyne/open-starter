// The standalone app on Linux: JUCE's own (juce_audio_plugin_client_Standalone.cpp), but for the audio settings it starts with.
//
// With nothing saved, JUCE asks for a sample rate and a buffer of 0 and takes the nearest the device has. ALSA's lists start
// at 8000 Hz and 16 samples, so that is what it opened with: dull, and too short a buffer to keep up ("Broken pipe"). This asks
// for 48000 and 512. The device still gets the nearest it has, and what is chosen in Audio/MIDI Settings is kept.
//
// Built into the Standalone target only (CMakeLists.txt), with JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1.

#include <juce_core/system/juce_TargetPlatform.h>
#include <juce_audio_plugin_client/detail/juce_CheckSettingMacros.h>

#include <juce_audio_plugin_client/detail/juce_IncludeSystemHeaders.h>
#include <juce_audio_plugin_client/detail/juce_IncludeModuleHeaders.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#include "Exercise.h"

namespace
{
constexpr double usualRate = 48000.0, lowestRate = 44100.0;
constexpr int usualBuffer = 512, smallestBuffer = 64;

class StandaloneApp final : public juce::JUCEApplication
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.folderName = "~/.config";
        properties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted (const juce::String&) override {}

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            holder = createHolder();   // no screen: it still plays
            return;
        }
        window = std::make_unique<juce::StandaloneFilterWindow> (
            getApplicationName(), juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId), createHolder());
        window->setVisible (true);
        if (Exercise::wanted())
            exercise = std::make_unique<Exercise> (*window->pluginHolder->processor, window->pluginHolder->player);
    }

    void shutdown() override
    {
        exercise = nullptr;
        holder = nullptr;
        window = nullptr;
        properties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        exercise = nullptr;   // the knobs go back before they are saved
        if (holder != nullptr)
            holder->savePluginState();
        if (window != nullptr)
            window->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] {
                if (auto* app = juce::JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        else
            quit();
    }

private:
    std::unique_ptr<juce::StandalonePluginHolder> createHolder()
    {
        auto* settings = properties.getUserSettings();

        // Saved by a version that started at 8000 Hz: the device is kept, its rate and buffer are not.
        if (const auto saved = settings->getXmlValue ("audioSetup"); saved != nullptr && saved->getDoubleAttribute ("audioDeviceRate", usualRate) < lowestRate)
        {
            saved->removeAttribute ("audioDeviceRate");
            saved->removeAttribute ("audioDeviceBufferSize");
            settings->setValue ("audioSetup", saved.get());
        }

        juce::AudioDeviceManager::AudioDeviceSetup start;
        start.sampleRate = usualRate;
        start.bufferSize = usualBuffer;
        auto made = std::make_unique<juce::StandalonePluginHolder> (settings, false, juce::String {}, &start);

        // The saved device is gone or wouldn't open: JUCE falls back to the default one, asking for 0 again.
        auto& devices = made->deviceManager;
        if (auto* device = devices.getCurrentAudioDevice();
            device != nullptr && (device->getCurrentSampleRate() < lowestRate || device->getCurrentBufferSizeSamples() < smallestBuffer))
        {
            auto setup = devices.getAudioDeviceSetup();
            setup.sampleRate = usualRate;
            setup.bufferSize = usualBuffer;
            devices.setAudioDeviceSetup (setup, false);
        }
        return made;
    }

    juce::ApplicationProperties properties;
    std::unique_ptr<juce::StandaloneFilterWindow> window;
    std::unique_ptr<juce::StandalonePluginHolder> holder;   // without a window
    std::unique_ptr<Exercise> exercise;                     // for scripts/weight.sh. Last, so it goes before what it plays
};
}

JUCE_CREATE_APPLICATION_DEFINE (StandaloneApp)
