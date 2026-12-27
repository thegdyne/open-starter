#pragma once

#include "../../source/library/rumination-lab/sound/Breakup.h"
#include "../../source/library/rumination-lab/sound/Drive.h"
#include "../../source/library/rumination-lab/sound/Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

// Three dirty delays, and how they feed each other. Grit drives what goes in, then makes each delay duller and its
// chip slower. Past 1200 ms a delay breaks up (Breakup.h).
// Sloth No More's Delays.h as it was at 0.1.1, kept to hold DelayNoMore3.h to its sound. Never change it.
namespace sloth
{
using namespace rumination;
class Delays
{
public:
    static constexpr std::size_t count = 3;
    using Three = std::array<double, count>;

    struct Settings
    {
        Three ms { 240.0, 360.0, 540.0 }, level { 0.8, 0.8, 0.8 };
        double feedback = 0.5, cross = 0.3, grit = 0.25, width = 0.7;
        bool chain = false;   // one into the next
    };
    struct Moves
    {
        Three octaves {}, lift {}, place {};   // of the time, and added to the level and the pan
    };
    // For the page: where each is heading, where its time has got to, and how loud it is.
    struct Shown
    {
        Three aim {}, ms {}, level {}, place {}, loud {};
        double line = Breakup::lineMs;   // ms, where they start to break up
    };

    void prepare (double newRate, const Settings& s, const Moves& m)
    {
        rate = newRate;
        const auto length = static_cast<std::size_t> (rate * 2.8);
        auto seed = std::uint32_t { 0 };
        for (auto& stage : stages)
        {
            stage = {};
            stage.line.assign (length, 0.0f);
            stage.breakup.prepare (rate, ++seed);
        }
        quick = glideOver (0.015, rate);
        slow = glideOver (0.12, rate);
        blocker = 1.0 - 2.0 * std::numbers::pi * 20.0 / rate;
        quieter = std::pow (0.9999, 48000.0 / rate);
        set (s, m);
        drive.prepare (rate);
        for (auto* glide : { &makeUp, &self, &next, &ring, &chain })
            glide->jump();
        for (auto& stage : stages)
        {
            stage.breakup.jump();
            for (auto* glide : { &stage.time, &stage.level, &stage.left, &stage.right })
                glide->jump();
        }
    }

    // Every tickSamples.
    void set (const Settings& s, const Moves& m) noexcept
    {
        // Feedback is how long it goes on. Cross is how much of it goes to the next delay and not to itself. Up to 80%
        // the gain round any loop is never above Feedback, so the repeats always die away. From there it climbs past 1.
        const auto danger = std::clamp ((s.feedback - 0.8) / 0.2, 0.0, 1.0);
        const auto all = s.feedback * 1.04 + 0.25 * danger * danger, own = all * (1.0 - s.cross);
        const auto held = std::pow (std::max (0.02, 1.0 - own), 3.0 * (1.0 - danger));
        self.to = own;
        next.to = s.chain ? 0.0 : all * s.cross;
        ring.to = s.chain ? all * s.cross * held : 0.0;
        chain.to = s.chain ? 1.0 : 0.0;

        const auto push = 1.0 + s.grit * s.grit * 14.0;
        drive.set ({ static_cast<float> (20.0 * std::log10 (push)) });
        makeUp.to = std::pow (push, -0.6);
        chip = std::min (1.0, 48000.0 * (1.0 - 0.86 * s.grit) / rate);
        rough = std::clamp (s.grit * 1.5 - 0.15, 0.0, 1.0);
        const auto brightest = 10500.0 * std::pow (0.2, s.grit);

        shown.line = Breakup::lineMs;

        for (std::size_t k = 0; k < count; ++k)
        {
            auto& stage = stages[k];
            const auto ms = turnBackTime (s.ms[k] * std::exp2 (m.octaves[k]), 20.0, 2600.0);
            const auto place = turnBack ((static_cast<double> (k) - 1.0) * s.width + m.place[k], -1.0, 1.0);
            const auto angle = (place + 1.0) * std::numbers::pi / 4.0;
            stage.time.to = ms * 0.001 * rate;
            stage.level.to = turnBack (s.level[k] + m.lift[k], 0.0, 1.0);
            stage.left.to = std::cos (angle);
            stage.right.to = std::sin (angle);
            stage.dull = 1.0 - std::exp (-2.0 * std::numbers::pi * brightest / (1.0 + ms / 1600.0) / rate);
            stage.breakup.set (ms);
            shown.aim[k] = ms;
            shown.ms[k] = stage.time.now / rate * 1000.0;
            shown.level[k] = stage.level.to;
            shown.place[k] = place;
            shown.loud[k] = stage.loud;
        }
    }

