#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

#include "AudioStretch.h"

// Looper του Audio In («Rec Audio-In loop»): έως 4 στρώσεις στερεοφωνικού ήχου, ίδια tempo και μέτρα με τις MIDI λούπες.
// Μπαίνει πριν τα FX του Audio In: ηχογραφεί το ακατέργαστο σήμα (μετά το level) και το παίζει πίσω μέσα στην ίδια είσοδο, άρα τα FX της εισόδου ισχύουν και στις στρώσεις.
// Η μηχανή δεν εξαρτάται από το JUCE (μόνο std), ώστε να ελέγχεται headless.
//
// Χειρισμός από το thread του UI: press / togglePlay / undo / clear (μπαίνουν σε μια θέση εντολής που διαβάζει το thread ήχου στην αρχή κάθε block).
//  press: Idle → περιμένει το επόμενο μέτρο και γράφει · Rec → κλείνει στο τέλος του μέτρου και παίζει · Play → overdub μίας στρώσης (ξεκινά στην αρχή του loop και κλείνει μόνο του στο τέλος του)
//  togglePlay: Stop ↔ Play (η επανεκκίνηση γίνεται στο επόμενο μέτρο) · undo: σβήνει την τελευταία στρώση (ή ακυρώνει όσα γράφονται) · clear: σβήνει όλα
//
// Αλλαγή tempo: το loop κρατά το μήκος του σε beats και όχι σε δείγματα, άρα μένει πάντα μαζί με τις MIDI λούπες. Μόλις αλλάξει το tempo, παίζει για λίγο σαν κασέτα
// (αλλάζει ταχύτητα και τόνο) ώσπου ένα δικό του thread να ετοιμάσει τον ήχο στον αρχικό τόνο (AudioStretch.h)· μετά περνά σε αυτόν με μικρό crossfade.
// Η αρχική ηχογράφηση κάθε στρώσης δεν πειράζεται ποτέ: στο tempo που γράφτηκε παίζει η ίδια, και κάθε νέο τέντωμα ξεκινά από αυτήν.
namespace flow
{
// Το tempo μέσα στην αποθήκευση: μήκος του loop σε beats και ρυθμός δειγματοληψίας κάθε στρώσης (0 / κενό = παλιό αρχείο, δεν το ξέρει)
struct AudioLoopTiming { double beats = 0.0; std::vector<double> rates; };

class AudioLoop
{
public:
    static constexpr int maxLayers = 4;
    enum State { Idle = 0, Armed, Rec, Closing, Play, ArmOver, Over, Stopped, ArmPlay };

    ~AudioLoop() { quit = true; if (worker.joinable()) worker.join(); }

    void prepare (double sr)
    {
        sampleRate = sr; capSamples = (size_t) (sr * 60.0);
        if (! worker.joinable()) worker = std::thread ([this] { work(); });
    }

    // ---- thread UI ----
    void press()      { ensureLayer (std::min (nLayers.load(), maxLayers - 1)); cmd = cmdPress; }
    void togglePlay() { cmd = cmdToggle; }
    void undo()       { cmd = cmdUndo; }
    void clear()      { cmd = cmdClear; }
    int  getState() const { return state.load(); }
    int  getLayers() const { return nLayers.load(); }
    float getPosition() const { return posOut.load(); }   // 0..1 μέσα στο loop (ή μέσα στο μέτρο που γράφεται)
    bool wantsAudio() const { return state.load() != Idle || cmd.load() != 0; }
    unsigned getVersion() const { return version.load(); }   // αλλάζει όποτε αλλάζει το περιεχόμενο (για την αποθήκευση)

    bool isStretching() const { return stretching.load(); }

    using Timing = AudioLoopTiming;

