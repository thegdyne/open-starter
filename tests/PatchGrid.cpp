// The patchable modulation grid (source/library/rumination-lab/sound/PatchGrid.h) and its buttons (source/params/PatchButtons.h),
// on their own.

#include "../source/library/rumination-lab/sound/PatchGrid.h"
#include "../source/params/PatchButtons.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <string>

namespace
{
enum Source : std::size_t { fromPlain, fromCircle, fromLoop, sourceCount };
enum Target : std::size_t { toPitch, toFold, toCoupling, targetCount };
constexpr std::array<rumination::Travel, targetCount> travels { {
    { 20.0, 2000.0, 0.3, 1.0, 0.0, 20.0, 2000.0 },   // Pitch, an octave each way
    { 0.0, 1.0, 1.0, 0.0, 0.5, 0.0, 1.0 },           // Fold, half its range
    { 0.0, 1.0, 1.0, 0.0, 0.6, 0.0, 1.0 }            // Coupling
} };
using Grid = rumination::PatchGrid<sourceCount, targetCount, 4, 3>;
using Signals = std::array<rumination::Signal, sourceCount>;
constexpr auto circle = rumination::Signal::Shape::circle, loop = rumination::Signal::Shape::loop;

Grid::Settings opening()
{
    Grid::Settings s;
    s.set = { 200.0, 0.4, 1.0 };
    s.sources = { fromPlain, fromPlain, fromPlain, fromPlain };
    s.targets = { toPitch, toFold, toCoupling };
    return s;
}

bool near (double a, double b) { return std::abs (a - b) < 1.0e-9; }
}

TEST_CASE ("PatchGrid: with its knobs or Coupling at 0, everything stays exactly where it is set", "[library][grid]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    auto s = opening();
    const Signals signals { { { 1.0 }, { 1.0, 0.0, circle }, { 1.0, 0.0, loop } } };

    grid.follow (s, signals);
    grid.move (s);
    CHECK (near (grid.value (toPitch), s.set[toPitch]));
    CHECK (near (grid.value (toFold), s.set[toFold]));
    CHECK_FALSE (grid.reaches (s, toPitch));

    for (auto& column : s.sends)
        column.fill (1.0);
    s.set[toCoupling] = 0.0;
    grid.follow (s, signals);
    grid.move (s);
    CHECK (near (grid.value (toPitch), s.set[toPitch]));
    CHECK (near (grid.value (toFold), s.set[toFold]));
    CHECK (near (grid.value (toCoupling), 0.0));
    CHECK_FALSE (grid.reaches (s, toPitch));
}

TEST_CASE ("PatchGrid: a target goes as far as its travel says, rows on the same one add up, and it stops at its ends", "[library][grid]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    auto s = opening();
    s.sends[0] = { 1.0, 1.0, 0.0 };
    const auto moved = [&] (double level) {
        grid.follow (s, { { { level }, {}, {} } });
        grid.move (s);
    };
    moved (1.0);
    CHECK (near (grid.value (toPitch), 400.0));
    CHECK (near (grid.value (toFold), 0.9));
    CHECK (grid.reaches (s, toPitch));
    moved (-1.0);
    CHECK (near (grid.value (toPitch), 100.0));
    CHECK (near (grid.value (toFold), 0.0));

    s.sends[0] = { 0.1, 0.2, 0.0 };
    s.targets = { toFold, toFold, toCoupling };
    moved (1.0);
    CHECK (near (grid.value (toFold), 0.4 + 0.5 * 0.3));
    CHECK (near (grid.value (toPitch), s.set[toPitch]));
}

