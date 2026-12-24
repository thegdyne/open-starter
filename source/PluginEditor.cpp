#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "PageFiles.h"
#include <BuildNumber.h>
#include "CapsulePage.h"
#include "CapsulePagePaths.h"
#include "PluginUI.h"
#include "PluginUIPaths.h"
#include <cstdlib>

namespace
{
// Said on the nameplate's hover text, so a debug build is never taken for another.
#ifdef PLUGIN_DEBUG_LOG
constexpr auto buildKind = " debug";
#else
constexpr auto buildKind = "";
#endif

std::optional<juce::WebBrowserComponent::Resource> loadResource (const juce::String& address)
{
    static constexpr page::Folder capsulePage { CapsulePage::paths, CapsulePage::namedResourceList, CapsulePage::getNamedResource };
    static constexpr page::Folder framework { PluginUI::paths, PluginUI::namedResourceList, PluginUI::getNamedResource };
    const auto file = page::find (address, capsulePage, framework);
    if (!file)
        return std::nullopt;
    return juce::WebBrowserComponent::Resource { file->bytes(), file->mime };
}

// Whether the panel draws with the graphics card: on Linux, PLUGIN_PANEL_GPU 0 or 1, read as the panel's own
// process reads it (scripts/container/cmake-build.sh). Elsewhere the web view always has the card.
bool panelHasCard()
{
   #if JUCE_LINUX
    static const bool card = [] {
        const auto* value = std::getenv ("PLUGIN_PANEL_GPU");
        return value != nullptr && (juce::String (value) == "0" || juce::String (value) == "1");
    }();
    return card;
   #else
    return true;
   #endif
}
}

PluginEditor::PluginEditor (PluginProcessor& owner)
    : AudioProcessorEditor (owner)
{
    auto options = juce::WebBrowserComponent::Options{}
                       .withNativeIntegrationEnabled()
                       .withKeepPageLoadedWhenBrowserIsHidden()
                       .withResourceProvider (loadResource)
                       // The page's title: PRODUCT_NAME from CMakeLists.txt.
                       .withInitialisationData ("productName", juce::String (JucePlugin_Name))
                       .withInitialisationData ("build", juce::String (JucePlugin_VersionString) + " build " + buildNumber + buildKind)
                       // Lab takes turns drawing only without it (lab.js).
                       .withInitialisationData ("panelCard", panelHasCard())
                       // MIDI learn (midi.js): arm, cancel, forget, and what is mapped where.
                       .withNativeFunction ("midiLearn",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                if (!args.isEmpty())
                                                    owner.midiLearn (args[0].toString());
                                                completion ({});
                                            })
                       .withNativeFunction ("midiCancelLearn",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                owner.midiCancelLearn();
                                                completion ({});
                                            })
                       .withNativeFunction ("midiForget",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                if (!args.isEmpty())
                                                    owner.midiForget (args[0].toString());
                                                completion ({});
                                            })
                       .withNativeFunction ("midiForgetAll",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                owner.midiForgetAll();
                                                completion ({});
                                            })
                       .withNativeFunction ("midiState",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.midiState());
                                            })
                       // Typed values: each control's readout in its own units...
                       .withNativeFunction ("describeParameters",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                auto* texts = new juce::DynamicObject();
                                                if (const auto* ids = args.isEmpty() ? nullptr : args[0].getArray())
                                                    for (const auto& id : *ids)
                                                        texts->setProperty (id.toString(), owner.describeParameter (id.toString()));
                                                completion (juce::var (texts));
                                            })
                       // ...and where to put a control for a value typed in those units.
                       .withNativeFunction ("positionForText",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (args.size() < 2 ? juce::var() : owner.positionForText (args[0].toString(), args[1].toString()));
                                            })
                       // The page is ready for live values, and has none yet (plugin.js).
                       .withEventListener ("pluginLiveWanted",
                                           [this] (const juce::var&) {
                                               pageWantsLive = true;
                                               liveSent.clear();
                                           })
                       // The page has handled the last frame of parameter values (WebParameterSync).
                       .withEventListener ("pluginFrameHandled",
                                           [this] (const juce::var&) {
                                               if (sync != nullptr)
                                                   sync->frameHandled();
                                           });

    std::vector<juce::RangedAudioParameter*> controls;
    std::vector<juce::RangedAudioParameter*> toggles;
    for (auto* parameter : owner.getParameters())
    {
        if (auto* sliderParameter = dynamic_cast<juce::AudioParameterFloat*> (parameter))
        {
            controls.push_back (sliderParameter);
            auto& relay = relays.emplace_back (std::make_unique<juce::WebSliderRelay> (sliderParameter->getParameterID()));
            auto metadata = std::make_unique<juce::DynamicObject>();
            metadata->setProperty ("id", sliderParameter->getParameterID());
            metadata->setProperty ("defaultNormalised", static_cast<double> (parameter->getDefaultValue()));

            // Stepped knobs show the name of each step.
            const auto& range = sliderParameter->getNormalisableRange();
            const auto interval = range.interval;
            if (interval > 0.0f)
            {
                juce::Array<juce::var> labels;
                const auto steps = juce::roundToInt ((range.end - range.start) / interval);
                for (int i = 0; i <= steps; ++i)
                    labels.add (static_cast<juce::AudioProcessorParameter*> (sliderParameter)->getText (range.convertTo0to1 (range.start + static_cast<float> (i) * interval), 32));
                metadata->setProperty ("valueLabels", labels);
            }

            options = options.withOptionsFrom (*relay)
                          .withInitialisationData ("rotaryParameters", juce::var (metadata.release()));
        }
        else if (auto* boolParameter = dynamic_cast<juce::AudioParameterBool*> (parameter))
        {
            toggles.push_back (boolParameter);
            auto& relay = toggleRelays.emplace_back (std::make_unique<juce::WebToggleButtonRelay> (boolParameter->getParameterID()));
            options = options.withOptionsFrom (*relay)
                          .withInitialisationData ("toggleParameters", boolParameter->getParameterID());
        }
    }

