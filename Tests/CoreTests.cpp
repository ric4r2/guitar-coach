// GuitarCoachTests: theory engine, lesson generators, pitch/note detection on synthetic guitar notes, progress file.
#include "core/Theory.h"
#include "core/Lessons.h"
#include "core/InputAnalyzer.h"
#include "core/GuitarVoice.h"
#include "core/Progress.h"
#include "core/Fingerings.h"
#include "core/BackingTrack.h"
#include "core/Licks.h"
#include "core/Rhythm.h"
#include "core/Planner.h"
#include "core/Reading.h"
#include "BinaryData.h"
#include "core/MonitorTone.h"
#include <cstdio>
#include <set>

using namespace theory;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static void testTheory()
{
    CHECK (noteFromMidi (40).name (true, false) == "E2", "low E");
    CHECK (noteFromMidi (61, true).name (true, false) == "Db4", "Db4");
    CHECK (parseNote ("Bb3")->midi() == 58, "Bb3");
    CHECK (parseNote ("F#4")->midi() == 66, "F#4");
    CHECK (parseNote (juce::String (juce::CharPointer_UTF8 ("C\xe2\x99\xaf" "5")))->midi() == 73, "C#5 unicode");

    auto iv = [] (const char* a, const char* b) { return intervalBetween (*parseNote (a), *parseNote (b)); };
    CHECK (iv ("C4", "E4").shortName() == "M3" && iv ("C4", "E4").semitones == 4, "C-E");
    CHECK (iv ("C4", "Eb4").shortName() == "m3", "C-Eb");
    CHECK (iv ("F4", "B4").shortName() == "A4", "F-B");
    CHECK (iv ("B3", "F4").shortName() == "d5", "B-F");
    CHECK (iv ("E2", "E3").shortName() == "P8", "octave");
    CHECK (iv ("A2", "G3").shortName() == "m7", "A-G");
    CHECK (iv ("C4", "D5").shortName() == "M9", "ninth");

    CHECK (transposeUp (*parseNote ("A2"), intervalFromShort ("P5")) == *parseNote ("E3"), "A + P5");
    CHECK (transposeUp (*parseNote ("Eb4"), intervalFromShort ("M3")) == *parseNote ("G4"), "Eb + M3");
    CHECK (transposeUp (*parseNote ("F#3"), intervalFromShort ("m3")) == *parseNote ("A3"), "F# + m3");
    CHECK (transposeUp (*parseNote ("Bb2"), intervalFromShort ("M7")) == *parseNote ("A3"), "Bb + M7");

    const auto& all = octaveIntervals();
    CHECK (all.size() == 13, "13 intervals");
    for (int i = 0; i < (int) all.size(); ++i)
        CHECK (all[(size_t) i].semitones == i, "interval %d", i);
    CHECK (intervalFromShort ("P4").longName() == "perfect 4th", "name");
    CHECK (intervalFromShort ("m6").longName() == "minor 6th", "name");

    CHECK (tonesText (3) == juce::String (juce::CharPointer_UTF8 ("1\xc2\xbd tones")), "1.5 tones");
    CHECK (tonesText (2) == "1 tone", "1 tone");
    CHECK (tonesText (1) == juce::String (juce::CharPointer_UTF8 ("\xc2\xbd tone")), "half tone");
    CHECK (tonesText (12) == "6 tones", "6 tones");

    CHECK (fretMidi (6, 0) == 40 && fretMidi (1, 12) == 76 && fretMidi (3, 4) == 59, "frets");
    CHECK (positionsOf (55, 12).size() == 3, "G3 has 3 places up to fret 12");
    CHECK (positionsOfPc (4, 12).size() == 8, "E everywhere: %d", (int) positionsOfPc (4, 12).size());
    CHECK (pcNameBoth (1) == juce::String (juce::CharPointer_UTF8 ("C\xe2\x99\xaf/D\xe2\x99\xad")), "C#/Db");
}

static void testLessons()
{
    const auto lessons = loadLessons();
    CHECK (lessons.size() == 33, "33 lessons, got %d", (int) lessons.size());
    int blues = 0;
    for (auto& l : lessons) blues += l.track == "blues" ? 1 : 0;
    CHECK (blues == 9, "9 blues lessons (%d)", blues);
    std::set<juce::String> ids;
    for (auto& l : lessons)
        CHECK (ids.insert (l.id).second && l.level >= 1 && l.level <= 4 && (l.track == "theory" || l.track == "blues") && ! l.exercises.empty(), "%s: unique id, level, exercises", l.id.toRawUTF8());
    juce::Random rng (42);
    int questions = 0;
    for (auto& l : lessons)
    {
        CHECK (l.body.size() > 3, "%s has text", l.id.toRawUTF8());
        for (auto& ex : l.exercises)
        {
            for (int i = 0; i < 300; ++i)
            {
                const auto q = makeQuestion (ex, rng);
                ++questions;
                const auto what = (l.id + " " + ex.title).toRawUTF8();
                if (! q.prompt.isNotEmpty() || q.prompt.startsWith ("Unknown"))
                {
                    CHECK (false, "%s: bad prompt", what);
                    break;
                }
                if (! q.choices.isEmpty())
                    CHECK (q.correctChoice >= 0 && q.correctChoice < q.choices.size(), "%s: correct choice in range (%s)", what, q.prompt.toRawUTF8());
                if (! q.sequence.empty())
                {
                    CHECK (q.sequenceGiven < (int) q.sequence.size(), "%s: something left to answer", what);
                    if (! q.choices.isEmpty())
                        for (size_t k = (size_t) q.sequenceGiven; k < q.sequence.size(); ++k)
                            CHECK (q.choices.contains (q.sequence[k].name()), "%s: %s is a choice", what, q.sequence[k].name().toRawUTF8());
                    if (q.staffClick)
                        CHECK (q.staffAccidentalButtons || [&] { for (auto& n : q.sequence) if (n.acc != 0) return false; return true; }(), "%s: accidentals can be written", what);
                    if (q.acceptsPlaying)
                        CHECK (q.judgePlayed && q.judgeFret, "%s: playing and clicking both work", what);
                    for (auto& n : q.sequence)
                        CHECK (std::abs (n.acc) <= 1, "%s: no double accidentals (%s)", what, n.name().toRawUTF8());
                    if (ex.type == "spellScale" || ex.type == "writeScale" || ex.type == "playScale")
                        CHECK ((int) q.sequence.size() == scaleType (ex.params.getProperty ("scale", "major").toString()).size() + 1
                               && q.sequence.front().pc() == q.sequence.back().pc(), "%s: root to root", what);
                    if (ex.type == "spellTriad" || ex.type == "playTriad")
                        CHECK (q.sequence.size() == 3 || q.sequence.size() == 4, "%s: chord tones", what);
                    if (ex.type.startsWith ("spell") || ex.type.startsWith ("play") || ex.type == "writeScale")
                        for (size_t k = 1; k < q.sequence.size(); ++k)
                            CHECK (q.sequence[k].midi() > q.sequence[k - 1].midi() || (ex.type == "playCell" && q.sequence[k].midi() != q.sequence[k - 1].midi()),
                                   "%s: in order", what);
                    for (size_t k = 1; k < q.sequence.size(); ++k)
                        CHECK (q.sequence[k].midi() != q.sequence[k - 1].midi(), "%s: no repeated note (the detector needs a change)", what);
                }
                if (q.tapRhythm)
                    CHECK (q.rhythm.size() >= 3 && q.rhythmBeats > 0 && q.listenTimes.size() == q.listenMidi.size() && q.tapBpm > 30, "%s: tap question", what);
                if (! q.listenChords.empty())
                    for (auto& c : q.listenChords)
                        CHECK (c.size() >= 3 && c.front() >= 30 && c.back() <= 84, "%s: chord voicing", what);
                if (ex.type == "diatonicChord" || ex.type == "progressionName" || ex.type == "chordFunction")
                    CHECK (q.choices.size() >= 3 && q.choices.size() == juce::StringArray (q.choices).size(), "%s: choices", what);
                if (q.showKeySignature)
                    CHECK (q.choices[q.correctChoice] == keyName (q.keySignature, (bool) ex.params.getProperty ("minor", false)), "%s: key matches", what);
                if (ex.type == "countKeySig" || ex.type == "circle" || ex.type == "earScale" || ex.type == "triadQuality" || ex.type == "earTriad")
                    CHECK (q.choices.size() >= 2 && q.choices.size() == juce::StringArray (q.choices).size(), "%s: choices", what);
                if (ex.type == "triadQuality" || ex.type == "inversionName")
                    CHECK (q.staffChord && q.staffNotes.size() >= 3, "%s: a chord on the staff", what);
                if (ex.type == "inversionName")
                {
                    CHECK (q.staffNotes.front().midi() >= 48 - 12 && q.staffNotes.back().midi() <= 69, "%s: fits the staff", what);
                    std::set<int> chordPcs;
                    for (auto& sn : q.staffNotes) chordPcs.insert (sn.pc());
                    CHECK (chordPcs.size() == 3, "%s: three different notes", what);
                }
                if (ex.type == "triadShape" || ex.type == "intervalShape")
                {
                    CHECK (! q.fretMarks.empty() && q.fretMarks.size() == q.revealMarks.size(), "%s: marks", what);
                    int lo = 99, hi = 0;
                    for (auto& m : q.fretMarks) { lo = juce::jmin (lo, m.fret); hi = juce::jmax (hi, m.fret); }
                    CHECK (hi - lo <= 4 && hi <= 15, "%s: playable span", what);
                }
                if (ex.type == "triadShape")
                {
                    juce::StringArray shown;
                    for (auto& m : q.fretMarks) shown.add (m.label);
                    CHECK (q.choices[q.correctChoice].startsWith (shown[0]) || q.choices[q.correctChoice].startsWith (shown[1]) || q.choices[q.correctChoice].startsWith (shown[2]),
                           "%s: the root is one of the shown notes", what);
                }
                if (q.judgePlayed)
                    CHECK (q.expectedMidi >= 40 && q.judgePlayed (q.expectedMidi), "%s: expected note is accepted", what);
                if (q.judgeChoice)
                    CHECK (q.judgeChoice (q.correctChoice), "%s: judgeChoice", what);
                if (q.judgeFret)
                {
                    bool any = false;
                    for (int s = 1; s <= 6 && ! any; ++s)
                        for (int f = 0; f <= q.maxFret && ! any; ++f)
                            any = q.judgeFret (s, f);
                    CHECK (any, "%s: some fret is right", what);
                }
                if (q.judgeStaff)
                    CHECK (! q.revealStaff.empty() && q.judgeStaff (q.revealStaff[0]), "%s: staff answer", what);
                if (ex.type == "nameStaff" || ex.type == "playStaff")
                {
                    const auto lo = parseNote (ex.params["lo"].toString())->midi(), hi = parseNote (ex.params["hi"].toString())->midi();
                    CHECK (q.staffNotes.size() == 1 && q.staffNotes[0].midi() >= lo && q.staffNotes[0].midi() <= hi, "%s: in range", what);
                    if (ex.type == "nameStaff")
                        CHECK (q.choices[q.correctChoice] == q.staffNotes[0].name(), "%s: name matches", what);
                }
                if (ex.type == "intervalName" || ex.type == "earInterval")
                {
                    const auto shown = ex.type == "intervalName" ? q.staffNotes : q.revealStaff;
                    CHECK (shown.size() == 2, "%s: two notes", what);
                    if (shown.size() == 2)
                        CHECK (q.choices[q.correctChoice] == intervalBetween (shown[0], shown[1]).longName().upToFirstOccurrenceOf (" (", false, false),
                               "%s: interval name matches", what);
                }
            }
        }
    }
    std::printf ("  %d generated questions checked\n", questions);
}

