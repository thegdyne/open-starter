// The instrument parts (source/library/rumination-lab/sound/): Breath, Reed, Tube, Movement and Noise, put together as a
// small duduk and held to the sketch they came from.

#include "../source/library/rumination-lab/sound/Breath.h"
#include "../source/library/rumination-lab/sound/Movement.h"
#include "../source/library/rumination-lab/sound/Noise.h"
#include "../source/library/rumination-lab/sound/Reed.h"
#include "../source/library/rumination-lab/sound/Tube.h"
#include "helpers/instrument_parts_take.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>

namespace
{
constexpr int blockSize = 128;   // the controls are worked out this often, as in the sketch

// The five parts and nothing else: no tuning table, no body, no room. This is how an instrument puts them together.
struct SmallDuduk
{
    struct Hands
    {
        bool blowing = false, endless = false;
        double hand = 0.0, vibrato = 1.0;
        int picked = 62;
    };

    explicit SmallDuduk (double sampleRate) : rate (sampleRate)
    {
        breath.prepare (rate, rumination::Breath::Settings());
        reed.prepare (rate, rumination::Reed::Settings());
        tube.prepare (rate, rumination::Tube::Settings());
        movement.prepare (rate, rumination::Movement::Settings());
        noise.prepare (rate, rumination::Noise::Settings());
    }

    void block (const Hands& hands, std::vector<double>& out)
    {
        const auto seconds = blockSize / rate;
        const auto tongue = [this] {
            reed.tap (breath.blows(), luck);
            movement.begin();
        };
        if (hands.blowing && ! wasBlowing)
            tongue();
        wasBlowing = hands.blowing;

        rumination::Breath::Wants wants;
        wants.blowing = hands.blowing;
        wants.moved = hands.picked != picked && (picked > 0 || ! hands.blowing);
        wants.drains = (0.45 + hands.hand) / 9.0;
        wants.endless = hands.endless;
        picked = hands.picked;
        breath.run (seconds, wants, luck);
        if (breath.begun())
            noise.puff (1.0);
        if (breath.back())
        {
            tongue();
            noise.puff (0.8);
        }

        const auto flows = breath.flows();
        movement.note (seconds, picked, flows, ! breath.taking() || ! breath.breathing() || breath.intakeTime() > 0.02);
        rumination::Movement::Now moves;
        moves.picked = picked;
        moves.flows = flows;
        moves.amount = hands.vibrato;
        moves.alive = 3.25;
        movement.run (seconds, moves, chance);

        rumination::Breath::Aim aim;
        aim.hand = hands.hand;
        aim.lean = movement.lean();
        aim.drift = movement.drift();
        aim.shift = movement.shift();
        aim.lasted = movement.lasted();
        aim.alive = 0.065;
        aim.rings = tube.ringing() > 0.12;
        aim.slipping = reed.slipping();
        breath.aim (seconds, aim);

        const auto hz = 440.0 * std::pow (2.0, (movement.midi() - 69) / 12.0), size = hz / 293.665;
        rumination::Reed::Now blown;
        blown.size = size;
        blown.flows = flows;
        blown.pushed = breath.pushed (1.0);
        blown.held = movement.held();
        blown.ringing = tube.ringing();
        reed.run (seconds, blown, chance);
        tube.to (0.92 / hz * std::pow (2.0, -movement.cents() / 1200.0), movement.jumps());
        tube.run (size, reed.scaled (size), reed.slipping());

        rumination::Noise::Now air;
        air.flows = flows;
        air.sucks = breath.sucks();
        air.lungs = breath.lungs();
        air.tone = breath.tone();
        noise.run (air);

        for (int i = 0; i < blockSize; ++i)
        {
            movement.tick();
            noise.tick (movement.shift(), breath.mouth(), chance);
            for (int step = 0; step < rumination::fastSteps; ++step)
            {
                const auto mouth = breath.tick();
                const auto arriving = tube.arriving (reed.touch(), 0.16 * movement.shift());
                tube.put (reed.meet (arriving, mouth, noise.into (reed.flow())));
            }
            tube.count();
            noise.out (reed.flow(), reed.brightness());
            out.push_back (0.4 * (tube.heard() * movement.dip (0.5) + noise.hissed()) + noise.inhaled());
        }
        tube.settle (blockSize);
    }

