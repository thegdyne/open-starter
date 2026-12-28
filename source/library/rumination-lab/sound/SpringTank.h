#pragma once

#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

// A real spring tank, for the drip, the jangle and the splash: a long one with two springs, built from measurements of a 4FB3A1B in a
// Eurorack reverb, The Big Room by Nonlinearcircuits. The recordings and what they showed are in github.com/thegdyne/module-capture,
// modules/big-room.md. `Spaces.h` has the older spring, which plugins use.
//
//   SpringTank tank;
//   tank.prepare (rate, random.stream ("spring"));
//   tank.set ({ .drive = 0.3f });
//   tank.kick (0.8f);                 // knock it
//   out = tank.tick (in);
//
// How it works. What was measured, and what wasn't:
//   - Sound runs along each spring and bounces off its ends, turned over once each time there and back. One takes 32.2 ms from
//     end to end and the other 40.6.
//   - The higher the pitch the later it arrives, along t = t0 / sqrt (1 - (f / 5950)^2), so nothing gets through above about 5.9 kHz.
//     That is the drip. Two kinds of allpass give it to within a tenth of a millisecond up to 4.6 kHz.
//   - Each spring is two pieces hooked together in the middle, as a photo of the tank shows, and the hook sends some sound back.
//     The coils aren't even either, which scatters the echoes into a haze: the jangle. So there is a small lump and a small step at
//     nine places along each. The middle one is the hook. Where the other eight are, and the size of all nine, were found by
//     search, to match the recording. They aren't a survey of the real coils.
//   - Each spring swings two ways at once, very slightly out of tune with itself: the recording has twice the notes that one way
//     gives, many of them in pairs a hertz or two apart. The second way is quieter and mostly rings longer. It is what makes the ring
//     sway slowly on top of everything else. So there are four of them: two springs, two ways. That it is two ways of swinging is a reading of
//     the recording, not something seen.
//   - The tone is the tank's coils and their capacitor: a hump at about 250 Hz, falling 12 dB an octave on both sides.
//   - A little dry sound leaks straight across, highs only.
//   - Drive is how hard it is hit. There are two ceilings, as measured: the driver's, before the springs, and the output's, after
//     them, which the loud lows reach first. At 0 it is clean.
//   - Feedback is the module's own way round: what comes out, only its lows, back into the driver. At 0.8 it hangs, and past that it howls.
//   - A knock shakes the whole of both springs at once, so it has no drip at the front, and the plate they hang from as well. A hard
//     one is a soft one 12 dB louder, as recorded: `kick (0)` is a fingertip and `kick (0.5f)` a knuckle. Past that the coils start
//     hitting each other, up to a good shake at 1. Drive has nothing to do with it.
//
// Mono, as the tank is: both sides come out the same. The springs run at about 12 kHz inside, whatever the host's rate, as there is
// nothing in them above 6. Everything is `latencySamples` late, and the springs 2 ms more, on top of their 32.
// It never allocates after prepare, locks or throws.
namespace rumination
{
class SpringTank
{
public:
    struct Settings
    {
        float mix = 1.0f;    // 0 dry, 1 only the spring
        float leak = 1.0f;   // the dry highs that get straight across: 1 as measured, 0 none
        float drive = 0.0f;      // 0 clean, 0.5 about as hard as the loud recording, 1 far past it
        float feedback = 0.0f;   // 0 none, 0.8 hangs, 1 howls
    };
    static constexpr int latencySamples = 2 * FourTimes::latencySamples;