// Plays a note through the synth voice and feeds it to the analyzer; returns the note events seen.
static std::vector<NoteEvent> detect (InputAnalyzer& a, GuitarVoice& v, double sr, const std::vector<int>& notes, double noteSeconds, double gapSeconds)
{
    std::vector<NoteEvent> events;
    std::vector<float> block (128);
    long long samplesDone = 0;
    auto run = [&] (double seconds)
    {
        const int blocks = (int) (seconds * sr / 128.0);
        for (int b = 0; b < blocks; ++b)
        {
            std::fill (block.begin(), block.end(), 0.0f);
            v.render (block.data(), 128);
            for (auto& x : block) x *= 0.3f;
            a.push (block.data(), 128);
            NoteEvent e;
            bool got = false;
            while (a.analyze (e, got))
                if (got)
                {
                    e.hz = (float) (samplesDone / sr);   // reuse: time of the event in seconds
                    events.push_back (e);
                }
            samplesDone += 128;
        }
    };
    for (int n : notes)
    {
        v.start (n, 0.9f, (int) (noteSeconds * sr));
        run (noteSeconds);
        v.release();
        run (gapSeconds);
    }
    return events;
}

static void testPitch()
{
    for (double sr : { 48000.0, 44100.0 })
    {
        int wrong = 0;
        float worstCents = 0.0f;
        for (int midi = 40; midi <= 84; ++midi)   // low E to the 1st string, 20th fret
        {
            InputAnalyzer a;
            a.prepare (sr);
            GuitarVoice v;
            v.prepare (sr);
            const auto ev = detect (a, v, sr, { midi }, 1.0, 0.0);
            const bool ok = ev.size() == 1 && ev[0].midi == midi;
            if (! ok)
            {
                ++wrong;
                std::printf ("    %.0f Hz: note %d -> %d events, first %d\n", sr, midi, (int) ev.size(), ev.empty() ? -1 : ev[0].midi);
            }
            else
                worstCents = std::max (worstCents, std::abs (ev[0].cents));
        }
        CHECK (wrong == 0, "every note E2..C6 detected once and right at %.0f Hz (%d wrong)", sr, wrong);
        CHECK (worstCents < 10.0f, "tuning within 10 cents (worst %.1f)", worstCents);
        std::printf ("  pitch at %.0f Hz: worst error %.1f cents\n", sr, worstCents);
    }

    // a phrase: each note reported once, and the same note plucked again is reported again
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        GuitarVoice v;
        v.prepare (48000.0);
        const std::vector<int> phrase { 45, 48, 50, 50, 52, 55, 57, 57 };
        const auto ev = detect (a, v, 48000.0, phrase, 0.45, 0.12);
        juce::String got;
        for (auto& e : ev) got << e.midi << " ";
        CHECK (ev.size() == phrase.size(), "phrase gives %d events: %s", (int) ev.size(), got.toRawUTF8());
        for (size_t i = 0; i < std::min (ev.size(), phrase.size()); ++i)
            CHECK (ev[i].midi == phrase[i], "phrase note %d", (int) i);
    }

    // a re-plucked note without silence in between still counts twice
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        GuitarVoice v;
        v.prepare (48000.0);
        const auto ev = detect (a, v, 48000.0, { 50, 50, 50 }, 0.5, 0.0);
        juce::String times;
        for (auto& e : ev) times << juce::String (e.hz, 2) << "s ";
        CHECK (ev.size() == 3, "three plucks of D3 give %d events at %s", (int) ev.size(), times.toRawUTF8());
    }

    // note gate: lifting a finger off a loud fretted note leaves a quiet open string ringing; that is not a new note.
    // A softer note that is really picked still counts.
    for (float gate : { 0.0f, 0.3f })
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        a.noteGate.store (gate);
        GuitarVoice played, leftover;
        played.prepare (48000.0);
        leftover.prepare (48000.0);
        std::vector<float> block (128), other (128);
        std::vector<int> notes;
        auto run = [&] (double seconds, float leftoverGain)
        {
            for (int b = 0; b < (int) (seconds * 48000.0 / 128.0); ++b)
            {
                std::fill (block.begin(), block.end(), 0.0f);
                std::fill (other.begin(), other.end(), 0.0f);
                played.render (block.data(), 128);
                leftover.render (other.data(), 128);
                for (int i = 0; i < 128; ++i) block[(size_t) i] = 0.3f * block[(size_t) i] + leftoverGain * other[(size_t) i];
                a.push (block.data(), 128);
                NoteEvent e;
                bool got = false;
                while (a.analyze (e, got))
                    if (got) notes.push_back (e.midi);
            }
        };
        played.start (55, 0.9f, 48000);        // G3, picked hard
        run (0.6, 0.0f);
        played.release();
        leftover.start (50, 0.9f, 48000);      // the open D string, ringing quietly as the finger lifts
        run (0.8, 0.05f);
        leftover.release();
        run (0.3, 0.0f);
        played.start (57, 0.9f, 48000);        // A3, picked about 6 dB softer: still a note
        auto softRun = [&] (double seconds)
        {
            for (int b = 0; b < (int) (seconds * 48000.0 / 128.0); ++b)
            {
                std::fill (block.begin(), block.end(), 0.0f);
                played.render (block.data(), 128);
                for (auto& x : block) x *= 0.15f;
                a.push (block.data(), 128);
                NoteEvent e;
                bool got = false;
                while (a.analyze (e, got))
                    if (got) notes.push_back (e.midi);
            }
        };
        softRun (0.6);
        juce::String got;
        for (int n : notes) got << n << " ";
        const bool hasLeftover = std::find (notes.begin(), notes.end(), 50) != notes.end();
        const bool hasSoft = std::find (notes.begin(), notes.end(), 57) != notes.end();
        if (gate > 0)
            CHECK (! hasLeftover && hasSoft && notes.size() == 2, "gate %.1f: leftover ignored, soft pick kept (%s)", gate, got.toRawUTF8());
        else
            CHECK (hasLeftover && hasSoft, "no gate: everything counts (%s)", got.toRawUTF8());
    }

    // silence and quiet noise: nothing
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        juce::Random r (1);
        std::vector<float> block (128);
        int events = 0;
        for (int b = 0; b < 48000 * 2 / 128; ++b)
        {
            for (auto& x : block) x = (r.nextFloat() - 0.5f) * 0.002f;
            a.push (block.data(), 128);
            NoteEvent e;
            bool got = false;
            while (a.analyze (e, got)) events += got ? 1 : 0;
        }
        CHECK (events == 0, "noise gives no notes (%d)", events);
    }

    // mains hum (60 Hz with harmonics, about -45 dBFS peak) is not a note and not a pitch
    for (double hum : { 50.0, 60.0 })
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        std::vector<float> block (128);
        int events = 0, valid = 0;
        double t = 0.0;
        for (int b = 0; b < 48000 * 2 / 128; ++b)
        {
            for (auto& x : block)
            {
                x = (float) (0.004 * std::sin (2 * 3.14159265 * hum * t) + 0.0015 * std::sin (2 * 3.14159265 * 3 * hum * t));
                t += 1.0 / 48000.0;
            }
            a.push (block.data(), 128);
            NoteEvent e;
            bool got = false;
            while (a.analyze (e, got)) { events += got ? 1 : 0; valid += a.getLatest().valid ? 1 : 0; }
        }
        CHECK (events == 0 && valid == 0, "%.0f Hz hum: %d notes, %d pitch frames", hum, events, valid);
    }
}

static juce::String names (const std::vector<Note>& notes)
{
    juce::StringArray s;
    for (auto& n : notes) s.add (n.name (false, false));
    return s.joinIntoString (" ");
}

