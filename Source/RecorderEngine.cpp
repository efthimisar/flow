#include "RecorderEngine.h"
#include <cmath>
#include <algorithm>
#include "ThirdParty/lame/lame.h"

// ---------------------------------------------------------------- WAV 24-bit με κεφαλίδα που ενημερώνεται τακτικά
class RecorderEngine::WavWriter
{
public:
    WavWriter (const juce::File& f, double sr) : stream (f), sampleRate ((uint32_t) std::lround (sr))
    {
        if (stream.failedToOpen()) return;
        stream.setPosition (0);
        stream.truncate();
        writeHeader (0);
    }

    bool ok() const { return ! stream.failedToOpen() && stream.getStatus().wasOk(); }

    bool write (const float* l, const float* r, int n)
    {
        bytes.ensureSize ((size_t) n * 6, false);
        auto* p = static_cast<uint8_t*> (bytes.getData());
        auto conv = [&p] (float v)
        {
            const float c = juce::jlimit (-1.0f, 1.0f, v);
            const int32_t s = (int32_t) std::lrintf (c * 8388607.0f);
            *p++ = (uint8_t) (s & 0xff); *p++ = (uint8_t) ((s >> 8) & 0xff); *p++ = (uint8_t) ((s >> 16) & 0xff);
        };
        for (int i = 0; i < n; ++i) { conv (l[i]); conv (r[i]); }
        if (! stream.write (bytes.getData(), (size_t) n * 6)) return false;
        dataBytes += (uint64_t) n * 6;
        return true;
    }

    // γράφει τα πραγματικά μεγέθη στην κεφαλίδα (ασφαλές ακόμη κι αν το host κρασάρει μετά)
    bool sync()
    {
        const auto pos = stream.getPosition();
        const bool a = writeHeader ((uint32_t) juce::jmin<uint64_t> (dataBytes, 0xffffffffu - 36));
        const bool b = stream.setPosition (pos);
        stream.flush();
        return a && b && stream.getStatus().wasOk();
    }

private:
    bool writeHeader (uint32_t dataSize)
    {
        if (! stream.setPosition (0)) return false;
        stream.write ("RIFF", 4);  stream.writeInt (36 + (int) dataSize);
        stream.write ("WAVE", 4);  stream.write ("fmt ", 4);
        stream.writeInt (16);      stream.writeShort (1);          // PCM
        stream.writeShort (2);     stream.writeInt ((int) sampleRate);
        stream.writeInt ((int) (sampleRate * 6)); stream.writeShort (6); stream.writeShort (24);
        stream.write ("data", 4);  stream.writeInt ((int) dataSize);
        return stream.getStatus().wasOk();
    }

    juce::FileOutputStream stream;
    uint32_t sampleRate;
    uint64_t dataBytes = 0;
    juce::MemoryBlock bytes;
};

