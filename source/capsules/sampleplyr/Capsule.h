#pragma once

#include "../../library/rumination-lab/sound/Reverb.h"
#include "Library.h"
#include "Parameters.h"
#include <atomic>

// SamplePLYR: plays samples over a beat, one at a time, where the beat's own drums come in and drop out. SeedPLYR tells it which beat and
// which bar (Player.h); on its own it counts from where the host starts. Audio that comes in passes through under it.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 960;
inline constexpr int editorHeight = 760;

struct Settings
{
    float amount = param::amount.defaultValue, space = param::space.defaultValue;
    int hear = 0, leave = 0, beat = param::beat.defaultIndex;
    bool fresh = false, back = false, look = false, out = false;
};

class Capsule
{
public:
    static constexpr double tailSeconds = 4.0;
    // A project opens with the samples in, and nothing pressed.
    static constexpr std::array notSaved { param::hear.id, param::leave.id, param::fresh.id, param::back.id, param::look.id, param::out.id };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto step = [&] (const auto& p) { return static_cast<int> (std::lround (static_cast<float> (get (p)))); };
        const auto isOn = [&] (const auto& p) { return get (p) > 0.5f; };
        Settings s;
        s.amount = get (param::amount);
        s.space = get (param::space);
        s.hear = step (param::hear);
        s.leave = step (param::leave);
        s.beat = step (param::beat);
        s.fresh = isOn (param::fresh);
        s.back = isOn (param::back);
        s.look = isOn (param::look);
        s.out = isOn (param::out);
        return s;
    }

    void prepare (double sampleRate, const Settings& settings)
    {
        rate = sampleRate;
        player.prepare (sampleRate, settings.beat);
        rumination::Reverb::Settings hall;
        hall.type = 3;
        reverb.set (hall);
        reverb.prepare (sampleRate);
        reverb.set (hall);
        wet = wetFor (settings);
        quiet = 1.0e9;
        last = settings;
        library.begin();
    }

    void setHostTime (const engine::HostTime& given) noexcept
    {
        time = given;
        if (given.bpm && *given.bpm > 0.0)
            library.setTempo (*given.bpm);
    }

    void noteIn (int channel, int note, int velocity) noexcept { player.heardNote (channel, note, velocity); }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        const auto& world = library.world();
        const auto track = player.where().track;
        Player::Asked asked;
        asked.amount = static_cast<double> (settings.amount) / 100.0;
        asked.isOut = settings.out;
        if (settings.hear > 0 && last.hear == 0)
            asked.hear = settings.hear - 1;
        if (settings.beat != last.beat && settings.beat != track)
            asked.track = settings.beat;
        if (settings.leave > 0 && last.leave == 0)
            library.leaveOut (track, settings.leave - 1);
        if (settings.fresh && ! last.fresh)
            library.deal (track);
        if (settings.back && ! last.back)
            library.goBack (track);
        if (settings.look && ! last.look)
            library.lookAgain();
        last = settings;

        // In pieces, for the reverb's own copy of the samples. Time goes on by as much.
        auto there = time;
        const auto each = time.bpm ? *time.bpm / 60.0 / rate : 0.0;
        for (int at = 0; at < samples;)
        {
            const auto n = std::min (samples - at, static_cast<int> (dryLeft.size()));
            std::fill_n (dryLeft.begin(), n, 0.0f);
            std::fill_n (dryRight.begin(), n, 0.0f);
            player.run (world, there, asked, dryLeft.data(), dryRight.data(), n);
            addSpace (settings, left + at, right + at, n);
            asked.hear = asked.track = -1;
            if (there.beats)
                *there.beats += n * each;
            at += n;
        }
        if (player.isSettled())
            library.finishedWithOlder (world);
        show();
    }

    // Lets go of what was pressed, and shows the beat that is playing.
    template <typename Out>
    void takeMoves (Out&& out) noexcept
    {
        if (last.hear > 0)
            out (param::hear, 0.0f);
        if (last.leave > 0)
            out (param::leave, 0.0f);
        if (last.fresh)
            out (param::fresh, 0.0f);
        if (last.back)
            out (param::back, 0.0f);
        if (last.look)
            out (param::look, 0.0f);
        if (const auto track = player.where().track; track != last.beat && library.world().tracks.size() > 0)
            out (param::beat, static_cast<float> (track));
    }

    void saveData (std::vector<std::uint8_t>& to) const
    {
        const auto text = library.save();
        const auto* from = reinterpret_cast<const std::uint8_t*> (text.toRawUTF8());
        to.assign (from, from + text.getNumBytesAsUTF8());
    }
    void loadData (std::span<const std::uint8_t> from) { library.load (juce::String::fromUTF8 (reinterpret_cast<const char*> (from.data()), static_cast<int> (from.size()))); }

    // now: World::State, whether the host plays, the track, its bar from 0, whether SeedPLYR is heard, the sample playing and the one a pad
    //      plays (-1 for none), the next one and its bar.
    // tracks: for each its number, its bars, how many samples, its seed, whether there is a plan to go back to.
    // plan: what is played, for each its sample, bar and length. changes: bars from 0. lines: the 8s on from them.
    // samples: for each its seconds, and whether it is left out. names: 40 letters for each, as numbers, 0 after the last.
    template <typename Out>
    void live (Out&& send) const
    {
        std::array<float, 9> n {};
        std::transform (now.begin(), now.end(), n.begin(), [] (const auto& v) { return v.load (std::memory_order_relaxed); });
        send ("now", std::span<const float> (n));
        const auto amountNow = static_cast<double> (amountShown.load (std::memory_order_relaxed)) / 100.0;
        library.look_at ([&] (const World& w) {
            std::array<float, mostTracks * 5> tracks {};
            for (std::size_t i = 0; i < std::min (w.tracks.size(), mostTracks); ++i)
            {
                const auto& t = w.tracks[i];
                const std::array<double, 5> words { static_cast<double> (t.number), static_cast<double> (t.bars), static_cast<double> (t.samples.size()), static_cast<double> (t.seed), t.canGoBack ? 1.0 : 0.0 };
                for (std::size_t k = 0; k < words.size(); ++k)
                    tracks[i * words.size() + k] = static_cast<float> (words[k]);
            }
            send ("tracks", std::span<const float> (tracks));
            std::vector<float> plan, changes, lines, samples, names;
            if (const auto at = static_cast<std::size_t> (std::max (0.0f, n[2])); at < w.tracks.size())
            {
                const auto& t = w.tracks[at];
                const auto many = plan::played (t.deal, amountNow);
                for (int i = 0; i < many; ++i)
                    if (const auto& p = t.deal[static_cast<std::size_t> (i)]; ! t.isLeftOut[static_cast<std::size_t> (p.id)])
                        plan.insert (plan.end(), { static_cast<float> (p.id), static_cast<float> (p.bar), static_cast<float> (p.length) });
                changes.assign (t.changes.begin(), t.changes.end());
                for (const auto& l : plan::linesOf (t.bars, t.changes))
                    if (l.worth >= 1.0)
                        lines.push_back (static_cast<float> (l.bar));
                for (std::size_t i = 0; i < t.samples.size(); ++i)
                {
                    samples.insert (samples.end(), { static_cast<float> (t.samples[i]->seconds), t.isLeftOut[i] ? 1.0f : 0.0f });
                    auto letters = juce::String::fromUTF8 (t.samples[i]->name.c_str()).getCharPointer();
                    for (int k = 0; k < 40; ++k)
                        names.push_back (letters.isEmpty() ? 0.0f : static_cast<float> (letters.getAndAdvance()));
                }
            }
            send ("plan", std::span<const float> (plan));
            send ("changes", std::span<const float> (changes));
            send ("lines", std::span<const float> (lines));
            send ("samples", std::span<const float> (samples));
            send ("names", std::span<const float> (names));
        });
    }

    Library& getLibrary() noexcept { return library; }   // for the tests

