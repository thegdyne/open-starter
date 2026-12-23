// Plays a finished plugin as a DAW does, and says what broke: the standard tests that every plugin gets, then its own
// (docs/PLAYTESTS.md). It knows nothing of the plugin but its sound and its controls. Run it with scripts/test-plugin.sh.
//
// Usage: PlayTest <plugin: .component or .vst3> --out <folder> [--normal-speed] [--only <file of test names>] [script.txt ...]
//        PlayTest <plugin> --out <folder> --prove
//
// --prove runs the standard tests and the click checks with a fault put in by the host itself, one for each: every one
// has to be caught, and a clean run of the click checks has to be clean.
//
// In the folder: report.txt, failed.txt (the names) and, for each failure, the sound that went in and came out.
// Exit code 0: all passed. 1: something failed. 2: the tests couldn't be run.

#include "Script.h"
#include <cstdio>
#include <functional>
#include <iterator>
#include <utility>

namespace
{
using namespace playtest;

struct Notes
{
    juce::StringArray wrong, worthKnowing, clicks;
};

struct Host
{
    juce::AudioPluginFormat& format;
    juce::PluginDescription description;
    bool normalSpeed = false;
    juce::StringArray notSaved;
};

bool sounds (const Rig& rig, std::size_t from)
{
    return std::any_of (rig.heard.begin() + static_cast<std::ptrdiff_t> (std::min (from, rig.heard.size())), rig.heard.end(),
                        [] (float x) { return std::abs (x) > 0.001f; });
}

void opens (Rig& rig, const Host&, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    rig.play (4.0);
    if (! sounds (rig, 0))
        notes.wrong.add ("drums go in and nothing comes out, with every control as it opens");
}

void ratesAndBlocks (Rig& rig, const Host&, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto size : { 32, 64, 441, 1024, 2048 })
            for (const auto uneven : { false, true })
            {
                rig.prepare (rate, size);
                rig.uneven = uneven;
                const auto from = rig.heard.size();
                rig.play (1.0);
                if (rig.trouble.isNotEmpty() || ! sounds (rig, from))
                {
                    notes.wrong.add ("at " + juce::String (rate / 1000.0, 1) + " kHz, blocks of " + (uneven ? "up to " : "") + juce::String (size) + ": "
                                     + (rig.trouble.isEmpty() ? juce::String ("silence") : rig.trouble));
                    return;
                }
            }
}

void transport (Rig& rig, const Host&, Notes& notes)
{
    auto& song = rig.song;
    rig.input.sound = Sound::drums;
    const auto then = [&] (const char* what, double seconds) {
        if (rig.trouble.isNotEmpty())
            return;
        rig.play (seconds);
        if (rig.trouble.isNotEmpty())
            notes.wrong.add (juce::String (what) + ": " + rig.trouble);
    };
    then ("stopped", 0.5);
    rig.playOldPlace (33.0);
    song.beat = 0.0;
    then ("started, the host giving its old place first", 2.0);
    song.cycle = juce::AudioPlayHead::LoopPoints { 4.0, 8.0 };
    song.beat = 4.0;
    then ("going round a one bar cycle", 6.0);
    song.cycle = juce::AudioPlayHead::LoopPoints { 4.0, 4.25 };
    then ("going round a very short cycle", 2.0);
    song.cycle.reset();
    song.beat = 101.3;
    then ("a jump on", 1.0);
    song.beat = 2.0;
    then ("a jump back", 1.0);
    for (const auto bpm : { 60.0, 61.7, 240.0, 20.0, 400.0, 120.0 })
    {
        song.bpm = bpm;
        then ("a change of tempo", 0.7);
    }
    song.top = 7;
    song.bottom = 8;
    then ("7/8", 2.0);
    song.playing = false;
    then ("stopped again", 1.0);
    song.beat = -8.0;
    song.playing = true;
    then ("before the song's start", 2.0);
}

void eachControl (Rig& rig, const Host&, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    rig.play (1.0);
    for (auto* p : rig.get().getParameters())
    {
        for (const auto value : { 0.0f, 1.0f, 0.5f, p->getDefaultValue() })
        {
            p->setValue (value);
            rig.play (0.08);
        }
        if (rig.trouble.isNotEmpty())
        {
            notes.wrong.add (p->getName (100) + ", end to end: " + rig.trouble);
            return;
        }
    }
}

void allAtOnce (Rig& rig, const Host&, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    juce::Random random { 2 };
    const auto& all = rig.get().getParameters();
    for (int i = 0; i < 400 && ! all.isEmpty(); ++i)
    {
        for (int k = 0; k < 6; ++k)
            all[random.nextInt (all.size())]->setValue (random.nextFloat());
        rig.play (0.05);
        if (rig.trouble.isNotEmpty())
        {
            notes.wrong.add (juce::String (0.05 * i, 1) + " s in: " + rig.trouble);
            return;
        }
    }
}

