#pragma once

#ifdef PLUGIN_DEBUG_LOG

#include "DebugEvents.h"
#include <atomic>
#include <fstream>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <string>
#include <vector>

// The log of a play test, for scripts/debug-session.sh. Only in a build made with scripts/build-local.sh --debug: without
// PLUGIN_DEBUG_LOG none of this is compiled.
//
// It writes only while the folder ~/Desktop/plugin-debug exists, which the script makes and takes away: one file for each
// copy of the plugin, with or without its window open. The message thread writes the file, 30 times a second. Other
// threads only add to a queue and set atomics.
//
// The file (docs/ARCHITECTURE.md, Debug sessions): lines starting with # say what was recorded; a line starting with
// "line," names the columns, again if there are more of them later; then one line for each thing that happened (row is
// event, or knob for a knob that moves smoothly) and one for how everything stood (row is state).
namespace engine
{
class DebugLog final : private juce::Timer,
                       private juce::AudioProcessorParameter::Listener
{
public:
    // The capsule's lists for its page, and its own readings (its debug()): one that is a state has its changes noted.
    using Live = std::vector<std::pair<juce::String, std::vector<float>>>;
    struct Reading
    {
        juce::String name;
        double value = 0.0;
        bool state = false;
    };
    using Readings = std::vector<Reading>;

    DebugLog (juce::AudioProcessor&, std::function<Live()> live, std::function<Readings()> readings);
    ~DebugLog() override;

    // Audio thread. Each block: what the host says, before anything else, then how loud it came in and went out.
    void block (const HostTime&, int samples) noexcept;
    void levels (float in, float out) noexcept;

    // Before playing, with processing held off.
    void prepared (double rate, int blockSize) noexcept;
    // A project's settings have been put back.
    void projectLoaded() noexcept;

    // While one of these exists, parameters that its thread changes are put down to `by`.
    class Because
    {
    public:
        Because (DebugLog& owner, debug::By by) noexcept : slot (owner.causes[by == debug::By::project ? 1 : 0])
        {
            slot.by.store (by, std::memory_order_relaxed);
            slot.thread.store (juce::Thread::getCurrentThreadId(), std::memory_order_release);
        }
        ~Because() { slot.thread.store (nullptr, std::memory_order_release); }
        Because (const Because&) = delete;
        Because& operator= (const Because&) = delete;

    private:
        struct Slot
        {
            std::atomic<juce::Thread::ThreadID> thread { nullptr };
            std::atomic<debug::By> by { debug::By::host };
        };
        friend class DebugLog;
        Slot& slot;
    };

    // The page was given these. Asking the capsule again would take its peaks from the page, so the log uses them.
    void pageTook (const Live&);

private:
    struct List
    {
        juce::String name;
        int columns = 0;   // `wide`: too long to log, so its loudest value only
    };
    static constexpr int wide = -1, widest = 16;

    void parameterValueChanged (int index, float value) override;
    void parameterGestureChanged (int index, bool starting) override;
    void timerCallback() override;

    void add (debug::What, debug::By, double was, double now, int parameter = -1) noexcept;
    void open();
    void fit (const Live&, const Readings&);
    void writeColumns();
    void writeEvents();
    void writeReadings (const Readings&);
    void writeWindow();
    void writeState (const Live&, const Readings&);
    void writeEvent (const char* row, const juce::String& what, const char* by, const juce::String& was, const juce::String& now, double beat, std::int64_t ticks);
    void comment (const juce::String& name, const juce::String& value);
    void endLine();
    juce::String screen() const;
    double seconds (std::int64_t ticks) const;

    juce::AudioProcessor& processor;
    std::function<Live()> askLive;
    std::function<Readings()> askReadings;
    std::vector<juce::RangedAudioParameter*> controls;

    // Any thread.
    std::atomic<bool> writing { false };
    debug::Queue<8192> queue;
    std::array<Because::Slot, 2> causes;   // the audio thread's, and a project loading
    std::vector<std::atomic<bool>> held;   // the panel has hold of this control

    // Set by the audio thread.
    debug::HostWatch watch;
    std::atomic<bool> hostPlaying { false };
    std::atomic<double> hostBeat { debug::none }, hostBpm { debug::none }, hostBar { debug::none };
    std::atomic<double> cycleFrom { debug::none }, cycleTo { debug::none };
    std::atomic<int> meterTop { 0 }, meterBottom { 0 };
    std::atomic<std::int64_t> samplesDone { 0 };
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<double> sampleRate { 0.0 };
    std::atomic<int> maxBlock { 0 };

    // Message thread.
    std::ofstream file;
    juce::File path;
    std::int64_t openedAt = 0, liveAt = 0;
    int line = 1, untilCheck = 0;
    std::size_t columnCount = 0;
    Live pageLive;
    std::vector<List> lists;
    std::vector<juce::String> readingNames;
    std::vector<float> lastValues;
    std::map<juce::String, double> lastStates;
    juce::String lastScreen;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DebugLog)
};
}

#endif
