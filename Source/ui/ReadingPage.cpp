#include "ReadingPage.h"

using reading::Judge;

static juce::String utf (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

// ================================================================ the scrolling staff

static constexpr int bottomStep = 2 + 7 * 4;   // written E4, the bottom line
static constexpr int topStep = bottomStep + 8;

static int keyAccidental (int letter, int fifths)
{
    static const int sharps[7] = { 3, 0, 4, 1, 5, 2, 6 };   // F C G D A E B
    static const int flats[7] = { 6, 2, 5, 1, 4, 0, 3 };    // B E A D G C F
    for (int i = 0; i < std::abs (fifths) && i < 7; ++i)
        if ((fifths > 0 ? sharps[i] : flats[i]) == letter)
            return fifths > 0 ? 1 : -1;
    return 0;
}

void ReadingStaff::setPiece (const reading::Piece* p, const std::vector<Judge::Mark>* m)
{
    piece = p;
    marks = m;
    shownAcc.clear();
    if (piece == nullptr) { repaint(); return; }
    setKeySignature (piece->keyFifths);
    // accidentals as printed: against the key signature, and lasting to the end of the bar
    std::map<int, int> inBar;
    int bar = -100;
    for (auto& e : piece->events)
    {
        const int b = e.beat < piece->pickup - 1.0e-9 ? -1 : (int) std::floor ((e.beat - piece->pickup) / piece->beatsPerBar + 1.0e-9);
        if (b != bar) { bar = b; inBar.clear(); }
        std::vector<int> acc;
        for (auto& n : e.notes)
        {
            const int step = n.diatonic() + 7;
            const int current = inBar.count (step) ? inBar[step] : keyAccidental (n.letter, piece->keyFifths);
            acc.push_back (n.acc != current ? n.acc : 99);
            inBar[step] = n.acc;
        }
        shownAcc.push_back (acc);
    }
    repaint();
}

float ReadingStaff::panelRight() const
{
    const float sp = spacing();
    return sp * (4.9f + 1.1f * (float) std::abs (keyFifths)) + sp * 3.6f;
}

float ReadingStaff::playLineX() const
{
    // near the left: most of the staff is the music still to come, to read ahead
    return panelRight() + spacing() * 2.4f + ((float) getWidth() - panelRight()) * 0.05f;
}

float ReadingStaff::pixelsPerBeat() const { return spacing() * 6.2f; }

void ReadingStaff::scrollTo (double beat)
{
    const double end = piece != nullptr ? piece->totalBeats() : 0.0;
    position = juce::jlimit (-2.0, juce::jmax (0.0, end - 1.0), beat);
    repaint();
}

void ReadingStaff::mouseDrag (const juce::MouseEvent& e)
{
    if (scrollable) scrollTo (dragStart - e.getDistanceFromDragStartX() / pixelsPerBeat());
}

void ReadingStaff::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (scrollable) scrollTo (position - (w.deltaX != 0.0f ? w.deltaX : w.deltaY) * 8.0);
}

juce::Colour ReadingStaff::colourFor (int i) const
{
    if (flashIndex == i && juce::Time::getMillisecondCounter() < flashUntil)
        return Palette::red;
    if (marks != nullptr && i < (int) marks->size())
    {
        const auto& m = (*marks)[(size_t) i];
        switch (m.grade)
        {
            case Judge::Grade::perfect: return juce::Colour (0xff2e7d32);
            case Judge::Grade::good:    return juce::Colour (0xff4f9a3a);
            case Judge::Grade::ok:      return juce::Colour (0xffa87b1f);
            case Judge::Grade::missed:  return Palette::red.withAlpha (0.75f);
            default: break;
        }
        if (m.wrong > 0) return Palette::red.darker (0.2f);
    }
    if (i == cursor) return juce::Colour (0xff2a6fa8);
    return Palette::ink;
}

void ReadingStaff::drawRest (juce::Graphics& g, float x, double len) const
{
    const float sp = spacing();
    g.setColour (Palette::ink);
    if (len >= 2.9)
    {
        // whole rest: hangs from the 4th line
        g.fillRect (x - sp * 0.6f, yForStep (bottomStep + 6), sp * 1.2f, sp * 0.5f);
        return;
    }
    if (len >= 1.9)
    {
        // half rest: sits on the middle line
        g.fillRect (x - sp * 0.6f, yForStep (bottomStep + 4) - sp * 0.5f, sp * 1.2f, sp * 0.5f);
        return;
    }
    const char* glyph = len >= 0.9 ? "\xf0\x9d\x84\xbd" : len >= 0.45 ? "\xf0\x9d\x84\xbe" : "\xf0\x9d\x84\xbf";
    g.setFont (Fonts::music (sp * (len >= 0.9 ? 3.4f : 2.9f)));
    g.drawText (utf (glyph), juce::Rectangle<float> (x - sp * 1.5f, yForStep (bottomStep + 4) - sp * 2.0f, sp * 3.0f, sp * 4.0f), juce::Justification::centred, false);
}

