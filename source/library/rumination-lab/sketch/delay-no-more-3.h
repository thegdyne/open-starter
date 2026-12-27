#pragma once

#include "../sound/DelayNoMore3.h"

// delay-no-more-3.html's sound: the three delays, which of them hear the input, and their outputs mixed to stereo. The example of loading them.
namespace rumination
{
class DelaysSketch
{
public:
    static constexpr std::size_t count = DelayNoMore3::count;
    struct Settings
    {
        DelayNoMore3::Settings delays;
        std::array<double, count> in { 1.0, 1.0, 1.0 }, level { 0.8, 0.8, 0.8 };
        double width = 0.7, mix = 0.5;   // 1 left, 2 in the middle, 3 right. Mix: the input, both, only the delays
    };

    void prepare (double rate)
    {
        quick = glideOver (0.015, rate);
        three.prepare (rate);
        set (settings);
        for (auto* list : { &in, &left, &right })
            for (auto& glide : *list)
                glide.jump();
        dry.jump();
        wet.jump();
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        three.set (s.delays);
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto angle = ((static_cast<double> (k) - 1.0) * s.width + 1.0) * std::numbers::pi / 4.0;
            in[k].to = s.in[k];
            left[k].to = s.level[k] * std::cos (angle);
            right[k].to = s.level[k] * std::sin (angle);
        }
        dry.to = std::min (1.0, 2.0 - 2.0 * s.mix);
        wet.to = std::min (1.0, 2.0 * s.mix);
    }

    Frame tick (Frame sound) noexcept
    {
        const auto mono = 0.5 * static_cast<double> (sound.left + sound.right);
        DelayNoMore3::Three into;
        for (std::size_t k = 0; k < count; ++k)
            into[k] = mono * in[k].tick (quick);
        const auto out = three.tick (into);
        auto l = 0.0, r = 0.0;
        for (std::size_t k = 0; k < count; ++k)
        {
            l += out[k] * left[k].tick (quick);
            r += out[k] * right[k].tick (quick);
        }
        const auto d = dry.tick (quick), w = wet.tick (quick);
        return { ceiling (static_cast<double> (sound.left) * d + l * w), ceiling (static_cast<double> (sound.right) * d + r * w) };
    }

    const DelayNoMore3& delays() const noexcept { return three; }

private:
    // Nothing under 0.7 is touched, and it never reaches 1.
    static float ceiling (double v) noexcept
    {
        const auto size = std::abs (v);
        return static_cast<float> (size <= 0.7 ? v : std::copysign (0.7 + 0.28 * std::tanh ((size - 0.7) / 0.28), v));
    }

    Settings settings;
    DelayNoMore3 three;
    std::array<Glide, count> in, left, right;
    Glide dry, wet;
    double quick = 0.001;
};
}