static void testScalesAndChords()
{
    const auto n = [] (const char* s) { return *parseNote (s); };
    CHECK (names (scaleNotes (n ("D3"), scaleType ("major"))) == "D E F# G A B C# D", "D major: %s", names (scaleNotes (n ("D3"), scaleType ("major"))).toRawUTF8());
    CHECK (names (scaleNotes (n ("F3"), scaleType ("major"))) == "F G A Bb C D E F", "F major");
    CHECK (names (scaleNotes (n ("Eb3"), scaleType ("major"), false)) == "Eb F G Ab Bb C D", "Eb major");
    CHECK (names (scaleNotes (n ("A3"), scaleType ("harmonicMinor"))) == "A B C D E F G# A", "A harmonic minor");
    CHECK (names (scaleNotes (n ("F#3"), scaleType ("naturalMinor"), false)) == "F# G# A B C# D E", "F# minor");
    CHECK (names (scaleNotes (n ("A3"), scaleType ("blues"), false)) == "A C D Eb E G", "A blues");
    CHECK (stepPattern (scaleNotes (n ("G3"), scaleType ("major"))) == "W W H W W W H", "major steps");
    CHECK (stepPattern (scaleNotes (n ("E3"), scaleType ("naturalMinor"))) == "W H W W H W W", "minor steps");
    CHECK (scaleType ("naturalMinor").isMinor() && ! scaleType ("major").isMinor() && scaleType ("minorPentatonic").isMinor(), "minor flag");
    CHECK (degreeLabel (intervalFromShort ("m3")) == "b3" && degreeLabel (intervalFromShort ("d5")) == "b5" && degreeLabel (intervalFromShort ("A5")) == "#5"
           && degreeLabel (intervalFromShort ("M7")) == "7", "degree labels");

    CHECK (keyFifths (n ("E"), false) == 4 && keyFifths (n ("Eb"), false) == -3 && keyFifths (n ("C"), false) == 0, "major key signatures");
    CHECK (keyFifths (n ("C#"), true) == 4 && keyFifths (n ("F"), true) == -4 && keyFifths (n ("A"), true) == 0, "minor key signatures");
    for (int f = -7; f <= 7; ++f)
    {
        CHECK (keyFifths (keyTonic (f, false), false) == f, "major tonic for %d", f);
        CHECK (keyFifths (keyTonic (f, true), true) == f, "minor tonic for %d", f);
        CHECK (mod12 (keyTonic (f, false).pc() - keyTonic (f, true).pc()) == 3, "relative minor 3 semitones down (%d)", f);
        CHECK ((int) keySignature (f).size() == std::abs (f), "signature size");
    }
    CHECK (names (keySignature (3)) == "F# C# G#" && names (keySignature (-4)) == "Bb Eb Ab Db", "signature order");
    CHECK (keyName (-3, false) == juce::String (juce::CharPointer_UTF8 ("E\xe2\x99\xad major")), "key name");

    CHECK (names (chordNotes (n ("C3"), chordType ("diminished"))) == "C Eb Gb", "C dim");
    CHECK (names (chordNotes (n ("E3"), chordType ("augmented"))) == "E G# B#", "E aug");
    CHECK (names (chordNotes (n ("Bb3"), chordType ("minor"))) == "Bb Db F", "Bb minor");
    const auto c = chordNotes (n ("C3"), chordType ("major"));
    const auto first = invert (c, 1), second = invert (c, 2);
    CHECK (first[0] == n ("E3") && first[2] == n ("C4"), "1st inversion");
    CHECK (second[0] == n ("G3") && second[1] == n ("C4") && second[2] == n ("E4"), "2nd inversion");
    CHECK (chordSymbol (n ("F#"), chordType ("minor")) == juce::String (juce::CharPointer_UTF8 ("F\xe2\x99\xafm")), "symbol");
    for (auto& t : triadTypes())
        CHECK (t.intervals.size() == 3, "triad size");
}

static void testFingerings()
{
    int fingerings = 0;
    for (auto& st : scaleTypes())
        for (int pc = 0; pc < 12; ++pc)
        {
            std::vector<int> pcs;
            for (auto& i : st.intervals) pcs.push_back (mod12 (pc + i.semitones));
            auto inScale = [&] (int midi) { return std::find (pcs.begin(), pcs.end(), mod12 (midi)) != pcs.end(); };

            const auto pos = positionFingerings (pc, st);
            int expected = 5;
            if (st.size() < 7)
            {
                expected = 0;
                for (auto& iv : st.intervals) expected += (iv.quality == "d" || iv.quality == "A") ? 0 : 1;
            }
            CHECK ((int) pos.size() == expected, "%s on %d: %d positions (%d)", st.id.toRawUTF8(), pc, expected, (int) pos.size());
            for (auto& fg : pos)
            {
                ++fingerings;
                std::set<int> degrees;
                for (size_t i = 0; i < fg.notes.size(); ++i)
                {
                    const auto& fn = fg.notes[i];
                    CHECK (fn.midi == fretMidi (fn.string, fn.fret) && inScale (fn.midi), "%s: note in scale", fg.name.toRawUTF8());
                    CHECK (pcs[(size_t) fn.degree] == mod12 (fn.midi), "degree index");
                    if (i > 0) CHECK (fn.midi > fg.notes[i - 1].midi, "ascending, no repeats");
                    degrees.insert (fn.degree);
                }
                CHECK (fg.highFret - fg.lowFret <= 4, "%s %s %d: span %d", st.id.toRawUTF8(), fg.name.toRawUTF8(), pc, fg.highFret - fg.lowFret);
                CHECK ((int) degrees.size() == st.size(), "%s %s: every degree", st.id.toRawUTF8(), fg.name.toRawUTF8());
                CHECK ((int) fg.notes.size() >= 2 * st.size(), "%s %s: covers two octaves (%d notes)", st.id.toRawUTF8(), fg.name.toRawUTF8(), (int) fg.notes.size());
            }

            const auto nps = threeNpsFingerings (pc, st);
            CHECK ((int) nps.size() == (st.size() == 7 ? 7 : 0), "3nps count");
            for (auto& fg : nps)
            {
                ++fingerings;
                CHECK (fg.notes.size() == 18, "18 notes");
                for (size_t i = 0; i < fg.notes.size(); ++i)
                {
                    const auto& fn = fg.notes[i];
                    CHECK (fn.string == 6 - (int) i / 3 && fn.fret >= 0 && inScale (fn.midi), "3nps note");
                    if (i % 3 == 2)
                        CHECK (fn.fret - fg.notes[i - 2].fret <= 5, "3nps stretch");
                }
            }
        }
    std::printf ("  %d fingerings checked\n", fingerings);

    // known shapes
    const auto cMajor = positionFingerings (0, scaleType ("major"));
    CHECK (cMajor[0].name.startsWith ("C shape") && cMajor[0].lowFret == 0 && cMajor[0].notes[0].midi == 40, "C major open C shape");
    bool eShape = false;
    for (auto& f : cMajor) eShape = eShape || (f.name.startsWith ("E shape") && f.lowFret == 7 && f.highFret == 10);
    CHECK (eShape, "C major E shape at frets 7-10");
    const auto am = positionFingerings (9, scaleType ("minorPentatonic"));
    CHECK (am[0].name.startsWith ("Box 1") && am[0].lowFret == 5 && am[0].highFret == 8 && am[0].notes.size() == 12, "A minor pentatonic box 1: %s, %d notes",
           am[0].name.toRawUTF8(), (int) am[0].notes.size());

    // runs and drills: right length, never the same note twice in a row
    auto noRepeats = [] (const std::vector<FretNote>& v) { for (size_t i = 1; i < v.size(); ++i) if (v[i].midi == v[i - 1].midi) return false; return true; };
    const auto& fg = cMajor[3];
    const int nNotes = (int) fg.notes.size();
    CHECK ((int) scaleRun (fg, RunPattern::upDown).size() == 2 * nNotes - 1, "up and down");
    CHECK ((int) scaleRun (fg, RunPattern::threes).size() == 3 * (2 * nNotes - 5), "threes");
    CHECK ((int) scaleRun (fg, RunPattern::fours).size() == 4 * (2 * nNotes - 7), "fours");
    CHECK ((int) scaleRun (fg, RunPattern::thirds).size() == 2 * (2 * nNotes - 5), "thirds");
    for (int p = 0; p < 5; ++p)
        CHECK (noRepeats (scaleRun (fg, (RunPattern) p)), "run %d has no repeated notes", p);
    for (int d = 0; d < 3; ++d)
        for (int f = 0; f <= 12; ++f)
        {
            const auto drill = techniqueDrill ((TechDrill) d, f);
            CHECK ((int) drill.size() == (d == 2 ? 63 : 47) && noRepeats (drill), "technique drill %d from fret %d", d, f);
        }
}

static void testRunScore()
{
    std::vector<double> even;
    for (int i = 0; i < 24; ++i) even.push_back (0.3 * i);   // eighth notes at 100 BPM
    auto s = scoreRun (even, 0, 100.0, 2);
    CHECK (s.clean && s.evenness > 0.99 && std::abs (s.averageBpm - 100.0) < 0.5, "even run: %.2f, %.1f BPM", s.evenness, s.averageBpm);
    s = scoreRun (even, 0, 0.0, 2);
    CHECK (s.clean, "even run without a metronome");
    s = scoreRun (even, 3, 100.0, 2);
    CHECK (! s.clean && s.accuracy < 0.9, "three wrong notes: not clean (%.2f)", s.accuracy);
    s = scoreRun (even, 0, 120.0, 2);
    CHECK (! s.clean, "too slow for the metronome");
    std::vector<double> ragged;
    double t = 0;
    for (int i = 0; i < 24; ++i) { ragged.push_back (t); t += (i % 2 == 0) ? 0.15 : 0.45; }
    s = scoreRun (ragged, 0, 100.0, 2);
    CHECK (! s.clean && s.evenness < 0.75, "uneven run: %.2f", s.evenness);
}

static void testBackingTrack()
{
    // every form and feel: plays, stays in range, follows the bars
    for (int form = 0; form < (int) bluesForms().size(); ++form)
        for (int feel = 0; feel < 4; ++feel)
        {
            BackingTrack t;
            t.prepare (48000.0);
            BackingSettings s;
            s.form = form;
            s.feel = feel;
            s.bpm = 120.0;          // a bar is 2 seconds
            s.keyPc = (form * 5 + feel) % 12;
            t.setSettings (s);
            t.start();
            std::vector<float> buf (480);
            double sumSq = 0, peak = 0;
            bool finite = true;
            int barAt3s = -9, barAt27s = -9, chorusAt27s = -9;
            const int blocks = 48000 * 28 / 480;
            for (int b = 0; b < blocks; ++b)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                t.render (buf.data(), (int) buf.size());
                for (auto x : buf)
                {
                    finite = finite && std::isfinite (x);
                    sumSq += (double) x * x;
                    peak = std::max (peak, (double) std::abs (x));
                }
                const double secs = (b + 1) * 480 / 48000.0;
                if (std::abs (secs - 1.0) < 0.005) CHECK (t.getBar() == -1, "count-in first (bar %d)", t.getBar());
                if (std::abs (secs - 3.0) < 0.005) barAt3s = t.getBar();
                if (std::abs (secs - 27.0) < 0.005) { barAt27s = t.getBar(); chorusAt27s = t.getChorus(); }
            }
            const double rms = std::sqrt (sumSq / (blocks * 480.0));
            CHECK (finite && peak < 1.5 && rms > 0.02, "form %d feel %d: rms %.3f peak %.2f", form, feel, rms, peak);
            CHECK (barAt3s == 0 && barAt27s == 0 && chorusAt27s == 1, "form %d feel %d: bars %d %d, chorus %d", form, feel, barAt3s, barAt27s, chorusAt27s);
        }

    // a two-bar excerpt stops by itself; muted parts make no sound
    {
        BackingTrack t;
        t.prepare (48000.0);
        BackingSettings s;
        s.countIn = false;
        s.stopAfterBars = 2;
        s.bpm = 120.0;
        t.setSettings (s);
        t.start();
        std::vector<float> buf (480);
        for (int b = 0; b < 100 * 5; ++b) { std::fill (buf.begin(), buf.end(), 0.0f); t.render (buf.data(), 480); }
        CHECK (! t.isPlaying(), "excerpt stopped after 2 bars");

        BackingTrack q;
        q.prepare (48000.0);
        s.stopAfterBars = 0;
        s.drums = s.bass = s.guitar = s.keys = false;
        q.setSettings (s);
        q.start();
        double sum = 0;
        for (int b = 0; b < 400; ++b) { std::fill (buf.begin(), buf.end(), 0.0f); q.render (buf.data(), 480); for (auto x : buf) sum += std::abs (x); }
        CHECK (sum < 1.0e-3, "all parts muted: silence (%.4f)", sum);
    }

    CHECK (bluesChordName (9, { 5, "7" }) == "D7" && bluesChordName (4, { 7, "7" }) == "B7", "chord names");
    CHECK (bluesChordName (5, { 6, "dim7" }) == "Bdim7" && bluesChordName (9, { 8, "7" }) == "F7", "jazz and minor names");
    CHECK (bluesRoman ({ 5, "7" }, false) == "IV7" && bluesRoman ({ 8, "7" }, true) == "bVI7", "numerals");
    for (auto& f : bluesForms())
        CHECK (f.bars.size() == 12, "%s has 12 bars", f.id.toRawUTF8());
}