void ReadingStaff::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Palette::cream);
    g.fillRoundedRectangle (r, 8.0f);
    const float sp = spacing();
    g.setColour (Palette::ink);
    for (int i = 0; i < 5; ++i)
        g.fillRect (sp * 0.6f, yForStep (bottomStep + 2 * i) - 0.6f, r.getWidth() - sp * 1.2f, 1.2f);
    g.fillRect (sp * 0.6f, yForStep (topStep), 1.5f, yForStep (bottomStep) - yForStep (topStep));
    drawClef (g);
    drawKeySignature (g);
    if (piece == nullptr)
        return;

    // time signature
    {
        const float x = sp * (4.9f + 1.1f * (float) std::abs (keyFifths)) + sp * 1.4f;
        g.setFont (Fonts::ui (sp * 2.3f, true));
        g.drawText (juce::String (piece->beatsPerBar), juce::Rectangle<float> (x, yForStep (topStep) - sp * 0.15f, sp * 1.8f, sp * 2.1f), juce::Justification::centred);
        g.drawText ("4", juce::Rectangle<float> (x, yForStep (bottomStep + 4) - sp * 0.05f, sp * 1.8f, sp * 2.1f), juce::Justification::centred);
    }

    const float left = panelRight();
    const float ppb = pixelsPerBeat();
    const float play = playLineX();

    // play line
    g.setColour (Palette::blue.withAlpha (0.14f));
    g.fillRect (play - sp * 1.6f, sp * 0.4f, sp * 3.2f, r.getHeight() - sp * 0.8f);
    g.setColour (Palette::blue.withAlpha (0.7f));
    g.fillRect (play - 1.0f, sp * 0.4f, 2.0f, r.getHeight() - sp * 0.8f);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, r.getWidth() - left - sp * 0.6f, r.getHeight()).toNearestInt());
    auto xOf = [&] (double beat) { return play + (float) (beat - position) * ppb; };
    const double firstBeat = position - (play - left) / ppb - 1.0, lastBeat = position + (r.getWidth() - play) / ppb + 1.0;

    // bar lines (and the end)
    const double total = piece->totalBeats();
    g.setColour (Palette::ink);
    for (double b = piece->pickup; b <= total + 1.0e-6; b += piece->beatsPerBar)
    {
        if (b < firstBeat || b > lastBeat || b <= 1.0e-6) continue;
        const float x = xOf (b) - sp * 1.7f;   // clear of a note on the downbeat
        const bool end = std::abs (b - total) < 1.0e-6;
        g.fillRect (x, yForStep (topStep), end ? 1.5f : 1.3f, yForStep (bottomStep) - yForStep (topStep));
        if (end) g.fillRect (x + sp * 0.4f, yForStep (topStep), sp * 0.45f, yForStep (bottomStep) - yForStep (topStep));
    }

    const auto& ev = piece->events;
    auto stepOf = [] (const theory::Note& n) { return n.diatonic() + 7; };
    const float stemLen = sp * 3.3f;

    // beam groups: neighbouring short notes inside one beat
    std::vector<int> groupOf (ev.size(), -1);
    std::vector<std::vector<int>> groups;
    for (int i = 0; i < (int) ev.size(); ++i)
    {
        const auto& e = ev[(size_t) i];
        if (e.rest() || e.length > 0.8) continue;
        const int beat = (int) std::floor (e.beat + 1.0e-6);
        if (i > 0 && groupOf[(size_t) i - 1] >= 0 && (int) std::floor (ev[(size_t) i - 1].beat + 1.0e-6) == beat)
            groups[(size_t) groupOf[(size_t) i - 1]].push_back (i);
        else
            groups.push_back ({ i });
        groupOf[(size_t) i] = (int) groups.size() - 1;
    }
    auto avgStep = [&] (const reading::Event& e) { double s = 0; for (auto& n : e.notes) s += stepOf (n); return s / juce::jmax (1, (int) e.notes.size()); };
    std::vector<bool> up (ev.size(), true);
    for (size_t i = 0; i < ev.size(); ++i) if (! ev[i].rest()) up[i] = avgStep (ev[i]) < bottomStep + 4;
    for (auto& grp : groups)
    {
        double s = 0;
        for (int i : grp) s += avgStep (ev[(size_t) i]);
        for (int i : grp) up[(size_t) i] = s / (double) grp.size() < bottomStep + 4;
    }
    auto stemX = [&] (int i) { const float x = xOf (ev[(size_t) i].beat); return up[(size_t) i] ? x + sp * 0.62f : x - sp * 0.62f; };
    auto stemStartY = [&] (int i)
    {
        int lo = 1000, hi = -1000;
        for (auto& n : ev[(size_t) i].notes) { lo = std::min (lo, stepOf (n)); hi = std::max (hi, stepOf (n)); }
        return std::make_pair (yForStep (up[(size_t) i] ? lo : hi), yForStep (up[(size_t) i] ? hi : lo));   // from the far head to the near end
    };

    for (int i = 0; i < (int) ev.size(); ++i)
    {
        const auto& e = ev[(size_t) i];
        if (e.beat + e.length < firstBeat || e.beat > lastBeat) continue;
        const float x = xOf (e.beat);
        if (e.rest()) { drawRest (g, x, e.length); continue; }
        const auto c = colourFor (i);
        const bool filled = e.length < 1.9, whole = e.length >= 3.9;
        // heads, a second apart: one of them on the other side of the stem
        std::vector<std::pair<int, size_t>> order;
        for (size_t k = 0; k < e.notes.size(); ++k) order.push_back ({ stepOf (e.notes[k]), k });
        std::sort (order.begin(), order.end());
        int prev = -1000;
        bool prevShifted = false;
        int accSlot = 0;
        for (auto& [step, k] : order)
        {
            const bool shifted = step - prev == 1 && ! prevShifted;
            const float hx = shifted ? (up[(size_t) i] ? x + sp * 1.25f : x - sp * 1.25f) : x;
            drawHead (g, hx, step, c, false, filled);
            const int acc = (size_t) i < shownAcc.size() && k < shownAcc[(size_t) i].size() ? shownAcc[(size_t) i][k] : 99;
            if (acc != 99)
            {
                const float ax = x - sp * (1.9f + 1.3f * (float) (accSlot++ % 3));
                if (acc == 0)
                {
                    g.setColour (c);
                    g.setFont (Fonts::music (sp * 2.6f));
                    g.drawText (utf ("\xe2\x99\xae"), juce::Rectangle<float> (ax - sp * 0.9f, yForStep (step) - sp * 1.6f, sp * 1.8f, sp * 2.6f), juce::Justification::centred, false);
                }
                else
                    drawAccidental (g, ax, step, acc, c);
            }
            const bool dotted = std::abs (e.length - 1.5) < 0.05 || std::abs (e.length - 3.0) < 0.05 || std::abs (e.length - 0.75) < 0.05;
            if (dotted)
            {
                g.setColour (c);
                const float dy = (step % 2 == bottomStep % 2) ? -sp * 0.5f : 0.0f;
                g.fillEllipse (x + sp * (shifted ? 2.3f : 1.05f), yForStep (step) + dy - sp * 0.18f, sp * 0.36f, sp * 0.36f);
            }
            prev = step;
            prevShifted = shifted;
        }
        if (! whole && groupOf[(size_t) i] < 0)
        {
            auto [far, near] = stemStartY (i);
            const float sx = stemX (i);
            const float end = up[(size_t) i] ? near - stemLen : near + stemLen;
            g.setColour (c);
            g.drawLine (sx, far, sx, end, 1.4f);
            if (e.length < 0.8)
                for (int f = 0; f < (e.length < 0.3 ? 2 : 1); ++f)
                {
                    const float y0 = end + (up[(size_t) i] ? 1.0f : -1.0f) * sp * 0.8f * (float) f;
                    juce::Path flag;
                    flag.startNewSubPath (sx, y0);
                    flag.quadraticTo (sx + sp * 1.1f, y0 + (up[(size_t) i] ? sp * 1.2f : -sp * 1.2f), sx + sp * 0.8f, y0 + (up[(size_t) i] ? sp * 2.4f : -sp * 2.4f));
                    g.strokePath (flag, juce::PathStrokeType (sp * 0.3f));
                }
        }
        // hints under the staff
        if (hintNames || hintFrets)
        {
            juce::String hint;
            if (hintNames)
                hint = e.together() && e.symbol.isNotEmpty() ? e.symbol : e.notes.size() == 1 ? e.notes[0].name (false) : juce::String();
            if (hintFrets && e.notes.size() == 1)
            {
                const auto fp = reading::fingering (e.notes[0].midi(), fret);
                const juce::String circled = juce::String::charToString ((juce::juce_wchar) (0x2460 + fp.string - 1));
                hint << (hint.isNotEmpty() ? " " : "") << circled << fp.fret;
            }
            g.setColour (c.withAlpha (0.85f));
            g.setFont (Fonts::ui (sp * 1.05f, true));
            g.drawText (hint, juce::Rectangle<float> (x - sp * 3.0f, r.getHeight() - sp * 1.9f, sp * 6.0f, sp * 1.4f), juce::Justification::centred);
        }
    }

    // beams
    for (auto& grp : groups)
    {
        if (grp.size() < 2)
        {
            const int i = grp.front();
            if (ev[(size_t) i].beat + 1 < firstBeat || ev[(size_t) i].beat > lastBeat) continue;
            // a lone short note: stem and flag
            auto [far, near] = stemStartY (i);
            const float sx = stemX (i);
            const bool u = up[(size_t) i];
            const float end = u ? near - stemLen : near + stemLen;
            g.setColour (colourFor (i));
            g.drawLine (sx, far, sx, end, 1.4f);
            for (int f = 0; f < (ev[(size_t) i].length < 0.3 ? 2 : 1); ++f)
            {
                const float y0 = end + (u ? 1.0f : -1.0f) * sp * 0.8f * (float) f;
                juce::Path flag;
                flag.startNewSubPath (sx, y0);
                flag.quadraticTo (sx + sp * 1.1f, y0 + (u ? sp * 1.2f : -sp * 1.2f), sx + sp * 0.8f, y0 + (u ? sp * 2.4f : -sp * 2.4f));
                g.strokePath (flag, juce::PathStrokeType (sp * 0.3f));
            }
            continue;
        }
        if (ev[(size_t) grp.back()].beat + 1 < firstBeat || ev[(size_t) grp.front()].beat > lastBeat) continue;
        const bool u = up[(size_t) grp.front()];
        float beamY = u ? 1.0e9f : -1.0e9f;
        for (int i : grp)
        {
            auto [far, near] = stemStartY (i);
            beamY = u ? juce::jmin (beamY, near - stemLen) : juce::jmax (beamY, near + stemLen);
        }
        g.setColour (Palette::ink);
        std::vector<float> xs;
        for (int i : grp)
        {
            auto [far, near] = stemStartY (i);
            const float sx = stemX (i);
            g.setColour (colourFor (i));
            g.drawLine (sx, far, sx, beamY, 1.4f);
            xs.push_back (sx);
        }
        g.setColour (Palette::ink);
        const float thick = sp * 0.45f;
        g.fillRect (xs.front(), u ? beamY : beamY - thick, xs.back() - xs.front() + 1.4f, thick);
        auto sixteenth = [&] (size_t k) { return ev[(size_t) grp[k]].length < 0.3; };
        const float y2 = u ? beamY + thick * 1.8f : beamY - thick * 2.8f;
        for (size_t k = 0; k < grp.size(); ++k)
        {
            if (! sixteenth (k)) continue;
            if (k + 1 < grp.size() && sixteenth (k + 1)) g.fillRect (xs[k], y2, xs[k + 1] - xs[k] + 1.4f, thick);
            else if (! (k > 0 && sixteenth (k - 1))) g.fillRect (k > 0 ? xs[k] - sp : xs[k], y2, sp + 1.4f, thick);
        }
        const double frac = ev[(size_t) grp[1]].beat - std::floor (ev[(size_t) grp[1]].beat + 1.0e-6);
        if (grp.size() == 3 && (std::abs (frac - 1.0 / 3.0) < 0.02))
        {
            g.setFont (Fonts::ui (sp * 1.1f, true));
            g.drawText ("3", juce::Rectangle<float> ((xs.front() + xs.back()) * 0.5f - sp, u ? beamY - sp * 1.5f : beamY + sp * 0.2f, sp * 2, sp * 1.3f), juce::Justification::centred);
        }
    }

    if (countIn > 0)
    {
        g.setColour (Palette::blue.withAlpha (0.85f));
        g.setFont (Fonts::ui (sp * 5.0f, true));
        g.drawText (juce::String (countIn), juce::Rectangle<float> (play - sp * 6.0f, 0, sp * 4.0f, r.getHeight()), juce::Justification::centred);
    }
}

