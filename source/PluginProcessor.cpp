#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "engine/HostTime.h"
#include "engine/MidiPorts.h"
#include "engine/StateData.h"
#include "params/MidiMap.h"
#include "params/TypedValue.h"
#include <algorithm>
#include <concepts>
#include <locale>
#include <span>
#include <sstream>

namespace
{
// The state's root tag and schema version. The host keeps each plugin's state apart, so the
// tag needs no renaming per plugin; never change it once a plugin is released.
constexpr auto stateType = "PluginState";
constexpr auto schemaKey = "schemaVersion";
constexpr int schemaVersion = 1;
// MIDI learn mappings, saved beside the parameters: <MIDI_MAP><MAP param channel cc/></MIDI_MAP>.
// Channel is 1..16 as people count them.
constexpr auto midiMapTag = "MIDI_MAP";
constexpr auto midiChannelKey = "channel";

struct ParameterBounds
{
    const char* id;
    float minimum;
    float maximum;
};

constexpr auto parameterBounds = [] {
    std::array<ParameterBounds, capsule::param::floats.size() + capsule::param::stepped.size() + capsule::param::bools.size()> bounds {};
    std::size_t i = 0;
    for (const auto* p : capsule::param::floats)
        bounds[i++] = { p->id, p->minimum, p->maximum };
    for (const auto* p : capsule::param::stepped)
        bounds[i++] = { p->id, 0.0f, static_cast<float> (p->count - 1) };
    for (const auto* p : capsule::param::bools)
        bounds[i++] = { p->id, 0.0f, 1.0f };
    return bounds;
}();

bool isValidState (const juce::XmlElement& xml)
{
    if (!xml.hasTagName (stateType) || xml.getStringAttribute (schemaKey) != juce::String (schemaVersion))
        return false;

    // Every known parameter may appear at most once, with a finite in-range value.
    // Unknown IDs (from a newer or older build) are skipped, not fatal.
    // Parameters missing from older states keep their current values.
    // Reject the entire snapshot on bad input so the current parameters remain intact.
    std::array<bool, parameterBounds.size()> seen {};
    int count = 0;
    for (const auto* child : xml.getChildIterator())
    {
        if (child->hasTagName (midiMapTag))
            continue;   // MIDI mappings: read separately, bad entries skipped
        if (!child->hasTagName ("PARAM"))
            return false;

        const auto id = child->getStringAttribute ("id");
        const auto match = std::find_if (parameterBounds.begin(), parameterBounds.end(),
                                         [&] (const auto& bounds) { return id == bounds.id; });
        if (match == parameterBounds.end())
            continue;

        auto& wasSeen = seen[static_cast<std::size_t> (match - parameterBounds.begin())];
        if (wasSeen)
            return false;
        wasSeen = true;

        // A classic-locale stream rejects non-finite spellings and overflow before DSP sees them.
        std::istringstream value (child->getStringAttribute ("value").toStdString());
        value.imbue (std::locale::classic());
        float number = 0.0f;
        if (!((value >> std::noskipws >> number) && value.eof() && number >= match->minimum && number <= match->maximum))
            return false;
        ++count;
    }
    return count > 0;
}

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto* p : capsule::param::floats)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { p->minimum, p->maximum, 0.0f, p->skew },
            p->defaultValue, juce::AudioParameterFloatAttributes {}.withLabel (p->unit)));

    // Stepped knobs are floats with whole-number steps, so the WebView knob drives them;
    // their text is the step name.
    for (const auto* p : capsule::param::stepped)
    {
        const auto* stepped = p;
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { 0.0f, static_cast<float> (p->count - 1), 1.0f },
            static_cast<float> (p->defaultIndex),
            juce::AudioParameterFloatAttributes {}
                .withStringFromValueFunction ([stepped] (float value, int) {
                    const auto index = juce::jlimit (0, stepped->count - 1, juce::roundToInt (value));
                    return juce::String (stepped->labels[static_cast<std::size_t> (index)]);
                })
                .withValueFromStringFunction ([stepped] (const juce::String& text) {
                    for (int i = 0; i < stepped->count; ++i)
                        if (text.trim().equalsIgnoreCase (stepped->labels[static_cast<std::size_t> (i)]))
                            return static_cast<float> (i);
                    return text.getFloatValue();
                })));
    }

    for (const auto* p : capsule::param::bools)
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { p->id, p->versionHint }, p->name, p->defaultValue));
    return layout;
}