private:
    static double wetFor (const Settings& s) noexcept { return std::pow (static_cast<double> (s.space) / 100.0, 1.5); }

    void addSpace (const Settings& settings, float* left, float* right, int n) noexcept
    {
        const auto want = wetFor (settings), ease = 1.0 - std::exp (-1.0 / (0.03 * rate));
        quiet = player.isSilent() ? quiet + n / rate : 0.0;
        const bool isUsed = (want > 0.0 || wet > 1.0e-5) && quiet < 6.0;   // no work once its tail has gone
        for (int i = 0; i < n; ++i)
        {
            const auto a = dryLeft[static_cast<std::size_t> (i)], b = dryRight[static_cast<std::size_t> (i)];
            left[i] += a;
            right[i] += b;
            if (isUsed)
            {
                wet += (want - wet) * ease;
                const auto room = reverb.tick ({ a, b });
                left[i] += static_cast<float> (wet) * room.left;
                right[i] += static_cast<float> (wet) * room.right;
            }
        }
        if (! isUsed)
            wet = want;
    }

    void show() noexcept
    {
        const auto& p = player.where();
        const std::array<int, 9> words { library.world().state, p.isPlaying, p.track, p.bar, p.isLinked, last.out ? -1 : p.playing, p.byHand, p.next, p.nextBar };
        for (std::size_t i = 0; i < words.size(); ++i)
            now[i].store (static_cast<float> (words[i]), std::memory_order_relaxed);
        amountShown.store (last.amount, std::memory_order_relaxed);
    }

    Library library;
    Player player;
    rumination::Reverb reverb;
    engine::HostTime time;
    Settings last;
    double rate = 48000.0, wet = 0.0, quiet = 1.0e9;
    std::array<float, 256> dryLeft {}, dryRight {};
    std::array<std::atomic<float>, 9> now {};
    std::atomic<float> amountShown { param::amount.defaultValue };
};
}
