#include "Reading.h"
#include "BinaryData.h"
#include <cmath>

namespace reading
{
using theory::Note;

// beats on a grid of twelfths: triplets and sixteenths add up exactly
static double snapBeat (double b) { return std::round (b * 12.0) / 12.0; }

static int floorDiv (int a, int b) { return (a >= 0 ? a / b : -((-a + b - 1) / b)); }

static Note noteAt (int letter, int acc, int midi)
{
    Note n { letter, acc, 4 };
    n.octave = floorDiv (midi - theory::naturalPc[letter] - acc, 12) - 1;
    return n;
}

std::vector<int> Event::midis() const
{
    std::vector<int> m;
    for (auto& n : notes) m.push_back (n.midi());
    return m;
}

std::vector<int> Event::pcs() const
{
    std::vector<int> v;
    for (auto& n : notes)
        if (std::find (v.begin(), v.end(), n.pc()) == v.end())
            v.push_back (n.pc());
    return v;
}

double Piece::totalBeats() const
{
    double end = 0.0;
    for (auto& e : events) end = std::max (end, e.beat + e.length);
    return end;
}

int Piece::notesToPlay() const
{
    int n = 0;
    for (auto& e : events) n += e.rest() ? 0 : 1;
    return n;
}

bool Piece::hasChords() const
{
    for (auto& e : events)
        if (e.together()) return true;
    return false;
}

const Piece* Library::piece (const juce::String& id) const
{
    for (auto& p : pieces) if (p.id == id) return &p;
    return nullptr;
}

const Level* Library::level (const juce::String& id) const
{
    for (auto& l : levels) if (l.id == id) return &l;
    return nullptr;
}

// ---------------------------------------------------------------- spelling and the neck

Note spell (int midi, int keyFifths)
{
    const auto tonic = theory::keyTonic (juce::jlimit (-7, 7, keyFifths), false);
    for (auto& n : theory::scaleNotes (tonic, theory::scaleType ("major"), false))
        if (n.pc() == theory::mod12 (midi))
            return noteAt (n.letter, n.acc, midi);
    return theory::noteFromMidi (midi, keyFifths < 0);
}

theory::FretPos fingering (int midi, int positionFret)
{
    const auto all = theory::positionsOf (midi, 22);
    theory::FretPos best { 1, 0 };
    double bestCost = 1.0e9;
    const int lo = positionFret == 0 ? 0 : positionFret - 1, hi = positionFret == 0 ? 4 : positionFret + 4;
    for (auto& p : all)
    {
        const double centre = positionFret == 0 ? 1.5 : positionFret + 1.5;
        double cost = std::abs (p.fret - centre);
        if (p.fret < lo || p.fret > hi) cost += 20.0;
        if (cost < bestCost) { bestCost = cost; best = p; }
    }
    return best;
}

std::vector<int> Shape::midis() const
{
    std::vector<int> m;
    for (int s = 6; s >= 1; --s)
        if (fret[(size_t) s] >= 0) m.push_back (theory::fretMidi (s, fret[(size_t) s]));
    return m;
}

int Shape::lowestFret() const
{
    int f = 99;
    for (int s = 1; s <= 6; ++s) if (fret[(size_t) s] > 0) f = std::min (f, fret[(size_t) s]);
    return f == 99 ? 0 : f;
}

int Shape::highestFret() const
{
    int f = 0;
    for (int s = 1; s <= 6; ++s) f = std::max (f, fret[(size_t) s]);
    return f;
}

std::vector<Shape> findShapes (const std::vector<int>& pcs, const std::vector<int>& strings, int fretLo, int fretHi, int maxSpan, int bassPc)
{
    std::vector<Shape> out;
    Shape cur;
    std::function<void (size_t)> go = [&] (size_t i)
    {
        if (i == strings.size())
        {
            // every chord note present, the bass right, and a reachable stretch
            for (int pc : pcs)
            {
                bool found = false;
                for (int m : cur.midis()) found = found || theory::mod12 (m) == pc;
                if (! found) return;
            }
            const auto m = cur.midis();
            if (bassPc >= 0 && (m.empty() || theory::mod12 (m.front()) != bassPc)) return;
            if (cur.highestFret() - cur.lowestFret() > maxSpan) return;
            out.push_back (cur);
            return;
        }
        const int s = strings[i];
        for (int f = 0; f <= fretHi; ++f)
        {
            if (f > 0 && f < fretLo) continue;
            if (f == 0 && fretLo > 3) continue;
            if (std::find (pcs.begin(), pcs.end(), theory::mod12 (theory::fretMidi (s, f))) == pcs.end()) continue;
            cur.fret[(size_t) s] = f;
            go (i + 1);
        }
        cur.fret[(size_t) s] = -1;
    };
    go (0);
    return out;
}

// ---------------------------------------------------------------- parsing

static bool parseDuration (const juce::String& d, double& len)
{
    if (d.isEmpty()) return false;
    double base = 0.0;
    switch (d[0])
    {
        case 'w': base = 4.0; break;
        case 'h': base = 2.0; break;
        case 'q': base = 1.0; break;
        case 'e': base = 0.5; break;
        case 's': base = 0.25; break;
        case 't': base = 1.0 / 3.0; break;
        default: return false;
    }
    const auto rest = d.substring (1);
    if (rest == ".") base *= 1.5;
    else if (rest.isNotEmpty()) return false;
    len = base;
    return true;
}

bool parseMusic (const juce::String& text, int beatsPerBar, double pickup, std::vector<Event>& out, juce::String& error)
{
    out.clear();
    double beat = 0.0, barStart = 0.0;
    double barLength = pickup > 0.0 ? pickup : beatsPerBar;
    int bar = 1;
    auto t = text.replace ("[", " [ ").replace ("]", " ] ");
    juce::StringArray tokens;
    tokens.addTokens (t, " \n\t", "");
    tokens.removeEmptyStrings();
    for (int i = 0; i < tokens.size(); ++i)
    {
        const auto tok = tokens[i];
        if (tok == "|")
        {
            if (std::abs ((beat - barStart) - barLength) > 1.0e-6)
            {
                error = "bar " + juce::String (bar) + " has " + juce::String (beat - barStart, 3) + " beats, not " + juce::String (barLength);
                return false;
            }
            barStart = beat;
            barLength = beatsPerBar;
            ++bar;
            continue;
        }
        Event e;
        e.beat = beat;
        juce::String dur;
        if (tok == "[")
        {
            // [C4 E4 G4]h
            ++i;
            while (i < tokens.size() && tokens[i] != "]")
            {
                auto n = theory::parseNote (tokens[i]);
                if (! n) { error = "bad note " + tokens[i] + " in bar " + juce::String (bar); return false; }
                e.notes.push_back (theory::octaveShift (*n, -1));
                ++i;
            }
            if (i + 1 >= tokens.size()) { error = "chord without a length in bar " + juce::String (bar); return false; }
            dur = tokens[++i];
        }
        else if (tok.startsWithChar ('r'))
            dur = tok.substring (1);
        else
        {
            // note name with octave, then the length: "F#4q", "Bb3e."
            int k = 1;
            while (k < tok.length() && (tok[k] == '#' || tok[k] == 'b')) ++k;
            while (k < tok.length() && (juce::CharacterFunctions::isDigit (tok[k]) || tok[k] == '-')) ++k;
            auto n = theory::parseNote (tok.substring (0, k));
            if (! n) { error = "bad note " + tok + " in bar " + juce::String (bar); return false; }
            e.notes.push_back (theory::octaveShift (*n, -1));
            dur = tok.substring (k);
        }
        if (! parseDuration (dur, e.length)) { error = "bad length in " + tok + " (bar " + juce::String (bar) + ")"; return false; }
        for (auto& n : e.notes)
            if (n.midi() < 40 || n.midi() > 88) { error = n.name (true) + " is off the guitar (bar " + juce::String (bar) + ")"; return false; }
        out.push_back (e);
        beat = snapBeat (beat + e.length);
    }
    if (beat - barStart > 1.0e-6 && std::abs ((beat - barStart) - barLength) > 1.0e-6)
    {
        error = "last bar has " + juce::String (beat - barStart, 3) + " beats";
        return false;
    }
    return true;
}

static int parseWrittenMidi (const juce::String& s, int fallback)
{
    auto n = theory::parseNote (s.trim());
    return n ? n->midi() - 12 : fallback;
}

Library parseLibrary (const juce::String& json, juce::StringArray* errors)
{
    Library lib;
    const auto root = juce::JSON::parse (json);
    int number = 1;
    if (auto* levels = root["levels"].getArray())
        for (auto& v : *levels)
        {
            Level l;
            l.number = number++;
            l.id = v["id"].toString();
            l.stage = v["stage"].toString();
            l.title = v["title"].toString();
            l.focus = v["focus"].toString();
            l.tip = v["tip"].toString();
            l.position = v["position"].toString();
            l.fret = (int) v["fret"];
            const auto range = juce::StringArray::fromTokens (v["range"].toString(), "-", "");
            if (range.size() == 2)
            {
                l.lowMidi = parseWrittenMidi (range[0], 52);
                l.highMidi = parseWrittenMidi (range[1], 67);
            }
            if (auto* k = v["keys"].getArray())
            {
                l.keys.clear();
                for (auto& x : *k) l.keys.push_back ((int) x);
            }
            if (l.keys.empty()) l.keys = { 0 };
            l.minor = (bool) v["minor"];
            if (v.hasProperty ("scale")) l.scale = v["scale"].toString();
            l.cells = juce::StringArray::fromTokens (v["cells"].toString(), " ", "");
            l.cells.removeEmptyStrings();
            if (l.cells.isEmpty()) l.cells = { "w", "h", "q" };
            l.chromatic = (double) v["chromatic"];
            l.chords = v["chords"].toString();
            if (v.hasProperty ("time")) l.beatsPerBar = (int) v["time"];
            if (v.hasProperty ("bars")) l.bars = (int) v["bars"];
            l.swing = (bool) v["swing"];
            if (v.hasProperty ("start")) l.startBpm = (double) v["start"];
            if (v.hasProperty ("target")) l.targetBpm = (double) v["target"];
            if (auto* s = v["songs"].getArray())
                for (auto& x : *s) l.songs.add (x.toString());
            lib.levels.push_back (l);
        }
    if (auto* pieces = root["pieces"].getArray())
        for (auto& v : *pieces)
        {
            Piece p;
            p.id = v["id"].toString();
            p.title = v["title"].toString();
            p.kind = v.hasProperty ("kind") ? v["kind"].toString() : juce::String ("song");
            p.credit = v["credit"].toString();
            p.levelId = v["level"].toString();
            p.keyFifths = (int) v["key"];
            p.minor = (bool) v["minor"];
            if (v.hasProperty ("time")) p.beatsPerBar = (int) v["time"];
            p.pickup = (double) v["pickup"];
            p.swing = (bool) v["swing"];
            if (v.hasProperty ("bpm")) p.bpm = (double) v["bpm"];
            juce::String error;
            if (! parseMusic (v["music"].toString(), p.beatsPerBar, p.pickup, p.events, error))
            {
                if (errors != nullptr) errors->add (p.id + ": " + error);
                continue;
            }
            lib.pieces.push_back (p);
        }
    return lib;
}

Library loadLibrary()
{
    return parseLibrary (juce::String::fromUTF8 (BinaryData::reading_json, BinaryData::reading_jsonSize));
}

// ---------------------------------------------------------------- new music

namespace
{
    struct Cell { const char* name; std::vector<double> lens; std::vector<bool> rests; int align; double weight; };   // align: 0 bar start, 2 even beat, 1 any beat