// How MIDI moves each parameter, and its default CC, in getParameters() order. Both come
// from the capsule's midi-map.json (params/MidiMap.h), which covers every parameter.
static_assert (std::size (midimap::entries) <= engine::MidiLearn::maxControls,
    "midi-map.json: more host parameters than MidiLearn's 64-bit control mask holds");
std::vector<engine::MidiControl> midiTargets (const juce::AudioProcessor& processor)
{
    using midimap::MapKind;
    using midimap::MapValues;
    std::vector<engine::MidiControl> controls;
    for (const auto* p : processor.getParameters())
    {
        const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (p);
        const auto id = ranged != nullptr ? ranged->getParameterID() : juce::String();
        const auto* entry = midimap::find (id.toStdString());
        jassert (entry != nullptr);   // MidiMap.h checks this at compile time
        if (entry == nullptr)
        {
            controls.push_back ({});
            continue;
        }
        const auto kind = [&] {
            if (entry->reaction == midimap::MapReaction::continuous)
                return engine::MidiTarget::continuous;
            if (entry->reaction == midimap::MapReaction::momentary)
                return engine::MidiTarget::momentary;
            switch (entry->kind)
            {
                case MapKind::toggle: return engine::MidiTarget::toggle;
                case MapKind::trigger: return engine::MidiTarget::trigger;
                case MapKind::choice: return entry->values == MapValues::pedal ? engine::MidiTarget::switch3 : engine::MidiTarget::choice;
                case MapKind::continuous: break;
            }
            return engine::MidiTarget::continuous;
        }();
        controls.push_back ({ kind, entry->options, entry->cc });
    }
    return controls;
}

const std::atomic<float>& raw (juce::AudioProcessorValueTreeState& state, const char* id)
{
    auto* value = state.getRawParameterValue (id);
    jassert (value != nullptr);
    return *value;
}
}