// ================================================================ the page

ReadingPage::ReadingPage (AudioEngine& e, Progress& p) : engine (e), progress (p), library (reading::loadLibrary())
{
    rng.setSeedRandomly();
    listViewport.setViewedComponent (&listContent, false);
    listViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (listViewport);
    for (int i = 0; i < (int) library.levels.size(); ++i)
    {
        auto* b = levelButtons.add (new juce::TextButton());
        b->onClick = [this, i] { selectLevel (i); };
        listContent.addAndMakeVisible (b);
    }

    modeBox.addItem ("Play along: the music keeps time", 1);
    modeBox.addItem ("Wait for me: one note at a time", 2);
    modeBox.setSelectedId ((int) progress.setting ("readMode", 1), juce::dontSendNotification);
    if (modeBox.getSelectedId() == 0) modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.onChange = [this] { progress.setSetting ("readMode", modeBox.getSelectedId()); repaint(); };
    pieceBox.onChange = [this] { if (state == State::idle) loadPiece(); };

    tempo.setSliderStyle (juce::Slider::LinearHorizontal);
    tempo.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
    tempo.setRange (30.0, 200.0, 1.0);
    tempo.setTextValueSuffix (" BPM");
    tempo.setValue (60.0, juce::dontSendNotification);

    auto toggle = [this] (juce::ToggleButton& t, const char* key, bool fallback)
    {
        t.setToggleState ((bool) progress.setting (key, fallback), juce::dontSendNotification);
        t.onClick = [this, &t, key]
        {
            progress.setSetting (key, t.getToggleState());
            staff.setHints (namesToggle.getToggleState(), fretsToggle.getToggleState(), level().fret);
            resized();
            updateBoard();
        };
        addAndMakeVisible (t);
    };
    toggle (namesToggle, "readNames", false);
    toggle (fretsToggle, "readFrets", false);
    toggle (clickToggle, "readClick", true);
    toggle (pickedToggle, "readPicked", true);
    namesToggle.setTooltip ("Note names under the staff. Use them while learning a level, then turn them off: reading is the point.");
    fretsToggle.setTooltip ("String and fret under each note, and the neck below the staff.");
    pickedToggle.setTooltip ("Only notes you pick count: a string ringing when you lift a finger, or ringing along, is ignored.");

    startButton.onClick = [this] { if (state == State::idle) start(); else stop(); };
    listenButton.onClick = [this] { if (state == State::idle) startListening(); else stop(); };
    calibrateButton.onClick = [this] { if (state == State::idle) startCalibration(); else stop(); };
    calibrateButton.setTooltip ("Play one note with each click: measures the delay of your setup, and how loud your real notes are");

    for (juce::Component* c : { (juce::Component*) &pieceBox, (juce::Component*) &modeBox, (juce::Component*) &tempo, (juce::Component*) &startButton,
                                (juce::Component*) &listenButton, (juce::Component*) &calibrateButton, (juce::Component*) &staff })
        addAndMakeVisible (c);
    addChildComponent (board);
    board.setMaxFret (15);

    engine.setMinNoteLevel ((float) (double) progress.setting ("noteFloor", 0.0));

    // start at the first level not passed yet
    int first = 0;
    while (first < (int) library.levels.size() - 1 && progress.bestTempo (library.levels[(size_t) first].key()) > 0.0)
        ++first;
    selectLevel (first);
    startTimerHz (60);
}