    double rate;
    rumination::Chance chance { 20261225u }, luck { 1225u };
    rumination::Breath breath;
    rumination::Reed reed;
    rumination::Tube tube;
    rumination::Movement movement;
    rumination::Noise noise;
    int picked = 0;
    bool wasBlowing = false;
};

double loudest (const std::vector<double>& sound, std::size_t from)
{
    auto most = 0.0;
    for (auto i = from; i < sound.size(); ++i)
        most = std::max (most, std::abs (sound[i]));
    return most;
}
}

TEST_CASE ("Instrument parts: a small duduk plays the take the sketch plays", "[library][parts]")
{
    // A soft note, a slur, a leap up and one down, a note held till the lungs are empty and past it, then blown hard
    // enough to crack.
    SmallDuduk duduk { 48000.0 };
    std::vector<double> sound;
    sound.reserve (24 * 48000);
    auto lowestLungs = 1.0;
    auto breathsBetween = 0;
    auto wasTaking = false;
    for (int block = 0; block < 24 * 375; ++block)
    {
        const auto at = block * blockSize / 48000.0;
        SmallDuduk::Hands hands;
        hands.blowing = (at > 0.5 && at < 13.0) || (at > 14.0 && at < 23.0);
        hands.hand = at < 3.0 ? 0.35 : at < 14.0 ? 0.7 : 1.0;
        hands.picked = at < 1.5 ? 62 : at < 2.5 ? 64 : at < 3.5 ? 72 : at < 14.0 ? 60 : at < 18.0 ? 67 : 55;
        hands.endless = at >= 14.0;
        duduk.block (hands, sound);
        lowestLungs = std::min (lowestLungs, duduk.breath.lungs());
        breathsBetween += duduk.breath.taking() && ! wasTaking ? 1 : 0;
        wasTaking = duduk.breath.taking();
    }

    CHECK (lowestLungs < 1e-9);
    CHECK (breathsBetween == 1);
    CHECK (duduk.reed.slips() == 1);

    // Shaking the last digit of every sum moves the sketch by less than 1e-11, so this is far wider than the machines differ.
    auto worst = 0.0;
    std::size_t worstAt = 0;
    for (std::size_t i = 0; i < takeFromTheSketch.size(); ++i)
    {
        const auto off = std::abs (sound[(i + 1) * static_cast<std::size_t> (takeEvery)] - takeFromTheSketch[i]);
        if (! (off <= worst))   // so a broken value counts too
        {
            worst = off;
            worstAt = i;
        }
    }
    INFO ("furthest off at " << static_cast<double> ((worstAt + 1) * static_cast<std::size_t> (takeEvery)) / 48000.0 << " s, by " << worst);
    CHECK (worst < 1e-6);
}

TEST_CASE ("Instrument parts: no breath, no sound; enough breath, a note; let go, it ends", "[library][parts]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        INFO ("at " << rate);
        SmallDuduk duduk { rate };
        const auto blocks = [rate] (double seconds) { return static_cast<int> (seconds * rate) / blockSize; };
        std::vector<double> sound;
        SmallDuduk::Hands hands;
        hands.vibrato = 0.0;
        hands.hand = 0.55;
        for (int i = 0; i < blocks (1.0); ++i)
            duduk.block (hands, sound);
        CHECK (loudest (sound, sound.size() / 2) < 0.001);

        sound.clear();
        hands.blowing = true;
        for (int i = 0; i < blocks (2.0); ++i)
            duduk.block (hands, sound);
        CHECK (loudest (sound, sound.size() / 2) > 0.1);
        CHECK (loudest (sound, sound.size() / 2) < 1.0);

        // Its pitch, by the times it crosses upwards. D4, and 36 cents under it with
        // no tuning table, as the sketch is without its own.
        auto first = 0.0, last = 0.0;
        auto times = 0;
        for (auto i = sound.size() / 2; i < sound.size(); ++i)
            if (sound[i - 1] <= 0.0 && sound[i] > 0.0)
            {
                last = static_cast<double> (i) - sound[i] / (sound[i] - sound[i - 1]);
                if (times++ == 0)
                    first = last;
            }
        REQUIRE (times > 100);
        const auto hz = (times - 1) * rate / (last - first);
        CHECK (std::abs (1200.0 * std::log2 (hz / 293.665) + 36.0) < 10.0);

        sound.clear();
        hands.blowing = false;
        for (int i = 0; i < blocks (3.0); ++i)
            duduk.block (hands, sound);
        CHECK (loudest (sound, sound.size() * 2 / 3) < 0.001);
    }
}