    // αντίγραφο της αρχικής ηχογράφησης για αποθήκευση: κάθε layer έχει το δικό της μήκος L (στρώσεις γραμμένες σε άλλο tempo) = L δείγματα αριστερά, μετά L δεξιά
    bool snapshot (int& length, std::vector<std::vector<float>>& layers, Timing* timing = nullptr) const
    {
        const int n = nLayers.load();
        length = origLen[0].load();
        layers.clear();
        if (timing != nullptr) { *timing = {}; timing->beats = beats.load(); }
        if (n <= 0 || length <= 0) return false;
        for (int l = 0; l < n; ++l)
        {
            if (! allocated[(size_t) l].load()) return false;
            const int len = origLen[(size_t) l].load();
            std::vector<float> v ((size_t) len * 2);
            std::copy (bufL[(size_t) l].begin(), bufL[(size_t) l].begin() + len, v.begin());
            std::copy (bufR[(size_t) l].begin(), bufR[(size_t) l].begin() + len, v.begin() + len);
            if (timing != nullptr) timing->rates.push_back (origRate[(size_t) l].load());
            layers.push_back (std::move (v));
        }
        return true;
    }
    // φόρτωση από αρχείο set (μόνο όταν δεν υπάρχει loop): μένει σε Stop, παίζει με το ▶
    bool restore (int length, const std::vector<std::vector<float>>& layers, const Timing& timing = {})
    {
        if (state.load() != Idle || length <= 0 || layers.empty() || (int) layers.size() > maxLayers || layers[0].size() != (size_t) length * 2) return false;
        for (auto& v : layers) if (v.empty() || v.size() % 2 != 0 || v.size() / 2 > capSamples * 8 || (timing.beats <= 0.0 && v.size() != layers[0].size())) return false;
        if (timing.beats <= 0.0 && (size_t) length > capSamples) return false;
        for (size_t l = 0; l < layers.size(); ++l)
        {
            const size_t len = layers[l].size() / 2;
            ensureLayer ((int) l, len);
            ++gen[l];
            std::copy (layers[l].begin(), layers[l].begin() + (long) len, bufL[l].begin());
            std::copy (layers[l].begin() + (long) len, layers[l].end(), bufR[l].begin());
            origLen[l] = (int) len;
            origRate[l] = l < timing.rates.size() && timing.rates[l] > 0.0 ? timing.rates[l] : sampleRate.load();
        }
        beats = std::max (0.0, timing.beats);   // 0 = παλιό αρχείο: το υπολογίζει το thread ήχου με το tempo του set
        loopLen = length;
        nLayers = (int) layers.size();
        pos = 0;
        ++version;
        state = Stopped;
        return true;
    }

