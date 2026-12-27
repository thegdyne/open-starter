// The library's two delays with a note length for their time: on the note at any tempo and rate, and as they always were when free.

#include "../source/library/rumination-lab/sound/Echo.h"
#include "../source/library/rumination-lab/sound/TapeEcho.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <memory>
#include <type_traits>
#include <vector>

using namespace rumination;

namespace
{
template <typename Delay>
typename Delay::Settings perfect (int every)
{
    typename Delay::Settings s;
    s.feedback = 0.7f;
    s.tone = 1.0f;
    s.flutter = 0.0f;
    s.every = every;
    if constexpr (std::is_same_v<Delay, TapeEcho>)
        s.wow = s.wear = s.lows = 0.0f;
    else
        s.pingPong = 0.0f;
    return s;
}

// A host, its clock and a delay, a block at a time.
template <typename Delay>
struct Song
{
    explicit Song (double atRate, double atBpm, typename Delay::Settings s) : rate (atRate), bpm (atBpm)
    {
        clock.prepare (rate);
        delay->prepare (rate);
        delay->set (s);
    }

    template <typename In>
    void play (int samples, In in)
    {
        static constexpr std::array sizes { 128, 1, 511, 64, 33, 1024, 7 };
        for (int done = 0; done < samples;)
        {
            const auto n = std::min (samples - done, sizes[turn++ % sizes.size()]);
            engine::HostTime host;
            host.playing = playing;
            host.bpm = bpm;
            host.beats = beat;
            clock.block (host, true);
            for (int i = 0; i < n; ++i)
            {
                if (i % tickSamples == 0)
                {
                    const auto now = clock.tick (std::min (tickSamples, n - i));
                    if (told)
                        delay->time (now);
                }
                const auto x = in (static_cast<int> (out.size()));
                out.push_back (delay->tick ({ x, x }).left);
            }
            if (playing)
                beat += n * bpm / (60.0 * rate);
            done += n;
        }
    }

    double rate, bpm, beat = 0.0;
    bool playing = true, told = true;
    std::size_t turn = 0;
    Clock clock;
    std::unique_ptr<Delay> delay = std::make_unique<Delay>();
    std::vector<float> out;
};

int loudest (const std::vector<float>& sound, double from, double to)
{
    const auto a = sound.begin() + static_cast<std::ptrdiff_t> (from), b = sound.begin() + static_cast<std::ptrdiff_t> (std::min (to, static_cast<double> (sound.size())));
    return static_cast<int> (std::max_element (a, b, [] (float x, float y) { return std::abs (x) < std::abs (y); }) - sound.begin());
}

constexpr auto silence = [] (int) { return 0.0f; };
constexpr auto click = [] (int i) { return i == 0 ? 0.2f : 0.0f; };

template <typename Delay>
void repeatsOnTheNote()
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto bpm : { 40.0, 97.0, 120.0, 220.0 })
            for (const auto every : { 4, 5, 6, 7, 8, 9, 10, 11 })
            {
                Song<Delay> song (rate, bpm, perfect<Delay> (every));
                const auto note = (Division::all[static_cast<std::size_t> (every)].beats * 60.0 / bpm) * rate;
                song.play (static_cast<int> (note * 4.5), click);
                CHECK (song.delay->playing() == every);
                for (int k = 1; k <= 4; ++k)
                {
                    const auto at = loudest (song.out, note * (k - 0.4), note * (k + 0.4));
                    INFO (rate << " Hz, " << bpm << " BPM, " << Division::of (every).name << ", repeat " << k << ": " << at << " for " << note * k);
                    CHECK (std::abs (at - note * k) < 0.0002 * rate * k);   // a fifth of a millisecond a trip: its filters
                }
            }
}

