// The slice deck in free time, held to itself as it was before the clock (tests/before-clock/, a copy from 8746667):
// the same playing gives the same sound, sample for sample. The copy has one later change, made to both: hits are heard
// once, as sharp as recorded (Window::hitNear). Delete both once the clock is in and signed off.

#include "../source/library/rumination-lab/sound/Deck.h"
#include "before-clock/Deck.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <memory>
#include <random>
#include <vector>

namespace
{
constexpr int block = 32;

// One deck, played: the same settings for either version.
template <typename Deck>
struct Player
{
    std::unique_ptr<Deck> deck = std::make_unique<Deck>();
    typename Deck::Settings s;
    std::vector<float> left = std::vector<float> (block), right = std::vector<float> (block);

    Player()
    {
        deck->prepare (48000.0, block, 20.0);
        s.balance = 1.0;
    }

    void run (const std::vector<float>& inL, const std::vector<float>& inR)
    {
        deck->set (s);
        deck->process (inL.data(), inR.data(), left.data(), right.data(), block);
    }
};

// A gesture made on both.
template <typename Change>
void both (Player<rumination::Deck>& now, Player<before_clock::Deck>& before, Change&& change)
{
    change (now.s);
    change (before.s);
}
}

TEST_CASE ("Library: Deck in free time is as it was before the clock, sample for sample", "[library][clock]")
{
    Player<rumination::Deck> now;
    Player<before_clock::Deck> before;
    std::mt19937 random { 7 };
    const auto pick = [&random] { return static_cast<double> (random() % 10000u) / 9999.0; };
    std::vector<float> inL (block), inR (block);

    auto worst = 0.0f, loudest = 0.0f;
    auto apart = 0.0;
    for (int b = 0; b < 45000; ++b)   // 30 seconds
    {
        // Two notes and a hit every half second.
        for (int i = 0; i < block; ++i)
        {
            const auto t = static_cast<double> (b * block + i) / 48000.0, since = std::fmod (t, 0.5);
            const auto hit = 0.5 * std::exp (-since * 40.0) * std::sin (6.283185307179586 * 1800.0 * since);
            inL[static_cast<std::size_t> (i)] = static_cast<float> (0.2 * std::sin (6.283185307179586 * 220.0 * t) + hit);
            inR[static_cast<std::size_t> (i)] = static_cast<float> (0.2 * std::sin (6.283185307179586 * 331.0 * t) + hit);
        }

        // Rec, 3 seconds, let go: a marked loop. Then something is changed every 0.4 seconds, and Rec again at 16.
        if (b == 1500 || b == 24000)
            both (now, before, [] (auto& s) { s.record = true; s.play = false; });
        if (b == 6000 || b == 30000)
            both (now, before, [] (auto& s) { s.record = false; s.play = true; });
        if (b > 6000 && b % 600 == 0)
        {
            const auto what = random() % 12u;
            const auto v = pick(), w = pick();
            const auto k = static_cast<std::size_t> (random() % 16u);
            both (now, before, [&] (auto& s) {
                switch (what)
                {
                    case 0: s.position = 0.8 * v; break;
                    case 1: s.size = 0.02 + 0.3 * v; break;
                    case 2: s.speed = v < 0.4 ? 1.0 : 4.0 * w - 2.0; break;
                    case 3: s.pitch = std::round (24.0 * v - 12.0); break;
                    case 4: s.grain = 0.02 + 0.13 * v; break;
                    case 5: s.slices = v < 0.3 ? 0 : v < 0.6 ? 4 : 16; break;
                    case 6: s.locks[k].semitones = std::round (24.0 * v - 12.0); s.locks[k].retrig = w < 0.5 ? 1 : 4; break;
                    case 7: s.locks[k].reverse = v < 0.5; s.locks[k].nudge = 0.4 * (w - 0.5); break;
                    case 8: s.locks[k].chance = v; s.locks[k].pitchVary = 5.0 * w; break;
                    case 9: s.off = v < 0.5 ? 0u : 1u << k; break;
                    case 10: s.send = 0.5 * v; s.pan = w - 0.5; break;
                    default: s.rtz = ! s.rtz; break;
                }
            });
        }
        now.run (inL, inR);
        before.run (inL, inR);
        for (std::size_t i = 0; i < static_cast<std::size_t> (block); ++i)
        {
            worst = std::max ({ worst, std::abs (now.left[i] - before.left[i]), std::abs (now.right[i] - before.right[i]) });
            loudest = std::max (loudest, std::abs (now.left[i]));
        }
        const auto& a = now.deck->read();
        const auto& c = before.deck->read();
        apart = std::max ({ apart, std::abs (a.begin - c.begin), std::abs (a.size - c.size), std::abs (a.head - c.head),
                            std::abs (a.markedPosition - c.markedPosition), std::abs (a.markedSize - c.markedSize) });
    }
    CHECK (loudest > 0.05f);       // it did play
    CHECK (worst < 1e-6f);
    CHECK (apart < 1e-9);
}
