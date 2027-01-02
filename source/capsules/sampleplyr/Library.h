#pragma once

#include "Player.h"
#include <atomic>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <mutex>

// The samples and the plans: reads the folders and deals the plans on a thread of its own, and hands the audio thread a finished World.
//
// The samples: one folder for each beat, called by its number, in
//   ~/.config/SamplePLYR/samples on Linux, ~/Library/SamplePLYR/samples on a Mac (or SAMPLEPLYR_SAMPLES)
// The beats, for their lengths and where their drums change: SeedPLYR's own file, beats.json in
//   ~/.config/Seed Player on Linux, ~/Library/Seed Player on a Mac (or SEED_PLAYER_BEATS)
// Without that file each folder is a beat of 192 bars that never changes.
namespace capsule
{
class Library final : private juce::Thread
{
public:
    Library() : juce::Thread ("SamplePLYR library")
    {
        formats.registerBasicFormats();
        worlds.push_back (std::make_unique<World>());
        current.store (worlds.back().get(), std::memory_order_release);
    }
    ~Library() override { stopThread (10000); }

    void begin()
    {
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
    }

    // ---- the audio thread
    const World& world() const noexcept { return *current.load (std::memory_order_acquire); }
    // Nothing older than this is used any more.
    void finishedWithOlder (const World& w) noexcept { finished.store (&w, std::memory_order_release); }
    void deal (int track) noexcept { ask (dealAgain, track, 0); }
    void goBack (int track) noexcept { ask (back, track, 0); }
    void leaveOut (int track, int sample) noexcept { ask (leave, track, sample); }
    void lookAgain() noexcept { ask (look, 0, 0); }
    void setTempo (double bpm) noexcept { tempo.store (bpm, std::memory_order_relaxed); }

    // ---- any other thread
    // Does what has been asked for now, where it is called. The thread does this by itself; tests call it.
    void settle()
    {
        const std::scoped_lock lock (working);
        work();
    }
    // What the page shows, held still while it reads it.
    template <typename See>
    void look_at (See&& see) const
    {
        const std::scoped_lock lock (publishing);
        see (*worlds.back());
    }

    // The plans as they are, so that a project opens with them whatever the folders hold by then.
    juce::String save() const
    {
        const std::scoped_lock lock (publishing);
        auto tracks = saved;
        for (const auto& t : worlds.back()->tracks)
            tracks[t.number] = keep (t);
        juce::DynamicObject::Ptr all = new juce::DynamicObject();
        for (const auto& [number, k] : tracks)
        {
            juce::DynamicObject::Ptr one = new juce::DynamicObject();
            one->setProperty ("seed", static_cast<int> (k.seed));
            juce::Array<juce::var> out, plays;
            for (const auto& n : k.leftOut)
                out.add (juce::String::fromUTF8 (n.c_str()));
            for (const auto& p : k.plays)
                plays.add (juce::Array<juce::var> { juce::String::fromUTF8 (p.name.c_str()), p.bar, p.length });
            one->setProperty ("out", out);
            one->setProperty ("plan", plays);
            all->setProperty (juce::String (number), one.get());
        }
        return juce::JSON::toString (juce::var (all.get()), true);
    }
    void load (const juce::String& text)
    {
        std::map<int, Kept> tracks;
        const auto file = juce::JSON::parse (text);
        if (const auto* all = file.getDynamicObject())
            for (const auto& entry : all->getProperties())
            {
                Kept k;
                k.seed = static_cast<std::uint32_t> (std::max (1, static_cast<int> (entry.value["seed"])));
                if (const auto* out = entry.value["out"].getArray())
                    for (const auto& n : *out)
                        k.leftOut.push_back (n.toString().toStdString());
                if (const auto* plays = entry.value["plan"].getArray())
                    for (const auto& p : *plays)
                        if (p.size() == 3)
                            k.plays.push_back ({ p[0].toString().toStdString(), static_cast<int> (p[1]), static_cast<double> (p[2]) });
                tracks[entry.name.toString().getIntValue()] = std::move (k);
            }
        {
            const std::scoped_lock lock (publishing);
            saved = std::move (tracks);
        }
        isLoaded.store (true, std::memory_order_release);
    }

private:
    enum What { dealAgain, back, leave, look };
    struct Ask
    {
        int what = 0, track = 0, sample = 0;
    };
    struct KeptPlay
    {
        std::string name;
        int bar = 0;
        double length = 0.0;
    };
    struct Kept
    {
        std::uint32_t seed = 1;
        std::vector<std::string> leftOut;
        std::vector<KeptPlay> plays;
    };

