#pragma once
// Rec Audio και export. Δεν εξαρτάται από GUI/plugin.
//  - Το Rec Audio δεν γράφει αρχείο: το κομμάτι ζει στο Linear. Εδώ κρατιέται πότε γράφει, πόση ώρα, και το αυτόματο ξεκίνημα / σταμάτημα.
//  - Το export γράφει ό,τι βγαίνει από το master σε WAV ή MP3, μόνο όταν το ζητήσεις.
//  - Ο audio thread μόνο αντιγράφει το σήμα σε lock-free FIFO και μετρά peaks· όλα τα άλλα γίνονται σε background thread.
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>

class RecorderEngine : private juce::Thread
{
public:
    enum class State { Armed, Recording, Stopped };

    static constexpr double kThresholdDb = -40.0;
    static constexpr double kMaxTakeSeconds = 12.0 * 60.0;
    static constexpr double kAutoSilenceSeconds = 60.0;   // αυτόματο Rec Audio: ησυχία (χωρίς πλήκτρα και χωρίς ήχο) πριν κοπεί το κομμάτι

    RecorderEngine();
    ~RecorderEngine() override;

    void prepare (double sampleRate);                     // μόνο από prepareToPlay (όχι audio thread)
    void process (const juce::AudioBuffer<float>& master);   // audio thread: δεν αλλάζει το buffer

    // message thread
    void setFolder (const juce::File& f);                 // φάκελος του export
    juce::File getFolder() const;
    void pressButton();                                   // stop ή νέο take
    // αυτόματο Rec Audio: γράφει μόνο του όταν παίζεις (πλήκτρο ή ήχος) και κόβει το κομμάτι μετά από ησυχία
    void setAuto (bool on) { autoMode.store (on); notify(); }
    bool isAuto() const noexcept { return autoMode.load(); }
    // audio thread: όσο παίζει το κομμάτι του Linear το αυτόματο Rec Audio δεν ξεκινά νέα λήψη πάνω του. 2 = καθόλου, 1 = μόνο με πλήκτρο (σβήνει ακόμα ο ήχος του), 0 = κανονικά
    void holdAuto (int h) noexcept { autoHold.store (h, std::memory_order_relaxed); }
    void humanActivity() noexcept { lastActivity.store (framesPushed.load (std::memory_order_relaxed), std::memory_order_relaxed); }   // audio thread: νότα ή sustain από τον παίκτη

    State  getState() const noexcept        { return (State) state.load(); }
    bool   isTapeFull() const noexcept      { return tapeFull.load(); }
    double getElapsedSeconds() const noexcept { return (double) framesTaken.load() / juce::jmax (1.0, sampleRate.load()); }
    float  getPeakL() noexcept              { return peakL.exchange (0.0f); }
    float  getPeakR() noexcept              { return peakR.exchange (0.0f); }
    // export: ό,τι βγαίνει από το master από το exportStart ως το exportEnd. beginExport / cancelExport: message thread, τα άλλα: audio thread πριν από το process()
    enum class ExportState { Idle, Running, Done, Failed };
    static constexpr double kExportTailSeconds = 10.0;    // πόσο περιμένει το πολύ να σβήσει ο ήχος μετά το τέλος
    enum class Format { Wav, Mp3 };                       // WAV 24 bit ή MP3 320 kbps
    bool beginExport (Format = Format::Wav);
    void cancelExport()                     { if (getExport() == ExportState::Running) { exportCancel = true; notify(); } }
    void clearExport()                      { if (getExport() != ExportState::Running) exportSt = (int) ExportState::Idle; }
    ExportState getExport() const noexcept  { return (ExportState) exportSt.load(); }
    juce::File getExportFile() const;
    void exportStart() noexcept             { exportFrom = framesPushed.load(); }
    void exportTailStart() noexcept         { exportTail = framesPushed.load(); }
    void exportEnd() noexcept               { exportTo = framesPushed.load(); }

    static juce::File makeTakeBase (const juce::File& folder, juce::Time t);

private:
    class WavWriter;
    struct Sink;                                // πού γράφει το export
    class WavSink; class Mp3Sink;

    void run() override;
    void workerStep();
    void startTake();
    void finishTake (bool full);
    void resetArmed();
    void exportChunk (const float* l, const float* r, int n);
    void dropExport (ExportState next);

    // FIFO audio → worker
    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> fifoBuf;
    std::atomic<int> dropped { 0 };
    std::atomic<int64_t> framesPushed { 0 };
    int64_t framesConsumed = 0;                 // μόνο worker

    std::unique_ptr<Sink> exportWriter;
    juce::File exportPart, exportFile;
    std::vector<float> exportL, exportR;
    int exportDropped = 0;
    std::atomic<int> exportSt { (int) ExportState::Idle };
    std::atomic<bool> exportCancel { false };
    std::atomic<int64_t> exportFrom { -1 }, exportTail { -1 }, exportTo { -1 };
    mutable juce::CriticalSection fileLock;
    juce::File folder;

    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<int> state { (int) State::Armed };
    std::atomic<bool> tapeFull { false };
    std::atomic<int64_t> framesTaken { 0 };
    std::atomic<bool> pressRequested { false };
    std::atomic<bool> autoMode { false };
    std::atomic<int> autoHold { 0 };
    std::atomic<int64_t> lastActivity { -1 };
    int64_t lastLive = 0, lastActSeen = -1;     // μόνο worker: τελευταίο frame με ήχο ή πλήκτρο
    std::atomic<bool> prepared { false };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };

    int64_t maxFrames = 0;
    juce::AudioBuffer<float> chunk;
    float thresholdLin = 0.01f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecorderEngine)
};