TEST_CASE ("PatchGrid: columns on the same source are spread evenly round the circle", "[library][grid]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    auto s = opening();
    s.sources = { fromCircle, fromCircle, fromCircle, fromCircle };
    const auto angle = 0.7;
    grid.follow (s, { { {}, { std::cos (angle), std::sin (angle), circle }, {} } });
    for (std::size_t column = 0; column < 4; ++column)
        CHECK (near (grid.sending()[column], std::cos (angle - 1.5707963267948966 * static_cast<double> (column))));

    // Two of them are opposites, and one alone is the source itself.
    s.sources = { fromCircle, fromPlain, fromCircle, fromLoop };
    grid.follow (s, { { { 0.3 }, { 0.6, 0.2, circle }, { -0.4, 0.0, loop } } }, { 0.9, 0.9, 0.9, 0.9 });
    CHECK (near (grid.sending()[0], 0.6));
    CHECK (near (grid.sending()[1], 0.3));
    CHECK (near (grid.sending()[2], -0.6));
    CHECK (near (grid.sending()[3], -0.4));

    // A loop's other columns are the instrument's own readings of it, from partOf's place.
    s.sources = { fromLoop, fromLoop, fromPlain, fromPlain };
    CHECK (near (Grid::partOf (s, 1), 0.5));
    grid.follow (s, { { { 0.3 }, {}, { -0.4, 0.0, loop } } }, { 0.1, 0.2, 0.0, 0.0 });
    CHECK (near (grid.sending()[0], -0.4));
    CHECK (near (grid.sending()[1], 0.2));
}

TEST_CASE ("PatchGrid: a source with no cycle is 0.3 s behind at 90 degrees", "[library][grid]")
{
    Grid grid { travels };
    grid.prepare (100.0);   // so 0.3 s is 30 blocks
    const auto s = opening();
    auto first = -1;
    for (int block = 0; block < 60 && first < 0; ++block)
    {
        grid.follow (s, { { { 0.5 }, {}, {} } });
        if (std::abs (grid.sending()[1]) > 0.25)
            first = block;
    }
    CHECK (first == 30);
}

TEST_CASE ("PatchGrid: a bad number from a source moves nothing", "[library][grid]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    auto s = opening();
    for (auto& column : s.sends)
        column.fill (1.0);
    const auto bad = std::numeric_limits<double>::quiet_NaN();
    for (int block = 0; block < 300; ++block)
        grid.follow (s, { { { bad }, { bad, bad, circle }, { bad, 0.0, loop } } });
    grid.move (s);
    CHECK (near (grid.value (toPitch), s.set[toPitch]));
    CHECK (near (grid.value (toFold), s.set[toFold]));
}

TEST_CASE ("PatchGrid: Rises hits once for each rise, as hard as its knobs, and Steps doesn't flicker", "[library][grid]")
{
    rumination::Rises rises;
    auto hits = 0;
    auto hardest = 0.0;
    for (int i = 0; i < 1000; ++i)   // five slow swings: it rises at the start, and again after each of five dips
    {
        const auto force = rises.tick (0.5 * std::sin (6.283185307179586 * 5.0 * static_cast<double> (i) / 1000.0), 0.5);
        hits += force > 0.0 ? 1 : 0;
        hardest = std::max (hardest, force);
    }
    CHECK (hits == 6);
    CHECK (near (hardest, 0.65));
    CHECK (near (rises.tick (1.0, 0.0), 0.0));

    rumination::Steps steps;
    CHECK (steps.tick (2.0, 2.0, 0.0) == 2);
    CHECK (steps.tick (2.0, 2.55, 0.5) == 2);
    CHECK (steps.tick (2.0, 2.65, 0.5) == 3);
    CHECK (steps.tick (2.0, 2.45, 0.5) == 3);
    CHECK (steps.tick (2.0, 2.45, 0.0) == 2);
}

