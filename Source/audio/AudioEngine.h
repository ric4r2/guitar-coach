#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include "core/InputAnalyzer.h"
#include "core/GuitarVoice.h"
#include "core/Metronome.h"
#include "core/BackingTrack.h"
#include "core/MonitorTone.h"
#include <array>

// The audio side of the app: listens to the guitar (pitch and note detection on its own thread),
// and plays example notes and the metronome. One AudioDeviceManager for the whole app.
class AudioEngine : private juce::AudioIODeviceCallback,
                    private juce::Thread,
                    private juce::ChangeListener
{
public:
    AudioEngine();
    ~AudioEngine() override;

    // Opens the audio device: the saved setup, or the Audient iD14 (ASIO first) at 48 kHz.
    void startAudio();
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }
    juce::String describeDevice() const;

    // input
    PitchFrame getPitch() const { return analyzer.getLatest(); }
    bool popNote (NoteEvent& e);                // notes played since the last call
    bool popOnset (double& seconds) { return analyzer.popOnset (seconds); }   // attacks, for rhythm tapping
    float takeInputPeak() { return analyzer.takeInputPeak(); }
    bool popChord (ChordEvent& e) { return analyzer.popChord (e); }   // strums, when chord detection is on
    void setChordDetection (bool on) { analyzer.chordsEnabled.store (on); }
    void setMinNoteLevel (float rms) { analyzer.minNoteLevel.store (rms); }
    float getMinNoteLevel() const { return analyzer.minNoteLevel.load(); }
    // the input clock, in seconds: what note and chord times are measured in. Falls back to the wall clock
    // when no device is running, so timing code works the same either way.
    double clockSeconds() const;
    bool isRunning() const { return prepared.load(); }
    void setNoteGate (float g) { analyzer.noteGate.store (g); }
    float getNoteGate() const { return analyzer.noteGate.load(); }
    void setInputChannel (int channel);         // -1 = all active inputs mixed, otherwise 0-based active input
    int getInputChannel() const { return inputChannel.load(); }

    // output
    void playNote (int midi, double delaySeconds = 0.0, double durationSeconds = 1.5, float velocity = 0.8f);
    // a bent note: starts at midi, glides by bendSemitones (negative = release) after bendAfterSeconds
    void playBentNote (int midi, double delaySeconds, double durationSeconds, float bendSemitones, double bendAfterSeconds, float velocity = 0.8f);
    void playSequence (const std::vector<int>& midis, double gapSeconds = 0.75, double durationSeconds = 1.2);
    void stopNotes();

    std::atomic<bool> metronomeOn { false };
    std::atomic<float> metronomeBpm { 80.0f };
    std::atomic<int> metronomeBeats { 4 };
    std::atomic<float> metronomeVolume { 7.0f };   // 0..10
    int getMetronomePulse() const { return metronome.getPulse(); }

    std::atomic<float> outputVolume { 0.8f };

    // hearing your own guitar through the app (the input sent to the output)
    std::atomic<bool> monitorOn { true };
    std::atomic<float> monitorVolume { 0.7f };   // 0..1
    std::atomic<bool> monitorWarm { true };      // clean-amp colour instead of dry

    // blues backing tracks
    BackingTrack& getBacking() { return backing; }

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void run() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void saveDeviceState();
    static juce::File settingsFile();

    juce::AudioDeviceManager deviceManager;
    InputAnalyzer analyzer;
    std::atomic<int> inputChannel { -1 };
    std::vector<float> monoIn, mixOut;

    struct NoteCommand { int midi; float velocity; int delaySamples; int durationSamples; float bend = 0.0f; int bendAfterSamples = 0; };
    juce::AbstractFifo commandFifo { 128 };
    std::array<NoteCommand, 128> commands {};
    std::array<NoteCommand, 64> pending {};
    int numPending = 0;
    std::atomic<bool> stopRequested { false };

    juce::AbstractFifo noteFifo { 64 };
    std::array<NoteEvent, 64> notes {};

    std::array<GuitarVoice, 8> voices;
    int nextVoice = 0;
    Metronome metronome;
    BackingTrack backing;
    MonitorTone monitorTone;
    float monitorGain = 0.0f;   // smoothed, audio thread
    double sampleRate = 48000.0;
    std::atomic<bool> prepared { false };
    bool started = false;
};