// ---------------------------------------------------------------- τα αρχεία του export
struct RecorderEngine::Sink
{
    virtual ~Sink() = default;
    virtual bool ok() const = 0;
    virtual bool write (const float* l, const float* r, int n) = 0;
    virtual bool finish() = 0;                  // κλείνει το αρχείο ολόκληρο
};
class RecorderEngine::WavSink : public Sink
{
public:
    WavSink (const juce::File& f, double sr) : w (f, sr) {}
    bool ok() const override { return w.ok(); }
    bool write (const float* l, const float* r, int n) override { return w.write (l, r, n); }
    bool finish() override { return w.sync(); }
private:
    WavWriter w;
};
// MP3 320 kbps, στερεοφωνικό, με το LAME. Πάνω από 48 kHz το MP3 δεν πάει: κατεβαίνει στο μισό
class RecorderEngine::Mp3Sink : public Sink
{
public:
    Mp3Sink (const juce::File& f, double sr) : stream (f)
    {
        if (stream.failedToOpen()) return;
        stream.setPosition (0); stream.truncate();
        g = lame_init();
        if (g == nullptr) return;
        int out = (int) std::lround (sr);
        while (out > 48000) out /= 2;
        lame_set_num_channels (g, 2);
        lame_set_in_samplerate (g, (int) std::lround (sr));
        lame_set_out_samplerate (g, out);
        lame_set_mode (g, JOINT_STEREO);
        lame_set_VBR (g, vbr_off);
        lame_set_brate (g, 320);
        lame_set_quality (g, 2);
        lame_set_write_id3tag_automatic (g, 0);
        ready = lame_init_params (g) >= 0;
    }
    ~Mp3Sink() override { if (g != nullptr) lame_close (g); }
    bool ok() const override { return ready && stream.getStatus().wasOk(); }
    bool write (const float* l, const float* r, int n) override
    {
        a.resize ((size_t) n); b.resize ((size_t) n);
        auto safe = [] (float v) { return std::isfinite (v) ? juce::jlimit (-1.0f, 1.0f, v) : 0.0f; };
        for (size_t i = 0; i < (size_t) n; ++i) { a[i] = safe (l[i]); b[i] = safe (r[i]); }
        bytes.resize ((size_t) (n + n / 2 + 7200 + 1024));
        return put (lame_encode_buffer_ieee_float (g, a.data(), b.data(), n, bytes.data(), (int) bytes.size()));
    }
    bool finish() override
    {
        bytes.resize (1 << 16);
        if (! put (lame_encode_flush (g, bytes.data(), (int) bytes.size()))) return false;
        const auto tag = lame_get_lametag_frame (g, bytes.data(), bytes.size());      // ακριβές μήκος: χωρίς κενό στην αρχή και στο τέλος
        if (tag > 0 && tag <= bytes.size() && (! stream.setPosition (0) || ! stream.write (bytes.data(), tag))) return false;
        stream.flush();
        return stream.getStatus().wasOk();
    }
private:
    bool put (int k) { return k >= 0 && (k == 0 || stream.write (bytes.data(), (size_t) k)); }
    juce::FileOutputStream stream;
    lame_global_flags* g = nullptr;
    bool ready = false;
    std::vector<float> a, b;
    std::vector<unsigned char> bytes;
};

// ---------------------------------------------------------------- RecorderEngine
RecorderEngine::RecorderEngine() : juce::Thread ("FlowRecorder") {}

RecorderEngine::~RecorderEngine()
{
    stopThread (30000);
    dropExport (ExportState::Idle);
}

void RecorderEngine::prepare (double sr)
{
    if (prepared.load() && std::abs (sr - sampleRate.load()) < 0.5) return;   // ίδιο sample rate: συνεχίζουμε

    const bool wasPrepared = prepared.exchange (false);
    stopThread (30000);
    if (wasPrepared)   // άλλαξε το sample rate: μια λήψη ή ένα export δεν συνεχίζει στη μέση
    {
        dropExport (ExportState::Failed);
        if (getState() == State::Recording) resetArmed();
    }

    sampleRate = sr;
    const int cap = (int) std::ceil (4.0 * sr);
    fifo.setTotalSize (cap);
    fifo.reset();
    fifoBuf.setSize (2, cap);
    fifoBuf.clear();
    framesPushed = 0; framesConsumed = 0;
    lastActivity.store (-1); lastActSeen = -1; lastLive = 0;
    chunk.setSize (2, 4096);
    maxFrames = (int64_t) std::llround (kMaxTakeSeconds * sr);
    thresholdLin = (float) std::pow (10.0, kThresholdDb / 20.0);
    if (getState() == State::Armed) framesTaken = 0;

    prepared = true;
    startThread (juce::Thread::Priority::normal);
}

static void raisePeak (std::atomic<float>& a, float v) { if (v > a.load (std::memory_order_relaxed)) a.store (v, std::memory_order_relaxed); }

