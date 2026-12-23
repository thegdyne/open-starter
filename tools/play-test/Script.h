#pragma once

#include "Listen.h"
#include "Rig.h"
#include <cstdlib>
#include <set>

// A plugin's own play tests, from its text files (docs/PLAYTESTS.md): one step a line, each done as it is read.
namespace playtest
{
struct Step
{
    juce::String where;         // file and line, for a failure
    juce::StringArray words;
    juce::String text;
};
struct Test
{
    juce::String name;
    std::vector<Step> steps;
};
struct Scripts
{
    std::vector<Test> tests;
    juce::StringArray notSaved;   // controls a project isn't meant to keep
    float loudestDb = 24.0f;      // louder than this, the sound has run away
};

inline void readScript (const juce::File& file, Scripts& scripts)
{
    juce::StringArray lines;
    file.readLines (lines);
    auto inTest = false;
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto text = lines[i].upToFirstOccurrenceOf ("#", false, false).trim();
        if (text.isEmpty())
            continue;
        const auto where = file.getFileName() + ":" + juce::String (i + 1);
        if (text.startsWithIgnoreCase ("test "))
        {
            scripts.tests.push_back ({ text.substring (5).trim(), {} });
            inTest = true;
        }
        else if (text.startsWithIgnoreCase ("not saved "))
            scripts.notSaved.add (text.substring (10).trim());
        else if (! inTest && text.startsWithIgnoreCase ("loudest "))
            scripts.loudestDb = juce::jlimit (0.0f, 60.0f, text.substring (8).getFloatValue());
        else if (! inTest)
            throw Problem ((where + ": a step before any test").toStdString());
        else
        {
            auto words = juce::StringArray::fromTokens (text, " \t", "\"");
            words.removeEmptyStrings();
            scripts.tests.back().steps.push_back ({ where, words, text });
        }
    }
}

class Player
{
public:
    explicit Player (Rig& r) : rig (r) {}

    juce::StringArray heardClicks;   // reported, not failed: there is no agreed limit yet

    // Every step; what went wrong, a line each.
    juce::StringArray run (const Test& test)
    {
        juce::StringArray wrong;
        for (const auto& step : test.steps)
        {
            try
            {
                const auto words = step.words;
                if (words[0].equalsIgnoreCase ("expect"))
                {
                    if (const auto problem = expect (words); problem.isNotEmpty())
                        wrong.add (step.where + "  " + step.text + ": " + problem);
                }
                else
                    act (words);
            }
            catch (const Problem& p)
            {
                wrong.add (step.where + "  " + step.text + ": " + p.what());
                break;   // the rest would only fail because of it
            }
        }
        return wrong;
    }

private:
    juce::MemoryBlock saved;   // by the step save

    static double number (const juce::String& word)
    {
        const auto text = word.toStdString();
        char* end = nullptr;
        const auto v = std::strtod (text.c_str(), &end);
        if (text.empty() || end != text.c_str() + text.size())
            throw Problem ("\"" + text + "\" isn't a number");
        return v;
    }

    // "4 bars", "2 beats", "0.5 seconds", from word `at`.
    double seconds (const juce::StringArray& words, int at) const
    {
        const auto n = number (words[at]);
        const auto unit = words[at + 1].toLowerCase();
        if (unit.startsWith ("bar"))
            return n * rig.song.bar() * 60.0 / rig.song.bpm;
        if (unit.startsWith ("beat"))
            return n * 60.0 / rig.song.bpm;
        if (unit.startsWith ("second"))
            return n;
        throw Problem ("how long? bars, beats or seconds");
    }
    double placeOfBar (const juce::String& word) const { return (number (word) - 1.0) * rig.song.bar(); }