    static std::size_t index (int i) noexcept { return static_cast<std::size_t> (i); }

    void ask (int what, int track, int sample) noexcept
    {
        const auto at = askedFor.load (std::memory_order_relaxed);
        if (at - taken.load (std::memory_order_acquire) >= asks.size())
            return;
        asks[at % asks.size()] = { what, track, sample };
        askedFor.store (at + 1, std::memory_order_release);
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            settle();
            wait (15);
        }
    }

    void work()
    {
        // What the audio thread has finished with goes.
        if (const auto* w = finished.load (std::memory_order_acquire))
        {
            const std::scoped_lock lock (publishing);
            while (worlds.size() > 1 && worlds.front().get() != w
                   && std::any_of (worlds.begin(), worlds.end(), [&] (const auto& p) { return p.get() == w; }))
                worlds.erase (worlds.begin());
        }

        const bool isOpened = isLoaded.exchange (false, std::memory_order_acq_rel);
        bool isStale = ! hasLooked;
        std::unique_ptr<World> next;
        const auto change = [&]() -> World& {
            if (next == nullptr)
            {
                const std::scoped_lock lock (publishing);
                next = std::make_unique<World> (*worlds.back());
            }
            return *next;
        };
        while (taken.load (std::memory_order_relaxed) != askedFor.load (std::memory_order_acquire))
        {
            const auto at = taken.load (std::memory_order_relaxed);
            const auto a = asks[at % asks.size()];
            taken.store (at + 1, std::memory_order_release);
            if (a.what == look)
            {
                isStale = true;
                continue;
            }
            if (a.track < 0 || a.track >= static_cast<int> (change().tracks.size()))
                continue;
            auto& t = change().tracks[index (a.track)];
            auto& past = before[t.number];
            if (a.what == dealAgain && ! t.samples.empty())
            {
                past.push_back (keep (t));
                if (past.size() > 50)
                    past.erase (past.begin());
                const auto old = t.seed;
                while (t.seed == old)
                    t.seed = 1u + static_cast<std::uint32_t> (dice.nextInt (999));
                dealTo (t);
            }
            else if (a.what == back && ! past.empty())
            {
                const auto out = t.isLeftOut;   // what is left out is his choice of samples, not part of a plan
                restore (t, past.back());
                t.isLeftOut = out;
                past.pop_back();
            }
            else if (a.what == leave && a.sample >= 0 && a.sample < static_cast<int> (t.samples.size()))
                t.isLeftOut.flip (index (a.sample));
            t.canGoBack = ! past.empty();
        }
        if (isStale)
        {
            hasLooked = true;
            if (isOpened)
                before.clear();
            next = read (isOpened);
        }
        else if (isOpened)
        {
            before.clear();
            for (auto& t : change().tracks)
            {
                t.canGoBack = false;
                bring (t, {});
            }
        }
        if (next != nullptr)
        {
            const std::scoped_lock lock (publishing);
            worlds.push_back (std::move (next));
            current.store (worlds.back().get(), std::memory_order_release);
        }
    }

    double bpmFor (const Track& t) const noexcept
    {
        const auto given = tempo.load (std::memory_order_relaxed);
        return given > 0.0 ? given : t.bpm;
    }
    void dealTo (Track& t) const
    {
        std::vector<plan::Item> pool;
        for (std::size_t i = 0; i < t.samples.size(); ++i)
            if (! t.isLeftOut[i])
                pool.push_back ({ static_cast<int> (i), t.samples[i]->seconds * bpmFor (t) / 240.0 });
        t.deal = plan::deal (pool, t.seed, t.bars, t.changes);
        if (t.deal.size() > mostPlays)
            t.deal.resize (mostPlays);
    }