    // ---- thread ήχου ----
    // l, r: η είσοδος (μετά το level). Γράφονται εδώ οι στρώσεις και προστίθεται το loop που παίζει.
    void process (float* l, float* r, int n, double beat0, double bps, double beatsPerBar)
    {
        if (n <= 0 || bps <= 0.0 || beatsPerBar <= 0.0) return;
        const double spb = beatsPerBar / bps;   // δείγματα ανά μέτρο
        int st = state.load();
        int nl = nLayers.load();
        size_t len = (size_t) loopLen.load();
        followTempo (st, nl, len, bps);

        const int c = cmd.exchange (0);
        if (c == cmdPress)
        {
            if (st == Idle) { st = Armed; }
            else if (st == Armed) { st = Idle; }
            else if (st == Rec)
            {
                const double bars = std::max (1.0, std::ceil ((double) recN / spb - 1e-6));
                target = std::max ((size_t) 1, (size_t) std::llround (bars * spb));
                st = Closing;
            }
            else if (st == Play) { if (nl < maxLayers && allocated[(size_t) nl].load() && bufL[(size_t) nl].size() >= len) st = ArmOver; }
            else if (st == ArmOver) st = Play;
            else if (st == Stopped) st = ArmPlay;
            else if (st == ArmPlay) st = Stopped;
        }
        else if (c == cmdToggle)
        {
            if (st == Play || st == Over || st == ArmOver) st = Stopped;
            else if (st == Stopped) st = ArmPlay;
            else if (st == ArmPlay) st = Stopped;
        }
        else if (c == cmdUndo)
        {
            if (st == Armed || st == Rec || st == Closing) { st = Idle; nl = 0; len = 0; loopLen = 0; ++version; }
            else if (st == Over || st == ArmOver) st = Play;
            else if (st == Play || st == Stopped || st == ArmPlay)
            {
                if (nl > 0) { --nl; ++version; }
                if (nl == 0) { st = Idle; len = 0; loopLen = 0; }
            }
        }
        else if (c == cmdClear)
        {
            if (nl > 0 || st != Idle) ++version;
            st = Idle; nl = 0; len = 0; loopLen = 0;
        }

        // το πρώτο όριο μέτρου μέσα στο block (-1 = κανένα)
        int barIdx = -1;
        {
            double ph = std::fmod (beat0, beatsPerBar);
            if (ph < 0.0) ph += beatsPerBar;
            const double k = ph < 1e-9 ? 0.0 : std::ceil ((beatsPerBar - ph) / bps);
            if (k < (double) n) barIdx = (int) k;
        }

        const auto closeFirst = [&] (double bars)   // η πρώτη στρώση έκλεισε σε ακέραια μέτρα
        {
            nl = 1; st = Play; pos = 0; loopLen = (int) len; nLayers = 1; ++version;
            beats = bars * beatsPerBar; origLen[0] = (int) len; origRate[0] = sampleRate.load();
        };
        const size_t cap = std::min (capSamples, bufL[0].size());

        for (int i = 0; i < n; ++i)
        {
            if ((st == Armed || st == ArmPlay) && i == barIdx)
            {
                if (st == Armed) { st = Rec; recN = 0; ++gen[0]; }
                else { st = Play; pos = 0; }
            }
            const float inL = l[i], inR = r[i];

            if (st == Rec || st == Closing)
            {
                if (recN < cap) { bufL[0][recN] = inL; bufR[0][recN] = inR; }
                ++recN;
                const bool full = recN >= cap;
                if (st == Closing && recN >= target) { len = target; closeFirst (std::round ((double) target / spb)); }
                else if (full)
                {
                    const double bars = std::max (1.0, std::floor ((double) cap / spb));
                    len = std::min (cap, (size_t) std::llround (bars * spb));
                    closeFirst (bars);
                }
            }
            else if ((st == Play || st == ArmOver || st == Over) && len > 0)
            {
                float oL = 0.0f, oR = 0.0f;
                for (int k = 0; k < nl; ++k) playLayer ((size_t) k, len, oL, oR);
                if (st == Over) writeOver ((size_t) nl, len, inL, inR);
                l[i] = inL + oL; r[i] = inR + oR;
                if (++pos >= len)
                {
                    pos = 0;
                    if (st == ArmOver) { st = Over; overLen = len; overW = 0; ++gen[(size_t) nl]; }
                    else if (st == Over) { origLen[(size_t) nl] = (int) overLen; origRate[(size_t) nl] = sampleRate.load(); ++nl; nLayers = nl; ++version; st = Play; }
                }
            }
        }

        state = st;
        nLayers = nl;
        loopLen = (int) len;
        if (st == Play || st == ArmOver || st == Over || st == Stopped || st == ArmPlay) posOut = len > 0 ? (float) ((double) pos / (double) len) : 0.0f;
        else if (st == Rec || st == Closing) posOut = (float) std::fmod ((double) recN / spb, 1.0);
        else posOut = 0.0f;
    }

private:
    enum { cmdPress = 1, cmdToggle, cmdUndo, cmdClear };

    // μόνο από το thread UI: δεσμεύει τη μνήμη μιας στρώσης πριν χρειαστεί (60 δλ στερεοφωνικά ≈ 23 MB, περισσότερο αν το loop μάκρυνε με το tempo)
    void ensureLayer (int k, size_t atLeast = 0)
    {
        if (k < 0 || k >= maxLayers || capSamples == 0) return;
        const size_t need = std::max ({ capSamples, atLeast, (size_t) loopLen.load() + 4096 });
        const int st = state.load();
        if (allocated[(size_t) k].load() && (bufL[(size_t) k].size() >= need || k < nLayers.load() || (st != Idle && st != Play && st != Stopped))) return;
        const std::lock_guard<std::mutex> hold (bufLock);   // το thread του τεντώματος μπορεί να αντιγράφει μια στρώση
        allocated[(size_t) k] = false;
        bufL[(size_t) k].assign (need, 0.0f);
        bufR[(size_t) k].assign (need, 0.0f);
        allocated[(size_t) k] = true;
    }