void saved (Rig& rig, const Host& host, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    juce::Random random { 3 };
    for (auto* p : rig.get().getParameters())
        p->setValue (p->isBoolean() ? (random.nextBool() ? 1.0f : 0.0f) : random.nextFloat());
    rig.play (1.0);
    rig.song.playing = false;
    rig.play (0.5);
    Rig::letHostRun (300);
    std::vector<float> before;
    for (auto* p : rig.get().getParameters())
        before.push_back (p->getValue());
    rig.reopen();
    rig.play (0.2);
    Rig::letHostRun (300);
    const auto& all = rig.get().getParameters();
    if (static_cast<std::size_t> (all.size()) != before.size())
    {
        notes.wrong.add ("it came back with another number of controls");
        return;
    }
    juce::StringArray lost, switches;
    for (int i = 0; i < all.size(); ++i)
    {
        auto& p = *all[i];
        const auto was = before[static_cast<std::size_t> (i)], now = p.getValue();
        const auto name = p.getName (100);
        // A stepped control rounds what it was given to a step, so it is the same if it reads the same.
        if (std::abs (was - now) <= 0.002f || p.getText (was, 64) == p.getText (now, 64) || host.notSaved.contains (name, true))
            continue;
        if (p.isBoolean())
            switches.add (name);
        else
            lost.add (name + " (" + p.getText (was, 32) + " came back as " + p.getText (now, 32) + ")");
    }
    if (! lost.isEmpty())
        notes.wrong.add ("not as saved: " + lost.joinIntoString (", "));
    if (! switches.isEmpty())
        notes.worthKnowing.add ("switches not saved, fine if they are only presses: " + switches.joinIntoString (", "));
    if (rig.trouble.isNotEmpty())
        notes.wrong.add (rig.trouble);
}

// The same project, opened, and loaded into a copy that is already recording or playing something else: both have to end
// up the same. Its knobs are set at random, the middle half of their travel, and what is on as it opens is turned off after
// it has heard four seconds, so a plugin that records has something in it.
void loadedWhilePlaying (Rig& rig, const Host& host, Notes& notes)
{
    rig.input.sound = Sound::drums;
    rig.song.playing = true;
    juce::Random random { 4 };
    juce::Array<juce::AudioProcessorParameter*> on;
    juce::StringArray turnedOff;
    for (auto* p : rig.get().getParameters())
        if (! p->isBoolean())
            p->setValue (0.25f + 0.5f * random.nextFloat());
        else if (p->getValue() > 0.5f)
        {
            on.add (p);
            turnedOff.add (p->getName (100));
        }
    rig.play (4.0);
    for (auto* p : on)
        p->setValue (0.0f);
    rig.play (1.0);
    const auto project = rig.save();
    notes.worthKnowing.add ("turned off: " + (turnedOff.isEmpty() ? juce::String ("nothing") : turnedOff.joinIntoString (", ")) + "; the project is "
                            + juce::String (static_cast<int> (project.getSize() / 1024)) + " KB");
    const auto valuesOf = [] (Rig& r) {
        Rig::letHostRun (300);
        std::vector<float> values;
        for (auto* p : r.get().getParameters())
            values.push_back (p->getValue());
        return values;
    };
    rig.reopen();
    rig.play (3.0);
    const auto opened = valuesOf (rig);

    Rig busy (host.format, host.description, host.normalSpeed);
    busy.fault = rig.fault;
    busy.input.sound = Sound::drums;
    busy.song.playing = true;
    busy.play (3.0);
    busy.loadWhilePlaying (project);
    busy.play (3.0);
    const auto loaded = valuesOf (busy);
    juce::StringArray moved, slightly;
    const auto& all = busy.get().getParameters();
    for (int i = 0; i < all.size(); ++i)
    {
        auto& p = *all[i];
        const auto a = opened[static_cast<std::size_t> (i)], b = loaded[static_cast<std::size_t> (i)];
        const auto name = p.getName (100);
        if (std::abs (a - b) > 0.002f && p.getText (a, 64) != p.getText (b, 64) && ! host.notSaved.contains (name, true))
            moved.add (name + " (" + p.getText (a, 32) + " opened, " + p.getText (b, 32) + " loaded)");
        else if (std::abs (a - b) > 1.0e-5f)
            slightly.add (name + " " + juce::String (a, 5) + " " + juce::String (b, 5));
    }
    if (! slightly.isEmpty())
        notes.worthKnowing.add ("opened and loaded, not counted as different: " + slightly.joinIntoString (", "));
    if (! moved.isEmpty())
        notes.wrong.add ("not the same loaded while it plays as opened: " + moved.joinIntoString (", "));
    if (busy.trouble.isNotEmpty())
        notes.wrong.add (busy.trouble);
    else if (rig.trouble.isNotEmpty())
        notes.wrong.add (rig.trouble);
}