namespace
{
// What a capsule may have besides read, prepare and process:
//   static constexpr double tailSeconds            how long it sounds after its input stops
//   static constexpr int latencySamples            how late its sound is: told to the host, and bypass
//                                                  is delayed to match
//   static constexpr std::array<const char*> notSaved   controls a project doesn't save
//   static constexpr midiSelector, midiShared      controls that share a CC: midiShared has lists of
//                                                  parameter ids, and midiSelector (a stepped
//                                                  parameter) says which of each list a CC moves
//   static constexpr midiFine                      a bool parameter: while it is on, CCs move knobs
//                                                  finely (engine/MidiLearn.h)
//   float midiFineBy (id) const                    with the fine button held, how many times finer a CC moves
//                                                  that control (12 at least): a fixed time a step, say
//   void setTempo (beats per minute)               the host's tempo, before each process
//   void setHostTime (const engine::HostTime&)     what the host says about time, before each process: whether it
//                                                  plays, tempo, place, bar, meter, cycle (engine/HostTime.h)
//   void takeMoves (out)                         calls out (parameter, value) after each process, for
//                                                  controls the capsule moves itself
//   void sendMidi (out)                            calls out (sample, bytes, how many) after each process, for the
//                                                  MIDI it plays, in order. SysEx too: the whole message, f0 to f7. What
//                                                  came in is then not passed on. Needs NEEDS_MIDI_OUTPUT TRUE in
//                                                  CMakeLists.txt (engine/MidiPorts.h)
//   void noteIn (note, velocity)                   each note that comes in, before each process; velocity 0 is let go.
//                                                  Or noteIn (channel, note, velocity), channel 1 to 16
//   void sysexIn (std::span<const std::uint8_t>)   each SysEx message that comes in, whole, before each process
//   void live (out)                                calls out (name, span of floats) for its page
//   void pageOpen (bool)                         told on the message thread when its page starts and stops taking what
//                                                  live gives, so pictures only the page sees are made only then
//   void saveData (std::vector<std::uint8_t>&) const   its own data, saved with the project after the
//                                                  parameters (engine/StateData.h): on the message thread
//   void loadData (std::span<const std::uint8_t>)  given that back when a project opens (empty if it
//                                                  has none), with processing held off
//   void debug (out)                               only in a debug build (engine/DebugLog.h): calls out (name, value)
//                                                  for its own columns in the log, on the message thread, as live. A
//                                                  bool or whole number is a state: each change is noted as an event
template <typename C>
concept HasTail = requires { { C::tailSeconds } -> std::convertible_to<double>; };
template <typename C>
concept HasLatency = requires { { C::latencySamples } -> std::convertible_to<int>; };
template <typename C>
concept HasUnsaved = requires { C::notSaved.begin(); };
template <typename C>
concept SharesMidi = requires { C::midiShared.begin(); C::midiSelector->id; };
template <typename C>
concept HasMidiFine = requires { C::midiFine->id; };
template <typename C>
concept FinesMidi = requires (const C& c) { { c.midiFineBy (std::string_view {}) } -> std::convertible_to<float>; };
template <typename C>
concept TakesTempo = requires (C& c) { c.setTempo (120.0); };
template <typename C>
concept TakesHostTime = requires (C& c, const engine::HostTime& time) { c.setHostTime (time); };
template <typename C>
concept MovesControls = requires (C& c) { c.takeMoves ([] (const auto&, float) {}); };
template <typename C>
concept ShowsLive = requires (C& c) { c.live ([] (const char*, std::span<const float>) {}); };
template <typename C>
concept KnowsPage = requires (C& c) { c.pageOpen (true); };
template <typename C>
concept KeepsData = requires (C& c, const C& k, std::vector<std::uint8_t>& out) {
    k.saveData (out);
    c.loadData (std::span<const std::uint8_t> {});
};

template <typename C>
void saveDataOf (const C& c, juce::MemoryBlock& state)
{
    if constexpr (KeepsData<C>)
    {
        std::vector<std::uint8_t> data;
        c.saveData (data);
        engine::appendData (state, data);
    }
}

// putBack puts the parameters back, with the sound held off too: a block in between would take them for presses.
template <typename C, typename PutBack>
void loadStateOf (C& c, const void* state, std::size_t size, juce::AudioProcessor& processor, PutBack&& putBack)
{
    if constexpr (KeepsData<C>)
    {
        const auto kept = engine::dataAfter (state, size);
        processor.suspendProcessing (true);
        putBack();
        c.loadData (kept);
        processor.suspendProcessing (false);
    }
    else
        putBack();
}

template <typename C>
constexpr double tailOf()
{
    if constexpr (HasTail<C>)
        return C::tailSeconds;
    else
        return 0.0;
}

template <typename C>
constexpr int latencyOf()
{
    if constexpr (HasLatency<C>)
        return C::latencySamples;
    else
        return 0;
}

template <typename C>
bool savedIn (const juce::String& id)
{
    if constexpr (HasUnsaved<C>)
        return std::none_of (C::notSaved.begin(), C::notSaved.end(), [&] (const char* other) { return id == other; });
    else
        return juce::ignoreUnused (id), true;
}

template <typename C, typename IndexOf>
const void* shareMidi (std::vector<std::vector<int>>& targets, IndexOf&& indexOf)
{
    if constexpr (SharesMidi<C>)
    {
        for (const auto& list : C::midiShared)
        {
            std::vector<int> indices;
            for (const auto* id : list)
                indices.push_back (indexOf (id));
            for (const auto index : indices)
                targets[static_cast<std::size_t> (index)] = indices;
        }
        return C::midiSelector;
    }
    else
        return juce::ignoreUnused (targets, indexOf), nullptr;
}

template <typename C>
constexpr const void* midiFineOf()
{
    if constexpr (HasMidiFine<C>)
        return C::midiFine;
    else
        return nullptr;
}

// A template, so a capsule without midiFineBy never has the call compiled.
template <typename C>
float midiFineByOf (const C& c, const juce::AudioProcessorParameter* parameter) noexcept
{
    if constexpr (FinesMidi<C>)
    {
        if (const auto* p = dynamic_cast<const juce::AudioProcessorParameterWithID*> (parameter))
            return static_cast<float> (c.midiFineBy (std::string_view (p->paramID.toRawUTF8())));
    }
    else
        juce::ignoreUnused (c, parameter);
    return engine::MidiLearn::fineBy;
}

template <typename C>
void passTempo (C& c, juce::AudioPlayHead* playHead) noexcept
{
    if constexpr (TakesTempo<C>)
    {
        if (playHead != nullptr)
            if (const auto position = playHead->getPosition())
                if (const auto tempo = position->getBpm())
                    c.setTempo (*tempo);
    }
    else
        juce::ignoreUnused (c, playHead);
}

[[maybe_unused]] engine::HostTime hostTime (juce::AudioPlayHead* playHead) noexcept
{
    engine::HostTime time;
    const auto number = [] (const juce::Optional<double>& v) { return v ? std::optional<double> { *v } : std::nullopt; };
    if (playHead != nullptr)
        if (const auto position = playHead->getPosition())
        {
            time.playing = position->getIsPlaying();
            time.bpm = number (position->getBpm());
            time.beats = number (position->getPpqPosition());
            time.barStart = number (position->getPpqPositionOfLastBarStart());
            if (const auto meter = position->getTimeSignature())
                time.meter = engine::HostTime::Meter { meter->numerator, meter->denominator };
            if (position->getIsLooping())
                if (const auto cycle = position->getLoopPoints())
                    time.cycle = engine::HostTime::Cycle { cycle->ppqStart, cycle->ppqEnd };
        }
    return time;
}

template <typename C>
void passHostTime (C& c, juce::AudioPlayHead* playHead) noexcept
{
    if constexpr (TakesHostTime<C>)
        c.setHostTime (hostTime (playHead));
    else
        juce::ignoreUnused (c, playHead);
}

template <typename C, typename Set>
void passMoves (C& c, Set&& set) noexcept
{
    if constexpr (MovesControls<C>)
        c.takeMoves (set);
    else
        juce::ignoreUnused (c, set);
}

template <typename C>
void collectLive (C& c, PluginProcessor::LiveValues& values)
{
    if constexpr (ShowsLive<C>)
        c.live ([&] (const char* name, std::span<const float> list) { values.emplace_back (name, std::vector<float> (list.begin(), list.end())); });
    else
        juce::ignoreUnused (c, values);
}

template <typename C>
void tellPageOpen (C& c, bool open)
{
    if constexpr (KnowsPage<C>)
        c.pageOpen (open);
    else
        juce::ignoreUnused (c, open);
}

#ifdef PLUGIN_DEBUG_LOG
template <typename C>
concept Debugs = requires (C& c) { c.debug ([] (const char*, auto) {}); };

template <typename C>
engine::DebugLog::Readings debugReadings (C& c)
{
    engine::DebugLog::Readings readings;
    if constexpr (Debugs<C>)
        c.debug ([&] (const char* name, auto value) { readings.push_back ({ name, static_cast<double> (value), ! std::is_floating_point_v<decltype (value)> }); });
    else
        juce::ignoreUnused (c);
    return readings;
}
#endif
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, stateType, makeParameterLayout()),
      learn (midiTargets (*this))
{
    const auto add = [this] (const auto* p) { values.add (p, &raw (parameters, p->id)); };
    for (const auto* p : capsule::param::floats)
        add (p);
    for (const auto* p : capsule::param::stepped)
        add (p);
    for (const auto* p : capsule::param::bools)
        add (p);
    sharedTargets.resize (static_cast<std::size_t> (getParameters().size()));
    sharedSelector = shareMidi<capsule::Capsule> (sharedTargets, [this] (const char* id) { return parameterIndex (id); });
    setLatencySamples (latencyOf<capsule::Capsule>());
#ifdef PLUGIN_DEBUG_LOG
    debugLog = std::make_unique<engine::DebugLog> (
        *this,
        [this] {
            LiveValues list;
            collectLive (dsp, list);
            return list;
        },
        [this] { return debugReadings (dsp); });
    tellPageOpen (dsp, true);   // the log reads what the page would, with the window closed too
#endif
    startTimer (10);
}