    // ---- tempo ----
    // πηγή μιας στρώσης: 0 = η αρχική ηχογράφηση, 1 / 2 = τεντωμένη. Πακέτο = αριθμός περιεχομένου (gen) << 2 | πηγή: αν αλλάξει το περιεχόμενο, ό,τι ετοιμάστηκε πριν αγνοείται
    static constexpr double close = 0.0006;   // κάτω από 1 cent: δεν χρειάζεται τέντωμα
    static bool fits (size_t have, size_t want) { return want > 0 && std::abs ((double) have / (double) want - 1.0) < close; }

    // thread ήχου, αρχή κάθε block: το τωρινό μήκος του loop, και αλλαγή πηγής όπου είναι έτοιμη
    void followTempo (int st, int nl, size_t& len, double bps)
    {
        if (nl > 0 && len > 0)
        {
            if (beats.load() <= 0.0)
            {
                const double b = (double) len * bps, r = std::round (b);
                beats = r >= 1.0 && std::abs (b - r) < 0.02 ? r : b;
            }
            const double want = beats.load() / bps;
            if (std::abs (want - (double) len) > 1.0)
            {
                const auto was = len;
                len = (size_t) std::max (1LL, std::llround (want));
                pos = std::min (len - 1, (size_t) ((double) pos * (double) len / (double) was));   // το ίδιο σημείο του loop
                loopLen = (int) len;
            }
        }
        const bool sounding = st == Play || st == ArmOver || st == Over;
        for (size_t k = 0; k < (size_t) maxLayers; ++k)
        {
            const unsigned g = gen[k].load() << 2;
            if ((cur[k].load() & ~3u) != g) { cur[k] = g; fade[k] = 0; }
            const unsigned w = wantSrc[k].load();
            if (fade[k] == 0 && (w & ~3u) == g && w != cur[k].load())
            {
                if (sounding && (int) k < nl) { fadeTo[k] = w; fade[k] = fadeLen = std::max (1, (int) (sampleRate.load() * 0.02)); }
                else cur[k] = w;
            }
        }
    }