static void testLicks()
{
    const auto licks = loadLicks();
    CHECK (licks.size() >= 12, "%d licks", (int) licks.size());
    std::set<juce::String> ids;
    for (auto& l : licks)
    {
        const auto what = l.id.toRawUTF8();
        CHECK (ids.insert (l.id).second && l.name.isNotEmpty() && l.description.isNotEmpty() && l.notes.size() >= 3, "%s: complete", what);
        double last = -1;
        for (size_t i = 0; i < l.notes.size(); ++i)
        {
            const auto& n = l.notes[i];
            CHECK (n.string >= 1 && n.string <= 6 && n.fret >= 0 && n.fret <= 17 && n.beat > last && n.beat + n.length <= l.beats + 1.0e-6, "%s: note %d", what, (int) i);
            CHECK ((n.tech != "b" && n.tech != "r") || n.bend == 1 || n.bend == 2, "%s: bend size", what);
            if (i > 0)
                CHECK (n.targetMidi() != l.notes[i - 1].targetMidi(), "%s: notes %d and %d are different pitches (the detector needs that)", what, (int) i - 1, (int) i);
            last = n.beat;
        }
        // in every key it stays on the neck, and moves by the right amount
        for (int pc = 0; pc < 12; ++pc)
        {
            const auto t = transposeLick (l, pc);
            for (size_t i = 0; i < t.notes.size(); ++i)
            {
                CHECK (t.notes[i].fret >= 0 && t.notes[i].fret <= 17, "%s in %d: fret %d", what, pc, t.notes[i].fret);
                CHECK (mod12 (t.notes[i].targetMidi() - l.notes[i].targetMidi() - (pc - 9)) == 0, "%s: transposed pitch", what);
            }
        }
        // played perfectly (with the fretted note heard before each bend), the follower finishes with no mistakes
        LickFollower f;
        f.reset (l);
        double time = 0;
        for (auto& n : l.notes)
        {
            if (n.tech == "b") CHECK (f.feed (n.fretMidi(), time) == LickFollower::Result::ignored, "%s: pre-bend note forgiven", what);
            f.feed (n.targetMidi(), time += 0.3);
        }
        CHECK (f.finished() && f.mistakes() == 0, "%s: clean run (%d mistakes)", what, f.mistakes());
    }

    // slides and wrong notes
    Lick slide;
    slide.notes = { { 3, 5, 0, 0.5 }, { 3, 9, 0.5, 1, 0, "s" }, { 2, 8, 1.5, 0.5 } };
    LickFollower f;
    f.reset (slide);
    f.feed (60, 0.0);
    CHECK (f.feed (62, 0.1) == LickFollower::Result::ignored, "slid-through note forgiven");
    CHECK (f.feed (64, 0.2) == LickFollower::Result::hit, "slide target");
    CHECK (f.feed (70, 0.4) == LickFollower::Result::wrong && f.mistakes() == 1, "wrong note counted");
    CHECK (f.feed (67, 0.6) == LickFollower::Result::finished, "finished");

    // rhythm: exact at any tempo scores 1; random timing scores low
    const std::vector<double> written { 0, 0.5, 1, 1.5, 2, 2.5, 3 };
    std::vector<double> exact, slowExact, sloppy;
    juce::Random r (5);
    for (auto b : written) { exact.push_back (0.25 + b * 0.5); slowExact.push_back (1.0 + b * 0.9); sloppy.push_back (b * 0.5 + (r.nextFloat() - 0.5) * 0.4); }
    CHECK (rhythmScore (written, exact) > 0.99 && rhythmScore (written, slowExact) > 0.99, "exact rhythm");
    CHECK (rhythmScore (written, sloppy) < 0.7, "sloppy rhythm: %.2f", rhythmScore (written, sloppy));
    CHECK (std::abs (swingBeat (1.5, true) - (1.0 + 2.0 / 3.0)) < 1.0e-9 && swingBeat (1.5, false) == 1.5 && swingBeat (2.0, true) == 2.0, "swing");

    // a bent note played by the synth is heard at its target pitch
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        GuitarVoice v;
        v.prepare (48000.0);
        v.start (62, 0.9f, 48000);
        v.bend (2.0, 4800, 4800);   // after 0.1 s, a whole step over 0.1 s
        std::vector<float> block (128);
        std::vector<int> heard;
        for (int b = 0; b < 48000 / 128; ++b)
        {
            std::fill (block.begin(), block.end(), 0.0f);
            v.render (block.data(), 128);
            for (auto& x : block) x *= 0.3f;
            a.push (block.data(), 128);
            NoteEvent e;
            bool got = false;
            while (a.analyze (e, got)) if (got) heard.push_back (e.midi);
        }
        CHECK (! heard.empty() && heard.back() == 64, "bend D3 to E3 heard as E3 (last %d, %d events)", heard.empty() ? -1 : heard.back(), (int) heard.size());
    }

    CHECK (chordNotes (*parseNote ("A3"), chordType ("dominant7")).size() == 4 && names (chordNotes (*parseNote ("A3"), chordType ("dominant7"))) == "A C# E G", "A7");
    CHECK (names (chordNotes (*parseNote ("B3"), chordType ("halfDiminished"))) == "B D F A", "Bm7b5");
    CHECK (names (chordNotes (*parseNote ("C3"), chordType ("diminished7"))) == "C Eb Gb Bbb", "Cdim7");
    CHECK (names (scaleNotes (*parseNote ("A3"), scaleType ("mixolydian"), false)) == "A B C# D E F# G", "A Mixolydian");
}

static void testHarmony()
{
    const auto n = [] (const char* s) { return *parseNote (s); };
    juce::StringArray cTriads, ebSevenths, gNumerals;
    for (int d = 0; d < 7; ++d)
    {
        const auto c = diatonicChord (n ("C3"), d, false);
        CHECK (c.type != nullptr, "C major degree %d identified", d);
        if (c.type != nullptr) cTriads.add (chordSymbol (c.root, *c.type));
        const auto e = diatonicChord (n ("Eb3"), d, true);
        CHECK (e.type != nullptr && e.notes.size() == 4, "Eb major 7th on degree %d", d);
        if (e.type != nullptr) ebSevenths.add (chordSymbol (e.root, *e.type));
        const auto g = diatonicChord (n ("G3"), d, false);
        if (g.type != nullptr) gNumerals.add (romanNumeral (d, *g.type));
    }
    const auto deg = juce::String (juce::CharPointer_UTF8 ("\xc2\xb0"));
    const auto flat = juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xad"));
    CHECK (cTriads.joinIntoString (" ") == "C Dm Em F G Am B" + deg, "C major triads: %s", cTriads.joinIntoString (" ").toRawUTF8());
    CHECK (ebSevenths.joinIntoString (" ") == "E" + flat + "maj7 Fm7 Gm7 A" + flat + "maj7 B" + flat + "7 Cm7 Dm7" + flat + "5",
           "Eb major sevenths: %s", ebSevenths.joinIntoString (" ").toRawUTF8());
    CHECK (gNumerals.joinIntoString (" ") == "I ii iii IV V vi vii" + deg, "numerals: %s", gNumerals.joinIntoString (" ").toRawUTF8());
    CHECK (romanNumeral (4, chordType ("dominant7")) == "V7" && romanNumeral (1, chordType ("minor7")) == "IIm7", "seventh numerals");
    CHECK (harmonicFunction (0) == "tonic" && harmonicFunction (3) == "subdominant" && harmonicFunction (4) == "dominant" && harmonicFunction (5) == "tonic", "functions");
    CHECK (identifyChord (chordNotes (n ("F#3"), chordType ("halfDiminished"))) == &chordType ("halfDiminished"), "identify half-diminished");
    for (auto& p : commonProgressions())
        for (int d : p.degrees)
            CHECK (d >= 0 && d < 7, "%s degrees", p.name.toRawUTF8());
}

