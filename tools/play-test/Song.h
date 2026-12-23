#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include <optional>

// The song a plugin is played in: where it is at every sample, what the host says about that, and the sound going in.
namespace playtest
{
class Song final : public juce::AudioPlayHead
{
public:
    double rate = 48000.0, bpm = 120.0;
    double beat = 0.0;   // quarter notes from the start
    int top = 4, bottom = 4;
    bool playing = false;
    std::optional<juce::AudioPlayHead::LoopPoints> cycle;
    // Logic gives its old place for the first block after Play: what it says instead of `beat`, for one block.
    std::optional<double> oldPlace;

    double bar() const noexcept { return 4.0 * top / bottom; }

    // One sample on.
    void step() noexcept
    {
        ++samples;
        if (! playing || oldPlace)
            return;
        beat += bpm / 60.0 / rate;
        if (cycle && beat >= cycle->ppqEnd - 1e-9 && beat < cycle->ppqEnd + 1.0)
            beat -= cycle->ppqEnd - cycle->ppqStart;
    }

    juce::Optional<PositionInfo> getPosition() const override
    {
        const auto place = oldPlace.value_or (beat);
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setBpm (bpm);
        p.setPpqPosition (place);
        p.setPpqPositionOfLastBarStart (std::floor (place / bar() + 1e-9) * bar());
        p.setTimeSignature (TimeSignature { top, bottom });
        p.setTimeInSamples (samples);
        p.setTimeInSeconds (static_cast<double> (samples) / rate);
        p.setIsLooping (cycle.has_value());
        if (cycle)
            p.setLoopPoints (*cycle);
        return p;
    }

private:
    std::int64_t samples = 0;
};

// What goes in. Beats: a short sound on every beat of the song, each of 64 beats different, so what comes out says which
// beat it was recorded on and when it is played, with nothing known of the plugin. As a track would, it follows the song.
enum class Sound { off, beats, drums, tone };

constexpr int differentBeats = 64;
constexpr double beatSoundSeconds = 0.06;
inline double lowPitch (int beat) noexcept { return 500.0 * std::pow (1.13, (beat % differentBeats) / 8); }
inline double highPitch (int beat) noexcept { return 1500.0 * std::pow (1.13, (beat % differentBeats) % 8); }

class Input
{
public:
    Sound sound = Sound::off;
    double tonePitch = 220.0;

    float next (const Song& song) noexcept
    {
        constexpr auto turn = juce::MathConstants<double>::twoPi;
        if (sound == Sound::tone)
        {
            phase = std::fmod (phase + turn * tonePitch / song.rate, turn);
            return static_cast<float> (0.25 * std::sin (phase));
        }
        if (sound == Sound::off || ! song.playing || song.oldPlace || song.beat < -1e-9)
            return 0.0f;
        const auto whole = std::floor (song.beat + 1e-9);
        const auto t = std::max (0.0, song.beat - whole) * 60.0 / song.bpm;
        const auto n = static_cast<int> (whole);
        if (sound == Sound::beats)
        {
            if (t >= beatSoundSeconds)
                return 0.0f;
            const auto shape = std::min ({ 1.0, t / 0.0005, (beatSoundSeconds - t) / 0.01 });
            return static_cast<float> (0.25 * shape * (std::sin (turn * lowPitch (n) * t) + std::sin (turn * highPitch (n) * t)));
        }
        // Drums: a kick on each beat, a noise on the second and fourth, and quieter ones between.
        noise = noise * 1664525u + 1013904223u;
        const auto hiss = static_cast<double> (static_cast<std::int32_t> (noise)) / 2147483648.0;
        const auto half = std::fmod (t, 30.0 / song.bpm);
        return static_cast<float> (0.5 * std::exp (-t / 0.12) * std::sin (turn * (50.0 * t + 3.0 * (1.0 - std::exp (-t / 0.03))))
                                   + (n % 2 == 1 ? 0.25 * std::exp (-t / 0.08) * hiss : 0.0) + 0.08 * std::exp (-half / 0.02) * hiss);
    }

private:
    double phase = 0.0;
    std::uint32_t noise = 1;
};
}