    static Kept keep (const Track& t)
    {
        Kept k { t.seed, {}, {} };
        for (std::size_t i = 0; i < t.samples.size(); ++i)
            if (t.isLeftOut[i])
                k.leftOut.push_back (t.samples[i]->name);
        for (const auto& p : t.deal)
            k.plays.push_back ({ t.samples[index (p.id)]->name, p.bar, p.length });
        return k;
    }
    // A plan that was kept. A sample that isn't there any more is left out of it, and nothing else moves. New ones wait for New.
    static void restore (Track& t, const Kept& k)
    {
        const auto named = [&] (const std::string& name) {
            const auto at = std::find_if (t.samples.begin(), t.samples.end(), [&] (const auto& s) { return s->name == name; });
            return at == t.samples.end() ? -1 : static_cast<int> (at - t.samples.begin());
        };
        t.seed = k.seed;
        t.isLeftOut.reset();
        t.deal.clear();
        for (const auto& n : k.leftOut)
            if (const auto i = named (n); i >= 0)
                t.isLeftOut.set (index (i));
        for (const auto& p : k.plays)
            if (const auto i = named (p.name); i >= 0 && p.bar >= 0 && p.length > 0.0 && t.deal.size() < mostPlays)
                t.deal.push_back ({ i, p.bar, p.length });
    }
    // The project's plan if it has one, or what it was before the folders were read again, or a new one.
    void bring (Track& t, const std::map<int, Kept>& was)
    {
        t.seed = 1u + static_cast<std::uint32_t> (dice.nextInt (999));
        {
            const std::scoped_lock lock (publishing);
            if (const auto k = saved.find (t.number); k != saved.end())
            {
                restore (t, k->second);
                saved.erase (k);
            }
            else if (const auto w = was.find (t.number); w != was.end())
                restore (t, w->second);
            else
            {
                t.isLeftOut.reset();
                t.deal.clear();
            }
        }
        if (t.deal.empty())
            dealTo (t);
    }

    static juce::File folderFor (const char* variable, const char* name, const char* inside)
    {
        const auto named = juce::SystemStats::getEnvironmentVariable (variable, {});
        return named.isNotEmpty() ? juce::File (named) : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile (name).getChildFile (inside);
    }

    std::unique_ptr<World> read (bool isOpened)
    {
        std::map<int, Kept> was;
        std::map<juce::String, std::pair<juce::Time, std::shared_ptr<const Sample>>> held;
        held.swap (files);
        if (! isOpened)
        {
            const std::scoped_lock lock (publishing);
            for (const auto& t : worlds.back()->tracks)
                was[t.number] = keep (t);
        }
        const auto folder = folderFor ("SAMPLEPLYR_SAMPLES", "SamplePLYR", "samples");
        auto next = std::make_unique<World>();
        next->tracks = readBeats (folderFor ("SEED_PLAYER_BEATS", "Seed Player", "beats.json"));
        if (next->tracks.empty())
        {
            for (const auto& f : folder.findChildFiles (juce::File::findDirectories, false))
                if (const auto number = f.getFileName().getIntValue(); number > 0 && next->tracks.size() < mostTracks)
                {
                    Track t;
                    t.number = number;
                    t.bars = 192;
                    next->tracks.push_back (std::move (t));
                }
            std::sort (next->tracks.begin(), next->tracks.end(), [] (const Track& a, const Track& b) { return a.number < b.number; });
        }
        next->state = World::noSamples;
        for (auto& t : next->tracks)
        {
            auto found = folder.getChildFile (juce::String (t.number)).findChildFiles (juce::File::findFiles, false);
            found.sort();
            for (const auto& f : found)
            {
                if (threadShouldExit() || t.samples.size() >= mostSamples)
                    break;
                if (f.getFileName().startsWithChar ('.'))
                    continue;
                const auto path = f.getFullPathName();
                const auto time = f.getLastModificationTime();
                auto& here = files[path];
                if (const auto h = held.find (path); h != held.end() && h->second.first == time)
                    here = h->second;
                else
                    here = { time, readSample (f) };
                if (here.second != nullptr)
                    t.samples.push_back (here.second);
            }
            if (! t.samples.empty())
                next->state = World::ready;
            bring (t, was);
        }
        return next;
    }

