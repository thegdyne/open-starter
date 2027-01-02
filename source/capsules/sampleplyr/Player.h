#pragma once

#include "../../engine/HostTime.h"
#include "Plan.h"
#include "Sample.h"
#include <bitset>
#include <memory>

// What is played, and when. SeedPLYR says which beat and bar it is on, just before each bar (heardNote). Without it, this counts by itself
// from where the host starts. Out silences the plan, which goes on underneath.
namespace capsule
{
inline constexpr std::size_t mostTracks = 8, mostSamples = 64, mostPlays = 128;

struct Track
{
    int number = 0, bars = 0;
    double bpm = 120.0;                                      // used only while the host gives no tempo
    std::vector<int> changes;                                // where its drums come in or drop out, bars from 0
    std::vector<std::shared_ptr<const Sample>> samples;      // by name
    std::bitset<mostSamples> isLeftOut;
    std::uint32_t seed = 1;
    std::vector<plan::Play> deal;                            // ids are places in samples
    bool canGoBack = false;
};
// Everything the audio thread reads. Never changed once it can see it: a new one takes its place (Library.h).
struct World
{
    enum State { loading, ready, noSamples };
    State state = loading;
    std::vector<Track> tracks;
};

class Player
{
public:
    struct Asked
    {
        int track = -1;            // chosen by hand in this block, or -1. Not while SeedPLYR chooses
        double amount = 0.3;
        bool isOut = false;
        int hear = -1;             // a pad pressed in this block, or -1
    };
    struct Place
    {
        int track = 0, bar = 0;
        bool isPlaying = false, isLinked = false;
        int playing = -1, byHand = -1;   // the sample's place, or -1. Out or not
        int next = -1, nextBar = 0;
    };

    // SeedPLYR, a little before each bar: on channel 15 the beat's number, then on channel 16 its bar from 0, 128 to a step of velocity.
    static constexpr int beatChannel = 15, barChannel = 16;

    void prepare (double rate, int track) noexcept
    {
        sampleRate = rate;
        voices.fill ({});
        place = {};
        place.track = std::max (0, track);
        isFresh = true;
        last = nullptr;
        wasPlaying = isHeard = false;
        nextBeat = 0.0;
        gate = 1.0;
        done.reset();
    }

    void heardNote (int channel, int note, int velocity) noexcept
    {
        if (velocity < 1)
            return;
        if (channel == beatChannel)
            saidBeat = note;
        else if (channel == barChannel && saidBeat > 0)
        {
            saidBar = note + 128 * (velocity - 1);
            isHeard = true;
        }
    }

    // Adds to left and right. wetIn is the same sound, for the reverb.
    void run (const World& world, const engine::HostTime& time, const Asked& asked, float* left, float* right, int samples) noexcept
    {
        const auto count = static_cast<int> (std::min (world.tracks.size(), mostTracks));
        if (&world != last)
        {
            // Another plan, or other samples. What is playing goes on if it is still there, and is let go if not.
            last = &world;
            done.reset();
            for (auto& v : voices)
                if (v.sample != nullptr && ! isIn (world, v.sample))
                    v.cut();
        }
        if (count == 0)
        {
            isHeard = false;
            place.isPlaying = time.playing;
            return render (asked.isOut, left, right, samples);
        }
        place.track = std::min (place.track, count - 1);
        if (asked.track >= 0 && asked.track < count && ! place.isLinked)   // from its top at the next bar line
        {
            place.track = asked.track;
            place.bar = 0;
            isFresh = true;
            done.reset();
        }

        const bool goes = time.playing && time.bpm && *time.bpm > 0.0 && time.beats;
        if (goes)
            play (world, *time.beats, *time.bpm / 60.0 / sampleRate, asked, samples);
        else if (wasPlaying)
        {
            for (auto& v : voices)
                if (! v.byHand)
                    v.cut();
            place.bar = 0;
            place.isLinked = false;
            isFresh = true;
            done.reset();
        }
        if (! goes)
            isHeard = false;
        place.isPlaying = wasPlaying = goes;

        const auto& track = world.tracks[index (place.track)];
        if (asked.hear >= 0 && asked.hear < static_cast<int> (track.samples.size()))
            press (*track.samples[index (asked.hear)], asked.hear);
        if (wasOut && ! asked.isOut && goes && planned() == nullptr)
            bringIn (track, asked.amount);
        wasOut = asked.isOut;

        render (asked.isOut, left, right, samples);
        show (track, asked.amount);
    }