    void prepare (double newRate, Random random = Random { 1 })
    {
        noise = random;
        rate = std::clamp (newRate, 8000.0, 384000.0);
        every = std::max<std::size_t> (1, static_cast<std::size_t> (std::lround (rate / 12000.0)));
        const auto slow = rate / static_cast<double> (every);

        // Down to the springs' rate and back up: a sinc with a Kaiser window, 60 dB down from 6.7 kHz.
        const auto length = taps * every;
        down.assign (length, 0.0f);
        in.assign (length, 0.0f);
        const auto bessel = [] (double x) {
            auto sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k)
            {
                term *= x * x / (4.0 * k * k);
                sum += term;
            }
            return sum;
        };
        auto total = 0.0;
        const auto middle = 0.5 * static_cast<double> (length - 1);
        for (std::size_t i = 0; i < length; ++i)
        {
            const auto x = (static_cast<double> (i) - middle) / static_cast<double> (every) * 0.98, side = (static_cast<double> (i) - middle) / (middle + 1.0);
            const auto wave = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x);
            down[i] = static_cast<float> (wave * bessel (5.65 * std::sqrt (1.0 - side * side)));
            total += static_cast<double> (down[i]);
        }
        for (auto& v : down)
            v = static_cast<float> (static_cast<double> (v) / total);

        for (std::size_t k = 0; k < coils.size(); ++k)
        {
            coils[k].prepare (measured[k], slow, 0.0012f);
            knockedCoils[k].prepare (measured[k], slow, 0.004f);
        }

