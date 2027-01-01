#pragma once
// Ο ήχος του Audio In μέσα στο Linear. Τρία πράγματα:
//   LinearCapture  γράφει ό,τι ακούγεται στην είσοδο (και το Rec Audio-In loop) όσο γράφει το Rec Audio, πριν από τα εφέ της εισόδου
//   LinearSound    μια τελειωμένη ηχογράφηση. Δεν αλλάζει ποτέ: το κόψιμο και η μετακίνηση αλλάζουν μόνο τα κομμάτια (Clip) που δείχνουν πάνω της
//   LinearVoice    παίζει τα κομμάτια. Όπου δύο ενώνονται, το ένα σβήνει μέσα στο άλλο· μια απλή κοψιά δεν ακούγεται
#include <array>
#include <atomic>
#include <memory>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
#include "LinearPlayer.h"

namespace flow
{
struct LinearSound
{
    static constexpr int chunkSize = 65536;                       // δείγματα ανά κανάλι
    using Chunk = std::unique_ptr<int16_t[]>;                     // L R L R... · nullptr = σιωπή
    std::string name;
    double rate = 48000.0;
    juce::int64 first = 0, length = 0;                            // first: πού αρχίζει μέσα στο πρώτο κομμάτι μνήμης
    std::vector<Chunk> chunks;
    std::vector<uint8_t> peaks;                                   // 100 το δευτερόλεπτο, για την οθόνη

    static constexpr const char* pattern = "Flow-linear-*.flac";
    static juce::String newName() { return "Flow-linear-" + juce::Uuid().toString() + ".flac"; }
    static bool isOurs (const juce::String& n) { return n.startsWith ("Flow-linear-") && n.endsWith (".flac") && ! n.containsAnyOf ("/\\"); }

    float at (juce::int64 i, int ch) const
    {
        if (i < 0 || i >= length) return 0.0f;
        i += first; const auto* c = chunks[(size_t) (i / chunkSize)].get();
        return c == nullptr ? 0.0f : (float) c[2 * (i % chunkSize) + ch] / 32767.0f;
    }
    static uint8_t peakByte (int p) { return (uint8_t) juce::jlimit (0, 255, juce::roundToInt (255.0 * std::sqrt (p / 32767.0))); }   // ρίζα: φαίνονται και τα σιγανά
    void findPeaks()
    {
        const juce::int64 w = juce::jmax ((juce::int64) 1, (juce::int64) (rate / 100.0)); peaks.clear();
        for (juce::int64 a = 0; a < length; a += w)
        {
            int p = 0;
            for (juce::int64 i = a + first, e = juce::jmin (length, a + w) + first; i < e; ++i)
                if (const auto* c = chunks[(size_t) (i / chunkSize)].get()) { const auto k = 2 * (i % chunkSize); p = juce::jmax (p, std::abs ((int) c[k]), std::abs ((int) c[k + 1])); }
            peaks.push_back (peakByte (p));
        }
    }
    // πού ακούγεται κάτι, σε δευτερόλεπτα: μια σιωπή δύο δευτερολέπτων χωρίζει δύο κομμάτια
    std::vector<std::pair<double, double>> spans() const
    {
        std::vector<std::pair<double, double>> out; const double w = juce::jmax (1.0, std::floor (rate / 100.0)) / rate, len = (double) length / rate;
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            if (peaks[i] < 12) continue;                          // -53 dB
            const double a = juce::jmax (0.0, i * w - 0.05), e = juce::jmin (len, (i + 1) * w + 0.3);
            if (! out.empty() && a - out.back().second < 2.0) out.back().second = e; else out.push_back ({ a, e });
        }
        return out;
    }

