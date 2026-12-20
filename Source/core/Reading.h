#pragma once
#include "Theory.h"
#include "InputAnalyzer.h"
#include <juce_core/juce_core.h>

// Reading: a graded path from three notes on the 1st string to chords and fast solos, played from a scrolling
// staff. Music is written for guitar (an octave above where it sounds); everything here holds sounding pitches,
// like the rest of the app, and the staff draws them an octave up.
namespace reading
{
    struct Event
    {
        double beat = 0.0, length = 1.0;     // in quarter notes from the start (the pickup counts)
        std::vector<theory::Note> notes;     // sounding; empty = rest; two or more = played together
        juce::String symbol;                 // chord symbol, shown only as a hint
        bool rest() const { return notes.empty(); }
        bool together() const { return notes.size() > 1; }
        std::vector<int> midis() const;
        std::vector<int> pcs() const;
    };

    struct Piece
    {
        juce::String id, title, kind;        // kind: "sight" (new every time), "song", "solo", "chords", "calibrate"
        juce::String credit, levelId;
        int keyFifths = 0;
        bool minor = false;
        int beatsPerBar = 4;
        double pickup = 0.0;                 // beats before the first full bar
        bool swing = false;                  // eighths played long-short
        double bpm = 60.0;                   // a sensible tempo to start
        std::vector<Event> events;
        double totalBeats() const;
        int notesToPlay() const;             // events that are not rests
        bool hasChords() const;
    };

    struct Level
    {
        int number = 0;
        juce::String id, stage, title, focus, tip, position;
        int fret = 0;                        // the position: index finger at this fret (0 = open position)
        int lowMidi = 52, highMidi = 67;     // sounding range of the notes
        std::vector<int> keys { 0 };         // key signatures (fifths) the exercises use
        bool minor = false;
        juce::String scale = "major";        // the notes used: major (of the key), minorPentatonic, blues, ...
        juce::StringArray cells;             // rhythm cells: w h. h q rq ee q.e eqe ssss ess sse e.s ttt ree rh
        double chromatic = 0.0;              // share of notes that are chromatic approach notes
        juce::String chords;                 // "", dyads, power, open, triads, shells, drop2, melodyChords
        int beatsPerBar = 4;
        int bars = 8;
        bool swing = false;
        double startBpm = 50.0, targetBpm = 80.0;
        juce::StringArray songs;             // ids of songs and solos at this level
        juce::String key() const { return "read/" + id; }
    };

    struct Library
    {
        std::vector<Level> levels;
        std::vector<Piece> pieces;           // songs and solos
        const Piece* piece (const juce::String& id) const;
        const Level* level (const juce::String& id) const;
    };

    Library loadLibrary();                                   // Content/reading.json
    Library parseLibrary (const juce::String& json, juce::StringArray* errors = nullptr);

    // "E5q D5q [C4 E4 G4]h rq | F#5e. G5s" in written pitch: w h q e s (whole .. sixteenth), t = triplet eighth,
    // a dot adds half. "|" is a bar line and is checked. Notes become sounding (an octave lower).
    bool parseMusic (const juce::String& text, int beatsPerBar, double pickup, std::vector<Event>& out, juce::String& error);

    // New music for a level, never the same twice.
    Piece generate (const Level&, juce::Random&);
    // Eight beats of "play any note with the click", for measuring the delay of your setup.
    Piece calibrationPiece();

    // Shapes for chords on the neck: strings 6..1, -1 = not played.
    struct Shape { std::array<int, 7> fret { -1, -1, -1, -1, -1, -1, -1 }; std::vector<int> midis() const; int lowestFret() const; int highestFret() const; };
    // every way to play these pitch classes on these strings (one note per string), within a stretch of maxSpan frets
    std::vector<Shape> findShapes (const std::vector<int>& pcs, const std::vector<int>& strings, int fretLo, int fretHi, int maxSpan, int bassPc = -1);

    // the note spelled the way the key writes it (F♯ in G, G♭ only in flat keys), at its octave
    theory::Note spell (int midi, int keyFifths);
    // a fingering hint: string and fret, near the level's position
    theory::FretPos fingering (int midi, int positionFret);

    // ---------------------------------------------------------------- playing it

    // Grades a performance: in time with a moving staff (play along), or note by note (wait mode).
    class Judge
    {
    public:
        enum class Grade { pending, perfect, good, ok, missed };
        struct Mark { Grade grade = Grade::pending; int wrong = 0; double error = 0.0; int playedMidi = -1; };
        struct Settings
        {
            bool waitMode = false;
            double bpm = 60.0;
            double latency = 0.0;            // seconds: measured delay of the setup, taken off attack times
            bool pickedOnly = true;          // notes without a pick attack do not count (leftovers, ringing strings)
        };

        void start (const Piece&, const Settings&, double beatZeroTime);
        double timeOfBeat (double beat) const;   // clock time, with swing
        double beatAt (double time) const;       // inverse of timeOfBeat (ignoring swing)

        void notePlayed (const NoteEvent&);
        void chordPlayed (const ChordEvent&);
        void update (double now);                // misses notes whose time has passed

        bool finished() const { return done; }
        int cursor() const;                      // the next note to play (wait mode: the one the staff waits on)
        const std::vector<Mark>& marks() const { return markList; }
        const Piece& piece() const { return p; }
        const Settings& settings() const { return set; }

        int score = 0, streak = 0, bestStreak = 0, hits = 0, misses = 0, wrongNotes = 0, extras = 0, total = 0;
        double accuracy() const;                 // notes right (wait mode: right first time)
        double timing() const;                   // 1 = every hit perfect
        int stars() const;                       // 0..3
        bool passed() const { return done && stars() >= 2; }
        juce::String feedback;                   // the last thing worth saying ("That was F♯4; the note is G4")
        juce::uint32 feedbackSerial = 0;
        double lastErrorMs = 0.0;                // timing of the last hit, + late / - early

        // windows, in seconds: perfect, good, ok (clamped for fast passages)
        static constexpr double perfectWindow = 0.06, goodWindow = 0.12, okWindow = 0.20;

    private:
        Piece p;
        Settings set;
        double zero = 0.0, spb = 1.0;
        int lastHitMidi = -1;                    // the note just played right, and when: its ringing can be heard again
        double lastHitTime = -1.0e9;             // at the next pick, and is not a mistake
        std::vector<Mark> markList;
        std::vector<double> times, window;       // per event
        bool done = false;
        void hit (int index, double error);
        void wrong (int index, int playedMidi, const juce::String& what);
        bool accepts (int index, int midi) const;
        void finishIfDone (double now);
    };

    // Next tempo to try at a level: the start tempo, then up 6 BPM after each pass, to the target.
    double suggestedBpm (const Level&, double bestPassedBpm);
}