static void testRhythm()
{
    juce::Random rng (9);
    const std::vector<double> allowed { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0 };
    for (int level = 1; level <= 3; ++level)
        for (int i = 0; i < 300; ++i)
        {
            const auto r = randomRhythm (level, 8, rng);
            bool ok = ! r.empty() && r.front().beat == 0.0;
            for (size_t k = 0; k < r.size(); ++k)
            {
                ok = ok && r[k].beat + r[k].length <= 8.0 + 1.0e-6;
                if (k > 0) ok = ok && r[k].beat >= r[k - 1].beat + r[k - 1].length - 1.0e-6;
                bool known = false;
                for (auto a : allowed) known = known || std::abs (a - r[k].length) < 0.01;
                ok = ok && known && (level >= 3 || r[k].length >= 0.5);
            }
            CHECK (ok && r.size() >= 4, "random rhythm level %d", level);
        }
    for (auto* cells : { &threePulseCells(), &fourPulseCells() })
        for (auto& c : *cells)
        {
            double total = 0;
            for (auto& e : cellEvents (c, 2.0)) { total += e.length; CHECK (e.beat >= 2.0 && e.beat < 3.0, "%s inside its beat", c.id.toRawUTF8()); }
            CHECK (std::abs (total + cellEvents (c, 0).front().beat - 1.0) < 1.0e-9, "%s fills the beat", c.id.toRawUTF8());
        }

    // taps: right but late by any amount scores 1; a missing tap and sloppy taps fail
    const auto written = randomRhythm (2, 8, rng);
    std::vector<double> exact, missing, sloppy;
    juce::Random j (4);
    for (auto& e : written)
    {
        exact.push_back (3.137 + e.beat * 0.75);   // 80 BPM
        sloppy.push_back (3.0 + (e.beat + (j.nextDouble() - 0.5) * 0.9) * 0.75);
    }
    missing = exact;
    missing.pop_back();
    CHECK (scoreTaps (written, exact, 80.0).score > 0.99, "exact taps");
    const auto m = scoreTaps (written, missing, 80.0);
    CHECK (m.missing == 1 && m.score < 1.0, "a missing tap counts");
    CHECK (scoreTaps (written, sloppy, 80.0).score < 0.75, "sloppy taps fail: %.2f", scoreTaps (written, sloppy, 80.0).score);
    CHECK (scoreTaps (written, exact, 100.0).score < 0.75, "right rhythm at the wrong tempo fails");

    // onsets: plucked notes in eighths at 120 BPM, then muted strums (noise bursts)
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        GuitarVoice v;
        v.prepare (48000.0);
        std::vector<float> block (128);
        int onsets = 0;
        auto run = [&] (double seconds, bool noise, juce::Random* r)
        {
            for (int b = 0; b < (int) (seconds * 48000 / 128); ++b)
            {
                std::fill (block.begin(), block.end(), 0.0f);
                v.render (block.data(), 128);
                for (auto& x : block) x *= 0.3f;
                if (noise && r != nullptr && b < 12)
                    for (auto& x : block) x += (r->nextFloat() - 0.5f) * 0.5f * (1.0f - (float) b / 12.0f);
                a.push (block.data(), 128);
                NoteEvent e;
                bool got = false;
                while (a.analyze (e, got)) {}
                double t;
                while (a.popOnset (t)) ++onsets;
            }
        };
        const int notes[] = { 45, 48, 50, 52, 55, 57, 55, 52 };
        for (int nn : notes) { v.start (nn, 0.9f, 48000 / 4); run (0.25, false, nullptr); }
        CHECK (onsets == 8, "8 plucked eighths give %d onsets", onsets);
        v.release();
        run (0.5, false, nullptr);
        onsets = 0;
        juce::Random r (2);
        for (int k = 0; k < 6; ++k) run (0.3, true, &r);
        CHECK (onsets == 6, "6 muted strums give %d onsets", onsets);
    }
}


static void testLevel4()
{
    const auto n = [] (const char* s) { return *parseNote (s); };
    CHECK (names (scaleNotes (n ("D3"), scaleType ("dorian"), false)) == "D E F G A B C", "D Dorian");
    CHECK (names (scaleNotes (n ("E3"), scaleType ("phrygian"), false)) == "E F G A B C D", "E Phrygian");
    CHECK (names (scaleNotes (n ("F3"), scaleType ("lydian"), false)) == "F G A B C D E", "F Lydian");
    CHECK (names (scaleNotes (n ("B3"), scaleType ("locrian"), false)) == "B C D E F G A", "B Locrian");
    // each mode has the notes of its parent major scale
    for (auto& m : majorModes())
        for (auto* key : { "C", "G", "F", "Bb", "D" })
        {
            auto tonic = n (key);
            tonic.octave = 3;
            auto root = scaleNotes (tonic, scaleType ("major"), false)[(size_t) m.degree];
            std::set<int> a, b;
            for (auto& x : scaleNotes (tonic, scaleType ("major"), false)) a.insert (x.pc());
            for (auto& x : scaleNotes (root, scaleType (m.scaleId), false)) b.insert (x.pc());
            CHECK (a == b && mod12 (root.pc() + scaleType (m.scaleId).parent) == tonic.pc(), "%s from %s", m.name.toRawUTF8(), key);
        }
    const auto c = n ("C3");
    juce::StringArray sec;
    for (int d = 1; d <= 5; ++d) { const auto x = secondaryDominant (c, d); sec.add (chordSymbol (x.root, *x.type)); }
    CHECK (sec.joinIntoString (" ") == "A7 B7 C7 D7 E7", "secondary dominants in C: %s", sec.joinIntoString (" ").toRawUTF8());
    juce::StringArray bor;
    for (auto& b : borrowedChords (c)) bor.add (chordSymbol (b.root, *b.type));
    const auto flat = juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xad"));
    CHECK (bor.joinIntoString (" ") == "E" + flat + " Fm A" + flat + " B" + flat, "borrowed chords in C: %s", bor.joinIntoString (" ").toRawUTF8());
    CHECK (tritoneSubstitute (n ("G3")).name (false, false) == "Db" && tritoneSubstitute (n ("E3")).name (false, false) == "Bb"
           && tritoneSubstitute (n ("F3")).name (false, false) == "B", "tritone substitutes");
    for (auto& sh : octaveShapes())
        for (int f = 3; f <= 9; ++f)
            CHECK (fretMidi (sh.highString, f + sh.frets) == fretMidi (sh.lowString, f) + 12, "%s shape octave", sh.name.toRawUTF8());
    for (auto& tn : dominantTensions())
        CHECK (intervalFromShort (tn.interval).semitones > 12, "%s is above the octave", tn.label.toRawUTF8());
}


static void testPlanner()
{
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("guitarcoach-test-plan.json");
    file.deleteFile();
    Progress p (file);
    p.setToday ("2026-11-16");
    CHECK (Progress::addDays ("2026-11-30", 2) == "2026-12-02" && Progress::daysBetween ("2026-11-16", "2026-12-16") == 30, "date arithmetic");

    // spaced repetition: pass -> box 0, due tomorrow; pass again next day -> box 1, 3 days; fail -> box 0, tomorrow
    p.recordExercise ("L1-staff/0", 9, 10);
    CHECK (p.box ("L1-staff/0") == 0 && p.dueDate ("L1-staff/0") == "2026-11-17" && ! p.isDue ("L1-staff/0"), "first pass");
    p.recordExercise ("L1-staff/0", 10, 10);
    CHECK (p.box ("L1-staff/0") == 0, "a second pass the same day does not move it up");
    p.setToday ("2026-11-17");
    CHECK (p.isDue ("L1-staff/0") && p.dueKeys().contains ("L1-staff/0"), "due the next day");
    p.recordExercise ("L1-staff/0", 8, 10);
    CHECK (p.box ("L1-staff/0") == 1 && p.dueDate ("L1-staff/0") == "2026-11-20", "box 1: 3 days");
    p.setToday ("2026-11-20");
    p.recordExercise ("L1-staff/0", 5, 10);
    CHECK (p.box ("L1-staff/0") == 0 && p.dueDate ("L1-staff/0") == "2026-11-21" && p.passed ("L1-staff/0"), "a slip sends it back to box 0");
    p.recordExercise ("L1-staff/1", 4, 10);
    CHECK (p.dueDate ("L1-staff/1").isEmpty(), "never passed: not reviewed");
    const auto d = p.day ("2026-11-20");
    CHECK (d.exercises == 2 && d.correct == 9 && d.questions == 20, "history of the day");
    p.addPracticeSeconds (95.0);
    CHECK (std::abs (p.day ("2026-11-20").seconds - 95.0) < 1e-6 && p.totalPracticeSeconds() >= 95.0, "practice time");
    p.recordRun ("tech");
    CHECK (p.day ("2026-11-20").techRuns == 1, "technique run counted");

    // the plan
    const auto all = loadLessons();
    std::vector<Lesson> theory, blues;
    for (auto& l : all) (l.track == "blues" ? blues : theory).push_back (l);
    const auto licks = loadLicks();
    const PlanContext ctx { theory, blues, licks };

    Progress fresh (juce::File{});
    fresh.setToday ("2026-11-16");
    const auto plan = makePlan (ctx, fresh, 45);
    juce::StringArray kinds;
    for (auto& item : plan) kinds.add (juce::String ((int) item.kind));
    CHECK (plan.size() >= 5 && plan.front().kind == PlanItem::Kind::warmup, "45-minute plan: %s", kinds.joinIntoString (",").toRawUTF8());
    bool hasNew = false, hasBlues = false, hasLick = false;
    for (auto& item : plan)
    {
        hasNew = hasNew || (item.kind == PlanItem::Kind::lesson && item.lessonId == "L1-staff" && item.exercise == 0);
        hasBlues = hasBlues || (item.kind == PlanItem::Kind::blues && item.lessonId == "B1-form");
        hasLick = hasLick || (item.kind == PlanItem::Kind::improv && item.lickId == licks.front().id);
        CHECK (! isDone (item, fresh) && item.title.isNotEmpty() && item.minutes > 0, "%s: open and complete", item.title.toRawUTF8());
        const auto back = PlanItem::fromVar (item.toVar());
        CHECK (back.title == item.title && back.kind == item.kind && back.exercise == item.exercise && back.lickId == item.lickId, "plan item round trip");
    }
    CHECK (hasNew && hasBlues && hasLick, "new exercise, blues lesson and lick in the plan");
    int total30 = 0, total60 = 0;
    for (auto& item : makePlan (ctx, fresh, 30)) total30 += item.minutes;
    for (auto& item : makePlan (ctx, fresh, 60)) total60 += item.minutes;
    CHECK (total30 >= 20 && total30 <= 35 && total60 >= 45 && total60 <= 70, "lengths: %d and %d minutes", total30, total60);

    // reviews show up when due, and the plan is kept for the day
    p.setToday ("2026-11-21");
    const auto withReview = todaysPlan (ctx, p, 45);
    bool review = false;
    for (auto& item : withReview) review = review || (item.kind == PlanItem::Kind::review && item.lessonId == "L1-staff" && item.exercise == 0);
    CHECK (review, "a due exercise is reviewed");
    p.recordExercise ("L1-staff/0", 10, 10);
    const auto again = todaysPlan (ctx, p, 45);
    CHECK (again.size() == withReview.size(), "the same plan all day");
    for (auto& item : again)
        if (item.kind == PlanItem::Kind::review && item.lessonId == "L1-staff")
            CHECK (isDone (item, p), "the review is done once practised");
    file.deleteFile();
}

static void testMonitor()
{
    // the clean-amp tone: about the same level as dry for a normal guitar signal, bounded for a loud one
    for (float amp : { 0.1f, 0.25f, 1.0f })
    {
        MonitorTone t;
        t.prepare (48000.0);
        double inSq = 0, outSq = 0, peak = 0;
        bool finite = true;
        for (int i = 0; i < 48000; ++i)
        {
            const float x = amp * (float) std::sin (2 * 3.14159265 * 220.0 * i / 48000.0);
            const float y = t.process (x, true);
            finite = finite && std::isfinite (y);
            if (i > 4800) { inSq += x * x; outSq += y * y; peak = std::max (peak, (double) std::abs (y)); }
        }
        const double gainDb = 10.0 * std::log10 (outSq / inSq);
        CHECK (finite && peak < 1.2 && (amp > 0.5 || std::abs (gainDb) < 4.0), "tone at %.2f: %.1f dB, peak %.2f", amp, gainDb, peak);
    }
    MonitorTone d;
    d.prepare (48000.0);
    CHECK (d.process (0.3f, false) == 0.3f, "dry is untouched");
}


