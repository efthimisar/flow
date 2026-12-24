#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

// Looper του Audio In («Rec Audio-In loop»): έως 4 στρώσεις στερεοφωνικού ήχου, ίδια tempo και μέτρα με τις MIDI λούπες.
// Μπαίνει πριν τα FX του Audio In: ηχογραφεί το ακατέργαστο σήμα (μετά το level) και το παίζει πίσω μέσα στην ίδια είσοδο, άρα τα FX της εισόδου ισχύουν και στις στρώσεις.
// Η μηχανή δεν εξαρτάται από το JUCE (μόνο std), ώστε να ελέγχεται headless.
//
// Χειρισμός από το thread του UI: press / togglePlay / undo / clear (μπαίνουν σε μια θέση εντολής που διαβάζει το thread ήχου στην αρχή κάθε block).
//  press: Idle → περιμένει το επόμενο μέτρο και γράφει · Rec → κλείνει στο τέλος του μέτρου και παίζει · Play → overdub μίας στρώσης (ξεκινά στην αρχή του loop και κλείνει μόνο του στο τέλος του)
//  togglePlay: Stop ↔ Play (η επανεκκίνηση γίνεται στο επόμενο μέτρο) · undo: σβήνει την τελευταία στρώση (ή ακυρώνει όσα γράφονται) · clear: σβήνει όλα
namespace flow
{
class AudioLoop
{
public:
    static constexpr int maxLayers = 4;
    enum State { Idle = 0, Armed, Rec, Closing, Play, ArmOver, Over, Stopped, ArmPlay };

    void prepare (double sr) { sampleRate = sr; capSamples = (size_t) (sr * 60.0); }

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

    // αντίγραφο για αποθήκευση: layer l = L δείγματα αριστερά, μετά L δεξιά
    bool snapshot (int& length, std::vector<std::vector<float>>& layers) const
    {
        const int n = nLayers.load();
        length = (int) loopLen.load();
        layers.clear();
        if (n <= 0 || length <= 0) return false;
        for (int l = 0; l < n; ++l)
        {
            if (! allocated[(size_t) l].load()) return false;
            std::vector<float> v ((size_t) length * 2);
            std::copy (bufL[(size_t) l].begin(), bufL[(size_t) l].begin() + length, v.begin());
            std::copy (bufR[(size_t) l].begin(), bufR[(size_t) l].begin() + length, v.begin() + length);
            layers.push_back (std::move (v));
        }
        return true;
    }
    // φόρτωση από αρχείο set (μόνο όταν δεν υπάρχει loop): μένει σε Stop, παίζει με το ▶
    bool restore (int length, const std::vector<std::vector<float>>& layers)
    {
        if (state.load() != Idle || length <= 0 || layers.empty() || (int) layers.size() > maxLayers) return false;
        if ((size_t) length > capSamples) return false;
        for (size_t l = 0; l < layers.size(); ++l)
        {
            if (layers[l].size() != (size_t) length * 2) return false;
            ensureLayer ((int) l);
            std::copy (layers[l].begin(), layers[l].begin() + length, bufL[l].begin());
            std::copy (layers[l].begin() + length, layers[l].end(), bufR[l].begin());
        }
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
            else if (st == Play) { if (nl < maxLayers && allocated[(size_t) nl].load()) st = ArmOver; }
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

        for (int i = 0; i < n; ++i)
        {
            if ((st == Armed || st == ArmPlay) && i == barIdx)
            {
                if (st == Armed) { st = Rec; recN = 0; }
                else { st = Play; pos = 0; }
            }
            const float inL = l[i], inR = r[i];

            if (st == Rec || st == Closing)
            {
                if (recN < capSamples) { bufL[0][recN] = inL; bufR[0][recN] = inR; }
                ++recN;
                const bool full = recN >= capSamples;
                if (st == Closing && recN >= target) { len = target; nl = 1; st = Play; pos = 0; loopLen = (int) len; nLayers = 1; ++version; }
                else if (full)
                {
                    const double bars = std::max (1.0, std::floor ((double) capSamples / spb));
                    len = std::min (capSamples, (size_t) std::llround (bars * spb));
                    nl = 1; st = Play; pos = 0; loopLen = (int) len; nLayers = 1; ++version;
                }
            }
            else if ((st == Play || st == ArmOver || st == Over) && len > 0)
            {
                float oL = 0.0f, oR = 0.0f;
                for (int k = 0; k < nl; ++k) { oL += bufL[(size_t) k][pos]; oR += bufR[(size_t) k][pos]; }
                if (st == Over) { bufL[(size_t) nl][pos] = inL; bufR[(size_t) nl][pos] = inR; }
                l[i] = inL + oL; r[i] = inR + oR;
                if (++pos >= len)
                {
                    pos = 0;
                    if (st == ArmOver) st = Over;
                    else if (st == Over) { ++nl; nLayers = nl; ++version; st = Play; }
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

    // μόνο από το thread UI: δεσμεύει τη μνήμη μιας στρώσης πριν χρειαστεί (60 δλ στερεοφωνικά ≈ 23 MB)
    void ensureLayer (int k)
    {
        if (k < 0 || k >= maxLayers || allocated[(size_t) k].load() || capSamples == 0) return;
        bufL[(size_t) k].assign (capSamples, 0.0f);
        bufR[(size_t) k].assign (capSamples, 0.0f);
        allocated[(size_t) k] = true;
    }

    double sampleRate = 48000.0;
    size_t capSamples = 0;
    std::vector<float> bufL[maxLayers], bufR[maxLayers];
    std::atomic<bool> allocated[maxLayers] {};
    std::atomic<int> cmd { 0 }, state { Idle }, nLayers { 0 }, loopLen { 0 };
    std::atomic<float> posOut { 0.0f };
    std::atomic<unsigned> version { 0 };
    size_t pos = 0, recN = 0, target = 0;   // μόνο thread ήχου
};
}