    void readSource (size_t k, unsigned src, size_t len, float& l, float& r) const
    {
        const auto& L = src == 0 ? bufL[k] : render[k][src - 1].l;
        const auto& R = src == 0 ? bufR[k] : render[k][src - 1].r;
        const size_t n = src == 0 ? (size_t) origLen[k].load() : L.size();
        if (n == 0) return;
        if (n == len) { l += L[pos]; r += R[pos]; return; }
        // άλλο μήκος από το τωρινό: διαβάζεται πιο γρήγορα ή αργά, με κυβική παρεμβολή
        const double p = (double) pos * (double) n / (double) len;
        const size_t i1 = std::min (n - 1, (size_t) p);
        const float f = (float) (p - (double) i1);
        const size_t i0 = i1 == 0 ? n - 1 : i1 - 1, i2 = i1 + 1 == n ? 0 : i1 + 1, i3 = i2 + 1 == n ? 0 : i2 + 1;
        const auto cubic = [f] (float a, float b, float c, float d)
        { return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a))); };
        l += cubic (L[i0], L[i1], L[i2], L[i3]);
        r += cubic (R[i0], R[i1], R[i2], R[i3]);
    }

    void playLayer (size_t k, size_t len, float& oL, float& oR)
    {
        if (fade[k] == 0) { readSource (k, cur[k].load (std::memory_order_relaxed) & 3u, len, oL, oR); return; }
        float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
        readSource (k, cur[k].load() & 3u, len, aL, aR);
        readSource (k, fadeTo[k] & 3u, len, bL, bR);
        const float g = (float) fade[k] / (float) fadeLen;
        oL += aL * g + bL * (1.0f - g);
        oR += aR * g + bR * (1.0f - g);
        if (--fade[k] == 0) cur[k] = fadeTo[k];
    }

    // overdub: γράφει στο μήκος που είχε το loop όταν άρχισε· αν το tempo αλλάξει στη μέση, η στρώση συνεχίζει και μένει στη θέση της
    void writeOver (size_t k, size_t len, float inL, float inR)
    {
        const size_t end = std::min (overLen, len == overLen ? pos + 1 : (size_t) ((double) (pos + 1) * (double) overLen / (double) len));
        for (; overW < end; ++overW) { bufL[k][overW] = inL; bufR[k][overW] = inR; }
    }

    // δικό του thread: όταν το tempo ησυχάσει, τεντώνει μία μία τις στρώσεις από την αρχική ηχογράφηση
    void work()
    {
        int last = 0, calm = 0;
        std::vector<float> inL, inR;
        while (! quit.load())
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (40));
            const int now = loopLen.load(), st = state.load(), nl = nLayers.load();
            if (nl == 0 || beats.load() <= 0.0 || st == Idle || st == Rec || st == Closing) { calm = 0; last = 0; continue; }
            calm = now == last ? calm + 1 : 0;
            last = now;
            if (calm < 5) continue;
            for (size_t k = 0; k < (size_t) nl && ! quit.load() && loopLen.load() == now; ++k)
            {
                const unsigned g = gen[k].load(), c = cur[k].load(), w = wantSrc[k].load();
                if ((c >> 2) != (g & (~0u >> 2)) || ((w >> 2) == (c >> 2) && w != c)) continue;   // το thread ήχου δεν έχει περάσει ακόμη στο προηγούμενο
                const double sr = sampleRate.load(), from = origRate[k].load();
                const unsigned src = c & 3u;
                unsigned next = src;
                if (from == sr && fits ((size_t) origLen[k].load(), (size_t) now)) next = 0;
                else if (src == 0 || ! fits (render[k][src - 1].l.size(), (size_t) now) || render[k][src - 1].rate != sr)
                {
                    next = src == 1 ? 2 : 1;
                    stretching = true;
                    {
                        const std::lock_guard<std::mutex> hold (bufLock);
                        const size_t n = std::min (bufL[k].size(), (size_t) origLen[k].load());
                        inL.assign (bufL[k].begin(), bufL[k].begin() + (long) n);
                        inR.assign (bufR[k].begin(), bufR[k].begin() + (long) n);
                    }
                    auto& out = render[k][next - 1];
                    out.rate = sr;
                    const bool ok = stretchLoop (inL, inR, out.l, out.r, (size_t) now, sr, from / sr, quit);
                    stretching = false;
                    if (! ok) continue;
                }
                if (next != src) wantSrc[k] = (g << 2) | next;
            }
        }
    }

    struct Render { std::vector<float> l, r; double rate = 0.0; };
    Render render[maxLayers][2];
    std::atomic<unsigned> gen[maxLayers] {}, cur[maxLayers] {}, wantSrc[maxLayers] {};
    std::atomic<int> origLen[maxLayers] {};
    std::atomic<double> origRate[maxLayers] {};
    std::atomic<double> beats { 0.0 };
    std::atomic<bool> quit { false }, stretching { false };
    std::mutex bufLock;
    std::thread worker;
    int fade[maxLayers] {}, fadeLen = 1;        // μόνο thread ήχου
    unsigned fadeTo[maxLayers] {};
    size_t overLen = 0, overW = 0;

    std::atomic<double> sampleRate { 48000.0 };
    size_t capSamples = 0;
    std::vector<float> bufL[maxLayers], bufR[maxLayers];
    std::atomic<bool> allocated[maxLayers] {};
    std::atomic<int> cmd { 0 }, state { Idle }, nLayers { 0 }, loopLen { 0 };
    std::atomic<float> posOut { 0.0f };
    std::atomic<unsigned> version { 0 };
    size_t pos = 0, recN = 0, target = 0;   // μόνο thread ήχου
};
}
