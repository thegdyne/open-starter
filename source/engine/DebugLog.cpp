#include "DebugLog.h"

#ifdef PLUGIN_DEBUG_LOG

#include <BuildNumber.h>
#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <utility>

namespace engine
{
using debug::By;
using debug::What;

namespace
{
constexpr int linesPerSecond = 30, checksPerSecond = 2;

const char* nameOf (By by)
{
    switch (by)
    {
        case By::host: return "host";
        case By::panel: return "panel";
        case By::midi: return "midi";
        case By::plugin: return "plugin";
        case By::project: return "project";
    }
    return "";
}

const char* nameOf (What what)
{
    switch (what)
    {
        case What::parameter: return "parameter";
        case What::start: return "host start";
        case What::stop: return "host stop";
        case What::jump: return "host jump";
        case What::cycle: return "host cycle";
        case What::prepare: return "sample rate";
        case What::project: return "project loaded";
    }
    return "";
}

// A number as the log has it: a point for the decimals wherever the computer is, and nothing for one that isn't there.
juce::String number (double value)
{
    if (! debug::given (value))
        return {};
    std::ostringstream out;
    out.imbue (std::locale::classic());
    out.precision (9);
    out << value;
    return juce::String (out.str());
}

// Text that can't be taken for more than one column.
juce::String plain (const juce::String& text) { return text.replaceCharacters (",\"\r\n", "    ").trim(); }

void raise (std::atomic<float>& peak, float value) noexcept
{
    auto now = peak.load (std::memory_order_relaxed);
    while (value > now && ! peak.compare_exchange_weak (now, value, std::memory_order_relaxed)) {}
}

juce::File sessionFolder() { return juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("plugin-debug"); }
}

DebugLog::DebugLog (juce::AudioProcessor& owner, std::function<Live()> live, std::function<Readings()> readings)
    : processor (owner), askLive (std::move (live)), askReadings (std::move (readings)), held (static_cast<std::size_t> (owner.getParameters().size()))
{
    for (auto* p : processor.getParameters())
    {
        controls.push_back (dynamic_cast<juce::RangedAudioParameter*> (p));
        p->addListener (this);
    }
    startTimerHz (linesPerSecond);
}

DebugLog::~DebugLog()
{
    stopTimer();
    for (auto* p : processor.getParameters())
        p->removeListener (this);
}

//==============================================================================
// Any thread: nothing here locks, allocates or touches the file.

void DebugLog::add (What what, By by, double was, double now, int parameter) noexcept
{
    if (writing.load (std::memory_order_acquire))
        queue.push ({ juce::Time::getHighResolutionTicks(), hostBeat.load (std::memory_order_relaxed), was, now, parameter, what, by });
}

void DebugLog::block (const HostTime& time, int samples) noexcept
{
    const auto put = [] (std::atomic<double>& to, const std::optional<double>& v) { to.store (v.value_or (debug::none), std::memory_order_relaxed); };
    put (hostBeat, time.beats);
    put (hostBpm, time.bpm);
    put (hostBar, time.barStart);
    put (cycleFrom, time.cycle ? std::optional (time.cycle->from) : std::nullopt);
    put (cycleTo, time.cycle ? std::optional (time.cycle->to) : std::nullopt);
    meterTop.store (time.meter ? time.meter->top : 0, std::memory_order_relaxed);
    meterBottom.store (time.meter ? time.meter->bottom : 0, std::memory_order_relaxed);
    hostPlaying.store (time.playing, std::memory_order_relaxed);
    if (const auto seen = watch.block (time, samples))
        add (seen->what, By::host, seen->was, seen->now);
    samplesDone.fetch_add (samples, std::memory_order_relaxed);
}

void DebugLog::levels (float in, float out) noexcept
{
    raise (inPeak, in);
    raise (outPeak, out);
}

void DebugLog::prepared (double rate, int blockSize) noexcept
{
    const auto was = sampleRate.exchange (rate, std::memory_order_relaxed);
    maxBlock.store (blockSize, std::memory_order_relaxed);
    watch.prepare (rate);
    add (What::prepare, By::host, was > 0.0 ? was : debug::none, rate);
}

void DebugLog::projectLoaded() noexcept { add (What::project, By::project, debug::none, debug::none); }

void DebugLog::parameterValueChanged (int index, float value)
{
    auto by = held[static_cast<std::size_t> (index)].load (std::memory_order_relaxed) ? By::panel : By::host;
    const auto thread = juce::Thread::getCurrentThreadId();
    for (const auto& cause : causes)
        if (cause.thread.load (std::memory_order_acquire) == thread)
            by = cause.by.load (std::memory_order_relaxed);
    add (What::parameter, by, debug::none, static_cast<double> (value), index);
}

void DebugLog::parameterGestureChanged (int index, bool starting)
{
    held[static_cast<std::size_t> (index)].store (starting, std::memory_order_relaxed);
}

//==============================================================================
// The message thread from here on.

void DebugLog::pageTook (const Live& live)
{
    if (! file.is_open())
        return;
    pageLive = live;
    liveAt = juce::Time::getHighResolutionTicks();
}

void DebugLog::timerCallback()
{
    // The script ends a session by moving the folder away; the next one gets a new file.
    if (--untilCheck <= 0)
    {
        untilCheck = linesPerSecond / checksPerSecond;
        if (file.is_open() && ! path.existsAsFile())
        {
            writing.store (false, std::memory_order_release);
            file.close();
        }
        if (! file.is_open() && sampleRate.load (std::memory_order_relaxed) > 0.0 && sessionFolder().isDirectory())
            open();
    }
    if (! file.is_open())
        return;

    // With the window closed (or its page not answering) nothing else asks the capsule, so the log does.
    const auto pageAge = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - liveAt);
    if (pageAge > 0.2)
        pageLive = askLive();
    const auto readings = askReadings();
    fit (pageLive, readings);
    writeEvents();
    writeReadings (readings);
    writeWindow();
    writeState (pageLive, readings);
    file.flush();
}