struct Standard
{
    const char* name;
    void (*run) (Rig&, const Host&, Notes&);
};
constexpr Standard standard[] {
    { "Every plugin: opens, and drums come through", opens },
    { "Every plugin: any sample rate and block size", ratesAndBlocks },
    { "Every plugin: play, stop, cycle, jump, tempo, meter", transport },
    { "Every plugin: each control, end to end", eachControl },
    { "Every plugin: controls thrown about at once", allAtOnce },
    { "Every plugin: a project saved and opened again", saved },
    { "Every plugin: a project loaded while it is playing", loadedWhilePlaying },
};

// Every test, with a fault it is there to catch. Returns how many got it wrong.
int prove (const Host& host, const std::function<void (const juce::String&)>& say)
{
    constexpr Fault faults[] { Fault::silent, Fault::silentAt96, Fault::brokenInCycle, Fault::loudAtTop, Fault::brokenLater, Fault::forgets, Fault::movesWhenLoaded };
    static_assert (std::size (faults) == std::size (standard));
    auto wrong = 0;
    const auto result = [&] (bool good, const juce::String& what, const juce::String& detail) {
        say ((good ? "PROVED  " : "MISSED  ") + what);
        if (detail.isNotEmpty())
            say ("          " + detail);
        wrong += good ? 0 : 1;
    };
    for (std::size_t i = 0; i < std::size (standard); ++i)
    {
        Notes notes;
        Rig rig (host.format, host.description, false);
        rig.fault = faults[i];
        standard[i].run (rig, host, notes);
        result (! notes.wrong.isEmpty(), standard[i].name, notes.wrong.joinIntoString ("; "));
    }
    const auto clicksHeard = [&] (const char* input, const char* expect, Fault fault) {
        Test test { "clicks", {} };
        for (const juce::String line : { input, "play", "run 1 second", "listen 5 seconds", expect })
            test.steps.push_back ({ "prove", juce::StringArray::fromTokens (line, " ", ""), line });
        Rig rig (host.format, host.description, false);
        rig.fault = fault;
        Player player (rig);
        auto lines = player.run (test);
        lines.addArray (player.heardClicks);
        return lines.joinIntoString ("; ");
    };
    for (const auto& [input, expect] : { std::pair { "input tone 217.3", "expect no clicks" }, std::pair { "input beats", "expect nothing between beats" } })
    {
        const auto clean = clicksHeard (input, expect, Fault::none);
        result (clean.isEmpty(), juce::String (expect) + ": quiet when there is nothing", clean);
        const auto spoiled = clicksHeard (input, expect, Fault::clicks);
        result (spoiled.isNotEmpty(), juce::String (expect) + ": hears one 28 dB under the tone", spoiled);
    }
    return wrong;
}

// A 16-bit stereo WAV.
void writeSound (const juce::File& file, const std::vector<float>& left, const std::vector<float>& right, double rate)
{
    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
        return;
    const auto bytes = static_cast<int> (left.size() * 4);
    out.write ("RIFF", 4);
    out.writeInt (36 + bytes);
    out.write ("WAVEfmt ", 8);
    out.writeInt (16);
    out.writeShort (1);
    out.writeShort (2);
    out.writeInt (static_cast<int> (rate));
    out.writeInt (static_cast<int> (rate) * 4);
    out.writeShort (4);
    out.writeShort (16);
    out.write ("data", 4);
    out.writeInt (bytes);
    const auto put = [&out] (float x) { out.writeShort (static_cast<short> (juce::jlimit (-1.0f, 1.0f, std::isfinite (x) ? x : 0.0f) * 32767.0f)); };
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        put (left[i]);
        put (right[i]);
    }
}
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String pluginPath, only;
    juce::File out;
    juce::StringArray files;
    auto normalSpeed = false, proving = false;
    for (int i = 1; i < argc; ++i)
    {
        const auto arg = juce::String::fromUTF8 (argv[i]);
        const auto next = [&] { return i + 1 < argc ? juce::String::fromUTF8 (argv[++i]) : juce::String(); };
        const auto file = [] (const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile (path); };
        if (arg == "--out")
            out = file (next());
        else if (arg == "--only")
            only = file (next()).loadFileAsString();
        else if (arg == "--normal-speed")
            normalSpeed = true;
        else if (arg == "--prove")
            proving = true;
        else if (pluginPath.isEmpty())
            pluginPath = file (arg).getFullPathName();
        else
            files.add (file (arg).getFullPathName());
    }
    if (pluginPath.isEmpty() || out == juce::File())
    {
        std::fprintf (stderr, "usage: PlayTest <plugin> --out <folder> [--normal-speed] [--only <file>] [script.txt ...]\n");
        return 2;
    }
    out.createDirectory();

    std::vector<std::unique_ptr<juce::AudioPluginFormat>> formats;
