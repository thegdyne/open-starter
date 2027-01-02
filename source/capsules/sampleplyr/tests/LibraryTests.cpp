#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

using namespace capsule;

#if ! JUCE_WINDOWS
namespace
{
void name (const char* variable, const juce::String& value) { ::setenv (variable, value.toRawUTF8(), 1); }

// A folder of made-up samples for two made-up beats, which the library is pointed at while it is there.
struct Folder
{
    juce::File at = juce::File::createTempFile ("sampleplyr");
    Folder()
    {
        at.createDirectory();
        at.getChildFile ("beats.json").replaceWithText (beats());
        for (int i = 0; i < 6; ++i)
            tone ("7/voice " + juce::String (i + 1) + ".wav", 0.5, 2.0 + i * 3.0, i % 2 == 0 ? 0.5f : 0.05f);
        tone ("3/only.wav", 0.0, 1.0, 0.3f);
        at.getChildFile ("7/.hidden").replaceWithText ("x");
        at.getChildFile ("7/notes.txt").replaceWithText ("not a sound");
        name ("SAMPLEPLYR_SAMPLES", at.getFullPathName());
        name ("SEED_PLAYER_BEATS", at.getChildFile ("beats.json").getFullPathName());
    }
    ~Folder()
    {
        ::unsetenv ("SAMPLEPLYR_SAMPLES");
        ::unsetenv ("SEED_PLAYER_BEATS");
        at.deleteRecursively();
    }
    // The kick of 7 comes in at bar 33 and drops out from 97 to 104.
    static juce::String beats()
    {
        juce::StringArray kick, hat;
        for (int bar = 0; bar < 160; ++bar)
        {
            hat.add ("[" + juce::String (bar * 16 + 3) + ", 0, 60]");
            if (bar >= 32 && ! (bar >= 96 && bar < 104))
                kick.add ("[" + juce::String (bar * 16 + 1) + ", 0, 110]");
        }
        return "{ \"set\": [[7, 86], [3, 87]], \"beats\": { \"3\": { \"bpm\": 100, \"bars\": 64, \"clean\": { \"kick\": [[1, 0, 100]] } }, \"7\": { \"bpm\": 125, \"bars\": 160, \"clean\": { \"kick\": ["
               + kick.joinIntoString (",") + "], \"hat\": [" + hat.joinIntoString (",") + "] } } } }";
    }
    void tone (const juce::String& path, double silence, double seconds, float level) const
    {
        const auto file = at.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::AudioBuffer<float> audio (1, static_cast<int> ((silence + seconds) * 22050.0));
        audio.clear();
        for (int i = static_cast<int> (silence * 22050.0); i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, level * static_cast<float> (std::sin (i * 0.1)));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (22050.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
};

std::vector<plan::Play> planOf (const Library& library, std::size_t track = 0) { return library.world().tracks.at (track).deal; }
}

TEST_CASE ("SamplePLYR: reads the folders, and where the drums change from SeedPLYR's file", "[sampleplyr]")
{
    const Folder folder;
    Library library;
    CHECK (library.world().state == World::loading);
    library.settle();
    const auto& w = library.world();
    REQUIRE (w.state == World::ready);
    REQUIRE (w.tracks.size() == 2);
    CHECK (w.tracks[0].number == 7);
    CHECK (w.tracks[0].bars == 160);
    CHECK (w.tracks[0].changes == std::vector { 32, 96, 104 });
    REQUIRE (w.tracks[0].samples.size() == 6);   // not the hidden one, nor the text
    CHECK (w.tracks[1].samples.size() == 1);
    const auto& s = *w.tracks[0].samples[1];
    CHECK (s.name == "voice 2");
    CHECK (s.start == Catch::Approx (0.49).margin (0.011));      // the silence before it is skipped
    CHECK (s.seconds == Catch::Approx (5.0).margin (0.05));
    CHECK (s.fade == Catch::Approx (0.12));                      // cut off on a sound
    // Ten times quieter, and about as loud once it is played.
    const auto& loud = *w.tracks[0].samples[0];
    CHECK (s.gain / loud.gain == Catch::Approx (10.0).epsilon (0.03));
    CHECK (! planOf (library).empty());
}

TEST_CASE ("SamplePLYR: New, Back, leaving out, and looking again", "[sampleplyr]")
{
    const Folder folder;
    Library library;
    library.settle();
    const auto first = planOf (library);
    library.deal (0);
    library.settle();
    const auto second = planOf (library);
    CHECK (second != first);
    CHECK (library.world().tracks[0].canGoBack);
    CHECK (planOf (library, 1).size() == library.world().tracks[1].deal.size());
    library.goBack (0);
    library.settle();
    CHECK (planOf (library) == first);
    CHECK (! library.world().tracks[0].canGoBack);

    library.leaveOut (0, first[0].id);
    library.settle();
    CHECK (planOf (library) == first);                            // the rest stays where it is
    CHECK (library.world().tracks[0].isLeftOut[static_cast<std::size_t> (first[0].id)]);
    library.deal (0);
    library.settle();
    for (const auto& p : planOf (library))
        CHECK (p.id != first[0].id);

    // A new file is in the pool at once and in the plan from the next New. One that has gone leaves its place empty.
    const auto before = planOf (library);
    const auto gone = library.world().tracks[0].samples[static_cast<std::size_t> (before[0].id)];
    folder.at.getChildFile ("7/" + juce::String (gone->name) + ".wav").deleteFile();
    folder.tone ("7/aaa.wav", 0.0, 1.0, 0.2f);
    const auto kept = library.world().tracks[0].samples[static_cast<std::size_t> (before[1].id)].get();
    library.lookAgain();
    library.settle();
    const auto& t = library.world().tracks[0];
    CHECK (t.samples.size() == 6);
    CHECK (t.samples[0]->name == "aaa");
    CHECK (t.deal.size() < before.size());
    CHECK (t.samples[static_cast<std::size_t> (t.deal[0].id)].get() == kept);   // and isn't read again
    CHECK (t.deal[0].bar == before[1].bar);
}

TEST_CASE ("SamplePLYR: a project opens with its own plan", "[sampleplyr][state]")
{
    const Folder folder;
    Library one;
    one.settle();
    one.deal (0);
    one.leaveOut (0, 2);
    one.settle();
    const auto text = one.save();

    Library two;                                                  // opened before the folders have been read
    two.load (text);
    two.settle();
    CHECK (planOf (two) == planOf (one));
    CHECK (two.world().tracks[0].isLeftOut == one.world().tracks[0].isLeftOut);
    CHECK (two.world().tracks[0].seed == one.world().tracks[0].seed);

    Library three;                                                // and after
    three.settle();
    three.deal (0);
    three.settle();
    three.load (text);
    three.settle();
    CHECK (planOf (three) == planOf (one));
    CHECK (! three.world().tracks[0].canGoBack);

    three.load ("not a project");
    three.settle();
    CHECK (! planOf (three).empty());
}

TEST_CASE ("SamplePLYR: with no folders at all it is silent and says so", "[sampleplyr]")
{
    const auto nowhere = juce::File::createTempFile ("nothing");
    name ("SAMPLEPLYR_SAMPLES", nowhere.getFullPathName());
    name ("SEED_PLAYER_BEATS", nowhere.getFullPathName());
    Library library;
    library.settle();
    CHECK (library.world().state == World::noSamples);
    library.deal (0);
    library.goBack (3);
    library.leaveOut (0, 9);
    library.settle();
    CHECK (library.world().tracks.empty());
    ::unsetenv ("SAMPLEPLYR_SAMPLES");
    ::unsetenv ("SEED_PLAYER_BEATS");
}
#endif