float PluginProcessor::value (const void* parameter) const noexcept
{
    if (const auto* found = values.find (parameter))
        return found->load (std::memory_order_relaxed);
    jassertfalse;
    return 0.0f;
}

//==============================================================================
// Typed values (params/TypedValue.h): what a control's readout says, and where a value typed
// into it puts the control.

namespace
{
// A capsule may describe its controls itself:
//   static std::string describe (std::string_view id, const Settings&)
// returning "" for the default readout. Optional; the example capsule doesn't.
template <typename C>
concept DescribesControls = requires (std::string_view id, const capsule::Settings& s) {
    { C::describe (id, s) } -> std::convertible_to<std::string>;
};

template <typename C, typename Get>
std::string capsuleText (std::string_view id, Get&& get)
{
    if constexpr (DescribesControls<C>)
        return std::string (C::describe (id, C::read (get)));
    else
        return {};
}
}

template <typename Get>
std::string PluginProcessor::describe (std::string_view id, Get&& get) const
{
    if (auto text = capsuleText<capsule::Capsule> (id, get); !text.empty())
        return text;
    for (const auto* p : capsule::param::floats)
        if (id == p->id)
            return params::readout (*p, get (*p));
    for (const auto* p : capsule::param::stepped)
        if (id == p->id)
            return params::readout (*p, get (*p));
    return {};
}