    void act (const juce::StringArray& words)
    {
        const auto what = words[0].toLowerCase();
        const auto first = words[1].toLowerCase();
        if (what == "tempo")
            rig.song.bpm = juce::jlimit (5.0, 990.0, number (words[1]));
        else if (what == "meter")
        {
            rig.song.top = juce::jmax (1, words[1].upToFirstOccurrenceOf ("/", false, false).getIntValue());
            rig.song.bottom = juce::jmax (1, words[1].fromFirstOccurrenceOf ("/", false, false).getIntValue());
        }
        else if (what == "cycle" && first == "off")
            rig.song.cycle.reset();
        else if (what == "cycle")
            rig.song.cycle = juce::AudioPlayHead::LoopPoints { placeOfBar (words[1]), placeOfBar (words[2]) };
        else if (what == "at" && first == "bar")
            rig.song.beat = placeOfBar (words[2]);
        else if (what == "play" && first == "from" && words[2].equalsIgnoreCase ("old"))
            rig.playOldPlace (placeOfBar (words[4]));   // play from old bar 9
        else if (what == "play")
            rig.song.playing = true;
        else if (what == "stop")
            rig.song.playing = false;
        else if (what == "input")
        {
            if (first == "beats") rig.input.sound = Sound::beats;
            else if (first == "drums") rig.input.sound = Sound::drums;
            else if (first == "tone")
            {
                rig.input.sound = Sound::tone;
                rig.input.tonePitch = words.size() > 2 ? number (words[2]) : 220.0;
            }
            else if (first == "off") rig.input.sound = Sound::off;
            else throw Problem ("input is beats, drums, tone or off");
        }
        else if (what == "set" && words.size() >= 3)   // the last word is the value, the rest the control's name
            rig.set (words.joinIntoString (" ", 1, words.size() - 2).unquoted(), words[words.size() - 1].unquoted());
        else if (what == "run")
            rig.play (seconds (words, 1));
        else if (what == "listen" && first == "from")   // listen from here: to the next expect, whatever is done till then
        {
            from = to = rig.heard.size();
            listening = true;
        }
        else if (what == "listen")
        {
            listening = false;
            from = rig.heard.size();
            rig.play (seconds (words, 1));
            to = rig.heard.size();
            // A little more, so a sound at the very end is all there; and the plugin's own lateness.
            const auto after = rig.latency() + static_cast<int> (0.05 * rig.song.rate);
            rig.play (after / rig.song.rate);
        }
        else if (what == "reopen")
            rig.reopen();
        else if (what == "save")
            saved = rig.save();
        else if (what == "load")   // into the plugin as it is, still playing or recording: a second goes by
        {
            if (saved.isEmpty())
                throw Problem ("nothing has been saved yet");
            rig.loadWhilePlaying (saved);
        }
        else
            throw Problem ("no such step");
    }

    juce::String expect (const juce::StringArray& words)
    {
        if (listening)
        {
            const auto lateness = static_cast<std::size_t> (rig.latency());
            to = std::max (from, rig.heard.size() - std::min (rig.heard.size(), lateness));
        }
        if (to <= from)
            throw Problem ("nothing has been listened to yet");
        const auto what = words.joinIntoString (" ", 1).toLowerCase();
        const auto late = static_cast<std::size_t> (rig.latency());
        const auto rate = rig.song.rate;

        const auto loudest = [&] {
            auto peak = 0.0f;
            for (auto i = from + late; i < to + late && i < rig.left.size(); ++i)
                peak = std::max ({ peak, std::abs (rig.left[i]), std::abs (rig.right[i]) });
            return static_cast<double> (juce::Decibels::gainToDecibels (peak, -200.0f));
        }();
        if (what == "sound")
            return loudest > -60.0 ? juce::String() : "silence";
        if (what == "silence")
            return loudest < -80.0 ? juce::String() : "sound, up to " + juce::String (loudest, 1) + " dB";
        if (what.startsWith ("peak under "))
            return loudest < number (words[3]) ? juce::String() : "it is " + juce::String (loudest, 1) + " dB";
        if (what.startsWith ("peak over "))
            return loudest > number (words[3]) ? juce::String() : "it is " + juce::String (loudest, 1) + " dB";

        if (what == "no clicks")
        {
            clicks (from + late, to + late, late);
            return {};
        }

        // The rest is about the beat sounds: where each was played in the song, and where it was recorded.
        const auto hits = hitsIn (rig.heard, from + late, to + late, rate);
        if (hits.empty())
            return "no beats heard";
        if (what == "nothing between beats")
        {
            between (hits, to + late, late);
            return {};
        }
        const auto songBeat = [&] (const Hit& hit) { return rig.beats[hit.at - late]; };
        const auto bar = juce::jmax (1, juce::roundToInt (rig.song.bar()));

        if (what.startsWith ("in time within "))
        {
            auto worst = 0.0;
            auto worstAt = 0.0;
            for (const auto& hit : hits)
            {
                const auto place = songBeat (hit);
                const auto off = (place - std::round (place)) * 60000.0 / rig.song.bpm;
                if (std::abs (off) > std::abs (worst))
                    worst = off, worstAt = place;
            }
            return std::abs (worst) <= number (words[4]) ? juce::String()
                                                         : juce::String (std::abs (worst), 1) + " ms " + (worst > 0.0 ? "late" : "early") + " at "
                                                               + placeText (worstAt, bar);
        }

        // How long the loop is: how many different beats come round, each following the one before it.
        std::set<int> different;
        for (const auto& hit : hits)
            different.insert (hit.beat);
        const auto length = static_cast<int> (different.size());
        if (what.startsWith ("loop "))
        {
            const auto wanted = juce::roundToInt (number (words[2]) * (words[3].startsWithIgnoreCase ("bar") ? bar : 1));
            const auto listened = static_cast<double> (to - from) / rate * rig.song.bpm / 60.0;
            if (listened < wanted + 1.0)
                throw Problem ("listen for longer than the loop to hear it come round");
            const auto text = [&] (int beats) { return beats % bar == 0 ? juce::String (beats / bar) + " bar(s)" : juce::String (beats) + " beat(s)"; };
            for (std::size_t i = 1; i < hits.size(); ++i)
            {
                const auto step = hits[i].beat - hits[i - 1].beat;
                if (step != 1 && step != 1 - wanted && step != 1 - differentBeats)
                    return "heard " + text (length) + ", and beat " + juce::String (hits[i - 1].beat + 1) + " was followed by beat "
                           + juce::String (hits[i].beat + 1) + " at " + placeText (songBeat (hits[i]), bar);
            }
            if (length != wanted)
                return "heard " + text (length);
            if (std::abs (static_cast<double> (hits.size()) - listened) > 1.5)
                return "heard " + juce::String (static_cast<int> (hits.size())) + " beats in the time of " + juce::String (listened, 1);
            return {};
        }
        // Each beat where it was recorded in the song (give or take whole loops), or on the same beat of a bar.
        const auto same = [&] (int every) -> juce::String {
            for (const auto& hit : hits)
            {
                const auto now = juce::roundToInt (songBeat (hit));
                if ((hit.beat - now) % every != 0)
                    return "beat " + juce::String (hit.beat % bar + 1) + " of bar " + juce::String (hit.beat / bar + 1) + " played at " + placeText (now, bar);
            }
            return {};
        };
        if (what == "lined up with the song")
            return same (length);
        if (what == "on the bar")
            return same (bar);
        throw Problem ("no such thing to expect");
    }