void DebugLog::open()
{
    const auto now = juce::Time::getCurrentTime();
    path = sessionFolder().getChildFile (juce::File::createLegalFileName (juce::String (JucePlugin_Name)) + " " + now.formatted ("%H%M%S") + " "
                                         + juce::Uuid().toString().substring (0, 4) + ".csv");
    file.clear();
    file.open (path.getFullPathName().toStdString(), std::ios::out | std::ios::trunc);
    if (! file.is_open())
        return;

    openedAt = juce::Time::getHighResolutionTicks();
    liveAt = 0;
    line = 1;
    columnCount = 0;
    lists.clear();
    readingNames.clear();
    lastStates.clear();
    lastScreen = "?";
    lastValues.clear();
    for (const auto* p : controls)
        lastValues.push_back (p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f);
    // Anything left from the last session.
    for (debug::Event old; queue.pop (old);) {}
    queue.takeLost();

    comment ("plugin", JucePlugin_Name);
    comment ("version", JucePlugin_VersionString);
    comment ("build", buildNumber);
    comment ("format", juce::AudioProcessor::getWrapperTypeDescription (processor.wrapperType));
    comment ("host", juce::PluginHostType().getHostDescription());
    comment ("host file", juce::File::getSpecialLocation (juce::File::hostApplicationPath).getFullPathName());
    comment ("system", juce::SystemStats::getOperatingSystemName());
    comment ("sample rate", number (sampleRate.load (std::memory_order_relaxed)));
    comment ("block size", juce::String (maxBlock.load (std::memory_order_relaxed)));
    comment ("started", now.toISO8601 (true));
    writing.store (true, std::memory_order_release);
}

// Makes room for every list and reading: columns are only ever added, so an earlier line keeps its meaning.
void DebugLog::fit (const Live& live, const Readings& readings)
{
    auto changed = columnCount == 0;
    for (const auto& [name, values] : live)
    {
        const auto needs = static_cast<int> (values.size()) > widest ? wide : static_cast<int> (values.size());
        const auto at = std::find_if (lists.begin(), lists.end(), [&wanted = name] (const auto& l) { return l.name == wanted; });
        if (at == lists.end())
            lists.push_back ({ name, needs });
        else if (at->columns != wide && (needs == wide || needs > at->columns))
            at->columns = needs;
        else
            continue;
        changed = true;
    }
    for (const auto& r : readings)
        if (std::find (readingNames.begin(), readingNames.end(), r.name) == readingNames.end())
        {
            readingNames.push_back (r.name);
            changed = true;
        }
    if (changed)
        writeColumns();
}

void DebugLog::writeColumns()
{
    juce::StringArray names { "line", "time_s", "row", "what", "by", "was", "now", "song_beat",
                              "playing", "bpm", "bar_start", "meter", "cycle_from", "cycle_to", "samples", "in_peak", "out_peak" };
    for (const auto* p : controls)
        names.add (p != nullptr ? "param." + p->getParameterID() : juce::String ("param"));
    for (const auto& l : lists)
    {
        if (l.columns == wide)
            names.add ("live." + plain (l.name) + ".peak");
        else
            for (int i = 1; i <= l.columns; ++i)
                names.add ("live." + plain (l.name) + "." + juce::String (i));
    }
    for (const auto& name : readingNames)
        names.add ("own." + plain (name));
    columnCount = static_cast<std::size_t> (names.size());
    file << names.joinIntoString (",");
    endLine();
}

