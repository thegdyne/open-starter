#pragma once

#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// Nothing gets past its Ceiling, not even between the samples, where a converter would clip. Push drives the sound up into it,
// for loud. Grown from the one in Noise Engine (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar), which
// went up to 3 dB over between samples and was 20 ms late.
//
// It looks ahead, so it is already down when a peak comes, and it goes down in a curve and not a corner. Both sides are turned
// down together. All of it is `latencySamples` late: 1.5 ms at 48 kHz.
class Limiter
{
public:
    static constexpr int latencySamples = 72;

    struct Settings
    {
        float push = 0.0f;       // dB, 0 to 24
        float ceiling = -1.0f;   // dB, -12 to 0
        float release = 0.1f;    // seconds, 0.02 to 1
    };

    Limiter()
    {
        // Three places between each two samples, from the 12 nearest: a windowed sinc.
        for (std::size_t k = 0; k < between.size(); ++k)
        {
            auto sum = 0.0;
            for (std::size_t i = 0; i < taps; ++i)
            {
                const auto x = static_cast<double> (i) - 5.0 - static_cast<double> (k + 1) / 4.0;
                const auto window = 0.5 + 0.5 * std::cos (std::numbers::pi * x / 6.25);
                between[k][i] = window * std::sin (std::numbers::pi * x) / (std::numbers::pi * x);
                sum += between[k][i];
            }
            for (auto& t : between[k])
                t /= sum;
        }
    }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        holdFor = static_cast<int> (0.01 * rate);
        push.jump();
        ceiling.jump();
        line = {};
        at = 0;
        lowest = {};
        first = 0;
        count = 0;
        time = 0;
        down = 1.0;
        held = 0;
        for (auto* b : { &one, &two })
            b->reset();
        gain = 1.0;
        set (settings);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        push.to = std::pow (10.0, std::clamp (static_cast<double> (s.push), 0.0, 24.0) / 20.0);
        ceiling.to = std::pow (10.0, std::clamp (static_cast<double> (s.ceiling), -12.0, 0.0) / 20.0);
        release = glideOver (std::clamp (static_cast<double> (s.release), 0.005, 5.0), rate);
    }

    Frame tick (Frame in) noexcept
    {
        push.tick (step);
        ceiling.tick (step);
        const auto safe = [] (float v) { return isSane (static_cast<double> (v)) ? static_cast<double> (v) : 0.0; };
        line[at] = { safe (in.left) * push.now, safe (in.right) * push.now };

        // The loudest the sound is from one sample to the next, half the taps ago.
        const auto top = std::max (loudest (0), loudest (1));
        const auto need = std::min (1.0, 0.985 * ceiling.now / std::max (1.0e-9, top));
        const auto least = leastOf (need);
        if (least <= down)
        {
            down = least;
            held = holdFor;
        }
        else if (held > 0)
            --held;
        else
            down += (least - down) * release;
        gain = two.tick (one.tick (down));

        const auto& late = line[(at + line.size() - static_cast<std::size_t> (latencySamples)) % line.size()];
        at = (at + 1) % line.size();
        const auto end = ceiling.now;
        const auto out = [&] (double v) { return static_cast<float> (std::clamp (v * gain, -end, end)); };
        return { out (late[0]), out (late[1]) };
    }

    double reduction() const noexcept { return -20.0 * std::log10 (std::max (1.0e-6, gain)); }   // in dB, 0 or more, for a meter

private:
    static constexpr std::size_t taps = 12;
    static constexpr int seenLate = 6, ahead = latencySamples - seenLate + 1;   // how long each peak's gain is kept

    // The average of the last `ahead / 2`. Two in a row make the curve down.
    struct Average
    {
        static constexpr std::size_t length = static_cast<std::size_t> (ahead) / 2;
        void reset() noexcept
        {
            last.fill (1.0);
            sum = static_cast<double> (length);
            place = 0;
        }
        double tick (double v) noexcept
        {
            sum += v - last[place];
            last[place] = v;
            place = place + 1 == length ? 0 : place + 1;
            return sum / static_cast<double> (length);
        }
        std::array<double, length> last {};
        double sum = 0.0;
        std::size_t place = 0;
    };

    double loudest (std::size_t side) const noexcept
    {
        const auto back = [&] (std::size_t n) { return line[(at + line.size() - n) % line.size()][side]; };
        auto most = std::max (std::abs (back (static_cast<std::size_t> (seenLate))), std::abs (back (static_cast<std::size_t> (seenLate) - 1)));
        for (const auto& t : between)
        {
            auto sum = 0.0;
            for (std::size_t i = 0; i < taps; ++i)
                sum += t[i] * back (taps - 1 - i);
            most = std::max (most, std::abs (sum));
        }
        return most;
    }

    // The least gain any peak still on its way needs. Kept in order, smallest first, each dropped when a smaller one comes.
    double leastOf (double need) noexcept
    {
        ++time;
        if (count > 0 && time - lowest[first].when >= ahead)
        {
            first = (first + 1) % lowest.size();
            --count;
        }
        while (count > 0 && lowest[(first + count - 1) % lowest.size()].gain >= need)
            --count;
        lowest[(first + count) % lowest.size()] = { need, time };
        ++count;
        return lowest[first].gain;
    }

    struct Need
    {
        double gain = 1.0;
        long long when = 0;
    };

    double rate = 48000.0, step = 0.002, release = 0.0002, down = 1.0, gain = 1.0;
    int held = 0, holdFor = 480;
    Settings settings;
    Glide push { 1.0, 1.0 }, ceiling { 0.891, 0.891 };
    std::array<std::array<double, taps>, 3> between {};
    std::array<std::array<double, 2>, 128> line {};
    std::size_t at = 0, first = 0, count = 0;
    std::array<Need, 128> lowest {};
    long long time = 0;
    Average one, two;
};
}