// ---------------------------------------------------------------- reading

// strums a chord (lowest string first, 12 ms apart) through the guitar voice, at the analyzer's own rate
static std::vector<float> strum (const std::vector<int>& midis, double sr, double seconds, double gap = 0.012)
{
    std::vector<float> out ((size_t) (seconds * sr), 0.0f);
    for (size_t k = 0; k < midis.size(); ++k)
    {
        GuitarVoice v;
        v.prepare (sr);
        v.start (midis[k], 0.8f, (int) (seconds * sr));
        const int offset = (int) (k * gap * sr);
        std::vector<float> buf (out.size() - (size_t) offset, 0.0f);
        v.render (buf.data(), (int) buf.size());
        for (size_t i = 0; i < buf.size(); ++i) out[(size_t) offset + i] += 0.25f * buf[i];
    }
    return out;
}

static std::vector<int> pcsOf (const std::vector<int>& midis)
{
    std::vector<int> v;
    for (int m : midis) if (std::find (v.begin(), v.end(), m % 12) == v.end()) v.push_back (m % 12);
    return v;
}

static void testChroma()
{
    struct C { const char* name; std::vector<int> midis; };
    const std::vector<C> chords {
        { "C",  { 48, 52, 55, 60, 64 } },          // x32010
        { "G",  { 43, 47, 50, 55, 59, 67 } },      // 320003
        { "D",  { 50, 57, 62, 66 } },              // xx0232
        { "Am", { 45, 52, 57, 60, 64 } },          // x02210
        { "Em", { 40, 47, 52, 55, 59, 64 } },      // 022000
        { "E",  { 40, 47, 52, 56, 59, 64 } },      // 022100
        { "F",  { 53, 57, 60, 65 } },              // xx3211
        { "C-E 3rd", { 60, 64 } },
        { "E5 power", { 40, 47, 52 } },
        { "Cmaj7 shell", { 48, 59, 64 } },         // x3x45x: C B E
        { "G7 drop2", { 53, 59, 62, 67 } },        // F B D G
        { "Dm7 drop2", { 53, 57, 60, 62 } },
    };
    const double sr = 24000.0;
    int right = 0;
    for (auto& c : chords)
    {
        const auto x = strum (c.midis, sr, 0.4);
        const int at = (int) (0.19 * sr);
        const auto prof = chroma::compute (x.data() + at, 4096, sr);
        const auto m = chroma::match (prof, pcsOf (c.midis));
        CHECK (m.ok, "chord %s heard as itself (in %.2f, weakest %.2f, missing %d, extra %d)", c.name, m.inChord, m.weakest, m.missingPc, m.extraPc);
        right += m.ok ? 1 : 0;
    }
    // and not as a neighbouring chord
    struct W { const char* played; std::vector<int> midis; const char* expected; std::vector<int> want; };
    const std::vector<W> wrong {
        { "C for Am", { 48, 52, 55, 60, 64 }, "Am", { 9, 0, 4 } },
        { "Am for C", { 45, 52, 57, 60, 64 }, "C", { 0, 4, 7 } },
        { "Em for G", { 40, 47, 52, 55, 59, 64 }, "G", { 7, 11, 2 } },
        { "G for Em", { 43, 47, 50, 55, 59, 67 }, "Em", { 4, 7, 11 } },
        { "E for Em", { 40, 47, 52, 56, 59, 64 }, "Em", { 4, 7, 11 } },
        { "D for Dm", { 50, 57, 62, 66 }, "Dm", { 2, 5, 9 } },
        { "single C for C-E", { 60 }, "C-E", { 0, 4 } },
        { "C-F for C-E", { 60, 65 }, "C-E", { 0, 4 } },
    };
    for (auto& w : wrong)
    {
        const auto x = strum (w.midis, sr, 0.4);
        const auto prof = chroma::compute (x.data() + (int) (0.19 * sr), 4096, sr);
        const auto m = chroma::match (prof, w.want);
        CHECK (! m.ok, "%s is not accepted (in %.2f, weakest %.2f)", w.played, m.inChord, m.weakest);
    }

    // through the analyzer: a strum gives one chord event, timed at the strum
    {
        InputAnalyzer a;
        a.prepare (48000.0);
        a.chordsEnabled.store (true);
        std::vector<float> silence (48000 / 2, 0.0f);
        const auto chord = strum ({ 48, 52, 55, 60, 64 }, 48000.0, 0.6);
        std::vector<float> all (silence);
        all.insert (all.end(), chord.begin(), chord.end());
        all.insert (all.end(), silence.begin(), silence.end());
        int events = 0;
        ChordEvent last;
        for (size_t i = 0; i + 128 <= all.size(); i += 128)
        {
            a.push (all.data() + i, 128);
            NoteEvent e;
            bool got = false;
            while (a.analyze (e, got)) {}
            ChordEvent c;
            while (a.popChord (c)) { ++events; last = c; }
        }
        CHECK (events == 1, "one strum, %d chord events", events);
        CHECK (std::abs (last.time - 0.5) < 0.04, "chord event at the strum: %.3f s", last.time);
        CHECK (chroma::match (last.profile, { 0, 4, 7 }).ok, "the strum is a C chord");
    }
}

static void testPickedNotes()
{
    // a picked note is marked picked, with its attack time close to the pluck
    InputAnalyzer a;
    a.prepare (48000.0);
    GuitarVoice v;
    v.prepare (48000.0);
    std::vector<float> block (128);
    std::vector<NoteEvent> got;
    double t = 0.0;
    auto run = [&] (double seconds, float gain)
    {
        for (int b = 0; b < (int) (seconds * 48000.0 / 128.0); ++b)
        {
            std::fill (block.begin(), block.end(), 0.0f);
            v.render (block.data(), 128);
            for (auto& x : block) x *= gain;
            a.push (block.data(), 128);
            NoteEvent e;
            bool g = false;
            while (a.analyze (e, g)) if (g) got.push_back (e);
            t += 128.0 / 48000.0;
        }
    };
    run (0.3, 0.3f);
    const double pluckAt = t;
    v.start (57, 0.9f, 48000);
    run (0.6, 0.3f);
    CHECK (got.size() == 1 && got[0].picked, "picked note reported as picked (%d events)", (int) got.size());
    if (! got.empty())
    {
        CHECK (std::abs (got[0].attackTime - pluckAt) < 0.03, "attack time %.3f, pluck at %.3f", got[0].attackTime, pluckAt);
        CHECK (got[0].time > got[0].attackTime, "the note is reported after its attack");
        CHECK (got[0].level > 0.0f, "level reported");
    }
    // the floor from calibration: quieter notes do not count
    a.minNoteLevel.store (1.0f);
    v.start (60, 0.9f, 48000);
    const size_t before = got.size();
    run (0.6, 0.3f);
    CHECK (got.size() == before, "notes under the calibrated floor are ignored");
}

static void testReadingLibrary()
{
    juce::StringArray errors;
    const auto lib = reading::parseLibrary (juce::String::fromUTF8 (BinaryData::reading_json, BinaryData::reading_jsonSize), &errors);
    CHECK (errors.isEmpty(), "reading.json parses: %s", errors.joinIntoString ("; ").toRawUTF8());
    CHECK (lib.levels.size() >= 30, "%d levels", (int) lib.levels.size());
    CHECK (lib.pieces.size() >= 18, "%d songs and solos", (int) lib.pieces.size());
    juce::StringArray ids;
    for (auto& l : lib.levels)
    {
        CHECK (! ids.contains (l.id), "level id %s once", l.id.toRawUTF8());
        ids.add (l.id);
        CHECK (l.lowMidi >= 40 && l.highMidi <= 88 && l.lowMidi < l.highMidi, "%s range %d-%d", l.id.toRawUTF8(), l.lowMidi, l.highMidi);
        CHECK (l.startBpm < l.targetBpm, "%s tempo goal above the start", l.id.toRawUTF8());
        CHECK (l.focus.isNotEmpty() && l.tip.isNotEmpty() && l.position.isNotEmpty(), "%s has its texts", l.id.toRawUTF8());
        for (auto& s : l.songs)
            CHECK (lib.piece (s) != nullptr, "%s lists song %s, which exists", l.id.toRawUTF8(), s.toRawUTF8());
    }
    for (auto& p : lib.pieces)
    {
        CHECK (lib.level (p.levelId) != nullptr && lib.level (p.levelId)->songs.contains (p.id), "%s belongs to its level", p.id.toRawUTF8());
        CHECK (p.notesToPlay() >= 8, "%s has notes", p.id.toRawUTF8());
        for (auto& e : p.events)
            for (auto& n : e.notes)
                CHECK (! theory::positionsOf (n.midi(), 22).empty(), "%s: %s playable", p.id.toRawUTF8(), n.name (true).toRawUTF8());
        // key signatures fit the notes: diatonic notes need no accidental most of the time
        int outside = 0, total = 0;
        const auto tonic = theory::keyTonic (p.keyFifths, false);
        const auto scale = theory::scaleNotes (tonic, theory::scaleType ("major"), false);
        for (auto& e : p.events)
            for (auto& n : e.notes)
            {
                bool in = false;
                for (auto& s : scale) in = in || (s.letter == n.letter && s.acc == n.acc);
                outside += in ? 0 : 1;
                ++total;
            }
        CHECK (outside * 4 <= total, "%s: %d of %d notes outside the key signature", p.id.toRawUTF8(), outside, total);
    }
    // the first level is only E, F and G on the 1st string
    {
        juce::Random r (1);
        const auto p = reading::generate (lib.levels[0], r);
        bool ok = true;
        for (auto& e : p.events) for (auto& n : e.notes) ok = ok && (n.midi() == 64 || n.midi() == 65 || n.midi() == 67);
        CHECK (ok, "level 1 reads E, F and G only");
    }
}