juce::String PluginProcessor::describeParameter (const juce::String& id) const
{
    return juce::String (describe (id.toStdString(), getter()));
}

juce::var PluginProcessor::positionForText (const juce::String& id, const juce::String& text) const
{
    auto* parameter = parameters.getParameter (id);
    const auto* target = parameters.getRawParameterValue (id);
    if (parameter == nullptr || target == nullptr)
        return {};
    const auto key = id.toStdString();
    // The readout as it would be with this control at `position` and everything else as now.
    const auto describeAt = [&] (float position) {
        const auto moved = parameter->convertFrom0to1 (position);
        const auto get = [&] (const auto& entry) {
            if (const auto* found = values.find (&entry))
                return found == target ? moved : found->load (std::memory_order_relaxed);
            jassertfalse;
            return 0.0f;
        };
        return describe (key, get);
    };
    const auto current = parameter->getValue();
    if (describeAt (current).empty())
        return {};
    const auto position = params::typed::positionFor (text.toStdString(), describeAt, current);
    return position ? static_cast<double> (*position) : -1.0;
}

//==============================================================================
// MIDI learn and the default CC map (engine/MidiLearn.h). CCs move parameters on the audio
// thread as they arrive (receiveMidi), so a VST3 host hears about it through the same process
// call; the message thread only arms learn, installs what was learned, and answers the UI.

