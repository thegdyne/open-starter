#pragma once

#include "../../../params/Params.h"
#include "Glide.h"
#include "Lorenz.h"
#include "Rossler.h"
#include "Sloths.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// The standard modulation. One source is seen as a pair of signals, a and b, each -1 to 1. Of n modulated
// controls, control k takes a cos θ + b sin θ, with θ k/n of a turn: four controls are in quadrature (0, 90,
// 180 and 270 degrees), more spread evenly round, so no two neighbours move together. Each control has an
// attenuverter, -1 to 1, that says how far and which way; the movement is in the control's own 0 to 1 travel,
// and turns back at the ends so a control set at its end still moves.
//
// In the capsule:
//
//   inline constexpr std::array modulated { rumination::Target { &param::time, &param::timeMod }, ... };
//   rumination::Lorenz lorenz;
//   rumination::Targets<modulated.size()> targets { modulated };
//   every tickSamples:  lorenz.advance (seconds, speed);
//                       targets.read (get);
//                       targets.move (rumination::planeOf (lorenz), on);
//   then targets.value (i) is control i's value, in its own units, and targets.normalised (i) is for the page.
namespace rumination
{
struct Plane
{
    double a = 0.0, b = 0.0;
};

// The sources as planes.
inline Plane planeOf (const Lorenz& lorenz) noexcept
{
    const auto q = lorenz.sources();
    return { q[0], q[2] };
}
inline Plane planeOf (const Rossler& rossler) noexcept { return { rossler.outX(), rossler.outY() }; }
inline Plane planeOf (const Sloths& sloths, std::size_t which = 0) noexcept
{
    const auto& s = sloths.signals();
    return { s.x[which], s.y[which] };
}

// Control k of n.
inline double phaseOf (Plane p, std::size_t k, std::size_t n) noexcept
{
    const auto turn = 6.283185307179586 * static_cast<double> (k) / static_cast<double> (std::max<std::size_t> (n, 1));
    return std::clamp (p.a * std::cos (turn) + p.b * std::sin (turn), -1.0, 1.0);
}

// A value in a control's 0 to 1 travel and back, as the host does it (skew below 1 gives the low end more).
inline double toTravel (const params::FloatParameter& knob, double value) noexcept
{
    const auto part = std::clamp ((value - knob.minimum) / (knob.maximum - knob.minimum), 0.0, 1.0);
    return std::abs (knob.skew - 1.0f) < 1e-6f ? part : std::pow (part, static_cast<double> (knob.skew));
}
inline double fromTravel (const params::FloatParameter& knob, double travel) noexcept
{
    const auto part = std::abs (knob.skew - 1.0f) < 1e-6f ? std::clamp (travel, 0.0, 1.0) : std::pow (std::clamp (travel, 0.0, 1.0), 1.0 / static_cast<double> (knob.skew));
    return knob.minimum + part * (knob.maximum - knob.minimum);
}

// Where modulation takes a control: its travel, plus amount (-1 to 1) times the signal, turned back at the ends.
inline double moveTravel (double travel, double amount, double signal) noexcept { return turnBack (travel + amount * signal, 0.0, 1.0); }

// A control and its attenuverter. The attenuverter's own range, whatever it is, counts as -1 to 1.
struct Target
{
    const params::FloatParameter* knob;
    const params::FloatParameter* amount;
};

template <std::size_t count>
class Targets
{
public:
    constexpr explicit Targets (std::array<Target, count> list) noexcept : targets (list) {}

    template <typename Get>
    void read (Get&& get) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& t = targets[i];
            travel[i] = toTravel (*t.knob, static_cast<double> (get (*t.knob)));
            const auto a = (static_cast<double> (get (*t.amount)) - t.amount->minimum) / (t.amount->maximum - t.amount->minimum);
            amount[i] = std::abs (a * 2.0 - 1.0) < 0.005 ? 0.0 : std::clamp (a * 2.0 - 1.0, -1.0, 1.0);
        }
    }

    // on false leaves every control where it is set.
    void move (Plane source, bool on = true) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
            moved[i] = on ? moveTravel (travel[i], amount[i], phaseOf (source, i, count)) : travel[i];
    }

    double value (std::size_t i) const noexcept { return fromTravel (*targets[i].knob, moved[i]); }
    double normalised (std::size_t i) const noexcept { return moved[i]; }
    const std::array<Target, count>& list() const noexcept { return targets; }

private:
    std::array<Target, count> targets;
    std::array<double, count> travel {}, amount {}, moved {};
};
}
