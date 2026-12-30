// Headless tests για το Linear (LinearTake + Engine). Χρησιμοποιεί το Rig του engine_tests.cpp και το πραγματικό Rec Audio.
#define main engine_tests_main
#include "engine_tests.cpp"
#undef main

static const double BPS = 256.0 / 48000.0 * 2.0;   // beats ανά buffer στα 120 bpm
static double now (Rig& r) { return r.e.beatPosOut.load(); }
static void poll (Rig& r) { r.e.linear.poll (now (r), [&] (int b) { return r.e.liveLoopNotes (b); }); }
static void to (Rig& r, double beat) { while (now (r) < beat - 1e-9) { r.step (1); poll (r); } }
static void recTo (Rig& r, bool on)   // A#0, και περιμένει το νήμα της εγγραφής
{
    r.e.recorder.pressButton();
    for (int i = 0; i < 400 && (r.e.recorder.getState() == RecorderEngine::State::Recording) != on; ++i) juce::Thread::sleep (5);
    CHECK ((r.e.recorder.getState() == RecorderEngine::State::Recording) == on);
    r.step (1); poll (r);
}
static juce::File dir() { auto d = juce::File ("/tmp/flow-linear-test"); d.createDirectory(); return d; }
static LoopSlot mk (int note, double beats)
{
    LoopSlot x; x.nLayers = 1; x.beats = beats; x.lbeats[0] = beats;
    for (int i = 0; i < (int) beats; ++i) { x.layers[0].push_back ({ (double) i, true, note, 100 }); x.layers[0].push_back ({ i + 0.5, false, note, 0 }); }
    return x;
}
static bool eq (double a, double b, double tol = 0.03) { return std::abs (a - b) < tol; }

static void t_free_and_loop()
{
    std::printf ("ελεύθερο παίξιμο, εγγραφή λούπας, επαναλήψεις, στοπ, συνεχόμενο παίξιμο\n");
    Rig r; r.add (0, 36, 59); r.add (1, 60, 83); r.e.recorder.setFolder (dir());
    r.on (72); r.off (72); r.step (3); poll (r);
    CHECK (r.e.linear.empty());                                         // πριν από το A#0 δεν γράφεται τίποτα
    recTo (r, true);
    auto& L = r.e.linear; const double o = L.originBeat();
    CHECK (L.isOn() && eq (o, now (r), 0.05) && L.lane (1).notes.empty());
    to (r, o + 1); r.on (74); to (r, o + 2); r.off (74); r.step (1); poll (r);
    CHECK (L.lane (1).notes.size() == 1 && eq (L.lane (1).notes[0].t, o + 1) && eq (L.lane (1).notes[0].e, o + 2));
    // λούπα στο block 1
    r.e.pressMain (0); r.step (2); poll (r);
    CHECK (L.lane (0).segs.size() == 1 && L.lane (0).segs[0].rec);
    r.on (40); r.step (30); r.off (40); r.step (2); poll (r);
    CHECK (L.lane (0).notes.size() == 1);
    const double a = r.e.blocks[0].recStart; to (r, a + 3); r.on (45); to (r, a + 3.5); r.off (45);
    r.e.pressMain (0); to (r, a + 4.2);
    CHECK (r.e.loopStateOut[0].load() == loopPlay);
    CHECK (L.lane (0).segs.size() == 1);
    { const auto& s = L.lane (0).segs[0]; CHECK (! s.rec && s.first && s.open && eq (s.L, 4, 1e-6) && eq (s.a, a) && s.notes.size() == 2); }
    CHECK (L.lane (0).notes.empty());                                   // οι νότες της λούπας δεν φαίνονται δύο φορές
    to (r, a + 9); r.on (76); to (r, a + 9.5); r.off (76); r.step (1); poll (r);
    CHECK (L.lane (1).notes.size() == 2);                               // το ελεύθερο παίξιμο συνεχίζει
    to (r, a + 13.0);
    CHECK (L.lane (0).segs.size() == 1 && L.lane (0).notes.empty());    // οι επαναλήψεις δεν γεμίζουν νότες
    r.e.pressTile (0, 0); to (r, a + 17.0);
    CHECK (! L.lane (0).segs[0].open && eq (L.lane (0).segs[0].e, a + 16, 1e-6));   // στοπ ακριβώς στο μέτρο
    const double p = std::fmod (r.e.blocks[0].loopAnchor - L.originBeat() + 400, 4); CHECK (eq (L.barOffset(), p < 0.02 || p > 3.98 ? 0 : p));
    // ξαναμπαίνει: νέο κομμάτι, όχι «πρώτο»
    r.e.pressTile (0, 0); to (r, a + 21.0);
    CHECK (L.lane (0).segs.size() == 2 && ! L.lane (0).segs[1].first);
    recTo (r, false);
    const double e = L.endBeat();
    CHECK (! L.isOn() && ! L.lane (0).segs[1].open);
    to (r, now (r) + 4); r.on (77); r.off (77); r.step (2); poll (r);
    CHECK (L.endBeat() == e && L.lane (1).notes.size() == 2);           // μετά το στοπ δεν προστίθεται τίποτα
    recTo (r, true);                                                    // νέα λήψη: καθαρή, αλλά η λούπα που παίζει ήδη φαίνεται από την αρχή
    CHECK (L.lane (1).notes.empty() && L.lane (0).segs.size() == 1 && L.lane (0).segs[0].s == L.originBeat() && ! L.lane (0).segs[0].first);
    recTo (r, false);
}

