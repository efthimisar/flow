#include "../Source/AudioLoop.h"
#include <cstdio>
#include <cstdlib>
using namespace flow;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf ("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
struct Rig
{
    AudioLoop a; double sr = 48000, bpm = 120, beat = 0.0; int blk = 256;
    double bps() const { return bpm / (60.0 * sr); }
    // τρέχει blocks με είσοδο = value (σταθερή) και επιστρέφει το άθροισμα εξόδου του τελευταίου block
    std::vector<float> L, R;
    float feed = 0.0f; long total = 0;
    void run (int samples, float v)
    {
        for (int done = 0; done < samples; done += blk)
        {
            L.assign ((size_t) blk, v); R.assign ((size_t) blk, v);
            a.process (L.data(), R.data(), blk, beat, bps(), 4.0);
            beat += blk * bps(); total += blk;
        }
    }
};
// ---- αλλαγή tempo ----
static double freqOf (const std::vector<float>& x, double sr)   // μηδενισμοί προς τα πάνω
{
    int n = 0; size_t a = 0, b = 0;
    for (size_t i = 1; i < x.size(); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (n == 0) a = i; b = i; ++n; }
    return n < 2 ? 0.0 : (n - 1) * sr / (double) (b - a);
}
static double rms (const std::vector<float>& x) { double e = 0; for (float v : x) e += v * v; return std::sqrt (e / (double) std::max<size_t> (1, x.size())); }
static std::vector<float> take (Rig& g, int samples)
{
    std::vector<float> out;
    while ((int) out.size() < samples) { g.run (g.blk, 0.0f); out.insert (out.end(), g.L.begin(), g.L.end()); }
    return out;
}
static void settle (Rig& g)   // σαν να τρέχει ο ήχος ώσπου να ετοιμαστεί το τέντωμα
{
    for (int i = 0; i < 1500; ++i) { g.run (g.blk, 0.0f); std::this_thread::sleep_for (std::chrono::milliseconds (1)); if (i > 400 && ! g.a.isStretching()) break; }
}
static void t_tempo()
{
    const double pi = 3.14159265358979;
    const int bar = 96000;   // 120 bpm
    std::vector<float> tone ((size_t) bar * 2), clicks ((size_t) bar * 2);
    for (int i = 0; i < bar; ++i) tone[(size_t) i] = tone[(size_t) (i + bar)] = 0.3f * (float) std::sin (2.0 * pi * 440.0 * i / 48000.0);
    for (int q = 0; q < 4; ++q) for (int i = 0; i < 400; ++i) clicks[(size_t) (q * 24000 + i)] = clicks[(size_t) (bar + q * 24000 + i)] = 0.8f * (float) std::sin (i * 0.4) * std::exp (-i / 80.0f);

    Rig g; g.a.prepare (g.sr);
    CHECK (g.a.restore (bar, { tone }));            // παλιό αρχείο χωρίς beats: τα βρίσκει από το tempo
    g.a.togglePlay(); g.run (256, 0.0f);
    auto orig = take (g, 48000);
    CHECK (std::fabs (freqOf (orig, g.sr) - 440.0) < 0.5);
    g.bpm = 100.0;
    auto tape = take (g, 24000);                    // αμέσως: σαν κασέτα, αλλά στον σωστό χρόνο
    CHECK (std::fabs (freqOf (tape, g.sr) - 440.0 * 100.0 / 120.0) < 2.0);
    settle (g);
    auto slow = take (g, 115200);
    printf ("120->100 bpm: %.2f Hz, rms %.3f (original %.3f)\n", freqOf (slow, g.sr), rms (slow), rms (orig));
    CHECK (std::fabs (freqOf (slow, g.sr) - 440.0) < 1.0);
    CHECK (std::fabs (rms (slow) / rms (orig) - 1.0) < 0.05);
    float worst = 0; for (size_t i = 1; i < slow.size(); ++i) worst = std::max (worst, std::fabs (slow[i] - slow[i - 1]));
    printf ("biggest step in a full cycle %.4f (sine: %.4f)\n", worst, 0.3 * 2.0 * pi * 440.0 / 48000.0);
    CHECK (worst < 0.03f);                          // χωρίς κλικ, και στην ένωση
    int n = 0; std::vector<std::vector<float>> lay; AudioLoop::Timing time;
    CHECK (g.a.snapshot (n, lay, &time) && n == bar && lay[0] == tone && time.beats == 4.0 && time.rates[0] == 48000.0);   // η αρχική ηχογράφηση μένει ανέπαφη
    g.bpm = 120.0; settle (g);
    while (std::fmod (g.beat + 1.0e-6, 4.0) > 0.01) g.run (g.blk, 0.0f);
    auto back = take (g, 48000);
    CHECK (std::fabs (freqOf (back, g.sr) - 440.0) < 0.3 && std::fabs (rms (back) - rms (orig)) < 1.0e-3);

    // τα χτυπήματα μένουν πάνω στα beats, σε πιο αργό και πιο γρήγορο tempo
    for (double bpm : { 90.0, 110.0, 140.0 })
    {
        Rig c; c.a.prepare (c.sr);
        CHECK (c.a.restore (bar, { clicks }, { 4.0, { 48000.0 } }));
        c.a.togglePlay(); c.run (256, 0.0f); c.bpm = bpm; settle (c);
        std::vector<float> x; std::vector<double> at;
        for (double b0 = c.beat; c.beat < b0 + 8.0;) { const double b = c.beat; c.run (c.blk, 0.0f); for (int i = 0; i < c.blk; ++i) { x.push_back (std::fabs (c.L[(size_t) i])); at.push_back (b + i * c.bps()); } }
        double off = 0; int found = 0; float peak = 0;
        for (double beat = std::ceil (at.front() + 0.5); beat < at.back() - 0.5; beat += 1.0)
        {
            double num = 0, den = 0; for (size_t i = 0; i < x.size(); ++i) if (std::fabs (at[i] - beat) < 0.25) { num += (at[i] - beat) * x[i] * x[i]; den += x[i] * x[i]; peak = std::max (peak, x[i]); }
            if (den > 0) { ++found; off = std::max (off, std::fabs (num / den) * 60000.0 / bpm); }
        }
        printf ("clicks at %.0f bpm: %d beats, worst offset %.1f ms, peak %.2f of 0.80\n", bpm, found, off, peak);
        CHECK (found >= 6 && off < 12.0);
    }

    // overdub σε άλλο tempo: κάθε στρώση κρατά το δικό της μήκος, και σώζεται και επιστρέφει
    g.bpm = 100.0; settle (g);
    g.a.press(); while (g.a.getLayers() < 2) g.run (256, 0.1f);
    AudioLoop::Timing t2; CHECK (g.a.snapshot (n, lay, &t2) && lay.size() == 2);
    CHECK (lay[0].size() == (size_t) bar * 2 && lay[1].size() == 115200 * 2 && t2.rates.size() == 2);
    Rig h; h.bpm = 100.0; h.a.prepare (h.sr);
    CHECK (h.a.restore (n, lay, t2)); h.a.togglePlay(); settle (h);
    double mean = 0; auto y = take (h, 115200); for (float v : y) mean += v; mean /= (double) y.size();
    CHECK (std::fabs (mean - 0.1) < 0.01 && h.a.getLayers() == 2);

    // tempo που αλλάζει μέσα σε overdub: η στρώση κλείνει κανονικά
    h.a.press(); while (h.a.getState() != AudioLoop::Over) h.run (256, 0.2f);
    h.run (20000, 0.2f); h.bpm = 130.0; while (h.a.getLayers() < 3) h.run (256, 0.2f);
    CHECK (h.a.snapshot (n, lay, &t2) && lay[2].size() == 115200 * 2);
    float lo = 1; for (float v : lay[2]) lo = std::min (lo, v); CHECK (lo > 0.19f);

    // άλλος ρυθμός δειγματοληψίας από την ηχογράφηση: ίδιος τόνος
    Rig r; r.sr = 44100.0; r.a.prepare (r.sr);
    CHECK (r.a.restore (bar, { tone }, { 4.0, { 48000.0 } })); r.a.togglePlay(); settle (r);
    auto z = take (r, 44100); printf ("48k recording at 44.1k: %.2f Hz\n", freqOf (z, r.sr));
    CHECK (std::fabs (freqOf (z, r.sr) - 440.0) < 1.5);

    // ταχύτητα: 60 δλ στερεοφωνικά
    std::vector<float> big (48000 * 60), oL, oR; for (size_t i = 0; i < big.size(); ++i) big[i] = 0.2f * (float) std::sin (i * 0.05);
    std::atomic<bool> stop { false }; const auto t0 = std::chrono::steady_clock::now();
    stretchLoop (big, big, oL, oR, 48000 * 66, 48000.0, 1.0, stop);
    printf ("60 s of audio stretched in %.2f s\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
}

int main()
{
    t_tempo();
    // 120 bpm: μέτρο = 2 s = 96000 δείγματα
    Rig g; g.a.prepare (g.sr);
    g.beat = 0.3;   // μέσα στο μέτρο
    g.a.press(); g.run (256, 0.0f);
    CHECK (g.a.getState() == AudioLoop::Armed);
    g.run (96000, 0.25f);   // περνά το όριο του μέτρου και γράφει
    CHECK (g.a.getState() == AudioLoop::Rec);
    g.a.press(); g.run (256, 0.25f);
    CHECK (g.a.getState() == AudioLoop::Closing);
    g.run (96000 * 2, 0.25f);
    CHECK (g.a.getState() == AudioLoop::Play);
    CHECK (g.a.getLayers() == 1);
    int len = 0; std::vector<std::vector<float>> lay;
    CHECK (g.a.snapshot (len, lay));
    printf ("loop length %d samples (%.3f bars)\n", len, len / 96000.0);
    CHECK (len % 96000 == 0 && len >= 96000);
    // το loop παίζει πίσω: είσοδος 0 → έξοδος ≈ 0.25
    g.run (4096, 0.0f);
    CHECK (std::fabs (g.L[10] - 0.25f) < 1e-4f);
    // overdub: ξεκινά στο wrap και κλείνει μετά από ένα κύκλο
    g.a.press(); g.run (256, 0.0f);
    CHECK (g.a.getState() == AudioLoop::ArmOver);
    g.run ((int) len * 2 + 4096, 0.1f);
    CHECK (g.a.getLayers() == 2);
    CHECK (g.a.getState() == AudioLoop::Play);
    g.run (4096, 0.0f);
    CHECK (std::fabs (g.L[10] - 0.35f) < 1e-3f);
    // undo
    g.a.undo(); g.run (512, 0.0f);
    CHECK (g.a.getLayers() == 1);
    g.run (512, 0.0f); CHECK (std::fabs (g.L[10] - 0.25f) < 1e-3f);
    // stop / play
    g.a.togglePlay(); g.run (512, 0.0f);
    CHECK (g.a.getState() == AudioLoop::Stopped); CHECK (std::fabs (g.L[10]) < 1e-6f);
    g.a.togglePlay(); g.run (96000 * 2, 0.0f);
    CHECK (g.a.getState() == AudioLoop::Play);
    // snapshot/restore σε νέο looper
    Rig h; h.a.prepare (h.sr);
    CHECK (g.a.snapshot (len, lay));
    CHECK (h.a.restore (len, lay));
    CHECK (h.a.getState() == AudioLoop::Stopped && h.a.getLayers() == 1);
    h.a.togglePlay(); h.run (96000 * 2 + 4096, 0.0f);
    CHECK (std::fabs (h.L[10] - 0.25f) < 1e-3f);
    // clear
    g.a.clear(); g.run (512, 0.0f);
    CHECK (g.a.getState() == AudioLoop::Idle && g.a.getLayers() == 0);
    // ακύρωση πριν το όριο
    g.a.press(); g.run (256, 0.0f); g.a.press(); g.run (256, 0.0f);
    CHECK (g.a.getState() == AudioLoop::Idle);
    // 4 στρώσεις και όριο
    Rig m; m.a.prepare (m.sr); m.beat = 0.0;
    m.a.press(); m.run (512, 0.0f); m.a.press(); m.run (256, 0.0f);  // αρχίζει αμέσως (beat=0)... 
    m.a.press(); m.run (96000 * 2, 0.1f);
    for (int k = 0; k < 6; ++k) { m.a.press(); m.run (96000 * 3, 0.05f); }
    printf ("layers after many presses: %d (max 4)\n", m.a.getLayers());
    CHECK (m.a.getLayers() <= 4);
    printf (fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails != 0;
}