    bool write (const juce::File& target) const                   // FLAC 16 bit
    {
        target.getParentDirectory().createDirectory();
        juce::TemporaryFile tmp (target);
        {
            auto file = std::make_unique<juce::FileOutputStream> (tmp.getFile(), 1 << 16);
            if (! file->openedOk()) return false;
            std::unique_ptr<juce::OutputStream> out = std::move (file);
            auto w = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (16).withQualityOptionIndex (3));
            if (w == nullptr) return false;
            std::vector<int> l (16384), r (16384);
            for (juce::int64 a = 0; a < length; a += (juce::int64) l.size())
            {
                const int n = (int) juce::jmin ((juce::int64) l.size(), length - a);
                for (int i = 0; i < n; ++i)
                {
                    const auto k = a + i + first; const auto* c = chunks[(size_t) (k / chunkSize)].get();
                    l[(size_t) i] = c == nullptr ? 0 : (int) c[2 * (k % chunkSize)] * 65536; r[(size_t) i] = c == nullptr ? 0 : (int) c[2 * (k % chunkSize) + 1] * 65536;
                }
                const int* both[] = { l.data(), r.data(), nullptr };
                if (! w->write (both, n)) return false;
            }
        }
        return tmp.overwriteTargetFileWithTemporary();
    }
    static std::shared_ptr<const LinearSound> read (const juce::File& f)
    {
        auto in = f.createInputStream();
        if (in == nullptr) return nullptr;
        std::unique_ptr<juce::AudioFormatReader> r (juce::FlacAudioFormat().createReaderFor (in.release(), true));
        if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate < 8000.0 || (double) r->lengthInSamples > 3600.0 * r->sampleRate) return nullptr;
        auto s = std::make_shared<LinearSound>(); s->name = f.getFileName().toStdString(); s->rate = r->sampleRate; s->length = r->lengthInSamples;
        std::vector<int> a (chunkSize), b (chunkSize); int* both[] = { a.data(), b.data() };
        for (juce::int64 at = 0; at < s->length; at += chunkSize)
        {
            const int n = (int) juce::jmin ((juce::int64) chunkSize, s->length - at);
            if (! r->read (both, 2, at, n, true)) return nullptr;
            Chunk c (new int16_t[2 * chunkSize]()); bool any = false;
            for (int i = 0; i < n; ++i) { c[(size_t) (2 * i)] = (int16_t) (a[(size_t) i] >> 16); c[(size_t) (2 * i + 1)] = (int16_t) (b[(size_t) i] >> 16); any |= c[(size_t) (2 * i)] != 0 || c[(size_t) (2 * i + 1)] != 0; }
            if (! any) c.reset();
            s->chunks.push_back (std::move (c));
        }
        s->findPeaks();
        return s;
    }
    // σβήνει παλιούς ήχους δίπλα στην αυτόματη αποθήκευση· μένουν όσα χρησιμοποιεί αυτή και το αντίγραφό της
    static void removeOthers (const juce::File& dir, const juce::StringArray& keep)
    {
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, pattern))
            if (isOurs (f.getFileName()) && ! keep.contains (f.getFileName())) f.deleteFile();
    }
};

class LinearCapture
{
public:
    ~LinearCapture() { for (auto& s : slots) delete[] s.load(); }

    //---- audio thread. Κάθε buffer πρώτα begin (πριν από το LinearTake::begin) και μετά write
    void begin (bool recording, bool listening, juce::int64 back, double sr) noexcept
    {
        active = recording || listening;
        if (recording == running) return;
        running = recording;
        if (recording) { startAt = std::max ((juce::int64) 0, pos.load() - back); rate = sr; ++started; }
        else { stopAt = pos.load(); ended = started.load(); }
    }
    void write (const float* l, const float* r, int n) noexcept   // nullptr = η είσοδος δεν έχει ήχο
    {
        if (! active) return;
        auto p = pos.load();
        if (l != nullptr)
            for (int i = 0; i < n; )
            {
                const auto q = p + i; const int k = (int) (q % size), m = std::min (n - i, size - k);
                if (auto* c = slots[slot (q / size)].load (std::memory_order_acquire))
                    for (int j = 0; j < m; ++j) { c[2 * (k + j)] = pack (l[i + j]); c[2 * (k + j) + 1] = pack (r[i + j]); }
                i += m;
            }
        pos.store (p + n, std::memory_order_release);
    }

    //---- message thread, συχνά: μνήμη για τα επόμενα δευτερόλεπτα, καθάρισμα των παλιών, και η εικόνα όσο γράφει
    void poll()
    {
        const auto p = pos.load (std::memory_order_acquire); const auto now = p / size;
        for (; made < now + 8; ++made) if (auto& s = slots[slot (made)]; s.load() == nullptr) s.store (new int16_t[2 * size](), std::memory_order_release);
        if (started.load() == ended.load()) { if (taken == ended.load()) for (; kept < now - 3; ++kept) delete[] slots[slot (kept)].exchange (nullptr); return; }
        if (shownTake != started.load()) { shownTake = started.load(); live.clear(); liveAt = startAt.load(); loud = false; }
        const auto w = std::max ((juce::int64) 1, (juce::int64) (rate.load() / 100.0));
        for (; liveAt + w <= p; liveAt += w)
        {
            int top = 0;
            for (auto i = liveAt; i < liveAt + w; ++i) if (const auto* c = slots[slot (i / size)].load()) { const auto k = 2 * (i % size); top = std::max (top, std::max (std::abs ((int) c[k]), std::abs ((int) c[k + 1]))); }
            live.push_back (LinearSound::peakByte (top)); loud |= live.back() >= 12;
        }
    }
    const std::vector<uint8_t>& livePeaks() const { return live; }
    bool heard() const { return loud; }
    // η λήψη που μόλις τελείωσε, ή nullptr αν η είσοδος ήταν σιωπηλή
    std::shared_ptr<const LinearSound> take()
    {
        if (started.load() != ended.load() || ended.load() == taken) return nullptr;
        taken = ended.load();
        const auto a = startAt.load(), e = stopAt.load(), now = pos.load (std::memory_order_acquire) / size;
        if (e <= a) return nullptr;
        auto s = std::make_shared<LinearSound>(); s->rate = rate.load(); s->first = a % size; s->length = e - a; s->name = LinearSound::newName().toStdString();
        for (auto i = a / size; i <= (e - 1) / size; ++i)
        {
            LinearSound::Chunk c;
            if (i < now - 1) c.reset (slots[slot (i)].exchange (nullptr));
            else if (const auto* from = slots[slot (i)].load()) { c.reset (new int16_t[2 * size]); std::copy (from, from + 2 * size, c.get()); }   // εδώ γράφει ακόμη η είσοδος
            if (c != nullptr && std::all_of (c.get(), c.get() + 2 * size, [] (int16_t x) { return x == 0; })) c.reset();
            s->chunks.push_back (std::move (c));
        }
        s->findPeaks();
        if (s->spans().empty()) return nullptr;
        return s;
    }

private:
    static constexpr int size = LinearSound::chunkSize;
    static constexpr size_t numSlots = 4096;
    static size_t slot (juce::int64 chunk) { return (size_t) chunk % numSlots; }
    static int16_t pack (float v) { return (int16_t) std::lround (std::max (-1.0f, std::min (1.0f, v)) * 32767.0f); }
    std::array<std::atomic<int16_t*>, numSlots> slots {};
    std::atomic<juce::int64> pos { 0 }, startAt { 0 }, stopAt { 0 };
    std::atomic<double> rate { 48000.0 };
    std::atomic<int> started { 0 }, ended { 0 };
    bool running = false, active = false;                         // audio thread
    juce::int64 made = 0, kept = 0, liveAt = 0; int taken = 0, shownTake = 0; std::vector<uint8_t> live; bool loud = false;   // message thread
};

