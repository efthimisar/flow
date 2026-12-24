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
int main()
{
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
