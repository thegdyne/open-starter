#pragma once

#include "Filter.h"
#include "FineLine.h"
#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include "Wheel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace rumination
{
// The sound against itself, a few thousandths of a second apart, and moving.
//
//   Tape   two tape machines with the same recording, as in the studios of 1966 and 1967. The copy starts behind, catches up,
//          and passes: the whoosh goes up through the top and comes back down. With Flip on, the two cancel as they cross, and
//          for a moment there is nothing.
//   Jet    the pedals of the later 1970s: the copy never quite catches up (0.4 to 14 ms), and is fed back to itself, up to a
//          ringing, whistling tube.
//
// How it moves:
//   Swing    round and round.
//   Let Go   a thumb slows the reel, further and further, and lets go: on the beat, if the wheel turns with the song.
//   Random   somewhere new each time round.
// Bounce is what the reel does when it is let go of: the motor overshoots, and it swings past where it should be, a little less
// each time, before it settles. (The Eventide Instant Flanger of 1975 had it first, and Juergen Haible's Storm Tide flangers after
// it.) Turning with the song, it swings in time too, at the nearest note to Bounce Hz. It answers anything sudden: Let Go, Random, a turn of Place, or a hit through Follow, which moves it with how loud the sound is.
//
// Place is where it sits when nothing moves; Depth sweeps it, and at full takes in the whole range wherever Place is. Depth 0
// is a still, tuned comb. Flip turns the copy over: hollow, odd harmonics. Feedback is Jet's only.
// Wide is how the Instant Flanger made two sides of one, and Haible after it: the left hears half the delay against the sound turned
// by two all-pass filters, the right all of it against four. Their notches fall in different places, so it opens right out.
// All of it is `latencySamples` late (2 ms at 48 kHz), because the copy has to get in front. The wheel can turn with the song.
class Flanger
{
public:
    static constexpr int latencySamples = 96;
    enum Kind { tape, jet, count };
    enum Shape { swing, letGo, random, shapeCount };

    struct Settings
    {
        int kind = tape;
        float hz = 0.12f;             // 0.02 to 10
        float depth = 1.0f;           // 0 to 1
        float place = 0.5f;           // 0 low to 1 high; for Tape the middle is where they cross
        float feedback = 0.0f;        // 0 to 0.97, Jet
        bool flip = false;
        float spread = 0.0f;          // 0 to 1: how far round the wheel the right is from the left, up to half
        float mix = 0.5f;             // 0 to 1: half is the deepest
        int every = Wheel::isFree;    // into Division, or free
        int shape = swing;
        float bounce = 0.0f;          // 0 to 1
        float follow = 0.0f;          // -1 to 1
        bool wide = false;
        float bounceHz = 1.5f;        // 0.4 to 6: how fast it swings
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { chaos = from.bits(); }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.03, rate);
        bottom = filterAt (90.0, rate);
        top = filterAt (9000.0, rate);
        for (auto& s : sides)
        {
            s.line.prepare (latencySamples + static_cast<int> (0.0055 * rate) + 16);
            s.loop.prepare (static_cast<int> (0.022 * rate) + 8);
            s.turned = {};
            s.low = s.high = s.speed = s.where = s.aim = s.last = s.chance = 0.0;
        }
        wheel.prepare (rate);
        follower.prepare (rate);
        calm = glideOver (0.008, rate);
        const auto steep = std::tan (std::numbers::pi * turnHz / rate);
        turn = (1.0 - steep) / (1.0 + steep);
        set (settings);
        for (auto* g : { &depth, &place, &feedback, &sign, &spread, &mix, &jetness, &bounce, &follow, &wide })
            g->jump();
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        const auto part = [] (float v) { return std::clamp (static_cast<double> (v), 0.0, 1.0); };
        wheel.set (std::clamp (static_cast<double> (s.hz), 0.02, 10.0), s.every);
        depth.to = part (s.depth);
        place.to = 2.0 * part (s.place) - 1.0;
        feedback.to = std::clamp (static_cast<double> (s.feedback), 0.0, 0.97);
        sign.to = s.flip ? -1.0 : 1.0;
        spread.to = part (s.spread);
        mix.to = part (s.mix);
        jetness.to = s.kind == jet ? 1.0 : 0.0;
        bounce.to = part (s.bounce);
        follow.to = std::clamp (static_cast<double> (s.follow), -1.0, 1.0);
        wide.to = s.wide ? 1.0 : 0.0;
        if (s.every == Wheel::isFree)
            spring = 2.0 * std::numbers::pi * swingHz() / rate;
    }

    // What Clock::tick gave, every tickSamples, for `every`.
    void time (const Clock::Now& now) noexcept
    {
        wheel.time (now);
        if (settings.every != Wheel::isFree)
        {
            // A whole bar, a half, a quarter, an eighth or a sixteenth: whichever is nearest.
            const auto beats = std::exp2 (std::clamp (std::round (std::log2 (rate / (swingHz() * now.samplesPerBeat))), -2.0, 2.0));
            spring = 2.0 * std::numbers::pi / (beats * now.samplesPerBeat);
        }
    }

    Frame tick (Frame in) noexcept
    {
        for (auto* g : { &depth, &place, &feedback, &sign, &spread, &mix, &jetness, &bounce, &follow, &wide })
            g->tick (step);
        for (auto* g : { &mix, &sign, &jetness, &wide })
            if (std::abs (g->now - g->to) < 1.0e-5)
                g->jump();
        const auto turned = wheel.tick();
        pushed = 2.0 * follow.now * follower.tick (in);
        return { side (sides[0], in.left, turned, true), side (sides[1], in.right, turned + 0.5 * spread.now, false) };
    }

    // How far behind the copy is just now on the left, in milliseconds; below 0 it is in front.
    double apartMs() const noexcept { return sides[0].apart * 1000.0 / rate; }

private:
    struct Side
    {
        FineLine line, loop;
        double low = 0.0, high = 0.0, apart = 0.0;
        std::array<double, 4> turned {};   // the all-pass filters
        double aim = 0.0, where = 0.0, speed = 0.0, last = 0.0, chance = 0.0;   // the reel
    };

    // Four the same, 10 k and 10 n, as Haible has them.
    static constexpr double turnHz = 1591.5;
    double swingHz() const noexcept { return std::clamp (static_cast<double> (settings.bounceHz), 0.4, 6.0); }

    double allPass (Side& s, std::size_t k, double x) const noexcept
    {
        const auto out = s.turned[k] - turn * x;
        s.turned[k] = x + turn * out;
        return out;
    }

    // Where the reel is, -1 (far behind) to 1 (close, or in front). A bounce can take it a little past either.
    double reel (Side& s, double around) noexcept
    {
        const auto t = around - std::floor (around);
        if (t < s.last)
        {
            chaos = chaos * 1664525u + 1013904223u;
            s.chance = static_cast<double> (chaos >> 8) / 8388608.0 - 1.0;
        }
        s.last = t;
        const auto moving = settings.shape == letGo ? -std::max (0.0, (t - 0.25) / 0.75) : settings.shape == random ? s.chance : Wheel::swing (around);
        s.aim += (place.now * (1.0 - depth.now) + moving * depth.now + pushed - s.aim) * calm;
        // A weight on a spring: the less it is held, the longer it swings.
        const auto held = 1.0 - 0.95 * std::sqrt (bounce.now);
        s.speed += spring * (spring * (s.aim - s.where) - 2.0 * held * s.speed);
        s.where += s.speed;
        const auto at = s.aim + (s.where - s.aim) * std::min (1.0, 20.0 * bounce.now);
        const auto six = at * at * at * at * at * at;
        return 1.2 * at / std::pow (2.985984 + six, 1.0 / 6.0);
    }

    float side (Side& s, float in, double around, bool isLeft) noexcept
    {
        s.line.write (in);
        const auto dry = static_cast<double> (s.line.read (latencySamples));
        const auto at = reel (s, around), share = isLeft ? 1.0 - 0.5 * wide.now : 1.0;

        auto wet = 0.0, against = dry;
        if (jetness.now < 1.0)
        {
            // It slows a little where they cross, as a hand on the reel does, or the best of it would be over in a moment; not so
            // much that nothing is heard. It goes further behind than in front: 1.1 ms one way, 2.6 the other.
            s.apart = -share * std::min (0.00117 * rate, (latencySamples - 6.0) / 1.42) * at * (0.6 + 0.4 * at * at) * (1.0 + 1.5 * std::max (0.0, -at));
            wet += (1.0 - jetness.now) * static_cast<double> (s.line.read (latencySamples + s.apart));
        }
        if (jetness.now > 0.0)
        {
            const auto behind = 0.014 * rate * std::pow (0.4 / 14.0, 0.5 + 0.5 * at);
            const auto heard = static_cast<double> (s.loop.read (behind)), part = share < 1.0 ? static_cast<double> (s.loop.read (std::max (FineLine::nearest, behind * share))) : heard;
            // What goes round again: no rumble, no fizz, and it can only get so loud.
            s.low += (heard - s.low) * bottom;
            s.high += (heard - s.low - s.high) * top;
            const auto round = dry + std::tanh (feedback.now * sign.now * s.high);
            s.loop.write (static_cast<float> (round));
            // The copy is set against what goes into the loop, not what came in: then the notches still go all the way down
            // when it is ringing.
            const auto level = std::pow (1.0 - feedback.now, 0.45);
            wet += jetness.now * part * level;
            against += (round * level - dry) * jetness.now;
            if (jetness.now > 0.5)
                s.apart = behind * share;
        }
        auto turned = against;
        for (std::size_t k = 0; k < (isLeft ? 2u : 4u); ++k)
            turned = allPass (s, k, turned);
        against += (turned - against) * wide.now;
        against = dry + (against - dry) * std::min (1.0, 4.0 * mix.now);
        const auto rest = 1.0 - mix.now, even = 1.0 / std::sqrt (rest * rest + mix.now * mix.now);
        return static_cast<float> (even * (against * rest + wet * sign.now * mix.now));
    }

    double rate = 48000.0, step = 0.001, bottom = 0.01, top = 0.7, calm = 0.003, spring = 0.0004, pushed = 0.0;
    std::uint32_t chaos = 17;
    Settings settings;
    Wheel wheel;
    Glide depth { 1.0, 1.0 }, place, feedback, sign { 1.0, 1.0 }, spread, mix { 0.5, 0.5 }, jetness, bounce, follow, wide;
    double turn = 0.8;
    Follower follower;
    std::array<Side, 2> sides;
};
}