int PluginProcessor::parameterIndex (const juce::String& id) const
{
    const auto& all = getParameters();
    for (int i = 0; i < all.size(); ++i)
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (all[i]); ranged != nullptr && ranged->getParameterID() == id)
            return i;
    return -1;
}

void PluginProcessor::midiLearn (const juce::String& id)
{
    if (const auto index = parameterIndex (id); index >= 0)
        learn.arm (index);
}

void PluginProcessor::midiCancelLearn() { learn.cancel(); }

void PluginProcessor::midiForget (const juce::String& id)
{
    if (const auto index = parameterIndex (id); index >= 0)
        learn.forget (index);
}

void PluginProcessor::midiForgetAll() { learn.forgetAll(); }

void PluginProcessor::midiChannel (int channel)
{
    if (channel == learn.channel())
        return;
    learn.setChannel (channel);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));   // so the host knows there is something to save
}

juce::var PluginProcessor::midiState() const
{
    const auto& all = getParameters();
    const auto idOf = [&] (int index) {
        const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (all[index]);
        return ranged != nullptr ? ranged->getParameterID() : juce::String();
    };
    auto* mappings = new juce::DynamicObject();
    for (const auto& m : learn.all())
    {
        const auto id = idOf (m.target);
        auto list = mappings->getProperty (id);
        if (!list.isArray())
            list = juce::Array<juce::var>();
        const auto channel = engine::midiChannelOf (m.slot) + 1;
        list.append ("CC " + juce::String (engine::midiControllerOf (m.slot)) + (channel > 1 ? " ch " + juce::String (channel) : juce::String()));
        mappings->setProperty (id, list);
    }
    // The default map's CC, for controls with nothing learned.
    auto* defaults = new juce::DynamicObject();
    for (int index = 0; index < all.size(); ++index)
        if (const auto cc = learn.defaultCc (index); cc >= 0 && !learn.learned (index))
            defaults->setProperty (idOf (index), "CC " + juce::String (cc));
    auto* state = new juce::DynamicObject();
    const auto armed = learn.armed();
    state->setProperty ("learning", armed >= 0 ? idOf (armed) : juce::String());
    state->setProperty ("mappings", juce::var (mappings));
    state->setProperty ("defaults", juce::var (defaults));
    state->setProperty ("channel", learn.channel());
    return juce::var (state);
}

void PluginProcessor::applyMidi() { learn.takeLearned(); }

namespace
{
// A change the plugin makes itself, from the audio thread, with no gesture: off the message
// thread the VST3 wrapper reports it to the host in this process call's output parameter
// changes instead of calling the host's edit methods.
void setFromAudioThread (juce::AudioProcessorParameter& p, float value) noexcept
{
    if (!juce::approximatelyEqual (p.getValue(), value))
        p.setValueNotifyingHost (value);
}
}

void PluginProcessor::receiveMidi (const juce::MidiBuffer& midi) noexcept
{
#ifdef PLUGIN_DEBUG_LOG
    const engine::DebugLog::Because because { *debugLog, engine::debug::By::midi };
#endif
    // Raw bytes, so nothing is built or allocated: a CC is 0xBn, controller, value.
    const auto& all = getParameters();
    constexpr auto fine = midiFineOf<capsule::Capsule>();
    for (const auto meta : midi)
        if (meta.numBytes >= 3 && (meta.data[0] & 0xf0) == 0xb0)
            learn.handle (
                meta.data[0] & 0x0f, meta.data[1] & 0x7f, meta.data[2] & 0x7f,
                [&] (int index) { return all.getUnchecked (index)->getValue(); },
                [&] (int index, float position) { setFromAudioThread (*all.getUnchecked (index), position); },
                [&] (int index) {
                    const auto& shared = sharedTargets[static_cast<std::size_t> (index)];
                    if (shared.empty())
                        return index;
                    const auto at = std::clamp (juce::roundToInt (value (sharedSelector)), 0, static_cast<int> (shared.size()) - 1);
                    return shared[static_cast<std::size_t> (at)];
                },
                fine != nullptr && value (fine) > 0.5f,
                [&] (int index) { return midiFineByOf (dsp, all.getUnchecked (index)); });
}