ReadingPage::~ReadingPage()
{
    stopTimer();
    engine.setChordDetection (false);
}

juce::String ReadingPage::levelStatus (const reading::Level& l) const
{
    const double best = progress.bestTempo (l.key());
    if (best >= l.targetBpm) return utf ("  \xe2\x9c\x93");
    if (best > 0.0) return "  " + juce::String (juce::roundToInt (best)) + "/" + juce::String (juce::roundToInt (l.targetBpm));
    if (progress.lastDate (l.key() + "/wait").isNotEmpty() || progress.lastDate (l.key()).isNotEmpty()) return utf ("  \xe2\x80\xa6");
    return {};
}

void ReadingPage::refreshList()
{
    int recommended = 0;
    while (recommended < (int) library.levels.size() - 1 && progress.bestTempo (library.levels[(size_t) recommended].key()) > 0.0)
        ++recommended;
    for (int i = 0; i < levelButtons.size(); ++i)
    {
        const auto& l = library.levels[(size_t) i];
        auto* b = levelButtons[i];
        b->setButtonText ((i == recommended ? utf ("\xe2\x96\xb6 ") : juce::String()) + juce::String (l.number) + ". " + l.title + levelStatus (l));
        b->setToggleState (i == levelIndex, juce::dontSendNotification);
        b->setColour (juce::TextButton::textColourOffId, i > recommended ? Palette::dim : Palette::text);
    }
    resized();
}