    const std::vector<Cell>& cellTable()
    {
        static const std::vector<Cell> t {
            { "w",    { 4.0 },                       { false },               0, 1.0 },
            { "h.",   { 3.0 },                       { false },               0, 1.0 },
            { "h",    { 2.0 },                       { false },               2, 2.0 },
            { "q",    { 1.0 },                       { false },               1, 3.0 },
            { "rq",   { 1.0 },                       { true },                1, 0.6 },
            { "rh",   { 2.0 },                       { true },                2, 0.4 },
            { "ee",   { 0.5, 0.5 },                  { false, false },        1, 3.0 },
            { "q.e",  { 1.5, 0.5 },                  { false, false },        2, 1.2 },
            { "eqe",  { 0.5, 1.0, 0.5 },             { false, false, false }, 2, 1.0 },
            { "ree",  { 0.5, 0.5 },                  { true, false },         1, 0.8 },
            { "ssss", { 0.25, 0.25, 0.25, 0.25 },    { false, false, false, false }, 1, 1.5 },
            { "ess",  { 0.5, 0.25, 0.25 },           { false, false, false }, 1, 1.0 },
            { "sse",  { 0.25, 0.25, 0.5 },           { false, false, false }, 1, 1.0 },
            { "e.s",  { 0.75, 0.25 },                { false, false },        1, 1.0 },
            { "ttt",  { 1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0 }, { false, false, false }, 1, 1.0 },
        };
        return t;
    }