static void testReadingGenerator()
{
    const auto lib = reading::loadLibrary();
    int pieces = 0;
    for (auto& l : lib.levels)
        for (int seed = 1; seed <= 40; ++seed)
        {
            juce::Random r (seed * 7919 + l.number);
            const auto p = reading::generate (l, r);
            ++pieces;
            const juce::String where = l.id + " seed " + juce::String (seed);
            CHECK (std::abs (p.totalBeats() - l.bars * l.beatsPerBar) < 1.0e-6, "%s: %.2f beats", where.toRawUTF8(), p.totalBeats());
            double beat = 0.0;
            bool contiguous = true, lengthsOk = true;
            for (auto& e : p.events)
            {
                contiguous = contiguous && std::abs (e.beat - beat) < 1.0e-6;
                lengthsOk = lengthsOk && e.length > 0.2;
                beat = e.beat + e.length;
            }
            CHECK (contiguous && lengthsOk, "%s: events follow each other", where.toRawUTF8());
            CHECK (p.notesToPlay() >= l.bars, "%s: %d notes", where.toRawUTF8(), p.notesToPlay());
            // nothing crosses a bar line
            for (auto& e : p.events)
            {
                const double inBar = std::fmod (e.beat, (double) l.beatsPerBar);
                CHECK (inBar + e.length <= l.beatsPerBar + 1.0e-6, "%s: a note at %.2f crosses the bar", where.toRawUTF8(), e.beat);
            }
            for (auto& e : p.events)
                for (auto& n : e.notes)
                {
                    CHECK (! theory::positionsOf (n.midi(), 22).empty(), "%s: %s off the neck", where.toRawUTF8(), n.name (true).toRawUTF8());
                    if (l.chords.isEmpty() || l.chords == "dyads")
                        CHECK (n.midi() >= l.lowMidi && n.midi() <= l.highMidi, "%s: %s outside the level's range", where.toRawUTF8(), n.name (true).toRawUTF8());
                }
            if (l.chords.isNotEmpty())
            {
                int together = 0;
                for (auto& e : p.events) together += e.together() ? 1 : 0;
                CHECK (together >= (l.chords == "melodyChords" ? l.bars - 1 : l.bars), "%s: %d chords", where.toRawUTF8(), together);
                // a chord's notes can be fingered: one per string, a reachable stretch
                for (auto& e : p.events)
                    if (e.together() && l.chords != "dyads")
                        CHECK (e.notes.size() <= 6, "%s: chord of %d notes", where.toRawUTF8(), (int) e.notes.size());
            }
            else
            {
                // melodies end on the key note
                const reading::Event* lastNote = nullptr;
                for (auto& e : p.events) if (! e.rest()) lastNote = &e;
                const auto tonic = theory::keyTonic (p.keyFifths, l.minor);
                const int endPc = lastNote != nullptr ? lastNote->notes[0].pc() : -1;
                const int third = (tonic.pc() + (l.minor ? 3 : 4)) % 12, fifth = (tonic.pc() + 7) % 12;
                const bool tonicInRange = [&] { for (int m = l.lowMidi; m <= l.highMidi; ++m) if (m % 12 == tonic.pc()) return true; return false; }();
                CHECK (endPc == tonic.pc() || (! tonicInRange && (endPc == third || endPc == fifth)), "%s: ends on %d, key %s", where.toRawUTF8(), endPc, tonic.name().toRawUTF8());
                if (l.chromatic <= 0.0 && l.scale == "major" && ! l.minor)
                {
                    const auto scale = theory::scaleNotes (theory::keyTonic (p.keyFifths, false), theory::scaleType ("major"), false);
                    for (auto& e : p.events)
                        for (auto& n : e.notes)
                        {
                            bool in = false;
                            for (auto& s : scale) in = in || (s.letter == n.letter && s.acc == n.acc);
                            CHECK (in, "%s: %s not in the key", where.toRawUTF8(), n.name (true).toRawUTF8());
                        }
                }
            }
        }
    // two runs of the same level are different music
    {
        juce::Random a (1), b (2);
        const auto p1 = reading::generate (lib.levels[6], a), p2 = reading::generate (lib.levels[6], b);
        bool same = p1.events.size() == p2.events.size();
        for (size_t i = 0; same && i < p1.events.size(); ++i) same = p1.events[i].midis() == p2.events[i].midis() && p1.events[i].length == p2.events[i].length;
        CHECK (! same, "sight-reading is new every time");
    }
    std::printf ("  %d pieces generated\n", pieces);
}

static NoteEvent playedNote (int midi, double t, bool picked = true)
{
    NoteEvent e;
    e.midi = midi;
    e.attackTime = t;
    e.time = t + 0.06;
    e.picked = picked;
    e.level = 0.1f;
    return e;
}

static void testReadingJudge()
{
    const auto lib = reading::loadLibrary();
    const auto* song = lib.piece ("mary-lamb");
    CHECK (song != nullptr, "song found");
    if (song == nullptr) return;
    reading::Judge::Settings s;
    s.bpm = 60.0;

    // played perfectly in time
    {
        reading::Judge j;
        j.start (*song, s, 10.0);
        for (auto& e : song->events)
            if (! e.rest()) j.notePlayed (playedNote (e.notes[0].midi(), j.timeOfBeat (e.beat) + 0.01));
        j.update (10.0 + song->totalBeats() + 2.0);
        CHECK (j.finished() && j.accuracy() == 1.0 && j.timing() > 0.99 && j.stars() == 3 && j.passed(), "perfect play: %.2f %.2f %d stars", j.accuracy(), j.timing(), j.stars());
        CHECK (j.bestStreak == j.total && j.misses == 0 && j.wrongNotes == 0, "streak %d of %d", j.bestStreak, j.total);
    }
    // a little late every time: good, not perfect, still passing
    {
        reading::Judge j;
        j.start (*song, s, 10.0);
        for (auto& e : song->events)
            if (! e.rest()) j.notePlayed (playedNote (e.notes[0].midi(), j.timeOfBeat (e.beat) + 0.1));
        j.update (100.0);
        CHECK (j.accuracy() == 1.0 && j.timing() < 0.9 && j.timing() > 0.6 && j.passed(), "late play: timing %.2f", j.timing());
    }
    // the setup's delay is taken off: 120 ms late with 120 ms latency is perfect
    {
        reading::Judge j;
        auto s2 = s;
        s2.latency = 0.12;
        j.start (*song, s2, 10.0);
        for (auto& e : song->events)
            if (! e.rest()) j.notePlayed (playedNote (e.notes[0].midi(), j.timeOfBeat (e.beat) + 0.12));
        j.update (100.0);
        CHECK (j.timing() > 0.99, "latency compensated: timing %.2f", j.timing());
    }
    // nothing played: all missed, no stars
    {
        reading::Judge j;
        j.start (*song, s, 10.0);
        j.update (100.0);
        CHECK (j.finished() && j.misses == j.total && j.stars() == 0 && ! j.passed(), "nothing played: %d misses", j.misses);
    }
    // wrong notes: counted, feedback says what the note is, the right note in the window still counts
    {
        reading::Judge j;
        j.start (*song, s, 10.0);
        const auto& first = song->events[0];
        j.notePlayed (playedNote (first.notes[0].midi() + 1, j.timeOfBeat (0) - 0.02));
        CHECK (j.wrongNotes == 1 && j.feedback.contains ("the note is"), "wrong note: %s", j.feedback.toRawUTF8());
        j.notePlayed (playedNote (first.notes[0].midi(), j.timeOfBeat (0) + 0.05));
        CHECK (j.hits == 1 && j.streak == 1, "corrected inside the window counts");
        // a note far from any written note is an extra
        j.notePlayed (playedNote (70, j.timeOfBeat (0.5)));
        CHECK (j.extras == 1 && j.streak == 0, "extra note: %d", j.extras);
    }
    // unpicked notes (a string ringing on, a finger lifted) are ignored when only picked notes count
    {
        reading::Judge j;
        j.start (*song, s, 10.0);
        j.notePlayed (playedNote (song->events[0].notes[0].midi() + 2, j.timeOfBeat (0), false));
        CHECK (j.wrongNotes == 0 && j.extras == 0, "unpicked note ignored");
        auto s3 = s;
        s3.pickedOnly = false;
        j.start (*song, s3, 10.0);
        j.notePlayed (playedNote (song->events[0].notes[0].midi(), j.timeOfBeat (0), false));
        CHECK (j.hits == 1, "unpicked note counts when the option is off");
    }
    // wait mode: the staff waits; a wrong note first makes it "ok", not perfect
    {
        reading::Judge j;
        auto w = s;
        w.waitMode = true;
        j.start (*song, w, 0.0);
        int i = 0;
        for (auto& e : song->events)
        {
            if (e.rest()) continue;
            CHECK (j.cursor() >= 0 && song->events[(size_t) j.cursor()].beat == e.beat, "wait mode waits on note %d", i);
            if (i == 2) j.notePlayed (playedNote (e.notes[0].midi() + 2, 1000.0 + i));
            j.notePlayed (playedNote (e.notes[0].midi(), 1000.0 + i));
            ++i;
        }
        CHECK (j.finished() && j.hits == j.total && j.wrongNotes == 1, "wait mode done");
        CHECK (std::abs (j.accuracy() - (double) (j.total - 1) / j.total) < 1e-9 && j.stars() >= 2, "wait mode accuracy %.2f", j.accuracy());
    }
    // swing: the eighth after the beat is played two thirds of the way through
    {
        const auto* solo = lib.piece ("solo-shuffle-a");
        CHECK (solo != nullptr && solo->swing, "swing solo");
        if (solo != nullptr)
        {
            reading::Judge j;
            j.start (*solo, s, 0.0);
            CHECK (std::abs (j.timeOfBeat (0.5) - 2.0 / 3.0) < 1e-9 && std::abs (j.timeOfBeat (1.0) - 1.0) < 1e-9, "swung offbeat");
            for (auto& e : solo->events)
                if (! e.rest()) j.notePlayed (playedNote (e.notes[0].midi(), j.timeOfBeat (e.beat)));
            j.update (100.0);
            CHECK (j.stars() == 3, "swing played right: %d stars", j.stars());
        }
    }
    // sixteenths at a fast tempo: windows shrink so neighbouring notes are not confused
    {
        const auto* solo = lib.piece ("solo-sixteenths-em");
        if (solo != nullptr)
        {
            reading::Judge j;
            auto f = s;
            f.bpm = 120.0;
            j.start (*solo, f, 0.0);
            for (auto& e : solo->events)
                if (! e.rest()) j.notePlayed (playedNote (e.notes[0].midi(), j.timeOfBeat (e.beat) + 0.02));
            j.update (100.0);
            CHECK (j.accuracy() == 1.0 && j.wrongNotes == 0, "fast sixteenths: %.2f, %d wrong", j.accuracy(), j.wrongNotes);
        }
    }
    // chords are judged from the strum's sound, single notes heard while strumming are not mistakes
    {
        const auto* song2 = lib.piece ("chords-pop");
        CHECK (song2 != nullptr && song2->hasChords(), "chord piece");
        if (song2 != nullptr)
        {
            reading::Judge j;
            j.start (*song2, s, 0.0);
            for (auto& e : song2->events)
            {
                ChordEvent c;
                c.time = j.timeOfBeat (e.beat);
                for (int pc : e.pcs()) c.profile[(size_t) pc] = 1.0f / (float) e.pcs().size();
                j.notePlayed (playedNote (e.notes[0].midi(), c.time + 0.01));
                j.chordPlayed (c);
            }
            j.update (100.0);
            CHECK (j.accuracy() == 1.0 && j.extras == 0 && j.wrongNotes == 0, "chords: %.2f, %d extra, %d wrong", j.accuracy(), j.extras, j.wrongNotes);
        }
    }
    // the tempo ladder
    {
        const auto& l = lib.levels[0];
        CHECK (reading::suggestedBpm (l, 0.0) == l.startBpm && reading::suggestedBpm (l, l.startBpm) == l.startBpm + 6.0
               && reading::suggestedBpm (l, l.targetBpm) == l.targetBpm, "tempo ladder");
    }
}