void ReadingPage::refreshPieces()
{
    pieceBox.clear (juce::dontSendNotification);
    const auto& l = level();
    pieceBox.addItem ("New sight-reading: " + juce::String (l.bars) + " bars, different every time", 1);
    int id = 100;
    for (auto& s : l.songs)
        if (auto* p = library.piece (s))
            pieceBox.addItem ((p->kind == "solo" ? "Solo: " : p->kind == "chords" ? "Chords: " : "Song: ") + p->title, id++);
    bool header = false;
    for (int li = 0; li < levelIndex; ++li)
        for (auto& s : library.levels[(size_t) li].songs)
            if (auto* p = library.piece (s))
            {
                if (! header) { pieceBox.addSectionHeading ("Earlier songs"); header = true; }
                pieceBox.addItem (p->title + "  (level " + juce::String (li + 1) + ")", id++);
            }
    pieceBox.setSelectedId (1, juce::dontSendNotification);
}

void ReadingPage::selectLevel (int index)
{
    if (state != State::idle) stop();
    levelIndex = juce::jlimit (0, (int) library.levels.size() - 1, index);
    refreshPieces();
    refreshList();
    loadPiece();
    staff.setHints (namesToggle.getToggleState(), fretsToggle.getToggleState(), level().fret);
    if (auto* b = levelButtons[levelIndex])
        listViewport.setViewPosition (0, juce::jmax (0, b->getY() - listViewport.getHeight() / 3));
    repaint();
}

void ReadingPage::selectLevelById (const juce::String& id)
{
    for (int i = 0; i < (int) library.levels.size(); ++i)
        if (library.levels[(size_t) i].id == id) { selectLevel (i); return; }
}

void ReadingPage::loadPiece()
{
    const int sel = pieceBox.getSelectedId();
    const auto& l = level();
    result.clear();
    resultDetail.clear();
    resultStars = -1;
    if (sel <= 1)
    {
        piece = reading::generate (l, rng);
        pieceKey = l.key();
        tempo.setValue (reading::suggestedBpm (l, progress.bestTempo (pieceKey)), juce::dontSendNotification);
    }
    else
    {
        // the n-th song in the list: this level's, then earlier levels'
        juce::StringArray ids;
        for (auto& s : l.songs) if (library.piece (s)) ids.add (s);
        for (int li = 0; li < levelIndex; ++li)
            for (auto& s : library.levels[(size_t) li].songs) if (library.piece (s)) ids.add (s);
        const int k = sel - 100;
        if (k < 0 || k >= ids.size()) return;
        piece = *library.piece (ids[k]);
        pieceKey = "read/song/" + piece.id;
        const double best = progress.bestTempo (pieceKey);
        tempo.setValue (best > 0.0 ? best + 6.0 : std::round (piece.bpm * 0.8), juce::dontSendNotification);
    }
    judge = {};
    staff.setPiece (&piece, nullptr);
    displayBeat = piece.pickup - 1.5;
    staff.setPosition (displayBeat);
    staff.setCursor (-1);
    staff.setCountIn (0);
    updateBoard();
    repaint();
}

void ReadingPage::start()
{
    if (pieceBox.getSelectedId() <= 1)
        loadPiece();   // sight-reading: new music every time
    reading::Judge::Settings s;
    s.waitMode = modeBox.getSelectedId() == 2;
    s.bpm = tempo.getValue();
    s.latency = (double) progress.setting ("readLatency", 0.0);
    s.pickedOnly = pickedToggle.getToggleState();
    const double spb = 60.0 / s.bpm;
    countInBeats = piece.beatsPerBar < 4 ? piece.beatsPerBar * 2 : piece.beatsPerBar;
    const double t = now();
    const double zero = t + 0.3 - (piece.pickup - countInBeats) * spb;
    judge.start (piece, s, s.waitMode ? t : zero);
    startTime = zero;
    nextClickBeat = piece.pickup - countInBeats;
    endBeat = piece.totalBeats();
    displayBeat = s.waitMode ? piece.events.front().beat - 1.0 : piece.pickup - countInBeats;
    engine.setChordDetection (piece.hasChords());
    staff.setPiece (&piece, &judge.marks());
    result.clear();
    resultDetail.clear();
    resultStars = -1;
    state = State::playing;
    staff.setScrollable (false);
    startButton.setButtonText ("Stop");
    listenButton.setEnabled (false);
    calibrateButton.setEnabled (false);
    updateBoard();
    repaint();
}

void ReadingPage::startListening()
{
    reading::Judge::Settings s;
    s.bpm = tempo.getValue();
    const double t = now();
    countInBeats = piece.beatsPerBar;
    const double zero = t + 0.3 - (piece.pickup - countInBeats) * 60.0 / s.bpm;
    judge.start (piece, s, zero);
    staff.setPiece (&piece, nullptr);
    nextClickBeat = piece.pickup - countInBeats;
    nextListenEvent = 0;
    endBeat = piece.totalBeats();
    state = State::listening;
    staff.setScrollable (false);
    listenButton.setButtonText ("Stop");
    startButton.setEnabled (false);
    calibrateButton.setEnabled (false);
}

