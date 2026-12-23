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
            else if (first == "tone") rig.input.sound = Sound::tone;
            else if (first == "off") rig.input.sound = Sound::off;
            else throw Problem ("input is beats, drums, tone or off");
        }
        else if (what == "set" && words.size() >= 3)   // the last word is the value, the rest the control's name
            rig.set (words.joinIntoString (" ", 1, words.size() - 2).unquoted(), words[words.size() - 1].unquoted());
        else if (what == "run")
            rig.play (seconds (words, 1));
        else if (what == "listen")
        {
            from = rig.heard.size();
            rig.play (seconds (words, 1));
            to = rig.heard.size();
            // A little more, so a sound at the very end is all there; and the plugin's own lateness.
            const auto after = rig.latency() + static_cast<int> (0.05 * rig.song.rate);
            rig.play (after / rig.song.rate);
        }
        else if (what == "reopen")
            rig.reopen();
        else
            throw Problem ("no such step");
    }

    juce::String expect (const juce::StringArray& words)
    {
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

        // The rest is about the beat sounds: where each was played in the song, and where it was recorded.
        const auto hits = hitsIn (rig.heard, from + late, to + late, rate);
        if (hits.empty())
            return "no beats heard";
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

    static juce::String placeText (double beat, int bar)
    {
        const auto n = juce::roundToInt (beat);
        return "bar " + juce::String (n / bar + 1) + " beat " + juce::String (n % bar + 1);
    }

    Rig& rig;
    std::size_t from = 0, to = 0;   // what was last listened to
};
}
