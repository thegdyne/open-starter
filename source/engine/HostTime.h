#pragma once

#include <optional>

namespace engine
{
// What the host says about time, once a block, as it is at the block's first sample. Each part is there only if the
// host gave it, so nothing missing is taken for beat 0. Places are in quarter notes from the song's start.
struct HostTime
{
    struct Meter
    {
        int top = 4, bottom = 4;
    };
    struct Cycle
    {
        double from = 0.0, to = 0.0;
    };

    bool playing = false;
    std::optional<double> bpm;        // quarter notes a minute
    std::optional<double> beats;      // where the song is
    std::optional<double> barStart;   // where its bar began
    std::optional<Meter> meter;
    std::optional<Cycle> cycle;       // only while the host is cycling
};
}