void ReadingPage::startCalibration()
{
    piece = reading::calibrationPiece();
    reading::Judge::Settings s;
    s.bpm = piece.bpm;
    s.pickedOnly = false;
    countInBeats = 4;
    const double t = now();
    judge.start (piece, s, t + 0.3 + countInBeats * 60.0 / s.bpm);
    staff.setPiece (&piece, nullptr);
    nextClickBeat = -countInBeats;
    endBeat = piece.totalBeats();
    calibrationErrors.clear();
    calibrationLevels.clear();
    state = State::calibrating;
    staff.setScrollable (false);
    calibrateButton.setButtonText ("Stop");
    startButton.setEnabled (false);
    listenButton.setEnabled (false);
    result = "Play one note with each of the 8 clicks after the count-in, as you normally would.";
    resultDetail.clear();
    resultColour = Palette::blue;
    resultStars = -1;
}

void ReadingPage::stop()
{
    state = State::idle;
    staff.setScrollable (true);
    engine.stopNotes();
    engine.setChordDetection (false);
    startButton.setButtonText ("Start");
    listenButton.setButtonText ("Listen");
    calibrateButton.setButtonText ("Check timing");
    startButton.setEnabled (true);
    listenButton.setEnabled (true);
    calibrateButton.setEnabled (true);
    staff.setCountIn (0);
    if (piece.kind == "calibrate")
        loadPiece();
    repaint();
}

void ReadingPage::scheduleClicks (double t)
{
    while (judge.timeOfBeat (nextClickBeat) < t + 0.3 && nextClickBeat < endBeat - 1.0e-6)
    {
        const double b = nextClickBeat;
        const bool countIn = b < piece.pickup - 1.0e-6;
        if (countIn || clickToggle.getToggleState() || state == State::calibrating)
        {
            const double inBar = std::fmod (b - piece.pickup + 1000.0 * piece.beatsPerBar, (double) piece.beatsPerBar);
            const bool accent = inBar < 1.0e-6;
            engine.playNote (accent ? 88 : 84, juce::jmax (0.0, judge.timeOfBeat (b) - t), 0.05, accent ? 0.55f : 0.38f);
        }
        nextClickBeat += 1.0;
    }
}

void ReadingPage::timerCallback()
{
    if (state == State::idle)
        return;
    const double t = now();
    if (state == State::playing)
    {
        const bool wait = judge.settings().waitMode;
        if (! wait)
        {
            judge.update (t);
            scheduleClicks (t);
            displayBeat = judge.beatAt (t);
            staff.setCountIn (displayBeat < piece.pickup - 1.0e-6 ? (int) std::ceil (piece.pickup - displayBeat - 1.0e-6) : 0);
        }
        else
        {
            const int c = judge.cursor();
            const double target = c >= 0 ? piece.events[(size_t) c].beat : endBeat;
            displayBeat += (target - displayBeat) * 0.2;
        }
        staff.setCursor (judge.cursor());
        staff.setPosition (displayBeat);
        if (judge.feedbackSerial != lastFeedbackSerial)
        {
            lastFeedbackSerial = judge.feedbackSerial;
            feedbackUntil = juce::Time::getMillisecondCounter() + 1800;
            if (judge.cursor() >= 0 && judge.marks()[(size_t) judge.cursor()].wrong > 0)
                staff.setFlash (judge.cursor(), juce::Time::getMillisecondCounter() + 350);
            updateBoard();
        }
        if (judge.finished() && (wait || displayBeat > endBeat + 0.5))
            finish();
        else if (! wait && displayBeat > endBeat + 3.0)
        {
            judge.update (t + 10.0);
            finish();
        }
        repaint();
        return;
    }
    // listening or checking the timing: the music plays, nothing is judged
    scheduleClicks (t);
    displayBeat = judge.beatAt (t);
    staff.setPosition (displayBeat);
    staff.setCountIn (displayBeat < (state == State::calibrating ? 0.0 : piece.pickup) - 1.0e-6 ? (int) std::ceil ((state == State::calibrating ? 0.0 : piece.pickup) - displayBeat - 1.0e-6) : 0);
    if (state == State::listening)
    {
        const double spb = 60.0 / judge.settings().bpm;
        while (nextListenEvent < (int) piece.events.size() && judge.timeOfBeat (piece.events[(size_t) nextListenEvent].beat) < t + 0.3)
        {
            const auto& e = piece.events[(size_t) nextListenEvent++];
            for (int m : e.midis())
                engine.playNote (m, juce::jmax (0.0, judge.timeOfBeat (e.beat) - t), e.length * spb * 0.95, e.together() ? 0.5f : 0.75f);
        }
        if (displayBeat > endBeat + 1.0)
            stop();
    }
    else if (displayBeat > endBeat + 0.6)
        finishCalibration();
    repaint();
}