    double span (const Cell& c) { double s = 0; for (auto l : c.lens) s += l; return s; }

    bool fits (const Cell& c, double pos, int bpb)
    {
        const double sp = span (c);
        if (pos + sp > bpb + 1.0e-9) return false;
        if (c.align == 0 && pos > 1.0e-9) return false;
        if (c.align == 2 && std::fmod (pos, 2.0) > 1.0e-9) return false;
        return true;
    }

    // one bar of rhythm: lengths, and which are rests
    std::vector<std::pair<double, bool>> rhythmBar (const Level& l, juce::Random& r, bool last)
    {
        std::vector<const Cell*> allowed;
        for (auto& c : cellTable())
            if (l.cells.contains (c.name)) allowed.push_back (&c);
        std::vector<std::pair<double, bool>> out;
        double pos = 0.0;
        const int bpb = l.beatsPerBar;
        if (last)
        {
            // end on a long note: the whole bar, or the second half
            for (auto* name : { "w", "h." })
                for (auto* c : allowed)
                    if (juce::String (c->name) == name && std::abs (span (*c) - bpb) < 1.0e-9)
                        return { { (double) bpb, false } };
        }
        const double stopAt = last ? bpb - 2.0 : (double) bpb;
        while (pos < stopAt - 1.0e-9)
        {
            double totalW = 0.0;
            std::vector<const Cell*> ok;
            for (auto* c : allowed)
                if (fits (*c, pos, (int) std::round (stopAt)) && ! (pos < 1.0e-9 && c->rests.front() && out.empty() && r.nextFloat() < 0.6f))
                {
                    ok.push_back (c);
                    totalW += c->weight;
                }
            if (ok.empty())
            {
                out.push_back ({ 1.0, false });   // a quarter always fits
                pos += 1.0;
                continue;
            }
            double pick = r.nextDouble() * totalW;
            const Cell* chosen = ok.back();
            for (auto* c : ok) { pick -= c->weight; if (pick <= 0) { chosen = c; break; } }
            for (size_t i = 0; i < chosen->lens.size(); ++i)
                out.push_back ({ chosen->lens[i], chosen->rests[i] });
            pos += span (*chosen);
        }
        if (last)
            out.push_back ({ bpb - pos, false });
        return out;
    }