        lowEnd.highPass (241.6, 1.835, rate);
        topEnd.lowPass (274.7, 0.506, rate);
        knockLowEnd.highPass (241.6, 1.835, rate);
        knockTopEnd.lowPass (274.7, 0.506, rate);
        slowLowEnd.highPass (241.6, 1.835, slow);
        slowTopEnd.lowPass (274.7, 0.506, slow);
        roundStep = static_cast<float> (filterAt (306.0, slow));
        for (std::size_t k = 0; k < body.size(); ++k)
        {
            constexpr std::array<double, 4> swings { 41.0, 56.6, 67.4, 138.5 };   // Hz, from the taps
            turnCos[k] = std::cos (6.283185307179586 * swings[k] / rate);
            turnSin[k] = std::sin (6.283185307179586 * swings[k] / rate);
        }
        keep = std::exp (-1.0 / (1.6 * rate));
        leakBy = 0.0928 * rate / 48000.0;
        slowRate = slow;
        step = glideOver (0.02, rate);
        takenStep = glideOver (0.5, rate);
        howlStep = glideOver (0.2, slow);
        levelStep = glideOver (0.03, rate);
        for (auto* g : { &mix, &leak, &hit, &round })
            g->jump();
        clear();
    }

    void set (const Settings& s) noexcept
    {
        aim (mix, s.mix, 0.0, 1.0);
        aim (leak, s.leak, 0.0, 4.0);
        if (isSane (static_cast<double> (s.drive)))
            hit.to = hitOf (std::clamp (static_cast<double> (s.drive), 0.0, 1.0));
        if (isSane (static_cast<double> (s.feedback)))
            round.to = roundOf (std::clamp (static_cast<double> (s.feedback), 0.0, 1.0));
    }

    // Knocks the tank: 0 a fingertip, 0.5 a knuckle, 1 a good shake.
    void kick (float force) noexcept
    {
        if (! isSane (static_cast<double> (force)))
            return;
        const auto hard = std::clamp (force, 0.0f, 1.0f);
        const auto size = std::pow (10.0f, 1.2f * (hard - 1.0f));   // even steps in loudness, 24 dB from end to end
        knock = std::max (knock, size);
        ringing = 12.0;
        rattle = std::max (rattle, std::max (0.0f, (hard - 0.5f) / 0.5f));
        // The plate the springs hang from swings as well, and is heard straight away. From rest, so it never clicks.
        for (auto& b : body)
            b.speed += thumpLevel * static_cast<double> (size);
    }

    void clear() noexcept
    {
        std::fill (in.begin(), in.end(), 0.0f);
        out.fill (0.0f);
        knocked.fill (0.0f);
        for (auto* both : { &coils, &knockedCoils })
            for (auto& c : *both)
                c.clear();
        for (auto* f : { &lowEnd, &topEnd, &slowLowEnd, &slowTopEnd, &knockLowEnd, &knockTopEnd })
            f->clear();
        body.fill ({});
        driver = {};
        output = {};
        dry.fill ({});
        dryAt = 0;
        first = second = {};
        level = 2.276 / hit.now;
        ringing = howling = 0.0;
        back = lows = knock = rattle = knockedNow = knockHeard = gritBefore = 0.0f;
        inAt = outAt = phase = 0;
        before = 0.0;
    }

    Frame tick (Frame x) noexcept
    {
        for (auto* g : { &mix, &leak, &hit, &round })
            g->tick (step);
        const auto safe = [] (float v) { return isSane (static_cast<double> (v)) ? v : 0.0f; };
        x = { safe (x.left), safe (x.right) };
        const auto late = dry[dryAt];
        dry[dryAt] = x;
        dryAt = dryAt + 1 == dry.size() ? 0 : dryAt + 1;

        const auto hard = static_cast<float> (hit.now);
        const auto given = 0.5f * (x.left + x.right) * hard;
        const auto driven = curves.tick (driver, given, [] (float v) { return under (v, driverTop, driverTop); });
        first.tick (static_cast<double> (driver.clean()), static_cast<double> (driven), takenStep);
        // Back to the loudness it came in at, and up to 7 dB more with Drive.
        const auto even = 2.276 / hit.now * std::pow (hit.now * 10.0, 0.13) * (1.0 + 0.015 * hit.now) * first.back (40.0) * second.back (20.0);
        level += (std::max (even, 2.2 * std::min (1.0, std::sqrt (howling))) - level) * levelStep;   // hard driven, a howl would have nowhere to go, so it is lifted
        inAt = inAt == 0 ? in.size() - 1 : inAt - 1;
        in[inAt] = driven;
        if (++phase >= every)
        {
            phase = 0;
            auto sum = 0.0f;
            for (std::size_t i = 0, at = inAt; i < in.size(); ++i)
            {
                sum += down[i] * in[at];
                at = at + 1 == in.size() ? 0 : at + 1;
            }
            outAt = outAt == 0 ? taps - 1 : outAt - 1;
            out[outAt] = springs (sum);
            knocked[outAt] = knocks();
        }
        auto wet = 0.0f, struck = 0.0f;
        for (std::size_t k = 0, at = outAt; k < taps; ++k)
        {
            wet += down[k * every + phase] * out[at];
            struck += down[k * every + phase] * knocked[at];
            at = at + 1 == taps ? 0 : at + 1;
        }
        const auto across = static_cast<double> (driven) - before;
        before = static_cast<double> (driven);
        // As the recordings have it, up to the output's ceiling, which isn't the same both ways up.
        const auto spring = toneGain * topEnd.tick (lowEnd.tick (static_cast<double> (wet) * static_cast<double> (every))) + leak.now * leakBy * across;
        auto thump = 0.0;
        for (std::size_t k = 0; k < body.size(); ++k)
        {
            auto& b = body[k];
            const auto was = b.place;
            b.place = keep * (was * turnCos[k] + b.speed * turnSin[k]);
            b.speed = keep * (b.speed * turnCos[k] - was * turnSin[k]);
            thump += b.place;
        }
        const auto room = static_cast<float> (roomOf (hit.now));
        const auto topped = curves.tick (output, static_cast<float> (spring), [room] (float v) { return under (v, room * outputTop, room * outputBottom); });
        second.tick (static_cast<double> (output.clean()), static_cast<double> (topped), takenStep);
        // A knock has nothing to do with how hard the sound goes in, so it comes by its own way, up to its own ceiling.
        const auto struckNow = toneGain * knockTopEnd.tick (knockLowEnd.tick (static_cast<double> (struck) * static_cast<double> (every))) + thump;
        const auto heard = static_cast<float> (mix.now) * (static_cast<float> (level) * topped + 0.6f * under (static_cast<float> (struckNow), 0.95f, 0.8f));
        const auto rest = static_cast<float> (1.0 - mix.now);
        return { rest * late.left + heard, rest * late.right + heard };
    }

