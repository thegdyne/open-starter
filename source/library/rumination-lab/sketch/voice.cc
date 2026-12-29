// The library's synth voice (sound/SynthVoice.h) for voice.html: a page to play it on. build-voice.sh compiles it.
#include "../sound/SynthVoice.cpp"

namespace
{
constexpr int rate = 48000, mostFrames = 4096;
rumination::SynthVoice voice;
rumination::SynthVoice::Settings settings;
float left[mostFrames], right[mostFrames], report[3];
int repeatEvery = 0, untilRepeat = 0, untilRelease = 0;
double note = 0.0;

// The page's key 0 is where Frequency points.
void strike()
{
    voice.strike (440.0 * std::exp2 ((settings.frequency + note - 69.0) / 12.0));
    if (! settings.drones)
        report[0] += 1.0f;
}
}

#define OUT(name) extern "C" __attribute__ ((export_name (#name)))

OUT (prepare) void prepare (std::uint32_t seed) { voice.prepare (rate, rumination::Random { seed }); }
OUT (set) void set (int k, float v)
{
    double* const place[] = { &settings.frequency, &settings.harmonics, &settings.timbre, &settings.morph, &settings.timbreByStrike,
        &settings.pitchByStrike, &settings.morphByStrike, &settings.decay, &settings.colour };
    // The module's Frequency as it leaves the factory: 4 octaves either side of C4.
    *place[k] = k == 0 ? 12.0 + 96.0 * static_cast<double> (v) : k >= 4 && k <= 6 ? 2.0 * static_cast<double> (v) - 1.0 : static_cast<double> (v);
    voice.set (settings);
}
OUT (model) void model (int m)
{
    settings.model = static_cast<rumination::SynthVoice::Model> (m);
    voice.set (settings);
}
OUT (trig) void trig (int in)
{
    settings.drones = in == 0;
    voice.set (settings);
}
OUT (key) void key (float semitones)
{
    note = static_cast<double> (semitones);
    untilRepeat = repeatEvery;
    untilRelease = 0;
    strike();
}
OUT (release) void release() { voice.release(); }
OUT (repeat) void repeat (float seconds)
{
    repeatEvery = static_cast<int> (seconds * rate);
    untilRepeat = 0;
}
OUT (look) float* look()
{
    const auto fm = settings.model >= rumination::SynthVoice::Model::fmBass && settings.model <= rumination::SynthVoice::Model::fmPads;
    report[1] = fm ? -1.0f : static_cast<float> (voice.picked());
    report[2] = fm ? static_cast<float> (voice.picked()) : -1.0f;
    return report;
}
OUT (lefts) float* lefts() { return left; }
OUT (rights) float* rights() { return right; }
OUT (render) void render (int n)
{
    for (int i = 0; i < n; ++i)
    {
        if (repeatEvery > 0 && --untilRepeat <= 0)
        {
            untilRepeat = repeatEvery;
            untilRelease = repeatEvery / 2;
            strike();
        }
        if (untilRelease > 0 && --untilRelease == 0)
            voice.release();
        const auto x = voice.tick();
        left[i] = x.left;
        right[i] = x.right;
    }
}