void RecorderEngine::process (const juce::AudioBuffer<float>& buffer)
{
    if (! prepared.load (std::memory_order_acquire)) return;
    const int n = buffer.getNumSamples(), nCh = buffer.getNumChannels();
    if (n <= 0 || nCh <= 0) return;

    const int chR = nCh > 1 ? 1 : 0;
    raisePeak (peakL, buffer.getMagnitude (0, 0, n));
    raisePeak (peakR, buffer.getMagnitude (chR, 0, n));

    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    if (n1 + n2 < n) { dropped.fetch_add (n); return; }                     // γεμάτο FIFO (π.χ. κόλλησε ο δίσκος)
    for (int c = 0; c < 2; ++c)
    {
        const float* src = buffer.getReadPointer (c == 0 ? 0 : chR);
        if (n1 > 0) fifoBuf.copyFrom (c, s1, src, n1);
        if (n2 > 0) fifoBuf.copyFrom (c, s2, src + n1, n2);
    }
    fifo.finishedWrite (n1 + n2);
    framesPushed.fetch_add (n, std::memory_order_relaxed);
}

void RecorderEngine::setFolder (const juce::File& f) { const juce::ScopedLock sl (fileLock); folder = f; }
juce::File RecorderEngine::getFolder() const          { const juce::ScopedLock sl (fileLock); return folder; }
void RecorderEngine::pressButton()                    { pressRequested = true; notify(); }

juce::File RecorderEngine::makeTakeBase (const juce::File& dir, juce::Time t)
{
    const auto base = "Flow_" + t.formatted ("%Y-%m-%d_%H-%M");
    auto f = dir.getChildFile (base);
    for (int i = 2; (f.withFileExtension ("zip").exists() || f.withFileExtension ("wav").exists() || f.withFileExtension ("mp3").exists()) && i < 1000; ++i)
        f = dir.getChildFile (base + "_" + juce::String (i).paddedLeft ('0', 2));
    return f;
}

// ---------------------------------------------------------------- worker
void RecorderEngine::run()
{
    while (! threadShouldExit())
    {
        workerStep();
        wait (8);
    }
}

void RecorderEngine::resetArmed()
{
    framesTaken = 0;
    tapeFull = false;
    state = (int) State::Armed;
}

void RecorderEngine::startTake()
{
    framesTaken = 0;
    tapeFull = false;
    state = (int) State::Recording;
}

void RecorderEngine::finishTake (bool full)   // στο αυτόματο οπλίζει ξανά: το επόμενο κομμάτι ξεκινά με τον επόμενο ήχο
{
    tapeFull = full;
    state = (int) State::Stopped;
    if (autoMode.load()) resetArmed();
}

void RecorderEngine::workerStep()
{
    if (pressRequested.exchange (false))
    {
        if (getState() == State::Recording) finishTake (false);
        else startTake();                                  // ξεκινά αμέσως στο πάτημα, όχι με τον πρώτο ήχο
    }

    if (exportCancel.exchange (false)) dropExport (ExportState::Idle);
    for (;;)
    {
        const int ready = fifo.getNumReady();
        if (ready <= 0) break;
        const int n = juce::jmin (ready, chunk.getNumSamples());
        int s1, n1, s2, n2;
        fifo.prepareToRead (n, s1, n1, s2, n2);
        for (int c = 0; c < 2; ++c)
        {
            if (n1 > 0) chunk.copyFrom (c, 0, fifoBuf, c, s1, n1);
            if (n2 > 0) chunk.copyFrom (c, n1, fifoBuf, c, s2, n2);
        }
        fifo.finishedRead (n1 + n2);
        const int cnt = n1 + n2;
        framesConsumed += cnt;
        exportChunk (chunk.getReadPointer (0), chunk.getReadPointer (1), cnt);

        if (autoMode.load())
        {
            // ήχος πάνω από το όριο ή νέα νότα/sustain από τον παίκτη = παίζεις· αλλιώς ησυχία
            bool live = chunk.getMagnitude (0, 0, cnt) > thresholdLin || chunk.getMagnitude (1, 0, cnt) > thresholdLin;
            const int64_t act = lastActivity.load (std::memory_order_relaxed);
            const bool key = act > lastActSeen;
            if (key) { lastActSeen = act; live = true; }
            const int keep = autoHold.load (std::memory_order_relaxed);
            if (live) lastLive = framesConsumed;
            if (getState() == State::Armed && live && (keep == 0 || (keep == 1 && key))) startTake();   // ξεκινά με το πρώτο πλήκτρο ή ήχο
        }

        if (getState() != State::Recording) continue;
        framesTaken = juce::jmin (maxFrames, framesTaken.load() + cnt);
        if (framesTaken.load() >= maxFrames) finishTake (true);                        // TAPE FULL στα 12:00
        else if (autoMode.load() && framesConsumed - lastLive >= (int64_t) (kAutoSilenceSeconds * sampleRate.load())) finishTake (false);
    }
}