private:
    static constexpr std::size_t sections = 10, joins = sections - 1, taps = 24;
    static constexpr double toneGain = 0.5309;   // to the recordings' own level
    static constexpr float driverTop = 0.61f, outputTop = 0.296f, outputBottom = 0.25f;   // measured, at that level

    // How hard a sound goes in, against the recordings' full level: from 20 dB under to 22 over.
    static double hitOf (double drive) noexcept { return 0.1 * std::pow (10.0, 2.1 * drive); }
    // How much a ceiling is taking away, worked out from the last half second or so, so that it can be put back. In silence it stays put.
    struct Taken
    {
        void tick (double went, double came, double step) noexcept
        {
            in += (went * went - in) * step;
            out += (came * came - out) * step;
        }
        double back (double most) const noexcept { return std::clamp (std::sqrt ((in + 1.0e-16) / (out + 1.0e-16)), 1.0, most); }
        double in = 0.0, out = 0.0;
    };
    // How much goes round again. It hangs at 1.
    static double roundOf (double feedback) noexcept { return hangs * (feedback < 0.8 ? std::pow (feedback / 0.8, 0.5) : 1.0 + 2.0 * (feedback - 0.8)); }
    static constexpr double hangs = -0.3;

    // With a soft sound turned back up, the output's ceiling would be far too loud to be any use, so it comes down with it.
    static double roomOf (double hit) noexcept { return std::min (1.0, 1.9 * hit); }

    // Straight, then a quick bend into a ceiling.
    static float under (float v, float top, float bottom) noexcept
    {
        const auto end = v < 0.0f ? bottom : top, a = v / end, two = a * a, four = two * two;
        return v / std::sqrt (std::sqrt (std::sqrt (1.0f + four * four)));
    }

    // One step of both springs, with what goes round.
    float springs (float sum) noexcept
    {
        // With a soft sound turned back up, a howl would drown it, so it stops growing sooner.
        const auto limit = roundLevel * static_cast<float> (std::min (1.0, 0.35 * hit.now));
        const auto again = std::tanh (back / limit);
        const auto into = under (sum + limit * again, driverTop, driverTop);
        auto all = 0.0f;
        for (auto& c : coils)
            all += c.tick (into, 0.0f, 0.0f);
        const auto came = static_cast<float> (toneGain * slowTopEnd.tick (slowLowEnd.tick (static_cast<double> (all) + static_cast<double> (knockedNow) / std::max (1.0, level))));
        lows += roundStep * (under (came, outputTop, outputBottom) - lows);
        back = static_cast<float> (round.now) * lows;
        // 1 once what goes round is past hanging, and loud.
        const auto past = std::clamp ((round.now / hangs - 1.0) * 10.0, 0.0, 1.0), loud = static_cast<double> (lows) / 0.12;
        howling += (past * loud * loud - howling) * howlStep;
        return all;
    }

    // One step of the same two springs, knocked. They rest when there is nothing left in them.
    float knocks() noexcept
    {
        if (ringing <= 0.0)
            return knockedNow = 0.0f;
        ringing -= 1.0 / slowRate;
        auto shaken = 0.0f, tick = 0.0f;
        if (knock > 1.0e-5f || knockHeard > 1.0e-5f)
        {
            // Brighter than plain noise, or the tone after it would leave only a rumble.
            const auto grit = static_cast<float> (noise.swing());
            knockHeard += (knock - knockHeard) * static_cast<float> (1.0 / (0.03 * slowRate));   // it takes a moment to shake it all
            shaken = knockLevel * knockHeard * (grit - 0.970f * gritBefore);
            gritBefore = grit;
            knock *= 1.0f - static_cast<float> (1.0 / (0.160 * slowRate));
        }
        if (rattle > 1.0e-3f)
        {
            // Coil against coil: single hits, fewer and softer as it settles.
            if (noise.chance (static_cast<double> (rattle) * 45.0 / slowRate))
                tick = rattleLevel * rattle * static_cast<float> (noise.swing());
            rattle *= 1.0f - static_cast<float> (1.0 / (1.1 * slowRate));
        }
        knockedNow = 0.0f;
        for (std::size_t k = 0; k < knockedCoils.size(); ++k)
            knockedNow += knockedCoils[k].tick (0.0f, k < 2 ? shaken : -shaken, k < 2 ? tick : 0.6f * tick);
        if (ringing <= 0.0)
            for (auto& c : knockedCoils)
                c.clear();
        return knockedNow;
    }
    static constexpr float roundLevel = 0.14f, knockLevel = 15.000f, rattleLevel = 220.000f;
    static constexpr double thumpLevel = 0.500;

    // One spring as it was measured. The numbers of allpasses are from end to end, the delay in samples at 12 kHz.
    struct Measured
    {
        std::size_t gentle, steep;   // allpasses at 0.30 and 0.78
        double delay;
        float level;
        // What is left after a bounce off an end, how much more of the lows, and how much is lost off the top, twice over.
        float kept, moreLow, dull, duller;
        std::array<float, joins> place, lump, bend;
    };
    static constexpr std::array<Measured, 4> measured { {
        // Spring 1, one way
        { 156, 114, 287, 0.9849f, 0.95794f, -0.01655f, 0.03642f, 0.03445f,
          { 0.0129f, 0.0731f, 0.1006f, 0.1946f, 0.5000f, 0.7867f, 0.8564f, 0.8732f, 0.9517f },
          { 0.0237f, 0.0638f, 0.0249f, 0.0764f, 0.0396f, 0.4292f, 0.2042f, 0.0966f, 0.0342f },
          { -0.0818f, -0.0668f, 0.0519f, -0.0210f, 0.0392f, -0.0176f, -0.0424f, -0.0455f, -0.0009f } },
        // Spring 1, the other way
        { 156, 114, 286, 0.1734f, 0.95105f, -0.00461f, 0.03642f, 0.03445f,
          { 0.0129f, 0.0731f, 0.1006f, 0.1946f, 0.5000f, 0.7867f, 0.8564f, 0.8732f, 0.9517f },
          { 0.0266f, 0.0716f, 0.0280f, 0.0858f, 0.0445f, 0.4823f, 0.2295f, 0.1085f, 0.0385f },
          { -0.0258f, -0.0211f, 0.0164f, -0.0066f, 0.0123f, -0.0056f, -0.0134f, -0.0143f, -0.0003f } },
        // Spring 2, one way
        { 197, 140, 363, 0.6773f, 0.92773f, 0.03713f, 0.01549f, 0.01983f,
          { 0.0268f, 0.0391f, 0.2955f, 0.4364f, 0.5000f, 0.5160f, 0.7685f, 0.8543f, 0.9266f },
          { 0.0638f, 0.0742f, 0.0412f, 0.1959f, 0.3502f, 0.2010f, 0.0287f, 0.3571f, 0.3401f },
          { -0.3306f, -0.1365f, -0.0370f, -0.0406f, 0.0392f, 0.0866f, -0.0118f, -0.0356f, 0.0879f } },
        // Spring 2, the other way
        { 197, 140, 373, 0.0472f, 0.98421f, 0.00388f, 0.01549f, 0.01983f,
          { 0.0268f, 0.0391f, 0.2955f, 0.4364f, 0.5000f, 0.5160f, 0.7685f, 0.8543f, 0.9266f },
          { 0.0596f, 0.0693f, 0.0385f, 0.1828f, 0.3268f, 0.1875f, 0.0268f, 0.3332f, 0.3173f },
          { -0.8670f, -0.3580f, -0.0971f, -0.1065f, 0.1029f, 0.2270f, -0.0310f, -0.0935f, 0.2305f } }
    } };

    class Coil
    {
    public:
        // wear: what each length loses off the top, so nothing high stays caught between two lumps.
        void prepare (const Measured& m, double slow, float newWear)
        {
            shape = &m;
            wear = newWear;
            lowStep = static_cast<float> (1.0 - std::pow (0.81, 12000.0 / slow));
            // The same length in ms at any rate. The allpasses hold a sound up too, by this many samples in the lows.
            const auto held = static_cast<double> (m.gentle) * (0.7 / 1.3) + static_cast<double> (m.steep) * (0.22 / 1.78);
            const auto whole = (m.delay + held) * slow / 12000.0 - held;
            std::size_t gentle = 0, steep = 0, line = 0;
            for (std::size_t i = 0; i < sections; ++i)
            {
                const auto to = i < joins ? static_cast<double> (m.place[i]) : 1.0;
                const auto upTo = [to] (double all) { return static_cast<std::size_t> (std::lround (to * all)); };
                auto& s = parts[i];
                s.gentle.resize (upTo (static_cast<double> (m.gentle)) - gentle);
                s.steep.resize (upTo (static_cast<double> (m.steep)) - steep);
                s.line.resize (std::max<std::size_t> (1, upTo (whole) - line));
                gentle += s.gentle.size();
                steep += s.steep.size();
                line += s.line.size();
            }
            clear();
        }
        void clear() noexcept
        {
            for (auto& s : parts)
            {
                std::fill (s.gentle.begin(), s.gentle.end(), Both {});
                std::fill (s.steep.begin(), s.steep.end(), Both {});
                std::fill (s.line.begin(), s.line.end(), Both {});
                s.at = 0;
                s.before = {};
            }
            sumBefore.fill (0.0f);
            moveBefore.fill (0.0f);
            ends.fill ({});
        }
        // hit goes in at the driver's end, shaken all along it, and struck at one place.
        float tick (float hit, float shaken, float struck) noexcept
        {
            std::array<Both, sections> from, to;
            for (std::size_t i = 0; i < sections; ++i)
                from[i] = parts[i].line[parts[i].at];
            to[0].on = hit - ends[0].bounce (*shape, lowStep, from[0].back);
            to[joins].back = ends[1].bounce (*shape, lowStep, from[joins].on);
            // Each join is a step, which sends some of everything back, and a lump just after it, which sends back the highs.
            for (std::size_t j = 0; j < joins; ++j)
            {
                const auto r = from[j].on, l = from[j + 1].back, k = shape->bend[j], c = std::sqrt (1.0f - k * k), g = shape->lump[j];
                const auto h = 1.0f / (1.0f + g), m = h * (sumBefore[j] - (1.0f - g) * moveBefore[j]);
                const auto q = ((h - 1.0f) * c * r + h * l + m) / (1.0f - (h - 1.0f) * k), after = c * r + k * q, move = q + after;
                sumBefore[j] = after + l;
                moveBefore[j] = move;
                to[j + 1].on = move - l;
                to[j].back = c * q - k * r;
            }
            if (shaken != 0.0f)
                for (std::size_t i = 0; i < sections; ++i)
                {
                    to[i].on += (i % 3 == 0 ? -1.0f : 1.0f) * shaken;
                    to[i].back += (i % 2 == 0 ? 0.8f : -0.8f) * shaken;
                }
            if (struck != 0.0f)
            {
                strikes = strikes + 3 >= sections ? strikes + 3 - sections : strikes + 3;
                to[strikes].on += struck;
                to[strikes].back -= struck;
            }
            for (std::size_t i = 0; i < sections; ++i)
            {
                auto& s = parts[i];
                auto x = to[i];
                const auto was = s.before;
                s.before = x;
                x.on += wear * (was.on - x.on);
                x.back += wear * (was.back - x.back);
                for (auto& z : s.gentle)
                    x = pass (z, 0.30f, x);
                for (auto& z : s.steep)
                    x = pass (z, 0.78f, x);
                s.line[s.at] = x;
                s.at = s.at + 1 >= s.line.size() ? 0 : s.at + 1;
            }
            return shape->level * from[joins].on;
        }

    private:
        // The sound going on to the far end, and the sound coming back.
        struct Both
        {
            float on = 0.0f, back = 0.0f;
        };
        struct Section
        {
            std::vector<Both> gentle, steep, line;
            std::size_t at = 0;
            Both before;
        };
        struct End
        {
            float bounce (const Measured& m, float lowStep, float x) noexcept
            {
                one += (1.0f - m.dull) * (x - one);
                const auto y = m.duller * (one + three) + (1.0f - 2.0f * m.duller) * two;
                three = two;
                two = one;
                low += lowStep * (y - low);
                return m.kept * y + m.moreLow * low;
            }
            float one = 0.0f, two = 0.0f, three = 0.0f, low = 0.0f;
        };
        static Both pass (Both& z, float a, Both x) noexcept
        {
            const Both y { a * x.on + z.on, a * x.back + z.back };
            z = { x.on - a * y.on, x.back - a * y.back };
            return y;
        }
        const Measured* shape = &measured[0];
        std::array<Section, sections> parts;
        std::array<float, joins> sumBefore {}, moveBefore {};
        std::array<End, 2> ends {};
        float lowStep = 0.19f, wear = 0.0f;
        std::size_t strikes = 0;
    };

    struct Filter
    {
        void highPass (double hz, double q, double rate) noexcept { shape (hz, q, rate, true); }
        void lowPass (double hz, double q, double rate) noexcept { shape (hz, q, rate, false); }
        void clear() noexcept { one = two = 0.0; }
        double tick (double x) noexcept
        {
            const auto y = b0 * x + one;
            one = b1 * x - a1 * y + two;
            two = b0 * x - a2 * y;
            return y;
        }
        void shape (double hz, double q, double rate, bool high) noexcept
        {
            const auto w = 6.283185307179586 * std::min (hz / rate, 0.45), c = std::cos (w), a = std::sin (w) / (2.0 * q), n = 1.0 / (1.0 + a);
            b0 = 0.5 * (high ? 1.0 + c : 1.0 - c) * n;
            b1 = (high ? -2.0 : 2.0) * b0;
            a1 = -2.0 * c * n;
            a2 = (1.0 - a) * n;
        }
        double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0, one = 0.0, two = 0.0;
    };

    double rate = 48000.0, leakBy = 0.0, step = 0.001, before = 0.0;
    std::size_t every = 4, inAt = 0, outAt = 0, phase = 0;
    std::vector<float> down, in;
    std::array<float, taps> out {};
    std::array<float, taps> knocked {};
    std::array<Coil, measured.size()> coils, knockedCoils;
    Taken first, second;
    double takenStep = 0.0, levelStep = 0.0, howlStep = 0.0, level = 22.76, howling = 0.0, ringing = 0.0;
    float knockedNow = 0.0f, knockHeard = 0.0f;
    Filter knockLowEnd, knockTopEnd, lowEnd, topEnd, slowLowEnd, slowTopEnd;
    Glide mix { 1.0, 1.0 }, leak { 1.0, 1.0 }, hit { 0.1, 0.1 }, round { 0.0, 0.0 };
    FourTimes curves;
    FourTimes::Side driver, output;
    std::array<Frame, static_cast<std::size_t> (latencySamples)> dry {};
    std::size_t dryAt = 0;
    Random noise { 1 };
    struct Swing
    {
        double place = 0.0, speed = 0.0;
    };
    std::array<Swing, 4> body {};
    std::array<double, 4> turnCos {}, turnSin {};
    double keep = 1.0;
    double slowRate = 12000.0;
    float gritBefore = 0.0f, roundStep = 0.1f, lows = 0.0f, back = 0.0f, knock = 0.0f, rattle = 0.0f;
};
}