    // the notes a level reads, in order, spelled for the key
    std::vector<Note> pool (const Level& l, int keyFifths)
    {
        const auto tonic = theory::keyTonic (juce::jlimit (-7, 7, keyFifths), l.minor);
        juce::String scaleId = l.scale;
        if (l.minor && scaleId == "major") scaleId = "naturalMinor";
        const auto scale = theory::scaleNotes (tonic, theory::scaleType (scaleId), false);
        std::vector<Note> out;
        for (int m = l.lowMidi; m <= l.highMidi; ++m)
            for (auto& n : scale)
                if (n.pc() == theory::mod12 (m))
                    out.push_back (noteAt (n.letter, n.acc, m));
        return out;
    }

    int nearestIndexOfPc (const std::vector<Note>& p, int pc, int around)
    {
        int best = 0, dist = 1 << 20;
        for (int i = 0; i < (int) p.size(); ++i)
            if (p[(size_t) i].pc() == pc && std::abs (i - around) < dist) { dist = std::abs (i - around); best = i; }
        return best;
    }

    int stepFrom (int idx, int size, juce::Random& r, int& repeats)
    {
        static const int moves[] = { 0, 1, -1, 2, -2, 3, -3, 4, -4 };
        static const double weights[] = { 0.08, 0.25, 0.25, 0.12, 0.12, 0.05, 0.05, 0.04, 0.04 };
        for (int tries = 0; tries < 40; ++tries)
        {
            double pick = r.nextDouble();
            int mv = 1;
            for (int k = 0; k < 9; ++k) { pick -= weights[k]; if (pick <= 0) { mv = moves[k]; break; } }
            // lean back towards the middle near the edges
            if (idx > size * 0.8 && mv > 0 && r.nextFloat() < 0.6f) mv = -mv;
            if (idx < size * 0.2 && mv < 0 && r.nextFloat() < 0.6f) mv = -mv;
            const int next = idx + mv;
            if (next < 0 || next >= size) continue;
            if (mv == 0 && (repeats >= 1 || size < 2)) continue;
            repeats = mv == 0 ? repeats + 1 : 0;
            return next;
        }
        return juce::jlimit (0, size - 1, idx + (idx > 0 ? -1 : 1));
    }

    // a chromatic note leading into `target` by a semitone, or none when that semitone is in the key
    std::optional<Note> approach (const Note& target, bool fromBelow, const std::vector<Note>& scaleNotes)
    {
        const int m = target.midi() + (fromBelow ? -1 : 1);
        for (auto& n : scaleNotes) if (n.pc() == theory::mod12 (m)) return std::nullopt;
        const int letter = (target.letter + (fromBelow ? 6 : 1)) % 7;
        Note guess { letter, 0, 4 };
        const int natural = theory::naturalPc[letter];
        int acc = theory::mod12 (m) - natural;
        if (acc > 6) acc -= 12;
        if (acc < -6) acc += 12;
        if (std::abs (acc) > 1) return std::nullopt;
        return noteAt (letter, acc, m);
    }

    struct OpenShape { const char* symbol; std::array<int, 7> fret; };
    const std::vector<OpenShape>& openShapes()
    {
        //                                    -  1   2   3   4   5   6   (string)
        static const std::vector<OpenShape> t {
            { "C",     { -1, 0, 1, 0, 2, 3, -1 } }, { "G",  { -1, 3, 0, 0, 0, 2, 3 } },  { "D",   { -1, 2, 3, 2, 0, -1, -1 } },
            { "A",     { -1, 0, 2, 2, 2, 0, -1 } }, { "E",  { -1, 0, 0, 1, 2, 2, 0 } },  { "Am",  { -1, 0, 1, 2, 2, 0, -1 } },
            { "Em",    { -1, 0, 0, 0, 2, 2, 0 } },  { "Dm", { -1, 1, 3, 2, 0, -1, -1 } }, { "F",   { -1, 1, 1, 2, 3, -1, -1 } },
            { "E7",    { -1, 0, 0, 1, 0, 2, 0 } },  { "A7", { -1, 0, 2, 0, 2, 0, -1 } },  { "D7",  { -1, 2, 1, 2, 0, -1, -1 } },
            { "G7",    { -1, 1, 0, 0, 0, 2, 3 } },  { "B7", { -1, 2, 0, 2, 1, 2, -1 } },  { "C7",  { -1, 0, 1, 3, 2, 3, -1 } },
            { "Bm",    { -1, 2, 3, 4, 4, 2, -1 } },
        };
        return t;
    }

