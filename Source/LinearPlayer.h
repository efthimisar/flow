#pragma once
// Το Play του Linear: ξαναστέλνει σε κάθε όργανο ακριβώς το MIDI που πήρε στη λήψη, στο tempo της λήψης.
// Μόνο thread ήχου, με το lock της Engine κρατημένο. Η λήψη (Data) είναι αμετάβλητο αντίγραφο που δίνει το message thread.
#include <memory>
#include "LinearTake.h"

namespace flow
{
class LinearPlayer
{
public:
    using Data = LinearTake::Data;
    std::shared_ptr<const Data> score;
    bool playing = false;
    double pos = 0.0;                              // beats από την αρχή του κομματιού

    bool ready() const { return score != nullptr && score->length > 0.0; }
    void start()
    {
        if (! ready()) return;
        if (pos >= score->length - 1.0e-6) pos = 0.0;
        if (cycling() && (pos < cyc0 - 1.0e-6 || pos >= cycleEnd() - 1.0e-6)) pos = cyc0;
        playing = true; locate();
    }
    void stop() { if (playing) release.set(); playing = false; }
    // μια διόρθωση: παίζει συνέχεια, ξαναπιάνουν μόνο τα blocks που άλλαξαν
    // moves: χρόνος που μπήκε ή έφυγε, η θέση πηγαίνει μαζί με το κομμάτι
    void replaced (uint32_t blocks, const std::vector<LinearTake::Move>& moves = {})
    {
        if (! ready()) { stop(); return; }
        for (const auto& m : moves) pos = m.len > 0.0 ? (pos >= m.at - 1.0e-6 ? pos + m.len : pos) : pos > m.at ? std::max (m.at, pos + m.len) : pos;
        pos = std::min (pos, score->length);
        if (playing) for (size_t b = 0; b < LinearTake::kBlocks; ++b) if ((blocks >> b) & 1u) { release.set (b); chase.set (b); }
    }
    // κύκλος: το [a, b) ξαναπαίζει ως να σβήσει. Άλμα έξω από αυτό παίζει κανονικά. b <= a: σβηστός
    void setCycle (double a, double b)
    {
        cyc0 = a; cyc1 = b;
        if (playing && cycling() && (pos < cyc0 || pos >= cycleEnd())) seek (cyc0);
    }
    double cycleEnd() const { return std::min (cyc1, score->length); }
    bool cycling() const { return ready() && cyc0 >= 0.0 && cycleEnd() - cyc0 >= 0.25; }
    // ξαναγράψιμο: οι παλιές νότες του block b σιωπούν στο [from, to)· b < 0: σβηστό
    void setPunch (int b, double from, double to)
    {
        if (pb >= 0 && hush) chase.set ((size_t) pb);
        pb = b; p0m = from; p1m = to; hush = false;
    }
    int punchBlock() const { return pb; }
    double punchEnd() const { return p1m; }
    bool wrapped() const { return looped; }          // γύρισε ο κύκλος σε αυτό το buffer, έστω στο τελευταίο του δείγμα
    void cue (double p)   // παίζει από το p, και πριν από την αρχή: όσο είναι αρνητικό μετρά μόνο
    {
        if (! ready()) return;
        pos = std::min (p, score->length); playing = true; turned = false; release.set(); locate();
    }
    void seek (double p)
    {
        if (! ready()) return;
        pos = std::max (0.0, std::min (p, score->length));
        if (playing) { release.set(); locate(); }
    }
    // αρχή κάθε buffer: το κομμάτι χρόνου που θα παιχτεί τώρα. false = μόλις τελείωσε
    bool begin (int numSamples, double sr)
    {
        if (! playing) return true;
        if (pos >= score->length) { stop(); pos = 0.0; return false; }
        if (turned) { turned = false; release.set(); chase.set(); }
        const double at = pos + 1.0e-6;
        bpm = score->tempo.empty() ? 120.0 : score->tempo.front().bpm;
        for (const auto& q : score->tempo) { if (q.t > at) break; bpm = q.bpm; }
        run = score->runs.empty() || score->runs.front().on;
        for (const auto& q : score->runs) { if (q.t > at) break; run = q.on; }
        bps = bpm / (60.0 * sr); p0 = pos; pos += (double) numSamples * bps; samples = numSamples; wrap = numSamples; looped = false;
        if (cycling() && p0 < cycleEnd() && pos >= cycleEnd() - 1.0e-9)   // γυρίζει στην αρχή του κύκλου, στο ακριβές δείγμα
        {
            wrap = std::max (0, std::min (numSamples, (int) std::ceil ((cycleEnd() - p0) / bps - 1.0e-6)));
            pos = cyc0 + (double) (numSamples - wrap) * bps;
            looped = true; turned = wrap == numSamples;             // ακριβώς στο τέλος του buffer: πιάνει στο επόμενο
        }
        return true;
    }
    double tempo() const { return bpm; }
    double from() const { return p0; }
    int wrapAt() const { return wrap; }              // δείγμα όπου γύρισε ο κύκλος, αλλιώς το τέλος του buffer
    double beatAt (int sample) const { return sample < wrap ? p0 + sample * bps : cyc0 + (sample - wrap) * bps; }
    double to() const { return score == nullptr ? 0.0 : std::min (pos, score->length); }
    double beatsPerSample() const { return bps; }
    bool pluginsRun() const { return run; }
    double clock() const { return score->clock + p0; }   // το beat που έβλεπαν τα plugins σε αυτό το σημείο της λήψης