    // Jumps over -40 dB of a held tone, biggest first.
    void clicks (std::size_t first, std::size_t last, std::size_t late)
    {
        const auto bar = juce::jmax (1, juce::roundToInt (rig.song.bar()));
        std::vector<Jump> found;
        for (const auto* side : { &rig.left, &rig.right })
            if (auto jumps = jumpsIn (*side, first, last, rig.song.rate, 0.01); jumps.size() > found.size())
                found = std::move (jumps);
        if (found.empty())
            return;
        std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.height > b.height; });
        juce::StringArray places;
        for (std::size_t i = 0; i < std::min<std::size_t> (found.size(), 6); ++i)
            places.add (juce::String (juce::roundToInt (juce::Decibels::gainToDecibels (found[i].height))) + " dB at " + placeText (rig.beats[found[i].at - late], bar)
                        + " (" + juce::String (static_cast<double> (found[i].at) / rig.song.rate, 3) + " s)");
        heardClicks.add (juce::String (static_cast<int> (found.size())) + " jump(s) in the tone: " + places.joinIntoString (", "));
    }

    // The loudest thing between one beat sound's end and the next one's start, against the loudest beat.
    void between (const std::vector<Hit>& hits, std::size_t last, std::size_t late)
    {
        const auto rate = rig.song.rate;
        const auto bar = juce::jmax (1, juce::roundToInt (rig.song.bar()));
        // Slowed down, a sound lasts longer: up to twice as long is still the sound.
        const auto after = static_cast<std::size_t> (2.0 * beatSoundSeconds * rate), before = static_cast<std::size_t> (0.005 * rate);
        auto loudest = 0.0f, stray = 0.0f;
        std::size_t strayAt = 0;
        for (std::size_t h = 0; h < hits.size(); ++h)
        {
            const auto end = std::min (last, h + 1 < hits.size() ? hits[h + 1].at - std::min (hits[h + 1].at, before) : last);
            for (auto i = hits[h].at; i < end; ++i)
            {
                const auto x = std::max (std::abs (rig.left[i]), std::abs (rig.right[i]));
                loudest = std::max (loudest, x);
                if (i > hits[h].at + after && x > stray)
                    stray = x, strayAt = i;
            }
        }
        if (stray > 0.001f * loudest)   // -60 dB
            heardClicks.add ("sound between beats, up to " + juce::String (juce::roundToInt (juce::Decibels::gainToDecibels (stray / loudest))) + " dB of them, at "
                             + placeText (rig.beats[strayAt - late], bar) + " (" + juce::String (static_cast<double> (strayAt) / rate, 3) + " s)");
    }

    static juce::String placeText (double beat, int bar)
    {
        const auto n = juce::roundToInt (beat);
        return "bar " + juce::String (n / bar + 1) + " beat " + juce::String (n % bar + 1);
    }

    Rig& rig;
    std::size_t from = 0, to = 0;   // what was last listened to
    bool listening = false;         // since `listen from here`
};
}