    Event chordEvent (double beat, double len, const std::vector<int>& midis, const std::vector<Note>& tones, int keyFifths, const juce::String& symbol)
    {
        Event e;
        e.beat = beat;
        e.length = len;
        e.symbol = symbol;
        for (int m : midis)
        {
            bool done = false;
            for (auto& t : tones)
                if (t.pc() == theory::mod12 (m)) { e.notes.push_back (noteAt (t.letter, t.acc, m)); done = true; break; }
            if (! done) e.notes.push_back (spell (m, keyFifths));
        }
        std::sort (e.notes.begin(), e.notes.end(), [] (const Note& a, const Note& b) { return a.midi() < b.midi(); });
        e.notes.erase (std::unique (e.notes.begin(), e.notes.end()), e.notes.end());
        return e;
    }

    int shapeDistance (const Shape& a, const Shape& b)
    {
        int d = 0;
        for (int s = 1; s <= 6; ++s)
            if (a.fret[(size_t) s] >= 0 && b.fret[(size_t) s] >= 0) d += std::abs (a.fret[(size_t) s] - b.fret[(size_t) s]);
            else if (a.fret[(size_t) s] != b.fret[(size_t) s]) d += 3;
        return d;
    }
}

Piece generate (const Level& l, juce::Random& r)
{
    Piece p;
    p.id = "sight-" + l.id;
    p.kind = l.chords.isEmpty() ? "sight" : "chords";
    p.levelId = l.id;
    p.keyFifths = l.keys[(size_t) r.nextInt ((int) l.keys.size())];
    p.minor = l.minor;
    p.beatsPerBar = l.beatsPerBar;
    p.swing = l.swing;
    p.bpm = l.startBpm;
    p.title = "New music: " + l.title;

    const auto notes = pool (l, p.keyFifths);
    const auto tonic = theory::keyTonic (juce::jlimit (-7, 7, p.keyFifths), l.minor);
    const auto majorTonic = theory::keyTonic (juce::jlimit (-7, 7, p.keyFifths), false);
    const auto scale = theory::scaleNotes (tonic, theory::scaleType (l.minor && l.scale == "major" ? "naturalMinor" : l.scale), false);
    const int bars = juce::jmax (2, l.bars);

    // the chords, for chord levels: a common progression, one chord a bar
    std::vector<theory::DiatonicChord> progression;
    if (l.chords.isNotEmpty() && l.chords != "dyads")
    {
        const bool sevenths = l.chords == "shells" || l.chords == "drop2";
        std::vector<const theory::Progression*> fitting;
        for (auto& pr : theory::commonProgressions())
        {
            if (pr.sevenths != sevenths && ! (sevenths && pr.degrees.size() >= 3)) continue;
            bool ok = true;
            if (l.chords == "open")
                for (int d : pr.degrees)
                {
                    const auto c = theory::diatonicChord (majorTonic, d, false);
                    bool found = false;
                    for (auto& s : openShapes()) found = found || theory::chordSymbol (c.root, *c.type) == juce::String (juce::CharPointer_UTF8 (s.symbol));
                    ok = ok && found;
                }
            if (l.chords == "power")
                for (int d : pr.degrees) ok = ok && d != 6;
            if (ok) fitting.push_back (&pr);
        }
        if (fitting.empty())
            fitting.push_back (&theory::commonProgressions().front());
        const auto* pr = fitting[(size_t) r.nextInt ((int) fitting.size())];
        for (int b = 0; b < bars; ++b)
        {
            const int d = b == bars - 1 ? 0 : pr->degrees[(size_t) b % pr->degrees.size()];
            progression.push_back (theory::diatonicChord (majorTonic, d, sevenths));
        }
    }

    // ---- single notes (and dyads, and the melody of melody-with-chords)
    int idx = notes.empty() ? 0 : nearestIndexOfPc (notes, tonic.pc(), (int) notes.size() / 2);
    int repeats = 0;
    Shape prevShape;
    bool havePrev = false;
    const std::vector<int> stringsA = r.nextBool() ? std::vector<int> { 3, 2, 1 } : std::vector<int> { 4, 3, 2 };
    const std::vector<int> shellStrings = r.nextBool() ? std::vector<int> { 6, 4, 3 } : std::vector<int> { 5, 4, 3 };
    const std::vector<int> drop2Strings = r.nextBool() ? std::vector<int> { 4, 3, 2, 1 } : std::vector<int> { 5, 4, 3, 2 };

    double beat = 0.0;
    for (int b = 0; b < bars; ++b)
    {
        const bool last = b == bars - 1;
        auto rhythm = rhythmBar (l, r, last);
        const theory::DiatonicChord* chord = progression.empty() ? nullptr : &progression[(size_t) b];
        bool first = true;
        for (auto& [len, isRest] : rhythm)
        {
            Event e;
            e.beat = beat;
            e.length = len;
            if (isRest)
            {
                p.events.push_back (e);
                beat = snapBeat (beat + len);
                first = false;
                continue;
            }
            const bool chordHere = chord != nullptr && (l.chords != "melodyChords" || first);
            if (chordHere)
            {
                std::vector<int> pcs;
                for (auto& n : chord->notes) pcs.push_back (n.pc());
                const auto symbol = theory::chordSymbol (chord->root, *chord->type);
                std::vector<Shape> shapes;
                if (l.chords == "open")
                {
                    for (auto& s : openShapes())
                        if (symbol == juce::String (juce::CharPointer_UTF8 (s.symbol))) { Shape sh; sh.fret = s.fret; shapes.push_back (sh); }
                }
                else if (l.chords == "power")
                {
                    pcs = { chord->root.pc(), theory::mod12 (chord->root.pc() + 7) };
                    for (auto& sh : findShapes (pcs, { 6, 5, 4 }, juce::jmax (0, l.fret - 1), l.fret + 7, 3, chord->root.pc()))
                        shapes.push_back (sh);
                    for (auto& sh : findShapes (pcs, { 5, 4, 3 }, juce::jmax (0, l.fret - 1), l.fret + 7, 3, chord->root.pc()))
                        shapes.push_back (sh);
                }
                else if (l.chords == "triads" || l.chords == "melodyChords")
                    shapes = findShapes (pcs, stringsA, juce::jmax (0, l.fret - 2), l.fret + 7, 3);
                else if (l.chords == "shells")
                {
                    std::vector<int> shell { chord->notes[0].pc(), chord->notes[1].pc(), chord->notes[3].pc() };
                    shapes = findShapes (shell, shellStrings, 1, 11, 3, chord->root.pc());
                }
                else if (l.chords == "drop2")
                    shapes = findShapes (pcs, drop2Strings, juce::jmax (1, l.fret - 2), l.fret + 8, 4);
                // keep shapes on the page: their notes within the level's range
                std::vector<Shape> inRange;
                for (auto& sh : shapes)
                {
                    bool ok = true;
                    for (int m : sh.midis()) ok = ok && m >= 40 && m <= l.highMidi + 5;
                    if (ok) inRange.push_back (sh);
                }
                if (! inRange.empty()) shapes = inRange;
                if (! shapes.empty())
                {
                    // the shape nearest the last one (smooth voice leading), else near the position
                    const Shape* best = &shapes.front();
                    int bestD = 1 << 20;
                    for (auto& sh : shapes)
                    {
                        const int d = havePrev ? shapeDistance (sh, prevShape) : std::abs (sh.lowestFret() - l.fret) * 2;
                        if (d < bestD) { bestD = d; best = &sh; }
                    }
                    prevShape = *best;
                    havePrev = true;
                    auto ce = chordEvent (beat, len, best->midis(), chord->notes, p.keyFifths, symbol);
                    p.events.push_back (ce);
                    if (l.chords == "melodyChords" && ! notes.empty())
                        idx = nearestIndexOfPc (notes, ce.notes.back().pc(), idx);
                    beat = snapBeat (beat + len);
                    first = false;
                    continue;
                }
            }
            if (notes.empty())
            {
                beat = snapBeat (beat + len);
                continue;
            }
            const bool lastNote = last && std::abs (beat + len - (b + 1) * (double) l.beatsPerBar - p.pickup) < 1.0e-6;
            if (lastNote)
            {
                // the key note, or the 3rd or 5th of the key chord when the key note is out of range
                const int third = l.minor ? 3 : 4;
                for (int pc : { tonic.pc(), (tonic.pc() + third) % 12, (tonic.pc() + 7) % 12 })
                {
                    bool have = false;
                    for (auto& n : notes) have = have || n.pc() == pc;
                    if (have) { idx = nearestIndexOfPc (notes, pc, idx); break; }
                }
            }
            else if (! (b == 0 && first))
                idx = stepFrom (idx, (int) notes.size(), r, repeats);
            e.notes.push_back (notes[(size_t) idx]);
            if (l.chords == "dyads")
            {
                // a diatonic 3rd above (or a 6th), when it is still in range
                const int up = r.nextFloat() < 0.7f ? 2 : 5;
                if (idx + up < (int) notes.size())
                    e.notes.push_back (notes[(size_t) idx + (size_t) up]);
                else if (idx - up >= 0)
                    e.notes.insert (e.notes.begin(), notes[(size_t) idx - (size_t) up]);
            }
            p.events.push_back (e);
            beat = snapBeat (beat + len);
            first = false;
        }
    }

    // chromatic approach notes: a note now and then becomes the semitone into the next one
    if (l.chromatic > 0.0)
        for (size_t i = 0; i + 1 < p.events.size(); ++i)
        {
            auto& a = p.events[i];
            const auto& b = p.events[i + 1];
            if (a.notes.size() != 1 || b.notes.size() != 1 || a.length > 1.0 || r.nextDouble() >= l.chromatic) continue;
            const bool below = r.nextBool();
            if (auto n = approach (b.notes[0], below, scale))
                if (n->midi() >= l.lowMidi && n->midi() <= l.highMidi)
                    a.notes[0] = *n;
        }
    return p;
}

Piece calibrationPiece()
{
    Piece p;
    p.id = "calibrate";
    p.kind = "calibrate";
    p.title = "Timing check";
    p.bpm = 70.0;
    for (int i = 0; i < 8; ++i)
    {
        Event e;
        e.beat = i;
        e.length = 1.0;
        e.notes = { Note { 4, 0, 3 } };   // G3: the open 3rd string (any note will do)
        p.events.push_back (e);
    }
    return p;
}

double suggestedBpm (const Level& l, double best)
{
    if (best <= 0.0) return l.startBpm;
    return juce::jmin (l.targetBpm, best + 6.0);
}

// ---------------------------------------------------------------- the judge

void Judge::start (const Piece& piece, const Settings& s, double beatZeroTime)
{
    p = piece;
    set = s;
    zero = beatZeroTime;
    spb = 60.0 / juce::jmax (20.0, s.bpm);
    markList.assign (p.events.size(), {});
    times.assign (p.events.size(), 0.0);
    window.assign (p.events.size(), okWindow);
    score = streak = bestStreak = hits = misses = wrongNotes = extras = 0;
    total = p.notesToPlay();
    done = total == 0;
    feedback.clear();
    lastErrorMs = 0.0;
    lastHitMidi = -1;
    lastHitTime = -1.0e9;
    std::vector<int> playable;
    for (int i = 0; i < (int) p.events.size(); ++i)
    {
        times[(size_t) i] = timeOfBeat (p.events[(size_t) i].beat);
        if (! p.events[(size_t) i].rest()) playable.push_back (i);
    }
    // in fast passages the windows must not reach the neighbouring notes
    for (size_t k = 0; k < playable.size(); ++k)
    {
        double gap = 1.0e9;
        if (k > 0) gap = std::min (gap, times[(size_t) playable[k]] - times[(size_t) playable[k - 1]]);
        if (k + 1 < playable.size()) gap = std::min (gap, times[(size_t) playable[k + 1]] - times[(size_t) playable[k]]);
        window[(size_t) playable[k]] = juce::jlimit (0.05, okWindow, gap * 0.5);
    }
}

double Judge::timeOfBeat (double beat) const
{
    double b = beat;
    if (p.swing)
    {
        const double whole = std::floor (beat + 1.0e-9);
        if (std::abs ((beat - whole) - 0.5) < 1.0e-6) b = whole + 2.0 / 3.0;
    }
    return zero + b * spb;
}

double Judge::beatAt (double time) const { return (time - zero) / spb; }

int Judge::cursor() const
{
    for (int i = 0; i < (int) p.events.size(); ++i)
        if (! p.events[(size_t) i].rest() && markList[(size_t) i].grade == Grade::pending)
            return i;
    return -1;
}

bool Judge::accepts (int i, int midi) const
{
    const auto& e = p.events[(size_t) i];
    return e.notes.size() == 1 && e.notes[0].midi() == midi;
}

void Judge::hit (int i, double error)
{
    auto& m = markList[(size_t) i];
    const double a = std::abs (error);
    const double w = window[(size_t) i];
    if (set.waitMode)
        m.grade = m.wrong == 0 ? Grade::perfect : Grade::ok;
    else
        m.grade = a <= std::min (perfectWindow, w * 0.4) ? Grade::perfect : a <= std::min (goodWindow, w * 0.7) ? Grade::good : Grade::ok;
    m.error = error;
    ++hits;
    const bool clean = m.wrong == 0;
    streak = clean ? streak + 1 : 1;
    bestStreak = std::max (bestStreak, streak);
    const int points = m.grade == Grade::perfect ? 100 : m.grade == Grade::good ? 70 : 40;
    score += points * (1 + std::min (3, streak / 8));
    lastErrorMs = error * 1000.0;
    const auto& ev = p.events[(size_t) i];
    lastHitMidi = ev.notes.size() == 1 ? ev.notes[0].midi() : -1;
    lastHitTime = times[(size_t) i] + error;
    if (! set.waitMode)
    {
        if (m.grade != Grade::perfect)
        {
            feedback = error > 0 ? "A little late" : "A little early";
            ++feedbackSerial;
        }
    }
}

void Judge::wrong (int i, int playedMidi, const juce::String& what)
{
    auto& m = markList[(size_t) i];
    ++m.wrong;
    m.playedMidi = playedMidi;
    ++wrongNotes;
    streak = 0;
    const auto& e = p.events[(size_t) i];
    juce::String want;
    if (e.together())
    {
        juce::StringArray names;
        for (auto& n : e.notes) names.add (n.name (true));
        want = names.joinIntoString (" ");
    }
    else
        want = e.notes[0].name (true);
    feedback = what + (e.together() ? ": the chord is " : ": the note is ") + want;
    ++feedbackSerial;
}

void Judge::notePlayed (const NoteEvent& n)
{
    if (done) return;
    if (set.pickedOnly && ! n.picked) return;
    const double t = n.attackTime - set.latency;
    if (set.waitMode)
    {
        const int c = cursor();
        if (c < 0) return;
        if (p.events[(size_t) c].together()) return;   // chords are judged from the strum's sound
        if (accepts (c, n.midi)) { hit (c, 0.0); lastHitTime = t; }
        else if (n.midi == lastHitMidi && t - lastHitTime < 0.6) return;   // the last note, still ringing
        else wrong (c, n.midi, "That was " + theory::noteFromMidi (n.midi, p.keyFifths < 0).name (true));
        finishIfDone (t);
        return;
    }
    // the nearest note still waiting, inside its window; the right pitch first
    int best = -1, bestRight = -1;
    double bestD = 1.0e9, bestRightD = 1.0e9;
    bool nearChord = false;
    for (int i = 0; i < (int) p.events.size(); ++i)
    {
        const auto& e = p.events[(size_t) i];
        if (e.rest() || markList[(size_t) i].grade != Grade::pending) continue;
        const double d = std::abs (t - times[(size_t) i]);
        if (d > window[(size_t) i]) continue;
        if (e.together()) { nearChord = true; continue; }
        if (d < bestD) { bestD = d; best = i; }
        if (accepts (i, n.midi) && d < bestRightD) { bestRightD = d; bestRight = i; }
    }
    if (bestRight >= 0) { hit (bestRight, t - times[(size_t) bestRight]); return; }
    if (n.midi == lastHitMidi && t - lastHitTime < 0.6) return;   // the last note, still ringing at the next pick
    if (best >= 0) { wrong (best, n.midi, "That was " + theory::noteFromMidi (n.midi, p.keyFifths < 0).name (true)); return; }
    if (nearChord) return;   // single notes heard while strumming a chord are not extra notes
    ++extras;
    streak = 0;
}

void Judge::chordPlayed (const ChordEvent& c)
{
    if (done) return;
    const double t = c.time - set.latency;
    auto judge = [&] (int i) -> bool
    {
        const auto m = chroma::match (c.profile, p.events[(size_t) i].pcs());
        if (m.ok) { hit (i, set.waitMode ? 0.0 : t - times[(size_t) i]); return true; }
        juce::String what = "Not quite";
        if (m.missingPc >= 0) what = "Missing " + theory::pcName (m.missingPc, p.keyFifths < 0);
        if (m.extraPc >= 0 && m.inChord < 0.72f) what = "Heard " + theory::pcName (m.extraPc, p.keyFifths < 0);
        wrong (i, -1, what);
        return false;
    };
    if (set.waitMode)
    {
        const int cur = cursor();
        if (cur >= 0 && p.events[(size_t) cur].together()) judge (cur);
        finishIfDone (t);
        return;
    }
    int best = -1;
    double bestD = 1.0e9;
    for (int i = 0; i < (int) p.events.size(); ++i)
    {
        const auto& e = p.events[(size_t) i];
        if (! e.together() || markList[(size_t) i].grade != Grade::pending) continue;
        const double d = std::abs (t - times[(size_t) i]);
        if (d <= window[(size_t) i] && d < bestD) { bestD = d; best = i; }
    }
    if (best >= 0) judge (best);
}

void Judge::update (double now)
{
    if (done) return;
    if (! set.waitMode)
    {
        // notes are reported a little after they are played: wait for that before calling one missed
        for (int i = 0; i < (int) p.events.size(); ++i)
        {
            auto& m = markList[(size_t) i];
            if (p.events[(size_t) i].rest() || m.grade != Grade::pending) continue;
            if (now - set.latency > times[(size_t) i] + window[(size_t) i] + 0.25)
            {
                m.grade = Grade::missed;
                ++misses;
                streak = 0;
            }
        }
    }
    finishIfDone (now);
}

void Judge::finishIfDone (double)
{
    if (cursor() < 0) done = true;
}

double Judge::accuracy() const
{
    if (total == 0) return 1.0;
    if (set.waitMode)
    {
        int first = 0;
        for (size_t i = 0; i < markList.size(); ++i)
            if (! p.events[i].rest() && markList[i].grade == Grade::perfect) ++first;
        return (double) first / total;
    }
    return (double) hits / total;
}

double Judge::timing() const
{
    if (set.waitMode || hits == 0) return set.waitMode ? 1.0 : 0.0;
    double s = 0.0;
    for (auto& m : markList)
        s += m.grade == Grade::perfect ? 1.0 : m.grade == Grade::good ? 0.75 : m.grade == Grade::ok ? 0.45 : 0.0;
    return s / hits;
}

int Judge::stars() const
{
    const double a = accuracy(), t = timing();
    if (set.waitMode)
        return a >= 0.95 ? 3 : a >= 0.85 ? 2 : a >= 0.7 ? 1 : 0;
    return a >= 0.95 && t >= 0.8 ? 3 : a >= 0.9 && t >= 0.6 ? 2 : a >= 0.75 ? 1 : 0;
}
}
