// The plan against the page's: tests/plans.txt, which sketch/plans.mjs writes with the page's own script.

#include "Plan.h"
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>

using namespace capsule;

TEST_CASE ("SamplePLYR: the plans are the page's", "[sampleplyr]")
{
    std::ifstream file (std::string (__FILE__).substr (0, std::string (__FILE__).find_last_of ("/\\") + 1) + "plans.txt");
    REQUIRE (file.good());
    std::string row;
    int plans = 0, plays = 0;
    while (std::getline (file, row))
    {
        std::istringstream in (row);
        int bars = 0, many = 0;
        in >> bars >> many;
        std::vector<int> changes (static_cast<std::size_t> (many));
        for (auto& c : changes)
            in >> c;
        std::uint32_t seed = 0;
        double amount = 0.0;
        in >> seed >> amount >> many;
        std::vector<plan::Item> pool;
        for (int i = 0; i < many; ++i)
        {
            double length = 0.0;
            in >> length;
            pool.push_back ({ i, length });
        }
        in >> many;
        std::vector<std::pair<int, int>> wanted;
        for (int i = 0; i < many; ++i)
        {
            std::pair<int, int> p;
            in >> p.first >> p.second;
            wanted.push_back (p);
        }
        REQUIRE (in);
        auto deal = plan::deal (pool, seed, bars, changes);
        deal.resize (static_cast<std::size_t> (plan::played (deal, amount)));
        std::sort (deal.begin(), deal.end(), [] (const auto& a, const auto& b) { return a.bar < b.bar; });
        std::vector<std::pair<int, int>> made;
        for (const auto& p : deal)
            made.emplace_back (p.id, p.bar);
        INFO (row);
        CHECK (made == wanted);
        ++plans;
        plays += many;
    }
    CHECK (plans == 360);
    CHECK (plays > 2000);
}

TEST_CASE ("SamplePLYR: where a beat changes, from which bars its drums play in", "[sampleplyr]")
{
    const auto bars = [] (std::initializer_list<std::pair<int, int>> on) {   // from 1, both ends in
        std::vector<bool> v (192, false);
        for (const auto& [a, z] : on)
            for (int b = a; b <= z; ++b)
                v[static_cast<std::size_t> (b - 1)] = true;
        return v;
    };
    // The snare's pickup belongs to the kick's entry, and a four bar drop is its way back in.
    CHECK (plan::changesOf ({ bars ({ { 25, 96 }, { 105, 132 }, { 137, 192 } }), bars ({ { 24, 192 } }), bars ({}), bars ({ { 1, 192 } }) }) == std::vector { 24, 96, 104, 136 });
    // A kick from the first bar is a change, and a bar without it isn't.
    CHECK (plan::changesOf ({ bars ({ { 1, 40 }, { 42, 192 } }), bars ({ { 65, 192 } }), bars ({}), bars ({ { 1, 192 } }) }) == std::vector { 0, 64 });
    CHECK (plan::changesOf ({ bars ({}), bars ({}), bars ({}), bars ({ { 1, 192 } }) }).empty());
}