// thread ήχου, με το lock της Engine
class LinearVoice
{
public:
    bool wants (const LinearPlayer& p) const { return cur.on || old.on || (p.playing && p.score != nullptr && p.score->sound != nullptr && ! p.score->lanes[LinearTake::audio].clips.empty()); }
    void render (const LinearPlayer& p, float* l, float* r, int n, double sr)   // προσθέτει
    {
        const auto* s = p.score != nullptr ? p.score->sound.get() : nullptr;
        if (s != seen) { seen = s; cur.on = old.on = false; }
        if (s == nullptr) return;
        const double step = s->rate / sr, bps = p.beatsPerSample();
        for (int i = 0; i < n; )
        {
            int next = n;
            if (! p.playing) { if (cur.on) leave (0.012 * sr); }
            else
            {
                const double beat = p.beatAt (i);
                const LinearTake::Clip* c = nullptr; double edge = 1.0e18;
                for (const auto& k : p.score->lanes[LinearTake::audio].clips)
                {
                    if (k.s > beat + 1.0e-6) { edge = k.s; break; }
                    if (k.e > beat + 1.0e-6) { c = &k; edge = k.e; break; }
                }
                next = (int) std::min ((double) n, std::max (i + 1.0, std::ceil (i + (edge - beat) / bps - 1.0e-6)));
                if (i < p.wrapAt()) next = std::min (next, p.wrapAt());
                if (c == nullptr) { if (cur.on) leave (0.012 * sr); }
                else
                {
                    const auto& tm = p.score->tempo;
                    const double want = (LinearTake::secondsAt (tm, 0.0, c->from) + LinearTake::secondsAt (tm, c->s, beat)) * s->rate;
                    if (! cur.on || std::abs (cur.pos - want) > 64.0)   // άλλο σημείο του ήχου: πέρασμα. Το ίδιο, έστω κομμένο: συνεχίζει
                    {
                        leave (std::max (0.012, c->in > 0.0 && beat < c->s + c->in ? LinearTake::secondsAt (tm, beat, c->s + c->in) : 0.0) * sr);
                        cur = { true, want, 1.0f };
                    }
                }
            }
            for (; i < next; ++i)
            {
                float a = 1.0f, b = 0.0f;
                if (x < 1.0) { a = (float) std::sin (x * 1.5707963267949); b = (float) std::cos (x * 1.5707963267949); x += dx; if (x >= 1.0) old.on = false; }
                level = a;
                if (cur.on) add (*s, cur, a, l[i], r[i], step);
                if (old.on) add (*s, old, b * old.g, l[i], r[i], step);
            }
        }
    }

private:
    struct Tape { bool on = false; double pos = 0.0; float g = 1.0f; } cur, old;
    const LinearSound* seen = nullptr;
    double x = 1.0, dx = 1.0; float level = 1.0f;
    void leave (double samples) { old = cur; old.g = level; cur.on = false; x = 0.0; dx = 1.0 / std::max (1.0, samples); }
    static void add (const LinearSound& s, Tape& t, float g, float& l, float& r, double step)
    {
        const auto i = (juce::int64) std::floor (t.pos); const float f = (float) (t.pos - (double) i);
        l += g * (s.at (i, 0) + f * (s.at (i + 1, 0) - s.at (i, 0))); r += g * (s.at (i, 1) + f * (s.at (i + 1, 1) - s.at (i, 1)));
        t.pos += step;
    }
};
}