    std::shared_ptr<const Sample> readSample (const juce::File& file)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples < 1 || reader->lengthInSamples > static_cast<juce::int64> (reader->sampleRate * 600.0))
            return nullptr;
        auto s = std::make_shared<Sample>();
        s->name = file.getFileNameWithoutExtension().toStdString();
        s->rate = reader->sampleRate;
        s->channels = reader->numChannels > 1 ? 2 : 1;
        const auto total = static_cast<int> (reader->lengthInSamples);
        s->data.resize (static_cast<std::size_t> (total) * index (s->channels));
        juce::AudioBuffer<float> part (s->channels, 65536);
        for (int at = 0; at < total; at += part.getNumSamples())
        {
            const auto n = std::min (part.getNumSamples(), total - at);
            part.clear();
            reader->read (&part, 0, n, at, true, s->channels > 1);
            for (int c = 0; c < s->channels; ++c)
                for (int i = 0; i < n; ++i)
                    s->data[static_cast<std::size_t> (at + i) * index (s->channels) + index (c)] = static_cast<std::int16_t> (std::lround (std::clamp (part.getSample (c, i), -1.0f, 1.0f) * 32767.0f));
        }
        return measure (*s) ? s : nullptr;
    }

    static std::vector<Track> readBeats (const juce::File& file)
    {
        std::vector<Track> tracks;
        const auto parsed = juce::JSON::parse (file.loadFileAsString());
        const auto* beats = parsed["beats"].getDynamicObject();
        if (beats == nullptr)
            return tracks;
        std::vector<int> order;
        if (const auto* set = parsed["set"].getArray())
            for (const auto& one : *set)
                order.push_back (static_cast<int> (one[0]));
        else
            for (const auto& one : beats->getProperties())
                order.push_back (one.name.toString().getIntValue());
        static const std::array<std::vector<const char*>, 4> lanes { { { "kick" }, { "snare", "layer" }, { "snare 2" }, { "hat", "open hat" } } };
        for (const auto number : order)
        {
            const auto beat = parsed["beats"][juce::Identifier (juce::String (number))];
            const auto bars = static_cast<int> (beat["bars"]);
            if (number < 1 || number > 127 || bars < 1 || bars > 16000 || tracks.size() >= mostTracks)
                continue;
            Track t;
            t.number = number;
            t.bars = bars;
            if (const auto bpm = static_cast<double> (beat["bpm"]); bpm > 20.0)
                t.bpm = bpm;
            std::array<std::vector<bool>, 4> plays;
            for (std::size_t d = 0; d < lanes.size(); ++d)
            {
                plays[d].assign (index (bars), false);
                for (const auto* lane : lanes[d])
                    if (const auto* hits = beat["clean"][juce::Identifier (lane)].getArray())
                        for (const auto& hit : *hits)
                            if (const auto bar = (static_cast<int> (hit[0]) - 1) / 16; static_cast<int> (hit[0]) > 0 && bar < bars)
                                plays[d][index (bar)] = true;
            }
            t.changes = plan::changesOf (plays);
            tracks.push_back (std::move (t));
        }
        return tracks;
    }

    juce::AudioFormatManager formats;
    juce::Random dice;
    std::map<juce::String, std::pair<juce::Time, std::shared_ptr<const Sample>>> files;   // read already, so looking again is quick
    std::map<int, std::vector<Kept>> before;     // for Back, by beat
    bool hasLooked = false;

    std::mutex working;                          // one at a time in work()
    mutable std::mutex publishing;               // worlds and saved. Never held for long, and never by the audio thread
    std::vector<std::unique_ptr<World>> worlds;  // the last is the one in use
    std::map<int, Kept> saved;                   // from a project, until its beat is read
    std::atomic<const World*> current { nullptr }, finished { nullptr };
    std::atomic<bool> isLoaded { false };
    std::atomic<double> tempo { 0.0 };
    std::array<Ask, 32> asks {};
    std::atomic<std::uint32_t> askedFor { 0 }, taken { 0 };
};
}
