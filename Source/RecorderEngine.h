#pragma once
// Μηχανή εγγραφής (Rec Audio). Δεν εξαρτάται από GUI/plugin.
//  - Ο audio thread μόνο αντιγράφει το σήμα σε lock-free FIFO και μετρά peaks.
//  - Το Rec Audio δεν γράφει αρχείο (kAutoWav): το κομμάτι ζει στο Linear. WAV (24-bit, στερεοφωνικό) γράφει μόνο το export, όταν το ζητήσεις.
//  - Ένας background thread ανιχνεύει ήχο, μετρά τη λήψη και γράφει το αρχείο του export.
//    Το zip με ένα WAV και ένα MIDI ανά block (stems για το Ableton Live) είναι κλειστό, βλ. kStemsZip.
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>

class RecorderEngine : private juce::Thread
{
public:
    enum class State { Armed, Recording, Stopped, Error };

    static constexpr bool   kAutoWav = false;             // true = όπως παλιά, κάθε λήψη αφήνει μόνη της ένα WAV στον φάκελο
    static constexpr bool   kStemsZip = false;            // true = όπως παλιά, και ένα zip με WAV / MIDI ανά block
    static constexpr int    kStems = 16;                  // ένα stem ανά block
    static constexpr int    kChannels = 2 + 2 * kStems;   // master L/R + stems L/R
    static constexpr double kThresholdDb = -40.0;
    static constexpr double kPreRollSeconds = 0.5;
    static constexpr double kMaxTakeSeconds = 12.0 * 60.0;
    static constexpr double kAutoSilenceSeconds = 60.0;   // αυτόματο Rec Audio: ησυχία (χωρίς πλήκτρα και χωρίς ήχο) πριν κοπεί το κομμάτι
    static constexpr double kAutoTailSeconds = 3.0;       // πόση ησυχία μένει στο τέλος του κομματιού
    static constexpr double kAutoMinSeconds = 8.0;        // πιο σύντομο από αυτό δεν αποθηκεύεται (τυχαίο πάτημα)
    static constexpr int    kSyncSeconds = 2;             // κάθε πόσα δευτερόλεπτα ενημερώνεται η κεφαλίδα του WAV

    RecorderEngine();
    ~RecorderEngine() override;

    // μόνο από prepareToPlay (όχι audio thread)
    void prepare (double sampleRate);
    void release();

    // audio thread: δεν αλλάζει τα buffers. stems: 2*kStems κανάλια (L/R ανά block), stemMask: ποια blocks έχουν ήχο
    void process (const juce::AudioBuffer<float>& master, const juce::AudioBuffer<float>& stems, uint32_t stemMask);

    // message thread
    void setFolder (const juce::File& f);
    juce::File getFolder() const;
    void pressButton();                                  // stop ή νέο take
    // αυτόματο Rec Audio: γράφει μόνο του όταν παίζεις (πλήκτρο ή ήχος) και κόβει το κομμάτι μετά από ησυχία
    void setAuto (bool on) { autoMode.store (on); notify(); }
    bool isAuto() const noexcept { return autoMode.load(); }
    // audio thread: όσο παίζει το κομμάτι του Linear το αυτόματο Rec Audio δεν ξεκινά νέα λήψη πάνω του. 2 = καθόλου, 1 = μόνο με πλήκτρο (σβήνει ακόμα ο ήχος του), 0 = κανονικά
    void holdAuto (int h) noexcept { autoHold.store (h, std::memory_order_relaxed); }
    void humanActivity() noexcept { lastActivity.store (framesPushed.load (std::memory_order_relaxed), std::memory_order_relaxed); }   // audio thread: νότα ή sustain από τον παίκτη

    // audio thread: τα MIDI που παίρνει κάθε block (νότες, CC, pitch bend) κατά τη λήψη· πάνε στο zip ως Block NN.mid
    void setTempo (double bpm) noexcept { tempoBpm.store (bpm, std::memory_order_relaxed); }
    void recordMidi (int block, const juce::MidiBuffer& events);
    // audio thread: κατάσταση ανά block στην αρχή κάθε block ήχου· οι αλλαγές γράφονται ως γεγονότα (flow_paint.json)
    void trackState (double bpm, const int* off, const int* stopped, const int* muteMask, int scene);
    // message thread: στιγμιότυπο πληροφοριών (όνομα plugin, ομάδα, loop, fx κ.λπ.) για το flow_paint.json
    void setInfo (const juce::var& v) { const juce::ScopedLock sl (infoLock); infoLatest = v; }
    State  getState() const noexcept        { return (State) state.load(); }
    bool   isTapeFull() const noexcept      { return tapeFull.load(); }
    double getElapsedSeconds() const noexcept { return (double) framesWritten.load() / juce::jmax (1.0, sampleRate.load()); }
    float  getPeakL() noexcept              { return peakL.exchange (0.0f); }
    float  getPeakR() noexcept              { return peakR.exchange (0.0f); }
    juce::File getCurrentFile() const;
    int    getDroppedFrames() const noexcept { return dropped.load(); }
    bool   isZipping() const noexcept       { return zipping.load(); }