PluginProcessor::~PluginProcessor() = default;

const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

// Without it the host is never told, and nothing the capsule sends arrives.
static_assert (! engine::midi::Sends<capsule::Capsule> || JucePlugin_ProducesMidiOutput, "This capsule has sendMidi: put NEEDS_MIDI_OUTPUT TRUE in CMakeLists.txt");

bool PluginProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool PluginProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double PluginProcessor::getTailLengthSeconds() const { return tailOf<capsule::Capsule>(); }

bool PluginProcessor::isSaved (const juce::String& id) { return savedIn<capsule::Capsule> (id); }

PluginProcessor::LiveValues PluginProcessor::liveValues()
{
    LiveValues list;
    collectLive (dsp, list);
#ifdef PLUGIN_DEBUG_LOG
    debugLog->pageTook (list);
#endif
    return list;
}

bool PluginProcessor::supportsOutboundEvents() { return engine::midi::Sends<capsule::Capsule>; }

void PluginProcessor::addOutboundEventsToQueue (const clap_output_events* out, const juce::MidiBuffer& midi, int offset)
{
    engine::midi::pushToClap (out, midi, offset);
}

void PluginProcessor::pageOpen (bool open)
{
#ifdef PLUGIN_DEBUG_LOG
    open = true;
#endif
    tellPageOpen (dsp, open);
}

int PluginProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram (int index)
{
    juce::ignoreUnused (index);
}

const juce::String PluginProcessor::getProgramName (int index)
{
    juce::ignoreUnused (index);
    // Steinberg's VST3 validator fails plugins whose single default program has no name
    return "Default";
}

void PluginProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused (index, newName);
}


//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, [[maybe_unused]] int samplesPerBlock)
{
    dsp.prepare (sampleRate, capsule::Capsule::read (getter()));
    dry.prepare (latencyOf<capsule::Capsule>());
#ifdef PLUGIN_DEBUG_LOG
    debugLog->prepared (sampleRate, samplesPerBlock);
#endif
}

void PluginProcessor::releaseResources() {}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto input = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::delayDry (juce::AudioBuffer<float>& buffer, bool hear) noexcept
{
    if constexpr (latencyOf<capsule::Capsule>() > 0)
    {
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto [l, r] = dry.tick (left[i], right[i]);
            if (hear)
            {
                left[i] = l;
                right[i] = r;
            }
        }
    }
    else
        juce::ignoreUnused (buffer, hear);
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept
#if defined(__clang__)
 #if __has_feature(realtime_sanitizer) && __has_cpp_attribute(clang::nonblocking)
    [[clang::nonblocking]]
 #endif
#endif
{
    juce::ScopedNoDenormals noDenormals;
    const auto samples = buffer.getNumSamples();
#ifdef PLUGIN_DEBUG_LOG
    debugLog->block (hostTime (getPlayHead()), samples);
#endif
    receiveMidi (midi);

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);
    // A mono input feeds both sides; from here on the buffer is stereo.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, samples);
    delayDry (buffer, false);
#ifdef PLUGIN_DEBUG_LOG
    const auto loudestIn = buffer.getMagnitude (0, samples);
#endif

    passTempo (dsp, getPlayHead());
    passHostTime (dsp, getPlayHead());
    engine::midi::passIn (dsp, midi);
    dsp.process (left, right, samples, capsule::Capsule::read (getter()));
    engine::midi::passOut (dsp, midi, samples, false);
#ifdef PLUGIN_DEBUG_LOG
    debugLog->levels (loudestIn, buffer.getMagnitude (0, samples));
    const engine::DebugLog::Because because { *debugLog, engine::debug::By::plugin };