void ReadingPage::finish()
{
    const bool wait = judge.settings().waitMode;
    const double bpm = judge.settings().bpm;
    state = State::idle;
    engine.setChordDetection (false);
    startButton.setButtonText ("Start");
    listenButton.setEnabled (true);
    calibrateButton.setEnabled (true);
    staff.setCountIn (0);
    staff.setCursor (-1);
    // back to the start, with this run's colours: drag the staff to look over it
    displayBeat = piece.pickup - 0.5;
    staff.setPosition (displayBeat);
    staff.setScrollable (true);

    const int total = juce::jmax (1, judge.total);
    const int right = juce::roundToInt (judge.accuracy() * total);
    const bool isSight = pieceKey == level().key();
    if (wait)
        progress.recordExercise (pieceKey + "/wait", right, total);
    else
    {
        progress.recordExercise (pieceKey, right, total);
        if (judge.passed())
            progress.recordTempo (pieceKey, bpm);
    }
    resultStars = judge.stars();
    const juce::String dot = utf ("  \xc2\xb7  ");
    resultDetail = juce::String (right) + " of " + juce::String (judge.total) + " notes right" + (wait ? " first time" : juce::String());
    if (! wait)
        resultDetail << dot << "timing " << juce::roundToInt (judge.timing() * 100) << "%" << dot << "best streak " << judge.bestStreak << dot << "score " << judge.score;
    if (judge.extras > 0)
        resultDetail << dot << judge.extras << (judge.extras == 1 ? " extra note" : " extra notes");
    if (wait)
    {
        result = judge.passed() ? "You can read it. Now play it in time: choose Play along."
                                : "Read it through once more, slowly. Say the names, then play.";
        resultColour = judge.passed() ? Palette::green : Palette::gold;
    }
    else if (judge.passed())
    {
        const double next = isSight ? reading::suggestedBpm (level(), progress.bestTempo (pieceKey)) : bpm + 6.0;
        if (isSight && bpm >= level().targetBpm)
            result = "Level mastered at " + juce::String (juce::roundToInt (bpm)) + " BPM! On to the next one.";
        else
            result = "Passed at " + juce::String (juce::roundToInt (bpm)) + " BPM. Next: " + juce::String (juce::roundToInt (next)) + " BPM.";
        tempo.setValue (next, juce::dontSendNotification);
        resultColour = Palette::green;
    }
    else
    {
        result = judge.accuracy() < 0.75 ? "Too many notes missed: slow down 10 BPM, or try Wait for me first."
                                         : "Nearly: 9 notes in 10, in time, to pass. Same tempo again.";
        if (judge.accuracy() < 0.75)
            tempo.setValue (juce::jmax (30.0, bpm - 10.0), juce::dontSendNotification);
        resultColour = Palette::gold;
    }
    refreshList();
    if (onProgressChanged) onProgressChanged();
    repaint();
}

void ReadingPage::finishCalibration()
{
    state = State::idle;
    if (calibrationErrors.size() >= 4)
    {
        auto e = calibrationErrors;
        std::sort (e.begin(), e.end());
        const double median = e[e.size() / 2];
        const double latency = juce::jlimit (-0.1, 0.4, median);
        progress.setSetting ("readLatency", latency);
        auto lv = calibrationLevels;
        std::sort (lv.begin(), lv.end());
        const float floor = lv[lv.size() / 2] * 0.2f;
        engine.setMinNoteLevel (floor);
        progress.setSetting ("noteFloor", (double) floor);
        result = "Done. Your setup adds " + juce::String (juce::roundToInt (latency * 1000.0)) + " ms: timing is now measured without it.";
        resultDetail = "Notes much quieter than the ones you just played are ignored from now on (" + juce::String (calibrationErrors.size()) + " notes heard).";
        resultColour = Palette::green;
    }
    else
    {
        result = "Only " + juce::String (calibrationErrors.size()) + " notes heard. Check the input on the Audio tab and try again.";
        resultDetail.clear();
        resultColour = Palette::gold;
    }
    resultStars = -1;
    // stop() reloads the piece, which clears the message: keep it
    const auto keepResult = result, keepDetail = resultDetail;
    const auto keepColour = resultColour;
    stop();
    result = keepResult;
    resultDetail = keepDetail;
    resultColour = keepColour;
    repaint();
}

void ReadingPage::notePlayed (const NoteEvent& e)
{
    liveMidi = e.midi;
    if (state == State::playing)
        judge.notePlayed (e);
    else if (state == State::calibrating && e.picked)
    {
        const double b = judge.beatAt (e.attackTime);
        const double k = std::round (b);
        if (k >= 0 && k < 8 && std::abs (b - k) < 0.45)
        {
            calibrationErrors.push_back (e.attackTime - judge.timeOfBeat (k));
            calibrationLevels.push_back (e.level);
        }
    }
}

void ReadingPage::chordPlayed (const ChordEvent& c)
{
    if (state == State::playing)
        judge.chordPlayed (c);
}

void ReadingPage::pitchChanged (const PitchFrame& f)
{
    if (board.isVisible())
        board.setLiveMidi (f.valid ? juce::roundToInt (f.midi) : -1);
}

void ReadingPage::updateBoard()
{
    const bool show = fretsToggle.getToggleState();
    board.setVisible (show);
    if (! show) return;
    std::vector<FretMark> marks;
    const int c = state == State::playing ? judge.cursor() : (piece.events.empty() ? -1 : 0);
    int k = c;
    while (k >= 0 && k < (int) piece.events.size() && piece.events[(size_t) k].rest()) ++k;
    if (k >= 0 && k < (int) piece.events.size())
        for (auto& n : piece.events[(size_t) k].notes)
        {
            const auto fp = reading::fingering (n.midi(), level().fret);
            marks.push_back ({ fp.string, fp.fret, n.name(), 1 });
        }
    board.setMarks (marks);
}

void ReadingPage::visibilityChanged()
{
    if (! isVisible() && state != State::idle)
        stop();
}

void ReadingPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (16, 12);
    auto left = r.removeFromLeft (300);
    drawPanel (g, left.toFloat());
    drawHeading (g, "Reading path", left.reduced (14, 8).removeFromTop (30), 19.0f);
    r.removeFromLeft (16);

    const auto& l = level();
    auto head = r.removeFromTop (124);
    g.setColour (Palette::dim);
    g.setFont (Fonts::ui (14.0f));
    g.drawText ("Level " + juce::String (l.number) + " of " + juce::String ((int) library.levels.size()) + utf ("  \xc2\xb7  ") + l.stage, head.removeFromTop (20), juce::Justification::centredLeft);
    g.setColour (Palette::gold);
    g.setFont (Fonts::ui (24.0f, true));
    g.drawText (l.title, head.removeFromTop (32), juce::Justification::centredLeft);
    g.setColour (Palette::text);
    g.setFont (Fonts::ui (15.5f));
    g.drawFittedText (l.focus, head.removeFromTop (40), juce::Justification::topLeft, 2, 1.0f);
    g.setColour (Palette::dim);
    g.setFont (Fonts::ui (14.0f));
    const double best = progress.bestTempo (l.key());
    g.drawFittedText (l.position + utf ("  \xc2\xb7  goal ") + juce::String (juce::roundToInt (l.targetBpm)) + " BPM"
                          + (best > 0 ? utf ("  \xc2\xb7  your best ") + juce::String (juce::roundToInt (best)) + " BPM" : juce::String())
                          + utf ("  \xc2\xb7  Tip: ") + l.tip,
                      head, juce::Justification::topLeft, 2, 1.0f);

    // under the staff: live score, then the result
    auto info = juce::Rectangle<int> (staff.getX(), staff.getBottom() + 8, staff.getWidth(), 64);
    const juce::String dot = utf ("  \xc2\xb7  ");
    if (state == State::playing)
    {
        g.setColour (Palette::text);
        g.setFont (Fonts::ui (18.0f, true));
        juce::String s = "Score " + juce::String (judge.score) + dot + "streak " + juce::String (judge.streak)
                       + dot + juce::String (judge.hits) + " of " + juce::String (judge.total);
        if (judge.wrongNotes > 0) s << dot << judge.wrongNotes << " wrong";
        if (judge.settings().waitMode) s << dot << "wait mode";
        g.drawText (s, info.removeFromTop (28), juce::Justification::centredLeft);
        if (juce::Time::getMillisecondCounter() < feedbackUntil && judge.feedback.isNotEmpty())
        {
            g.setColour (judge.feedback.startsWith ("A little") ? Palette::gold : Palette::red);
            g.setFont (Fonts::ui (17.0f));
            g.drawText (judge.feedback, info.removeFromTop (28), juce::Justification::centredLeft);
        }
    }
    else if (result.isNotEmpty())
    {
        auto top = info.removeFromTop (30);
        if (resultStars >= 0)
        {
            juce::String stars;
            for (int i = 0; i < 3; ++i) stars << utf (i < resultStars ? "\xe2\x98\x85" : "\xe2\x98\x86");
            g.setColour (Palette::gold);
            g.setFont (Fonts::music (26.0f));
            g.drawText (stars, top.removeFromLeft (100), juce::Justification::centredLeft);
        }
        g.setColour (resultColour);
        g.setFont (Fonts::ui (18.0f, true));
        g.drawFittedText (result, top, juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (Palette::dim);
        g.setFont (Fonts::ui (15.0f));
        g.drawFittedText (resultDetail, info.removeFromTop (28), juce::Justification::centredLeft, 1, 0.8f);
    }
    else
    {
        g.setColour (Palette::dim);
        g.setFont (Fonts::ui (15.0f));
        g.drawFittedText (piece.kind == "song" || piece.kind == "solo" || piece.kind == "chords"
                              ? piece.title + (piece.credit.isNotEmpty() ? " (" + piece.credit + ")" : juce::String()) + ". Press Start: one bar of clicks, then play what reaches the blue line."
                              : juce::String ("New music every time you press Start, so you are reading, not remembering. One bar of clicks, then play what reaches the blue line."),
                          info.removeFromTop (44), juce::Justification::topLeft, 2, 1.0f);
    }
}

void ReadingPage::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    auto left = r.removeFromLeft (300);
    listViewport.setBounds (left.reduced (8, 8).withTrimmedTop (36));
    const int w = listViewport.getWidth() - listViewport.getScrollBarThickness() - 4;
    int y = 0;
    listContent.heads.clear();
    juce::String stage;
    for (int i = 0; i < levelButtons.size(); ++i)
    {
        const auto& l = library.levels[(size_t) i];
        if (l.stage != stage)
        {
            stage = l.stage;
            listContent.heads.push_back ({ { 4, y + 4, w - 8, 26 }, stage });
            y += 32;
        }
        levelButtons[i]->setBounds (4, y, w - 8, 32);
        y += 36;
    }
    listContent.setSize (w, y + 8);

    r.removeFromLeft (16);
    r.removeFromTop (124);
    auto row1 = r.removeFromTop (34);
    startButton.setBounds (row1.removeFromRight (110).reduced (2));
    row1.removeFromRight (8);
    modeBox.setBounds (row1.removeFromRight (juce::jmin (290, row1.getWidth() / 2)).reduced (2));
    row1.removeFromRight (8);
    pieceBox.setBounds (row1.reduced (2));
    r.removeFromTop (6);

    auto row2 = r.removeFromTop (32);
    calibrateButton.setBounds (row2.removeFromRight (130).reduced (2));
    listenButton.setBounds (row2.removeFromRight (90).reduced (2));
    tempo.setBounds (row2.removeFromLeft (juce::jmin (240, row2.getWidth() / 3)).reduced (2));
    const int tw = row2.getWidth() / 4;
    for (auto* t : { &namesToggle, &fretsToggle, &clickToggle, &pickedToggle })
        t->setBounds (row2.removeFromLeft (t == &pickedToggle ? row2.getWidth() : tw).reduced (4, 0));
    r.removeFromTop (10);

    const bool showBoard = fretsToggle.getToggleState();
    const int boardH = showBoard ? juce::jlimit (110, 170, r.getHeight() / 4) : 0;
    const int staffH = juce::jlimit (150, 260, r.getHeight() - 72 - boardH - 8);
    staff.setBounds (r.removeFromTop (staffH));
    r.removeFromTop (72);   // score and results
    board.setBounds (r.removeFromTop (boardH));
    board.setVisible (showBoard);
}