    // export: ό,τι βγαίνει από το master από το exportStart ως το exportEnd. beginExport / cancelExport: message thread, τα άλλα: audio thread πριν από το process()
    enum class ExportState { Idle, Running, Done, Failed };
    static constexpr double kExportTailSeconds = 10.0;    // πόσο περιμένει το πολύ να σβήσει ο ήχος μετά το τέλος
    bool beginExport();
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

    void run() override;
    void workerStep();
    void startTake (int backFrames = 0);
    void finishTake (bool full);
    void finishAuto (bool full);
    void enterError();
    void resetArmed();
    void startWorker();
    void stopWorker();
    bool writeRange (const juce::AudioBuffer<float>& src, int start, int n);
    void closeWriters (bool& ok);
    void packZip();
    void drainMidi();
    void drainInfo (bool atStart);
    juce::var buildPaintJson();
    bool writeMidiFile (int block, const juce::File& f);

    // FIFO audio → worker
    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> fifoBuf;
    std::atomic<int> dropped { 0 };
    std::atomic<uint32_t> stemMaskNow { 0 };

    // MIDI audio thread → worker. frame = θέση στη ροή του FIFO ήχου (ίδια χρονική βάση με το WAV)
    struct MidiEv { int64_t frame = 0; uint8_t block = 0, b0 = 0, b1 = 0, b2 = 0; };
    juce::AbstractFifo midiFifo { 1 };
    std::vector<MidiEv> midiRing;
    std::atomic<int64_t> framesPushed { 0 };
    std::atomic<double> tempoBpm { 120.0 };
    std::atomic<int> midiDropped { 0 };
    int64_t framesConsumed = 0, takeStartFrame = 0;   // μόνο worker
    double takeBpm = 120.0;
    std::vector<MidiEv> takeMidi[kStems];
    juce::File midiFile[kStems];

    // γεγονότα κατάστασης audio thread → worker (ίδια χρονική βάση)
    struct InfoEv { int64_t frame = 0; uint8_t type = 0, block = 0; int32_t iv = 0; float fv = 0.0f; };   // type: 0 tempo, 1 off, 2 mute, 3 stop, 4 σκηνή
    juce::AbstractFifo infoFifo { 1 };
    std::vector<InfoEv> infoRing;
    double lastBpm = -1.0;                                         // μόνο audio thread
    int lastOff[kStems], lastStop[kStems], lastMute[kStems], lastScene = -1;
    double curBpm = 120.0; int curOff[kStems] = {}, curStop[kStems] = {}, curMute[kStems] = {}, curScene = 0;   // μόνο worker: κατάσταση μέχρι τώρα
    double initBpm = 120.0; int initOff[kStems] = {}, initStop[kStems] = {}, initMute[kStems] = {}, initScene = 0;   // κατάσταση στο πρώτο sample του take
    std::vector<InfoEv> takeInfo;
    float takeStemPeak[kStems] = {};
    juce::CriticalSection infoLock;
    juce::var infoLatest, infoStart, infoEnd;
    juce::Time takeStartTime;
    int64_t takeLength = 0;

    // pre-roll (μόνο worker)
    juce::AudioBuffer<float> preRoll;
    int preRollLen = 0, preRollPos = 0, preRollFilled = 0;

    std::unique_ptr<WavWriter> writer;
    bool taking = false;                        // γράφεται λήψη (με ή χωρίς αρχείο)

    void exportChunk (const float* l, const float* r, int n);
    void dropExport (ExportState next);
    std::unique_ptr<WavWriter> exportWriter;
    juce::File exportPart, exportFile;
    std::vector<float> exportL, exportR;
    int exportDropped = 0;
    std::atomic<int> exportSt { (int) ExportState::Idle };
    std::atomic<bool> exportCancel { false };
    std::atomic<int64_t> exportFrom { -1 }, exportTail { -1 }, exportTo { -1 };
    std::unique_ptr<WavWriter> stemWriter[kStems];
    juce::File masterFile, stemFile[kStems], zipFile;
    uint32_t takeMask = 0;
    juce::File currentFile;
    mutable juce::CriticalSection fileLock;
    juce::File folder;

    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<int> state { (int) State::Armed };
    std::atomic<bool> tapeFull { false };
    std::atomic<bool> zipping { false };
    std::atomic<int64_t> framesWritten { 0 };
    std::atomic<bool> pressRequested { false };
    std::atomic<bool> autoMode { false };
    std::atomic<int> autoHold { 0 };
    std::atomic<int64_t> lastActivity { -1 };
    int64_t lastLive = 0, lastActSeen = -1;     // μόνο worker: τελευταίο frame με ήχο ή πλήκτρο
    std::vector<MidiEv> pendMidi;               // MIDI πριν ξεκινήσει αυτόματο take (για να μην χαθούν οι πρώτες νότες)
    std::atomic<bool> prepared { false };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };

    int64_t maxFrames = 0, framesSinceSync = 0;
    juce::AudioBuffer<float> chunk;
    float thresholdLin = 0.01f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecorderEngine)
};