#endif
    // all() is in the host's parameter order.
    passMoves (dsp, [this] (const auto& entry, float value) {
        const auto& all = values.all();
        const auto at = std::find_if (all.begin(), all.end(), [&] (const auto& v) { return v.first == &entry; });
        if (at != all.end())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (getParameters().getUnchecked (static_cast<int> (at - all.begin()))))
                setFromAudioThread (*p, p->convertTo0to1 (value));
    });
}

void PluginProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
#ifdef PLUGIN_DEBUG_LOG
    debugLog->block (hostTime (getPlayHead()), buffer.getNumSamples());
#endif
    // Learning and mapped controls still work while bypassed.
    receiveMidi (midi);
    // The capsule's DSP is not called: the input passes dry.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    delayDry (buffer, true);
    engine::midi::passOut (dsp, midi, buffer.getNumSamples(), true);
}

bool PluginProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty (schemaKey, schemaVersion, nullptr);
    if (auto xml = state.createXml())
    {
        for (auto* child = xml->getFirstChildElement(); child != nullptr;)
        {
            auto* next = child->getNextElement();
            if (!isSaved (child->getStringAttribute ("id")))
                xml->removeChildElement (child, true);
            child = next;
        }
        auto* map = xml->createNewChildElement (midiMapTag);
        if (learn.channel() != 0)
            map->setAttribute (midiChannelKey, learn.channel());
        for (const auto& m : learn.all())
        {
            const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (getParameters()[m.target]);
            if (ranged == nullptr)
                continue;
            auto* entry = map->createNewChildElement ("MAP");
            entry->setAttribute ("param", ranged->getParameterID());
            entry->setAttribute ("channel", engine::midiChannelOf (m.slot) + 1);
            entry->setAttribute ("cc", engine::midiControllerOf (m.slot));
        }
        copyXmlToBinary (*xml, destData);
        saveDataOf (dsp, destData);
    }
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    if (auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && isValidState (*xml))
    {
        // MIDI mappings: entries for unknown controls or out-of-range numbers are skipped.
        // A project saved without any is loaded as having none.
        std::vector<engine::MidiLearn::Mapping> mappings;
        auto channelOnly = 0;   // a project from before there was a choice hears them all
        if (auto* map = xml->getChildByName (midiMapTag))
        {
            channelOnly = map->getIntAttribute (midiChannelKey, 0);
            for (const auto* entry : map->getChildWithTagNameIterator ("MAP"))
            {
                const auto channel = entry->getIntAttribute ("channel", 0) - 1;
                const auto cc = entry->getIntAttribute ("cc", -1);
                const auto index = parameterIndex (entry->getStringAttribute ("param"));
                if (index >= 0 && channel >= 0 && channel < engine::midiChannels && cc >= 0 && cc < engine::midiControllers)
                    mappings.push_back ({ engine::midiSlot (channel, cc), index });
            }
            xml->removeChildElement (map, true);
        }
        learn.replace (mappings);
        learn.setChannel (channelOnly);

        // Drop parameters this build doesn't know, so they aren't saved again, and those a
        // project doesn't save: they keep their current values.
        for (auto* child = xml->getFirstChildElement(); child != nullptr;)
        {
            auto* next = child->getNextElement();
            const auto id = child->getStringAttribute ("id");
            if (!isSaved (id) || std::none_of (parameterBounds.begin(), parameterBounds.end(), [&] (const auto& b) { return id == b.id; }))
                xml->removeChildElement (child, true);
            child = next;
        }
#ifdef PLUGIN_DEBUG_LOG
        const engine::DebugLog::Because because { *debugLog, engine::debug::By::project };
#endif
        loadStateOf (dsp, data, static_cast<std::size_t> (sizeInBytes), *this, [&] { parameters.replaceState (juce::ValueTree::fromXml (*xml)); });
#ifdef PLUGIN_DEBUG_LOG
        debugLog->projectLoaded();
#endif
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
