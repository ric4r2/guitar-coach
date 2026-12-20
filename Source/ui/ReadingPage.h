#pragma once
#include "ExerciseView.h"
#include "core/Reading.h"

// The music moving right to left past a play line, like a rhythm game, but written as real notation:
// clef, key signature and time signature stay put on the left, bar lines and accidentals as in print.
class ReadingStaff : public StaffView
{
public:
    void setPiece (const reading::Piece* piece, const std::vector<reading::Judge::Mark>* marks);
    void setPosition (double beatAtPlayLine) { position = beatAtPlayLine; repaint(); }
    void setCursor (int eventIndex) { cursor = eventIndex; }
    void setHints (bool noteNames, bool frets, int positionFret) { hintNames = noteNames; hintFrets = frets; fret = positionFret; repaint(); }
    void setCountIn (int beatsLeft) { countIn = beatsLeft; }
    void setFlash (int eventIndex, juce::uint32 until) { flashIndex = eventIndex; flashUntil = until; }
    float playLineX() const;
    float pixelsPerBeat() const;
    float xForBeatAt (double beat) const { return playLineX() + (float) (beat - position) * pixelsPerBeat(); }
    void paint (juce::Graphics&) override;
    // between runs: drag or scroll to look back over the music (and the marks of the last run)
    void setScrollable (bool s) { scrollable = s; setMouseCursor (s ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseDown (const juce::MouseEvent&) override { dragStart = position; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    double getPosition() const { return position; }

private:
    bool scrollable = true;
    double dragStart = 0.0;
    void scrollTo (double beat);
    const reading::Piece* piece = nullptr;
    const std::vector<reading::Judge::Mark>* marks = nullptr;
    std::vector<std::vector<int>> shownAcc;   // per event, per note: the accidental to print (99 = none)
    double position = -2.0;
    int cursor = -1, countIn = 0, fret = 0, flashIndex = -1;
    juce::uint32 flashUntil = 0;
    bool hintNames = false, hintFrets = false;
    float panelRight() const;
    juce::Colour colourFor (int eventIndex) const;
    void drawRest (juce::Graphics&, float x, double length) const;
};

class ReadingPage : public juce::Component, public LiveInput, private juce::Timer
{
    friend struct PathTester;   // Tests/Paths.cpp drives every screen
public:
    ReadingPage (AudioEngine&, Progress&);
    ~ReadingPage() override;

    void notePlayed (const NoteEvent&) override;
    void chordPlayed (const ChordEvent&) override;
    void pitchChanged (const PitchFrame&) override;

    void selectLevel (int index);
    void selectLevelById (const juce::String& id);
    int currentLevelIndex() const { return levelIndex; }
    const reading::Library& getLibrary() const { return library; }
    std::function<void()> onProgressChanged;
    std::function<double()> clock;            // seconds; the engine's input clock by default (tests set their own)

    void start();                             // with the chosen piece, mode and tempo
    void stop();

    // for the snapshot tool
    void selectPieceIndex (int index) { pieceBox.setSelectedItemIndex (index, juce::sendNotificationSync); }
    void setWaitMode (bool wait) { modeBox.setSelectedId (wait ? 2 : 1, juce::sendNotificationSync); }
    void setHintsShown (bool names, bool frets)
    {
        namesToggle.setToggleState (names, juce::sendNotificationSync);
        fretsToggle.setToggleState (frets, juce::sendNotificationSync);
        staff.setHints (names, frets, level().fret);
        resized();
        updateBoard();
    }
    void tick() { timerCallback(); }
    const reading::Piece& getPiece() const { return piece; }
    const reading::Judge& getJudge() const { return judge; }
    void visibilityChanged() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    AudioEngine& engine;
    Progress& progress;
    reading::Library library;
    juce::Random rng;
    int levelIndex = 0;

    struct ListContent : juce::Component
    {
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> heads;
        void paint (juce::Graphics& g) override { for (auto& [area, title] : heads) drawHeading (g, title, area, 16.0f); }
    };
    ListContent listContent;
    juce::Viewport listViewport;
    juce::OwnedArray<juce::TextButton> levelButtons;

    juce::ComboBox pieceBox, modeBox;
    juce::Slider tempo;
    juce::ToggleButton namesToggle { "Note names" }, fretsToggle { "Frets" }, clickToggle { "Click" }, pickedToggle { "Picked notes only" };
    juce::TextButton startButton { "Start" }, listenButton { "Listen" }, calibrateButton { "Check timing" };
    ReadingStaff staff;
    FretboardView board;

    enum class State { idle, playing, listening, calibrating };
    State state = State::idle;
    reading::Piece piece;
    reading::Judge judge;
    juce::String pieceKey;                    // the progress key this attempt counts for
    double startTime = 0.0, nextClickBeat = 0.0, endBeat = 0.0, displayBeat = -2.0;
    int countInBeats = 4, nextListenEvent = 0;
    std::vector<double> calibrationErrors;
    std::vector<float> calibrationLevels;
    juce::String result, resultDetail;
    juce::Colour resultColour;
    int resultStars = -1;
    juce::uint32 feedbackUntil = 0, lastFeedbackSerial = 0;
    int liveMidi = -1;

    const reading::Level& level() const { return library.levels[(size_t) levelIndex]; }
    double now() const { return clock ? clock() : engine.clockSeconds(); }
    void refreshList();
    void refreshPieces();
    void loadPiece();                         // the chosen entry of pieceBox into `piece`
    void finish();
    void finishCalibration();
    void startCalibration();
    void startListening();
    void scheduleClicks (double t);
    void updateBoard();
    juce::String levelStatus (const reading::Level&) const;
    void timerCallback() override;
};