    const Place& where() const noexcept { return place; }
    // Nothing from before the World it was last given is still sounding.
    bool isSettled() const noexcept { return std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.sample != nullptr && v.isCut; }); }
    bool isSilent() const noexcept { return std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.sample != nullptr; }); }

private:
    struct Voice
    {
        const Sample* sample = nullptr;
        int id = -1, delay = 0;
        double at = 0.0;           // seconds into what is played
        double held = 1.0;         // falls to 0 once it is cut
        bool byHand = false, isCut = false;
        void cut() noexcept { isCut = true; }
    };

    static std::size_t index (int i) noexcept { return static_cast<std::size_t> (i); }

    static bool isIn (const World& world, const Sample* sample) noexcept
    {
        for (const auto& t : world.tracks)
            for (const auto& s : t.samples)
                if (s.get() == sample)
                    return true;
        return false;
    }

    void play (const World& world, double beat, double each, const Asked& asked, int samples) noexcept
    {
        const bool follows = wasPlaying && std::abs (beat - nextBeat) < 0.01;
        const auto from = follows ? nextBeat : beat - 1.0e-6, end = beat + samples * each;
        nextBeat = end;
        if (! wasPlaying)
        {
            isFresh = true;
            place.isLinked = false;
        }
        auto line = std::ceil (from / 4.0) * 4.0;
        if (isHeard)
        {
            // It comes a little before its bar, or in the block the bar is in. Any later, and it is for the bar that has begun.
            const auto soon = 0.12 * each * sampleRate;
            if (line - from > soon && line >= end)
            {
                isHeard = false;
                arrive (world, saidBeat, saidBar, asked, 0);
            }
        }
        for (; line < end; line += 4.0)
        {
            const auto at = std::clamp (static_cast<int> (std::lround ((line - beat) / each)), 0, samples - 1);
            if (isHeard)
            {
                isHeard = false;
                arrive (world, saidBeat, saidBar, asked, at);
            }
            else if (! place.isLinked)   // by itself. With SeedPLYR there, no word means it is in a breakdown: wait
            {
                auto bar = isFresh ? 0 : place.bar + 1;
                isFresh = false;
                if (bar >= world.tracks[index (place.track)].bars)
                {
                    bar = 0;
                    const auto count = static_cast<int> (std::min (world.tracks.size(), mostTracks));
                    for (int k = 1; k <= count; ++k)
                        if (const auto t = (place.track + k) % count; ! world.tracks[index (t)].samples.empty())
                        {
                            place.track = t;
                            break;
                        }
                    done.reset();
                }
                place.bar = bar;
                start (world.tracks[index (place.track)], asked, at);
            }
        }
    }

    void arrive (const World& world, int number, int bar, const Asked& asked, int at) noexcept
    {
        for (std::size_t t = 0; t < std::min (world.tracks.size(), mostTracks); ++t)
            if (world.tracks[t].number == number)
            {
                // From the top of a beat all of it is to be played again. A loop only goes back a little, and repeats nothing.
                if (static_cast<int> (t) != place.track || ! place.isLinked || bar == 0 || bar < place.bar - 8)
                    done.reset();
                place.track = static_cast<int> (t);
                place.bar = bar;
                place.isLinked = true;
                isFresh = false;
                return start (world.tracks[t], asked, at);
            }
        place.isLinked = true;   // a beat there are no samples for
    }

    // The plan's voice, if it has one that isn't ending.
    Voice* planned() noexcept
    {
        for (auto& v : voices)
            if (v.sample != nullptr && ! v.byHand && ! v.isCut)
                return &v;
        return nullptr;
    }

    void start (const Track& track, const Asked& asked, int at) noexcept
    {
        const auto many = plan::played (track.deal, asked.amount);
        for (int i = 0; i < many; ++i)
            if (const auto& p = track.deal[index (i)]; p.bar == place.bar && ! track.isLeftOut[index (p.id)] && ! done[index (i)])
            {
                done.set (index (i));
                if (planned() != nullptr)   // after New, what was playing is let finish
                    return;
                if (! asked.isOut)
                    for (auto& v : voices)
                        if (v.byHand)
                            v.cut();
                return begin (*track.samples[index (p.id)], p.id, at, false);
            }
    }

    // Out let go between two samples: the next one comes in there and then, and not again at its own bar.
    void bringIn (const Track& track, double amount) noexcept
    {
        if (const auto i = nextOf (track, amount); i >= 0)
        {
            done.set (index (i));
            for (auto& v : voices)
                v.cut();
            const auto id = track.deal[index (i)].id;
            begin (*track.samples[index (id)], id, 0, false);
        }
    }

    int nextOf (const Track& track, double amount) const noexcept
    {
        const auto many = plan::played (track.deal, amount);
        int found = -1;
        for (int i = 0; i < many; ++i)
        {
            const auto& p = track.deal[index (i)];
            if (p.bar > place.bar - (isFresh ? 1 : 0) && ! done[index (i)] && ! track.isLeftOut[index (p.id)] && (found < 0 || p.bar < track.deal[index (found)].bar))
                found = i;
        }
        return found;
    }

    // A pad: pressed again while it plays, it stops.
    void press (const Sample& sample, int id) noexcept
    {
        bool was = false;
        for (auto& v : voices)
            if (v.sample != nullptr)
            {
                was = was || (v.id == id && v.byHand && ! v.isCut);
                v.cut();
            }
        if (! was)
            begin (sample, id, 0, true);
    }

    void begin (const Sample& sample, int id, int delay, bool byHand) noexcept
    {
        auto* to = &voices[0];
        for (auto& v : voices)   // a free one, or else the one nearest its end
            if (v.sample == nullptr || (to->sample != nullptr && v.held < to->held))
                to = &v;
        *to = { &sample, id, delay, 0.0, 1.0, byHand, false };
    }

    void render (bool isOut, float* left, float* right, int samples) noexcept
    {
        const auto ease = 1.0 - std::exp (-1.0 / (0.012 * sampleRate)), cutEach = 1.0 / (0.06 * sampleRate);
        const auto gateFrom = gate;
        for (auto& v : voices)
        {
            auto g = gateFrom;
            for (int i = 0; i < samples && v.sample != nullptr; ++i)
            {
                g += ((isOut ? 0.0 : 1.0) - g) * ease;
                if (v.delay > 0)
                {
                    --v.delay;
                    continue;
                }
                const auto& s = *v.sample;
                const auto togo = s.seconds - v.at;
                if (togo <= 0.0 || v.held <= 0.0)
                {
                    v = {};
                    break;
                }
                auto level = s.gain * v.held * v.held * std::min (1.0, v.at / 0.004);
                if (togo < s.fade)
                {
                    const auto c = std::cos ((1.0 - togo / s.fade) * 1.5707963267948966);
                    level *= c * c;
                }
                if (! v.byHand)
                    level *= g;
                const auto x = (s.start + v.at) * s.rate;
                const auto whole = static_cast<long> (x);
                const auto part = static_cast<float> (x - static_cast<double> (whole));
                left[i] += static_cast<float> (level) * between (s, whole, part, 0);
                right[i] += static_cast<float> (level) * between (s, whole, part, 1);
                v.at += 1.0 / sampleRate;
                if (v.isCut)
                    v.held -= cutEach;
            }
        }
        gate += ((isOut ? 0.0 : 1.0) - gate) * (1.0 - std::pow (1.0 - ease, samples));
    }

    // Four points, Catmull and Rom's curve.
    static float between (const Sample& s, long i, float t, int c) noexcept
    {
        const auto b = s.at (i, c);
        if (t < 1.0e-6f)
            return b;
        const auto a = s.at (i - 1, c), d = s.at (i + 1, c), e = s.at (i + 2, c);
        return b + 0.5f * t * (d - a + t * (2.0f * a - 5.0f * b + 4.0f * d - e + t * (3.0f * (b - d) + e - a)));
    }

    void show (const Track& track, double amount) noexcept
    {
        place.playing = place.byHand = -1;
        for (const auto& v : voices)
            if (v.sample != nullptr && ! v.isCut && v.delay == 0)
                (v.byHand ? place.byHand : place.playing) = v.id;
        const auto i = nextOf (track, amount);
        place.next = i < 0 ? -1 : track.deal[index (i)].id;
        place.nextBar = i < 0 ? 0 : track.deal[index (i)].bar;
    }

    double sampleRate = 48000.0, nextBeat = 0.0, gate = 1.0;
    std::array<Voice, 6> voices {};
    std::bitset<mostPlays> done;      // of this time through the beat
    Place place;
    const World* last = nullptr;
    int saidBeat = 0, saidBar = 0;
    bool isHeard = false, wasPlaying = false, isFresh = true, wasOut = false;
};
}