// From sound to score: a piece played by the synth guitar, heard by the analyzer, judged in time.
static void playThroughAnalyzer (const reading::Piece& piece, double bpm, double& accuracy, double& timing, int& wrong, int& extras)
{
    const double sr = 48000.0, spb = 60.0 / bpm, zero = 0.5;
    reading::Judge j;
    reading::Judge::Settings s;
    s.bpm = bpm;
    j.start (piece, s, zero);
    const double end = j.timeOfBeat (piece.totalBeats()) + 1.0;
    std::vector<float> audio ((size_t) (end * sr), 0.0f);
    for (auto& e : piece.events)
    {
        if (e.rest()) continue;
        const int start = (int) (j.timeOfBeat (e.beat) * sr);
        const int len = (int) (e.length * spb * sr * 0.95);
        int k = 0;
        for (int m : e.midis())
        {
            GuitarVoice v;
            v.prepare (sr);
            v.start (m, 0.85f, len);
            const int at = start + (int) (k++ * 0.012 * sr);   // a strum, low to high
            std::vector<float> buf ((size_t) len, 0.0f);
            v.render (buf.data(), len);
            // stopped at the end of its length, as a player would
            for (int i = 0; i < len && at + i < (int) audio.size(); ++i)
                audio[(size_t) (at + i)] += 0.3f * buf[(size_t) i] * (i > len - 400 ? (float) (len - i) / 400.0f : 1.0f);
        }
    }
    InputAnalyzer a;
    a.prepare (sr);
    a.chordsEnabled.store (piece.hasChords());
    for (size_t i = 0; i + 128 <= audio.size(); i += 128)
    {
        a.push (audio.data() + i, 128);
        NoteEvent e;
        bool got = false;
        while (a.analyze (e, got))
            if (got)
            {
                const int before = j.wrongNotes;
                j.notePlayed (e);
                if (j.wrongNotes > before && std::getenv ("GC_DEBUG") != nullptr)
                    std::printf ("    wrong: heard %d at %.3f (attack %.3f, picked %d): %s\n", e.midi, e.time, e.attackTime, (int) e.picked, j.feedback.toRawUTF8());
            }
        ChordEvent c;
        while (a.popChord (c)) j.chordPlayed (c);
        j.update ((double) (i + 128) / sr);
    }
    j.update (end + 5.0);
    accuracy = j.accuracy();
    timing = j.timing();
    wrong = j.wrongNotes;
    extras = j.extras;
}

static void testReadingEndToEnd()
{
    const auto lib = reading::loadLibrary();
    for (auto id : { "mary-lamb", "jingle-bells", "minuet-g", "greensleeves", "solo-shuffle-a", "chords-pop" })
    {
        const auto* p = lib.piece (id);
        if (p == nullptr) { CHECK (false, "piece %s", id); continue; }
        double acc = 0, tim = 0;
        int wrong = 0, extras = 0;
        playThroughAnalyzer (*p, p->hasChords() ? 60.0 : 72.0, acc, tim, wrong, extras);
        CHECK (acc >= 0.95 && tim >= 0.75, "%s from audio: %.0f%% notes, timing %.0f%%, %d wrong, %d extra", id, acc * 100, tim * 100, wrong, extras);
        std::printf ("  %s: %.0f%% notes, timing %.0f%%, %d wrong, %d extra\n", id, acc * 100, tim * 100, wrong, extras);
    }
    // generated music too, a few levels, from audio
    for (int li : { 0, 6, 9, 15, 18, 20, 21, 22, 27 })
    {
        juce::Random r (li * 31 + 5);
        const auto p = reading::generate (lib.levels[(size_t) li], r);
        double acc = 0, tim = 0;
        int wrong = 0, extras = 0;
        playThroughAnalyzer (p, lib.levels[(size_t) li].startBpm + 10.0, acc, tim, wrong, extras);
        CHECK (acc >= 0.9 && tim >= 0.7, "%s from audio: %.0f%% notes, timing %.0f%%, %d wrong, %d extra", lib.levels[(size_t) li].id.toRawUTF8(), acc * 100, tim * 100, wrong, extras);
        std::printf ("  %s: %.0f%% notes, timing %.0f%%, %d wrong, %d extra\n", lib.levels[(size_t) li].id.toRawUTF8(), acc * 100, tim * 100, wrong, extras);
    }
}

static void testProgressSafety()
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("guitarcoach-safety");
    dir.deleteRecursively();
    dir.createDirectory();
    auto file = dir.getChildFile ("progress.json");

    // a daily backup is made when an existing file is opened
    {
        Progress p (file);
        p.recordExercise ("L1-staff/0", 9, 10);
    }
    {
        Progress p (file);
        CHECK (p.passed ("L1-staff/0"), "kept after reopening");
    }
    auto backups = dir.getChildFile ("backups").findChildFiles (juce::File::findFiles, false, "progress-*.json");
    CHECK (backups.size() == 1 && backups[0].loadFileAsString().contains ("L1-staff/0"), "one daily backup with the scores (%d)", backups.size());

    // an unreadable file is copied aside before anything is written over it
    file.replaceWithText ("{ this is not json");
    {
        Progress p (file);
        p.recordExercise ("L2-neck/0", 8, 10);
    }
    auto aside = dir.findChildFiles (juce::File::findFiles, false, "progress-unreadable-*.json");
    CHECK (aside.size() == 1 && aside[0].loadFileAsString() == "{ this is not json", "unreadable file kept aside (%d)", aside.size());

    // practice time not yet written is saved when the app closes
    file.deleteFile();
    {
        Progress p (file);
        p.addPracticeSeconds (12.0);
    }
    {
        Progress p (file);
        CHECK (std::abs (p.day (p.today()).seconds - 12.0) < 1e-6, "short practice saved on close: %.1f s", p.day (p.today()).seconds);
    }

    // today's plan saved by the previous version (one plan, no byMinutes) is still today's plan
    file.replaceWithText (R"({"plan":{"date":")" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d")
                          + R"(","items":{"minutes":45,"items":[{"kind":1,"title":"New: The staff and the treble clef","detail":"x","minutes":10,"lesson":"L1-staff","exercise":0,"drill":0,"scale":"","root":7,"lick":""}]}}})");
    {
        Progress p (file);
        const auto lessons = loadLessons();
        std::vector<Lesson> theoryL, bluesL;
        for (auto& l : lessons) (l.track == "blues" ? bluesL : theoryL).push_back (l);
        const auto licks = loadLicks();
        const PlanContext ctx { theoryL, bluesL, licks };
        auto plan = todaysPlan (ctx, p, 45);
        CHECK (plan.size() == 1 && plan[0].title == "New: The staff and the treble clef", "old saved plan kept (%d items)", (int) plan.size());
        auto plan30 = todaysPlan (ctx, p, 30);
        auto again = todaysPlan (ctx, p, 45);
        CHECK (again.size() == 1 && again[0].title == plan[0].title, "45 -> 30 -> 45 brings the same plan back");
        CHECK (! plan30.empty(), "a 30 minute plan");
    }
    dir.deleteRecursively();
}

static void testProgress()
{
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("guitarcoach-test-progress.json");
    file.deleteFile();
    {
        Progress p (file);
        CHECK (p.bestScore ("L1/0") < 0, "new");
        p.recordExercise ("L1/0", 6, 10);
        p.recordExercise ("L1/0", 9, 10);
        p.recordExercise ("L1/0", 7, 10);
        p.recordDrill ("noteFinder", 4.0);
        p.recordDrill ("noteFinder", 5.0);
        p.recordTempo ("tech/1/2", 80.0);
        p.recordTempo ("tech/1/2", 75.0);
    }
    Progress p (file);
    CHECK (std::abs (p.bestScore ("L1/0") - 0.9) < 1e-9, "best kept: %f", p.bestScore ("L1/0"));
    CHECK (p.attempts ("L1/0") == 3, "attempts");
    CHECK (p.passed ("L1/0"), "passed");
    CHECK (std::abs (p.bestDrill ("noteFinder") - 4.0) < 1e-9, "drill best");
    CHECK (std::abs (p.bestTempo ("tech/1/2") - 80.0) < 1e-9 && p.bestTempo ("other") == 0.0, "tempo best");
    CHECK (p.streakDays() == 1, "streak today");
    file.deleteFile();
}

int main()
{
    std::printf ("theory\n");    testTheory();
    std::printf ("scales\n");    testScalesAndChords();
    std::printf ("fingerings\n"); testFingerings();
    std::printf ("runs\n");      testRunScore();
    std::printf ("backing\n");   testBackingTrack();
    std::printf ("licks\n");     testLicks();
    std::printf ("harmony\n");   testHarmony();
    std::printf ("rhythm\n");    testRhythm();
    std::printf ("level 4\n");   testLevel4();
    std::printf ("planner\n");   testPlanner();
    std::printf ("monitor\n");   testMonitor();
    std::printf ("lessons\n");   testLessons();
    std::printf ("pitch\n");     testPitch();
    std::printf ("progress\n");  testProgress();
    std::printf ("safety\n");    testProgressSafety();
    std::printf ("chroma\n");    testChroma();
    std::printf ("picked\n");    testPickedNotes();
    std::printf ("reading\n");   testReadingLibrary();
    std::printf ("generator\n"); testReadingGenerator();
    std::printf ("judge\n");     testReadingJudge();
    std::printf ("from audio\n"); testReadingEndToEnd();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