#if JUCE_WINDOWS
    // The default backend (IE) can't show the page. WebView2's default data folder is next to the
    // host's program, which usually can't be written to, so it gets its own under %LOCALAPPDATA%.
    const auto webViewData = juce::File::getSpecialLocation (juce::File::windowsLocalAppData)
                                 .getChildFile (JucePlugin_Manufacturer)
                                 .getChildFile (JucePlugin_Name)
                                 .getChildFile ("WebView2");
    webViewData.createDirectory();
    options = options.withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
                  .withWinWebView2Options (juce::WebBrowserComponent::Options::WinWebView2 {}.withUserDataFolder (webViewData));
#endif

    browser = std::make_unique<juce::WebBrowserComponent> (options);
    addAndMakeVisible (*browser);

    sync = std::make_unique<WebParameterSync> ([this] {
        browser->emitEventIfBrowserIsVisible ("pluginFrame", juce::var());
    });
    for (std::size_t i = 0; i < controls.size(); ++i)
        sync->addSlider (*controls[i], *relays[i]);
    for (std::size_t i = 0; i < toggles.size(); ++i)
        sync->addToggle (*toggles[i], *toggleRelays[i]);
    sync->sendMore = [this, &owner] (bool unanswered) { return sendLive (owner, unanswered); };
    sync->start();

    // The page is drawn at the capsule's design size (capsule::editorWidth and editorHeight,
    // matching --design-w and --design-h on the page) and scales to the window, so the window
    // opens at that size and resizes at its aspect ratio.
    const auto width = capsule::editorWidth, height = capsule::editorHeight;
    setResizable (true, true);
    setResizeLimits (width * 3 / 4, height * 3 / 4, width * 2, height * 2);
    getConstrainer()->setFixedAspectRatio (static_cast<double> (width) / height);
    setSize (width, height);
    browser->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
}

int PluginEditor::sendLive (PluginProcessor& owner, bool all)
{
    if (!pageWantsLive)
        return 0;
    if (all)
        liveSent.clear();
    // Every other frame without the graphics card: the page then draws no more than that (inTurn in lab.js).
    else if (!panelHasCard() && (skipLive = !skipLive))
        return 0;
    auto changes = std::make_unique<juce::DynamicObject>();
    for (auto& [name, list] : owner.liveValues())
    {
        auto& sent = liveSent[name];
        if (sent == list)
            continue;
        juce::Array<juce::var> numbers;
        for (const auto number : list)
            numbers.add (std::round (static_cast<double> (number) * 10000.0) / 10000.0);
        changes->setProperty (name, numbers);
        sent = std::move (list);
    }
    const auto count = changes->getProperties().size();
    if (count > 0)
        browser->emitEventIfBrowserIsVisible ("pluginLive", juce::var (changes.release()));
    return count;
}

void PluginEditor::resized()
{
    browser->setBounds (getLocalBounds());
}