// ---------------------------------------------------------------- export του κομματιού: μόνο όταν το ζητήσεις
// Γράφει σε προσωρινό αρχείο· το WAV εμφανίζεται στον φάκελο μόνο ολόκληρο.
bool RecorderEngine::beginExport (Format format)
{
    if (getExport() == ExportState::Running || ! prepared.load()) return false;
    const juce::File dir = getFolder();
    if (! dir.createDirectory().wasOk() || ! dir.hasWriteAccess()) return false;
    const auto target = makeTakeBase (dir, juce::Time::getCurrentTime()).withFileExtension (format == Format::Mp3 ? "mp3" : "wav");
    exportPart = dir.getChildFile ("." + target.getFileName() + ".part");
    std::unique_ptr<Sink> w;
    if (format == Format::Mp3) w = std::make_unique<Mp3Sink> (exportPart, sampleRate.load()); else w = std::make_unique<WavSink> (exportPart, sampleRate.load());
    if (! w->ok()) { w.reset(); exportPart.deleteFile(); return false; }
    { const juce::ScopedLock sl (fileLock); exportFile = target; }
    exportWriter = std::move (w);               // ο worker δεν το αγγίζει πριν γίνει Running
    exportFrom = exportTail = exportTo = -1; exportDropped = dropped.load(); exportCancel = false;
    exportSt = (int) ExportState::Running;
    return true;
}
juce::File RecorderEngine::getExportFile() const { const juce::ScopedLock sl (fileLock); return exportFile; }

void RecorderEngine::dropExport (ExportState next)
{
    if (getExport() != ExportState::Running) return;
    exportWriter.reset();
    exportPart.deleteFile();
    exportSt = (int) next;
}

void RecorderEngine::exportChunk (const float* l, const float* r, int n)
{
    if (getExport() != ExportState::Running) return;
    const int64_t a = framesConsumed - n, from = exportFrom.load(), tail = exportTail.load(), to = exportTo.load();
    if (dropped.load() != exportDropped) { dropExport (ExportState::Failed); return; }   // έχασε ήχο: καλύτερα κανένα αρχείο παρά ένα με κενό
    if (from < 0) return;
    const int s = (int) juce::jlimit<int64_t> (0, n, from - a), e = to < 0 ? n : (int) juce::jlimit<int64_t> (0, n, to - a);
    if (e > s)
    {
        bool ok = true;
        const int64_t fade0 = tail < 0 ? -1 : tail + (int64_t) ((kExportTailSeconds - 1.0) * sampleRate.load());
        if (fade0 >= 0 && a + e > fade0)        // ουρά που δεν σβήνει μόνη της: χαμηλώνει στο τελευταίο δευτερόλεπτο
        {
            exportL.assign (l + s, l + e); exportR.assign (r + s, r + e);
            for (int i = 0; i < e - s; ++i)
            {
                const float g = (float) juce::jlimit (0.0, 1.0, 1.0 - (double) (a + s + i - fade0) / sampleRate.load());
                exportL[(size_t) i] *= g; exportR[(size_t) i] *= g;
            }
            ok = exportWriter->write (exportL.data(), exportR.data(), e - s);
        }
        else ok = exportWriter->write (l + s, r + s, e - s);
        if (! ok) { dropExport (ExportState::Failed); return; }
    }
    if (to >= 0 && framesConsumed >= to)
    {
        const bool ok = exportWriter->finish();
        exportWriter.reset();
        if (! ok || ! exportPart.moveFileTo (getExportFile())) { exportPart.deleteFile(); exportSt = (int) ExportState::Failed; return; }
        exportSt = (int) ExportState::Done;
    }
}