#if JUCE_MAC
    formats.push_back (std::make_unique<juce::AudioUnitPluginFormat>());
#endif
    formats.push_back (std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    juce::AudioPluginFormat* format = nullptr;
    for (const auto& f : formats)
        if (format == nullptr && f->fileMightContainThisPluginType (pluginPath))
        {
            f->findAllTypesForFile (found, pluginPath);
            if (! found.isEmpty())
                format = f.get();
        }
    if (format == nullptr)
    {
        std::fprintf (stderr, "no plugin in %s\n", pluginPath.toRawUTF8());
        return 2;
    }

    Host host { *format, *found[0], normalSpeed, {} };
    Scripts scripts;
    try
    {
        for (const auto& file : files)
            readScript (juce::File (file), scripts);
    }
    catch (const Problem& p)
    {
        std::fprintf (stderr, "%s\n", p.what());
        return 2;
    }
    host.notSaved = scripts.notSaved;
    Rig::loudestDb = scripts.loudestDb;

    juce::StringArray report, failed;
    const auto say = [&report] (const juce::String& line) {
        std::printf ("%s\n", line.toRawUTF8());
        std::fflush (stdout);
        report.add (line);
    };
    if (proving)
    {
        say ("Proving the tests on " + host.description.name + " " + host.description.version);
        auto wrong = 0;
        try
        {
            wrong = prove (host, say);
        }
        catch (const Problem& p)
        {
            say (p.what());
            wrong = 1;
        }
        say (wrong == 0 ? "ALL PROVED" : "NOT ALL PROVED");
        out.getChildFile ("proved.txt").replaceWithText (report.joinIntoString ("\n") + "\n");
        return wrong == 0 ? 0 : 1;
    }
    const auto wanted = juce::StringArray::fromLines (only);
    auto run = 0;
    const auto one = [&] (const juce::String& name, const std::function<void (Rig&, Notes&)>& play) {
        if (only.isNotEmpty() && ! wanted.contains (name))
            return;
        ++run;
        // Said before, so if the plugin takes everything down with it, this is the last line.
        std::printf ("      %s\n", name.toRawUTF8());
        std::fflush (stdout);
        Notes notes;
        std::unique_ptr<Rig> rig;
        try
        {
            rig = std::make_unique<Rig> (host.format, host.description, host.normalSpeed);
            if (host.normalSpeed)
                Rig::letHostRun (700);   // a debug build looks for its log's folder twice a second
            play (*rig, notes);
        }
        catch (const Problem& p)
        {
            notes.wrong.add (p.what());
        }
        say ((notes.wrong.isEmpty() ? "PASS  " : "FAIL  ") + name);
        for (const auto& line : notes.wrong)
            say ("        " + line);
        for (const auto& line : notes.worthKnowing)
            say ("        note: " + line);
        for (const auto& line : notes.clicks)
            say ("        CLICKS: " + line);
        if (notes.wrong.isEmpty() && notes.clicks.isEmpty())
            return;
        if (! notes.wrong.isEmpty())
            failed.add (name);
        if (rig != nullptr)
        {
            const auto file = juce::String (run) + " " + juce::File::createLegalFileName (name).substring (0, 60).trim();
            writeSound (out.getChildFile (file + " in.wav"), rig->in, rig->in, rig->song.rate);
            writeSound (out.getChildFile (file + " out.wav"), rig->left, rig->right, rig->song.rate);
        }
    };

    say (host.description.name + " " + host.description.version + ", " + format->getName() + ", " + juce::Time::getCurrentTime().toString (true, true));
    for (const auto& test : standard)
        one (test.name, [&] (Rig& rig, Notes& notes) { test.run (rig, host, notes); });
    for (const auto& test : scripts.tests)
        one (test.name, [&] (Rig& rig, Notes& notes) {
            Player player (rig);
            notes.wrong = player.run (test);
            notes.clicks = player.heardClicks;
            if (rig.trouble.isNotEmpty())
                notes.wrong.add (rig.trouble);
        });

    say ({});
    say (juce::String (run - failed.size()) + " passed, " + juce::String (failed.size()) + " failed");
    out.getChildFile ("report.txt").replaceWithText (report.joinIntoString ("\n") + "\n");
    out.getChildFile ("failed.txt").replaceWithText (failed.isEmpty() ? juce::String() : failed.joinIntoString ("\n") + "\n");
    return failed.isEmpty() ? 0 : 1;
}