    struct Pair
    {
        double left = 0.0, right = 0.0;
    };

    Pair tick (double in) noexcept
    {
        const auto feed = static_cast<float> (in);
        // Drive is 48 samples late, so the first echo is too: about a millisecond.
        const auto driven = static_cast<double> (drive.tick ({ feed, feed }).left) * makeUp.tick (quick);
        const auto toSelf = self.tick (quick), toNext = next.tick (quick), round = ring.tick (quick), along = chain.tick (quick);
        const auto one = stages[0].out, two = stages[1].out, three = stages[2].out;
        const Three into {
            driven + one * toSelf + three * (toNext + round),
            driven * (1.0 - along) + two * toSelf + one * (toNext + along),
            driven * (1.0 - along) + three * toSelf + two * (toNext + along)
        };

        Pair out;
        for (std::size_t k = 0; k < count; ++k)
        {
            auto& stage = stages[k];
            const auto heard = run (stage, into[k]) * stage.level.tick (quick);
            stage.loud = std::max (stage.loud * quieter, std::abs (heard));
            out.left += heard * stage.left.tick (quick);
            out.right += heard * stage.right.tick (quick);
        }
        return out;
    }

    const Shown& show() const noexcept { return shown; }

private:
    struct Stage
    {
        std::vector<float> line;
        std::size_t at = 0;
        Breakup breakup;
        Glide time, level, left, right;   // time in samples
        double dull = 1.0, phase = 0.0, held = 0.0, low = 0.0, lastLow = 0.0, out = 0.0, loud = 0.0;
    };

    double run (Stage& stage, double in) const noexcept
    {
        stage.line[stage.at] = static_cast<float> (std::tanh (in));
        const auto late = stage.breakup.tick (read (stage, stage.time.tick (slow)));
        stage.at = stage.at + 1 < stage.line.size() ? stage.at + 1 : 0;

        // The chip: a sample and hold, then the low-pass and a DC blocker.
        stage.phase += chip;
        if (stage.phase >= 1.0)
        {
            stage.phase -= 1.0;
            stage.held = late;
        }
        stage.low += (late + (stage.held - late) * rough - stage.low) * stage.dull;
        stage.out = stage.low - stage.lastLow + blocker * stage.out;
        stage.lastLow = stage.low;
        if (! isSane (stage.out))
        {
            stage.out = stage.low = stage.lastLow = stage.held = 0.0;
            stage.breakup.clear();
        }
        return stage.out;
    }

    // This many samples back, between samples (Hermite).
    static double read (const Stage& stage, double behind) noexcept
    {
        const auto length = stage.line.size();
        auto place = static_cast<double> (stage.at) - behind;
        if (place < 0.0)
            place += static_cast<double> (length);
        const auto i = std::min (static_cast<std::size_t> (std::max (0.0, place)), length - 1);
        const auto f = place - static_cast<double> (i);
        const auto sample = [&] (std::size_t k) { return static_cast<double> (stage.line[k % length]); };
        const auto a = sample (i + length - 1), b = sample (i), c = sample (i + 1), d = sample (i + 2);
        const auto m = 0.5 * (c - a), n = a - 2.5 * b + 2.0 * c - 0.5 * d, o = 0.5 * (d - a) + 1.5 * (b - c);
        return ((o * f + n) * f + m) * f + b;
    }

    double rate = 48000.0, quick = 0.001, slow = 0.0002, blocker = 0.997, quieter = 0.9999;
    double chip = 1.0, rough = 0.0;
    rumination::Drive drive;
    Glide makeUp, self, next, ring, chain;
    std::array<Stage, count> stages;
    Shown shown;
};
}