void DebugLog::writeEvents()
{
    for (debug::Event e; queue.pop (e);)
    {
        if (e.what != What::parameter)
        {
            writeEvent ("event", nameOf (e.what), nameOf (e.by), number (e.was), number (e.now), e.beat, e.ticks);
            continue;
        }
        const auto index = static_cast<std::size_t> (e.parameter);
        const auto* p = index < controls.size() ? controls[index] : nullptr;
        if (p == nullptr)
            continue;
        const auto now = p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, static_cast<float> (e.now)));
        const auto was = std::exchange (lastValues[index], now);
        if (juce::exactlyEqual (was, now))
            continue;   // a host may send a value again
        // A switch or a stepped knob is something happening; a smooth one is a move.
        const auto* row = p->getNormalisableRange().interval > 0.0f ? "event" : "knob";
        writeEvent (row, p->getParameterID(), nameOf (e.by), number (was), number (now), e.beat, e.ticks);
    }
    if (const auto lost = queue.takeLost(); lost > 0)
        writeEvent ("event", "events lost", "", {}, juce::String (lost), debug::none, juce::Time::getHighResolutionTicks());
}

void DebugLog::writeReadings (const Readings& readings)
{
    for (const auto& r : readings)
    {
        if (! r.state)
            continue;
        const auto [at, first] = lastStates.try_emplace (r.name, r.value);
        if (first)
            continue;
        if (const auto was = std::exchange (at->second, r.value); ! juce::exactlyEqual (was, r.value))
            writeEvent ("event", r.name, "plugin", number (was), number (r.value), hostBeat.load (std::memory_order_relaxed), juce::Time::getHighResolutionTicks());
    }
}

// Where the plugin's window is, as "x y width height" of its screen, or "closed": what the script takes pictures of.
void DebugLog::writeWindow()
{
    const auto now = screen();
    if (now == lastScreen)
        return;
    writeEvent ("event", "window", "", lastScreen == "?" ? juce::String() : lastScreen, now, hostBeat.load (std::memory_order_relaxed), juce::Time::getHighResolutionTicks());
    lastScreen = now;
}

juce::String DebugLog::screen() const
{
    const auto* editor = processor.getActiveEditor();
    if (editor == nullptr || ! editor->isShowing())
        return "closed";
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (editor->getScreenBounds());
    if (display == nullptr)
        return "unknown";
    const auto area = display->logicalBounds.toNearestInt();
    return juce::String (area.getX()) + " " + juce::String (area.getY()) + " " + juce::String (area.getWidth()) + " " + juce::String (area.getHeight());
}

void DebugLog::writeEvent (const char* row, const juce::String& what, const char* by, const juce::String& was, const juce::String& now, double beat, std::int64_t ticks)
{
    juce::StringArray cells { juce::String (line), number (seconds (ticks)), row, plain (what), by, plain (was), plain (now), number (beat) };
    while (static_cast<std::size_t> (cells.size()) < columnCount)
        cells.add ({});
    file << cells.joinIntoString (",");
    endLine();
}

void DebugLog::writeState (const Live& live, const Readings& readings)
{
    const auto of = [] (const std::atomic<double>& v) { return number (v.load (std::memory_order_relaxed)); };
    const auto top = meterTop.load (std::memory_order_relaxed), bottom = meterBottom.load (std::memory_order_relaxed);
    juce::StringArray cells { juce::String (line), number (seconds (juce::Time::getHighResolutionTicks())), "state", "", "", "", "", of (hostBeat),
                              hostPlaying.load (std::memory_order_relaxed) ? "1" : "0", of (hostBpm), of (hostBar),
                              top > 0 ? juce::String (top) + "/" + juce::String (bottom) : juce::String(), of (cycleFrom), of (cycleTo),
                              juce::String (static_cast<juce::int64> (samplesDone.load (std::memory_order_relaxed))),
                              number (static_cast<double> (inPeak.exchange (0.0f, std::memory_order_relaxed))),
                              number (static_cast<double> (outPeak.exchange (0.0f, std::memory_order_relaxed))) };
    for (const auto* p : controls)
        cells.add (p != nullptr ? number (static_cast<double> (p->convertFrom0to1 (p->getValue()))) : juce::String());
    for (const auto& l : lists)
    {
        const auto at = std::find_if (live.begin(), live.end(), [&] (const auto& entry) { return entry.first == l.name; });
        if (l.columns == wide)
        {
            auto peak = 0.0f;
            if (at != live.end())
                for (const auto v : at->second)
                    peak = std::max (peak, std::abs (v));
            cells.add (number (static_cast<double> (peak)));
            continue;
        }
        for (int i = 0; i < l.columns; ++i)
            cells.add (at != live.end() && static_cast<std::size_t> (i) < at->second.size() ? number (static_cast<double> (at->second[static_cast<std::size_t> (i)]))
                                                                                         : juce::String());
    }
    for (const auto& name : readingNames)
    {
        const auto at = std::find_if (readings.begin(), readings.end(), [&] (const auto& r) { return r.name == name; });
        cells.add (at != readings.end() ? number (at->value) : juce::String());
    }
    file << cells.joinIntoString (",");
    endLine();
}

void DebugLog::comment (const juce::String& name, const juce::String& value)
{
    file << "# " << name << ": " << value;
    endLine();
}

void DebugLog::endLine()
{
    file << '\n';
    ++line;
}

double DebugLog::seconds (std::int64_t ticks) const { return juce::Time::highResolutionTicksToSeconds (ticks - openedAt); }
}

#endif