template <typename Delay>
void keepsGoing()
{
    // A 200 Hz note all through: a new tempo, a stop, a start somewhere else, a jump, a new length and a bend.
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto s = perfect<Delay> (6);
        s.feedback = 0.5f;
        Song<Delay> song (rate, 120.0, s);
        const auto part = static_cast<int> (rate * 1.7);
        const auto note = [rate] (int i) { return 0.1f * static_cast<float> (std::sin (6.283185307179586 * 200.0 * i / rate) * std::min (1.0, i / (0.02 * rate))); };
        song.play (part, note);
        song.bpm = 90.0;
        song.play (part, note);
        CHECK (std::abs (song.delay->seconds() - 60.0 / 90.0) < 1e-9);
        song.playing = false;
        song.bpm = 90.0;
        song.play (part, note);
        CHECK (std::abs (song.delay->seconds() - 60.0 / 90.0) < 1e-9);
        song.playing = true;
        song.beat = 33.3;
        song.play (part, note);
        song.beat = 5.1;
        song.play (part, note);
        s.every = 9;
        song.delay->set (s);
        song.play (part, note);
        CHECK (std::abs (song.delay->seconds() - 30.0 / 90.0) < 1e-9);
        s.bend = 1.0f;
        song.delay->set (s);
        song.play (part, note);
        CHECK (std::abs (song.delay->seconds() - 60.0 / 90.0) < 1e-9);
        s.every = Wheel::isFree;
        s.bend = 0.0f;
        s.seconds = 0.25f;
        song.delay->set (s);
        song.play (part, note);
        CHECK (song.delay->playing() == Wheel::isFree);
        CHECK (std::abs (song.delay->seconds() - 0.25) < 1e-9);

        // Beginning to bend, as when Time is turned, makes 0.0025 of this at most. Cutting to the new time makes ten times that.
        auto roughest = 0.0f, peak = 0.0f;
        auto sensible = true;
        for (std::size_t i = 2; i < song.out.size(); ++i)
        {
            roughest = std::max (roughest, std::abs (song.out[i] - 2.0f * song.out[i - 1] + song.out[i - 2]));
            peak = std::max (peak, std::abs (song.out[i]));
            sensible = sensible && isSane (static_cast<double> (song.out[i]));
        }
        INFO (rate << " Hz: roughest " << roughest << ", peak " << peak);
        CHECK (peak < 0.6f);
        CHECK (roughest < 0.004f);
        CHECK (sensible);
    }
}

template <typename Delay>
void freeIsFree()
{
    // Told the time or not, whatever the song does.
    auto s = perfect<Delay> (Wheel::isFree);
    s.flutter = 0.5f;
    Song<Delay> song (48000.0, 97.0, s), alone (48000.0, 97.0, s);
    alone.told = false;
    const auto sound = [] (int i) { return 0.3f * static_cast<float> (std::sin (i * 0.031) * std::sin (i * 0.0007)); };
    for (auto* one : { &song, &alone })
    {
        one->play (48000, sound);
        one->bpm = 150.0;
        one->play (48000, sound);
    }
    CHECK (song.out == alone.out);
}
}

TEST_CASE ("Library: the echoes repeat on the note, at any tempo and rate", "[library][echo-time]")
{
    repeatsOnTheNote<Echo>();
    repeatsOnTheNote<TapeEcho>();
}

TEST_CASE ("Library: the echoes carry on through a new tempo, a stop, a start and a jump, without a click", "[library][echo-time]")
{
    keepsGoing<Echo>();
    keepsGoing<TapeEcho>();
}

TEST_CASE ("Library: a free echo takes no notice of the song", "[library][echo-time]")
{
    freeIsFree<Echo>();
    freeIsFree<TapeEcho>();
}

TEST_CASE ("Library: an echo starts on its note, though the song came after it", "[library][echo-time]")
{
    // Opened with the song stopped, then played at another tempo: nothing had been heard, so there is nothing to bend.
    Song<Echo> song (48000.0, 120.0, perfect<Echo> (4));
    song.playing = false;
    song.play (24000, silence);
    song.playing = true;
    song.bpm = 60.0;
    song.play (120000, [] (int i) { return i == 24000 ? 0.2f : 0.0f; });
    CHECK (std::abs (loudest (song.out, 24000, 144000) - (24000 + 96000)) < 10);
}

TEST_CASE ("Library: a note too long for an echo is halved, one too short doubled, and it says so", "[library][echo-time]")
{
    const auto told = [] (double bpm, int every, double barBeats) {
        EchoTime length;
        length.set (0.3, every, 0.0);
        length.prepare (48000.0, 0.01, 3.0);
        Clock::Now now;
        now.bpm = bpm;
        now.samplesPerBeat = 60.0 / bpm * 48000.0;
        now.barBeats = barBeats;
        length.time (now);
        return std::pair { length.playing(), std::round (length.samples() / now.samplesPerBeat * 1e6) / 1e6 };
    };
    CHECK (told (40.0, 4, 4.0) == std::pair { 4, 2.0 });                         // 3 seconds exactly: it fits
    CHECK (told (39.0, 4, 4.0) == std::pair { 6, 1.0 });
    CHECK (told (60.0, 3, 4.0) == std::pair { 4, 2.0 });                         // one bar of 4 seconds plays 1/2
    CHECK (told (120.0, 0, 4.0) == std::pair { 3, 4.0 });
    CHECK (told (60.0, 3, 5.0) == std::pair { static_cast<int> (Division::count), 2.5 });   // half a bar of 5/4 has no name
    CHECK (told (240.0, 15, 4.0) == std::pair { 14, 0.0625 });                   // 1/128 under 10 ms
}