namespace
{
constexpr params::FloatParameter knob11 { "k11", "", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 }, knob12 { "k12", "", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
constexpr params::FloatParameter knob21 { "k21", "", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 }, knob22 { "k22", "", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
constexpr params::FloatParameter couplingKnob { "coupling", "", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
constexpr params::SteppedParameter source1 { "s1", "", { "A", "B", "C" }, 3, 0, 1 }, source2 { "s2", "", { "A", "B", "C" }, 3, 1, 1 };
constexpr params::SteppedParameter target1 { "t1", "", { "A", "B" }, 2, 0, 1 }, target2 { "t2", "", { "A", "B" }, 2, 1, 1 };
constexpr params::BoolParameter next1 { "n1", "", false, 1 }, next2 { "n2", "", false, 1 }, row1 { "r1", "", false, 1 }, row2 { "r2", "", false, 1 };
constexpr params::BoolParameter resetButton { "reset", "", false, 1 }, exampleButton { "example", "", false, 1 };
constexpr params::Patch<2, 2> patch {
    .knobs = { { { &knob11, &knob12 }, { &knob21, &knob22 } } },
    .sources = { &source1, &source2 },
    .targets = { &target1, &target2 },
    .nextSource = { &next1, &next2 },
    .patchRow = { &row1, &row2 },
    .reset = &resetButton,
    .example = &exampleButton,
    .pattern = { { { 0.5f, 0.0f }, { 0.0f, 0.25f } } },
    .coupling = &couplingKnob
};
}

TEST_CASE ("PatchButtons: Reset, Example and a column's next source work with no window", "[library][grid]")
{
    std::map<std::string, float> values { { "k11", 30.0f }, { "k12", 0.0f }, { "k21", 0.0f }, { "k22", 0.0f }, { "coupling", 80.0f }, { "s1", 2.0f }, { "s2", 1.0f }, { "t1", 1.0f }, { "t2", 1.0f } };
    const auto get = [&values] (const auto& parameter) { return values[parameter.id]; };
    const auto out = [&values] (const auto& parameter, float value) { values[parameter.id] = value; };
    params::PatchButtons<2, 2> buttons { patch };
    buttons.start (params::PatchButtons<2, 2>::read (patch, get));
    const auto press = [&] (const char* id) {
        values[id] = 1.0f;
        buttons.take (params::PatchButtons<2, 2>::read (patch, get));
        values[id] = 0.0f;
        buttons.take (params::PatchButtons<2, 2>::read (patch, get));
        buttons.moves (out);
    };

    rumination::PatchGrid<3, 2, 2, 2>::Settings settings;
    patch.read (get, settings);
    CHECK (std::abs (settings.sends[0][0] - 0.3) < 1.0e-6);
    CHECK (settings.sources[0] == 2);
    CHECK (settings.targets[0] == 1);

    press ("n1");   // the last source goes round to the first
    CHECK (std::lround (values["s1"]) == 0);
    press ("n1");
    CHECK (std::lround (values["s1"]) == 1);

    press ("example");
    CHECK (std::lround (values["k11"]) == 50);
    CHECK (std::lround (values["k22"]) == 25);
    CHECK (std::lround (values["s1"]) == 0);
    CHECK (std::lround (values["t1"]) == 0);
    CHECK (std::lround (values["coupling"]) == 80);   // left, as it isn't near 0

    press ("reset");
    CHECK (std::lround (values["k11"]) == 0);
    CHECK (std::lround (values["k22"]) == 0);
    CHECK (std::lround (values["coupling"]) == 50);

    values["coupling"] = 0.0f;
    press ("example");
    CHECK (std::lround (values["coupling"]) == 50);

    // Held down as it opens isn't a press.
    values["reset"] = 1.0f;
    values["k11"] = 70.0f;
    buttons.start (params::PatchButtons<2, 2>::read (patch, get));
    buttons.take (params::PatchButtons<2, 2>::read (patch, get));
    buttons.moves (out);
    CHECK (std::lround (values["k11"]) == 70);

    constexpr auto ids = params::withPatch (std::array { "fine" }, patch);
    CHECK (ids.size() == 7);
    CHECK (std::string (ids.back()) == "example");
}

TEST_CASE ("PatchButtons: in a matrix mixer, a knob whose job changes goes back to 0", "[library][grid][mixer]")
{
    auto mixing = patch;
    mixing.sounds = 1;   // A is a sound in both lists, the rest is movement
    std::map<std::string, float> values { { "k11", 30.0f }, { "k12", 40.0f }, { "s1", 0.0f }, { "s2", 1.0f }, { "t1", 0.0f }, { "t2", 1.0f } };
    const auto get = [&values] (const auto& parameter) { return values[parameter.id]; };
    const auto out = [&values] (const auto& parameter, float value) { values[parameter.id] = value; };
    params::PatchButtons<2, 2> buttons { mixing };
    buttons.start (params::PatchButtons<2, 2>::read (mixing, get));
    const auto next = [&] {
        for (const auto down : { 1.0f, 0.0f })
        {
            values["n1"] = down;
            buttons.take (params::PatchButtons<2, 2>::read (mixing, get));
        }
        buttons.moves (out);
    };
    next();   // sound to movement: the row that is a way in, but not the one that is a control
    CHECK (std::lround (values["s1"]) == 1);
    CHECK (std::lround (values["k11"]) == 0);
    CHECK (std::lround (values["k12"]) == 40);
    values["k11"] = 20.0f;
    next();   // movement to movement
    CHECK (std::lround (values["k11"]) == 20);
    next();   // and round to the sound again
    CHECK (std::lround (values["s1"]) == 0);
    CHECK (std::lround (values["k11"]) == 0);
}

TEST_CASE ("PatchGrid: a small knob moves its target as the grid would, either way, and adds to it", "[library][grid][direct]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    const Signals signals { { { 0.6 }, { -0.8, 0.3, circle }, { 0.5, 0.0, loop } } };
    const auto at = [&] (const Grid::Settings& s, std::size_t target) {
        grid.follow (s, signals);
        grid.move (s);
        return grid.value (target);
    };
    for (const std::size_t source : { fromPlain, fromCircle, fromLoop })
        for (const std::size_t target : { toPitch, toFold })
        {
            auto through = opening(), direct = opening(), both = opening();
            through.set[toCoupling] = direct.set[toCoupling] = both.set[toCoupling] = 0.7;
            for (auto& column : through.sources)
                column = source == fromPlain ? fromCircle : fromPlain;
            through.sources[0] = both.sources[0] = source;
            both.sources[1] = both.sources[2] = both.sources[3] = source == fromPlain ? fromCircle : fromPlain;
            through.sends[0][target == toPitch ? 0 : 1] = 0.5;
            direct.direct[target] = { 0.5, source };
            CHECK (near (at (direct, target), at (through, target)));
            CHECK (grid.reaches (direct, target));

            both.sends[0][target == toPitch ? 0 : 1] = 0.2;
            both.direct[target] = { 0.3, source };
            CHECK (near (at (both, target), at (through, target)));

            both.direct[target].amount = -0.2;
            CHECK (near (at (both, target), both.set[target]));
        }
}

TEST_CASE ("PatchGrid: a small knob at 0, or Coupling at 0, moves nothing, and a bad number does no harm", "[library][grid][direct]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    auto s = opening();
    const auto wrong = std::numeric_limits<double>::quiet_NaN();
    const auto go = [&] (double level) {
        grid.follow (s, { { { level }, {}, {} } });
        grid.move (s);
    };
    for (auto& one : s.direct)
        one = { 0.0, fromPlain };
    go (1.0);
    for (std::size_t k = 0; k < targetCount; ++k)
        CHECK (near (grid.value (k), s.set[k]));
    CHECK_FALSE (grid.reaches (s, toFold));

    for (auto& one : s.direct)
        one = { 1.0, fromPlain };
    go (wrong);
    CHECK (near (grid.value (toFold), s.set[toFold]));
    s.direct[toFold].source = 99;   // past the end is the last
    go (1.0);
    CHECK (near (grid.value (toFold), s.set[toFold]));

    s.direct[toFold].source = fromPlain;
    s.set[toCoupling] = 0.0;
    go (1.0);
    for (std::size_t k = 0; k < targetCount; ++k)
        CHECK (near (grid.value (k), s.set[k]));
    CHECK_FALSE (grid.reaches (s, toFold));
}

TEST_CASE ("PatchGrid: a small knob on one of its own knobs turns that up and down, and at 0 isn't there", "[library][grid][direct]")
{
    Grid grid { travels, toCoupling };
    grid.prepare (375.0);
    const auto at = [&] (const Grid::Settings& s, double level) {
        grid.follow (s, { { { level }, {}, {} } });
        grid.move (s);
        return grid.value (toFold);
    };
    auto s = opening(), turned = opening();
    s.set[toCoupling] = turned.set[toCoupling] = 0.7;
    s.sends[0][1] = 0.2;
    s.sendDirect[0][1] = { 0.5, fromPlain };
    turned.sends[0][1] = 0.2 + 0.5 * 0.6 * 0.7;   // as far as Coupling is set
    CHECK (near (at (s, 0.6), at (turned, 0.6)));
    grid.follow (s, { { { 0.6 }, {}, {} } });
    CHECK (near (grid.send (s, 0, 1), turned.sends[0][1]));

    s.sends[0][1] = 0.0;
    CHECK (grid.reaches (s, toFold));
    s.sendDirect[0][1].amount = 0.0;
    CHECK_FALSE (grid.reaches (s, toFold));
    CHECK (near (at (s, 1.0), s.set[toFold]));
    s.sendDirect[0][1] = { 1.0, 99 };   // past the end is the last, and a bad number does no harm
    CHECK (near (at (s, std::numeric_limits<double>::quiet_NaN()), s.set[toFold]));
}

TEST_CASE ("PatchButtons: the grid's own small knobs are read, and let go by Reset and by a new job", "[library][grid][direct]")
{
    static constexpr params::FloatParameter amount { "a11", "", -1.0f, 1.0f, 0.0f, 1.0f, "", 1 };
    static constexpr params::SteppedParameter by { "b11", "", { "Nothing", "B", "C" }, 3, 0, 1 };
    auto mixing = patch;
    mixing.sounds = 1;
    mixing.firstMover = 1;
    mixing.amounts[0][0] = &amount;
    mixing.movedBy[0][0] = &by;
    std::map<std::string, float> values { { "k11", 30.0f }, { "a11", -0.5f }, { "b11", 2.0f }, { "s1", 0.0f }, { "s2", 1.0f }, { "t1", 0.0f }, { "t2", 1.0f }, { "coupling", 50.0f } };
    const auto get = [&values] (const auto& parameter) { return values[parameter.id]; };
    const auto out = [&values] (const auto& parameter, float value) { values[parameter.id] = value; };
    rumination::PatchGrid<3, 2, 2, 2>::Settings settings;
    mixing.read (get, settings);
    CHECK (near (settings.sendDirect[0][0].amount, -0.5));
    CHECK (settings.sendDirect[0][0].source == 2);
    CHECK (near (settings.sendDirect[1][1].amount, 0.0));
    values["b11"] = 0.0f;   // nobody has it, so it does nothing
    mixing.read (get, settings);
    CHECK (near (settings.sendDirect[0][0].amount, 0.0));

    for (const auto* button : { "n1", "reset" })
    {
        values["a11"] = -0.5f;
        values["b11"] = 2.0f;
        params::PatchButtons<2, 2> buttons { mixing };
        buttons.start (params::PatchButtons<2, 2>::read (mixing, get));
        values[button] = 1.0f;
        buttons.take (params::PatchButtons<2, 2>::read (mixing, get));
        values[button] = 0.0f;
        buttons.moves (out);
        CHECK (near (static_cast<double> (values["a11"]), 0.0));
        CHECK (near (static_cast<double> (values["b11"]), 0.0));
        values["s1"] = 0.0f;
    }
}