static void t_overdub_mute_switch()
{
    std::printf ("overdub, σίγαση, αλλαγή πλακιδίου, ακύρωση εγγραφής\n");
    Rig r; r.add (0, 36, 59); r.e.recorder.setFolder (dir());
    r.e.setSlot (0, 1, mk (40, 4)); r.e.setSlot (0, 2, mk (45, 8));
    recTo (r, true); auto& L = r.e.linear;
    r.e.pressTile (0, 1); r.step (2); poll (r);
    CHECK (L.lane (0).segs.size() == 1 && L.lane (0).segs[0].notes.size() == 4);
    const double a = r.e.blocks[0].loopAnchor;
    to (r, a + 2); r.e.pressTile (0, 2); to (r, a + 5);
    CHECK (L.lane (0).segs.size() == 2 && eq (L.lane (0).segs[0].e, a + 4, 1e-6) && eq (L.lane (0).segs[1].s, a + 4, 1e-6) && eq (L.lane (0).segs[1].L, 8, 1e-6));
    CHECK (L.lane (0).segs[1].notes.size() == 8 && L.lane (0).segs[1].notes[0].note == 45);
    r.e.pressMute (0); r.step (3); poll (r); CHECK (! L.lane (0).segs.back().open);
    r.e.pressMute (0); r.step (3); poll (r); CHECK (L.lane (0).segs.back().open && L.lane (0).segs.size() == 3);
    r.e.pressMain (0); r.step (2); r.on (50); r.step (20); r.off (50); r.step (2); poll (r);   // overdub: η νότα φαίνεται πάνω από τη λούπα
    CHECK (r.e.loopStateOut[0].load() == loopOver && L.lane (0).notes.size() == 1 && L.lane (0).segs.back().open);
    r.e.pressMain (0); to (r, now (r) + 5);
    CHECK (r.e.loopLayersOut[0].load() == 2 && L.lane (0).segs.back().notes.size() > 8 && L.lane (0).notes.size() == 1);
    r.e.pressUndo (0); to (r, now (r) + 2); CHECK (! L.lane (0).segs.back().open);
    const size_t n = L.lane (0).segs.size();
    r.e.blocks[0].autoPaused = false; r.e.pressMain (0); r.step (2); r.on (52); r.step (20); r.off (52); r.step (2); poll (r);
    CHECK (L.lane (0).segs.back().rec);
    r.e.pressUndo (0); to (r, now (r) + 2);
    CHECK (L.lane (0).segs.size() == n && L.lane (0).notes.size() == 2);   // ακυρώθηκε: μένει ό,τι ακούστηκε, ως ελεύθερο παίξιμο
    recTo (r, false);
}

static void t_shift_and_order()
{
    std::printf ("αλλαγή ρολογιού, νότες που μένουν, ουρά που γεμίζει\n");
    auto f = [] (int) { return std::vector<LinearTake::LoopNote>(); };
    LinearTake t; std::bitset<128> s;
    t.begin (10, true, 0, false); s.set (60); t.noteOn (0, 11, 60); t.sample (0, 11.5, {}, s); t.clock (12, 13.5);   // +1.5
    t.begin (13.5, true, 0, false); s.reset(); t.sample (0, 14.5, {}, s); t.clock (14.5, 14.5);
    t.poll (14.5, f);
    CHECK (eq (t.originBeat(), 11.5) && eq (t.lane (0).notes[0].t, 12.5) && eq (t.lane (0).notes[0].e, 14.5) && eq (t.length(), 3.0));
    t.begin (14.5, false, 0, false); t.poll (15, f); CHECK (eq (t.length(), 3.0));
    LinearTake u; u.noteOn (2, 0.9, 64); s.set (64); u.sample (2, 0.95, {}, s); u.begin (1.0, true, 0.6, true); s.reset(); u.clock (1.1, 1.1); u.sample (2, 1.4, {}, s);
    u.poll (1.4, f); CHECK (u.lane (2).notes.size() == 1 && eq (u.lane (2).notes[0].e, 1.4));      // αυτόματο Rec Audio: η πρώτη νότα δεν χάνεται
    for (int i = 0; i < 100; ++i) u.clock (2.1 + i, 2.1 + i), u.begin (2.1 + i, i < 99, 0, true);
    u.poll (200, f); CHECK (eq (u.endBeat(), 5.4, 0.1));                                           // και η ησυχία στο τέλος κόβεται
    LinearTake v; for (int i = 0; i < 40000; ++i) v.noteOn (0, i, 60); CHECK (v.droppedEvents() == 40000 - 32768);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_free_and_loop(); t_overdub_mute_switch(); t_shift_and_order();
    dir().deleteRecursively();
    std::printf ("%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    std::fflush (stdout); _exit (fails ? 1 : 0);
}