    // emit (sample, b0, b1, b2) για ό,τι πρέπει να πάρει το όργανο του block b σε αυτό το buffer
    template <typename Emit> void render (int b, Emit&& emit)
    {
        part (b, 0, p0, wrap < samples ? cycleEnd() : pos, emit);
        if (playing && wrap < samples) { release.set ((size_t) b); chase.set ((size_t) b); part (b, wrap, cyc0, pos, emit); }
    }

private:
    template <typename Emit> void part (int b, int at0, double p0, double pos, Emit& emit)   // ένα συνεχόμενο κομμάτι χρόνου, από το δείγμα at0
    {
        const auto ub = (size_t) b;
        auto& h = held[ub];
        bool quiet = false;
        if (b == pb && playing)
        {
            quiet = p0 >= p0m - LinearTake::Edit::early && p0 < p1m - LinearTake::Edit::early;
            if (quiet && pos > p0m && (h.any() || pedal[ub] != 0 || bent[ub] != 0)) release.set (ub);
            if (hush && ! quiet) chase.set (ub);
            hush = quiet;
        }
        if (release[ub])
        {
            release.reset (ub);
            if (h.any()) for (size_t i = 0; i < h.size(); ++i) if (h[i]) emit (at0, (uint8_t) (0x80 | (i >> 7)), (uint8_t) (i & 127), (uint8_t) 0);
            h.reset();
            for (int ch = 0; ch < 16; ++ch)
            {
                if ((pedal[ub] >> ch) & 1) emit (at0, (uint8_t) (0xb0 | ch), (uint8_t) 64, (uint8_t) 0);
                if ((bent[ub] >> ch) & 1) emit (at0, (uint8_t) (0xe0 | ch), (uint8_t) 0, (uint8_t) 64);
            }
            pedal[ub] = bent[ub] = 0;
        }
        if (! playing || quiet) return;
        const auto& m = score->lanes[ub].midi;
        auto send = [&] (int at, const LinearTake::Midi& e)
        {
            const int st = e.b0 & 0xf0, ch = e.b0 & 15; const size_t k = (size_t) (ch << 7 | e.b1);
            if (st == 0x90 && e.b2 > 0) h.set (k);
            else if (st == 0x80 || st == 0x90) { if (! h[k]) return; h.reset (k); }   // την έχει κόψει ήδη ένα άλμα
            else if (st == 0xb0 && e.b1 == 64) pedal[ub] = (uint16_t) (e.b2 >= 64 ? pedal[ub] | (1 << ch) : pedal[ub] & ~(1 << ch));
            else if (st == 0xe0) bent[ub] = (uint16_t) (e.b1 != 0 || e.b2 != 64 ? bent[ub] | (1 << ch) : bent[ub] & ~(1 << ch));
            emit (at, e.b0, e.b1, e.b2);
        };
        auto& i = next[ub];
        if (chase[ub])   // ξεκινά από τη μέση: οι τελευταίες τιμές των χειριστηρίων και οι νότες που κρατιούνταν εκεί
        {
            chase.reset (ub);
            for (auto& x : last) x = -1;
            for (i = 0; i < m.size() && m[i].t < p0 - 1.0e-6; ++i)
            {
                const auto& e = m[i]; const int st = e.b0 & 0xf0, ch = e.b0 & 15;
                if (st == 0x80 || st == 0x90) last[(size_t) (ch << 7 | e.b1)] = st == 0x90 && e.b2 > 0 ? (int) i : -1;
                else if (st == 0xb0) last[(size_t) (2048 + (ch << 7 | e.b1))] = (int) i;
                else if (st == 0xe0 || st == 0xd0) last[(size_t) (4096 + ch + (st == 0xd0 ? 16 : 0))] = (int) i;
            }
            for (size_t k = 2048; k < last.size(); ++k) if (last[k] >= 0) send (at0, m[(size_t) last[k]]);
            for (size_t k = 0; k < 2048; ++k) if (last[k] >= 0) send (at0, m[(size_t) last[k]]);
        }
        const double end = std::min (pos, score->length + 1.0e-6);
        for (; i < m.size() && m[i].t < end; ++i)
            send (std::max (0, std::min (samples - 1, at0 + (int) ((m[i].t - p0) / bps + 0.5))), m[i]);
    }

    void locate() { chase.set(); }
    double bpm = 120.0, bps = 0.0, p0 = 0.0;
    double cyc0 = -1.0, cyc1 = -1.0;
    int pb = -1; double p0m = 0.0, p1m = 0.0; bool hush = false;
    int samples = 0, wrap = 0;
    bool run = true, turned = false, looped = false;
    std::array<size_t, LinearTake::kBlocks> next {};
    std::array<std::bitset<2048>, LinearTake::kBlocks> held {};   // κανάλι * 128 + νότα: ό,τι κρατάει τώρα το κομμάτι
    std::array<uint16_t, LinearTake::kBlocks> pedal {}, bent {};
    std::bitset<LinearTake::kBlocks> release, chase;
    std::array<int, 4096 + 32> last {};
};
}
