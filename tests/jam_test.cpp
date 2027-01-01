// Headless tests για το Maschine Jam (JamControl): στέλνει ψεύτικα reports πλήκτρων στην πραγματική Engine και διαβάζει τα φωτάκια. Δεν ελέγχει τη σύνδεση USB.
#define main engine_tests_main
#include "engine_tests.cpp"
#undef main
#include "../Source/JamControl.h"

using J = JamControl;
static bool eq (double a, double b, double tol) { return std::abs (a - b) <= tol; }
static LoopSlot mk (int note, double beats)
{
    LoopSlot x; x.nLayers = 1; x.beats = beats; x.lbeats[0] = beats;
    for (int i = 0; i < (int) beats; ++i) { x.layers[0].push_back ({ (double) i, true, note, 100 }); x.layers[0].push_back ({ i + 0.5, false, note, 0 }); }
    return x;
}
struct Pad
{
    Rig r; J j { r.e }; uint8_t d[17] { 1 }; juce::uint32 ms = 1000;
    int view = 0, rows = -1, views = 0, recs = 0, edits = 0, quant = 0, saves = 0, links = 0, loads = 0, pick = 0; bool list = false; juce::String msg;
    Pad()
    {
        j.onSelect = [this] (int b) { r.e.selectedBlock = b; }; j.onRow = [this] (int x) { rows = x; r.e.launchRow (x); };
        j.onSet = [this] (int s) { r.e.activeSet = s; }; j.onView = [this] (int v) { view = v; }; j.viewNow = [this] { return view; }; j.onSave = [this] { ++saves; };
        j.onAudioIn = [this] { r.e.audioInOn = 1 - r.e.audioInOn.load(); }; j.onLink = [this] { ++links; }; j.onMetronome = [this] { r.e.clickOn = 1 - r.e.clickOn.load(); };
        j.browsing = [this] { return list; }; j.onBrowse = [this] (int d, bool go) { if (go) { ++loads; list = false; } else if (d != 0) pick += d; else list = ! list; };
        j.onNextView = [this] { ++views; view = (view + 1) % 3; }; j.onRecAudio = [this] { ++recs; };
        j.onEdited = [this] { ++edits; }; j.onQuantize = [this] (bool x) { quant += x ? 1 : 10; };
        j.linearShown = [this] { return view == 2; }; j.hue = [] (int b) { return b % 6 + 1; }; j.onMessage = [this] (const juce::String& s) { msg = s; };
    }
    void raw (int n, bool on) { if (on) d[2 + n / 8] |= (uint8_t) (1 << (n % 8)); else d[2 + n / 8] &= (uint8_t) ~(1 << (n % 8)); }
    void send() { ms += 20; j.report (d, 17, ms); }
    void set (int n, bool on) { raw (n, on); send(); }
    void tap (int n) { set (n, true); set (n, false); }
    void pad (int row, int col) { tap (J::kPad1 + row * 8 + col); }
    void turn (int t) { d[1] = (uint8_t) ((d[1] + t) & 15); send(); }
    int led (int row, int col) { return j.pads[(size_t) (8 + row * 8 + col)]; }
    void draw (juce::uint32 at) { j.render (at); }          // at: πολλαπλάσιο του 500 = φάση «αναμμένο», +250 = «σβηστό»
    void to (double beat) { while (r.e.beatPosOut.load() < beat) r.step (1); }
    double now() { return r.e.beatPosOut.load(); }
};

static void t_loops()
{
    std::printf ("Loop view: χρώματα, launch, stop ανά block, scenes\n");
    Pad p; p.r.add (0, 36, 59); p.r.add (1, 60, 83);
    p.r.e.setSlot (0, 1, mk (40, 4)); p.r.e.setSlot (1, 1, mk (70, 4)); p.r.e.setSlot (0, 2, mk (45, 4)); p.send(); p.r.step (2);
    p.draw (10000);
    CHECK (p.led (1, 0) == J::colour (1, 0) && p.led (1, 1) == J::colour (2, 0) && p.led (0, 0) == 0);       // χρώμα του block, άδειο σβηστό
    CHECK (p.led (1, 6) == J::whiteDim && p.led (1, 7) == J::whiteDim && p.led (0, 6) == 0);
    CHECK (p.j.pads[72] == J::white && p.j.pads[73] == J::colour (2, 1) && p.j.pads[74] == 0);                // A λευκό = επιλεγμένο
    p.pad (1, 1); p.r.step (3); p.draw (10000);
    CHECK (p.r.e.liveRow[1].load() == 1 && p.led (1, 1) == J::white && p.r.e.selectedBlock.load() == 1 && p.j.pads[73] == J::white);
    CHECK (p.j.pads[1] == J::white && p.j.pads[0] == 0);
    CHECK (p.j.keys[28] == 127 && p.j.keys[0] > 0 && p.j.keys[0] < 30 && p.j.keys[32] == p.j.keys[0] && p.j.keys[36] == 0);   // PLAY τέρμα, SONG και TEMPO χαμηλά, SELECT σβηστό
    p.set (J::kSong, true); p.draw (10000); CHECK (p.j.keys[0] == 127); p.set (J::kSong, false);
    p.tap (J::kScene1 + 1); p.r.step (1); p.draw (10000); CHECK (p.r.e.loopStopPendOut[1].load() == 1);      // ■ του block 2
    p.tap (J::kScene1 + 1); p.r.step (1); CHECK (p.r.e.loopStopPendOut[1].load() == 0);                       // ξανά = ακύρωση
    p.tap (J::kScene1 + 1); p.to (p.now() + 5.0); p.draw (10000);
    CHECK (p.r.e.loopStoppedOut[1].load() == 1 && p.led (1, 1) == J::colour (2, 0));
    p.pad (1, 6); CHECK (p.rows == 1); p.draw (p.ms); CHECK (p.led (1, 6) == J::green); p.draw (p.ms + 1000); CHECK (p.led (1, 6) == J::whiteDim);
    p.to (p.now() + 5.0); p.draw (10000); CHECK (p.led (1, 0) == J::white && p.led (1, 1) == J::white);
    p.pad (1, 7); p.draw (p.ms); CHECK (p.led (1, 7) == J::red); p.to (p.now() + 5.0);
    CHECK (p.r.e.loopStoppedOut[0].load() == 1 && p.r.e.loopStoppedOut[1].load() == 1);
    p.pad (6, 6); CHECK (p.rows == 1);                                                                         // άδεια σκηνή: τίποτα
    p.tap (J::kGrid); CHECK (p.quant == 11);
    p.set (J::kTempo, true); p.turn (5); p.turn (-2); p.set (J::kTempo, false); CHECK (p.r.e.tempo.load() == 123.0);
    p.turn (4); CHECK (p.r.e.tempo.load() == 123.0);
    p.tap (J::kNext); CHECK (p.r.e.activeSet.load() == 1); p.draw (10000); CHECK (p.led (1, 0) == 0 && p.j.keys[31] == 127);
}

static void t_rec()
{
    std::printf ("εγγραφή όπως στο Ableton: ένα pad, αναβοσβήνει στο beat, σταθερό κόκκινο όσο γράφει, ξανά το pad = κλείνει και παίζει λευκό\n");
    Pad p; p.r.add (0, 36, 59); p.send(); p.r.step (2);
    const double t0 = p.now(); p.pad (3, 0); p.r.step (1); p.draw (10000); CHECK (p.led (3, 0) == J::red);
    p.to (t0 + 0.75); p.draw (10000); CHECK (p.led (3, 0) == 0); p.to (t0 + 1.25); p.draw (10000); CHECK (p.led (3, 0) == J::red);
    p.tap (J::kRec); CHECK (p.recs == 1 && p.r.e.rowPendRec[0].load() == 1);                                  // REC = Rec Audio, δεν αγγίζει τη λούπα
    p.to (t0 + 4.2); p.r.on (40); p.to (p.now() + 1.0); p.r.off (40); p.draw (10000);
    CHECK (p.r.e.liveRow[0].load() == 3 && p.r.e.loopStateOut[0].load() == loopRec && p.led (3, 0) == J::red && p.j.keys[29] == 14);
    p.draw (10250); CHECK (p.led (3, 0) == J::red);
    p.to (t0 + 7.0); p.pad (3, 0); p.r.step (2); p.draw (10250); CHECK (p.led (3, 0) == J::redDim);           // κλείνει στο τέλος του μέτρου
    {   // παίζει λούπα: χαμηλό σταθερό κόκκινο ως το μέτρο, μετά αναβοσβήνει τέσσερις φορές
        Pad w; w.r.add (0, 36, 59); w.r.add (1, 60, 83); w.r.e.setSlot (0, 1, mk (40, 4)); w.r.step (2); w.r.e.pressTile (0, 1); w.r.step (2); const double a = w.r.e.blocks[0].loopAnchor;
        w.to (a + 1.6); w.pad (0, 1); w.r.step (2); for (double x : { 1.8, 2.3, 3.9 }) { w.to (a + x); w.draw (10000); CHECK (w.led (0, 1) == J::redDim); w.draw (10250); CHECK (w.led (0, 1) == J::redDim); }
        for (int k = 0; k < 4; ++k) { w.to (a + 4.1 + k); w.draw (10000); CHECK (w.led (0, 1) == J::red); w.to (a + 4.7 + k); w.draw (10000); CHECK (w.led (0, 1) == 0); }
        w.to (a + 8.2); CHECK (w.r.e.loopStateOut[1].load() == loopRec);
    }
    p.to (t0 + 8.2); p.draw (10000);
    CHECK (p.r.e.loopStateOut[0].load() == loopPlay && p.r.e.blocks[0].loopBeats == 4.0 && p.led (3, 0) == J::white);
}

static void t_clear_copy()
{
    std::printf ("CLEAR + pad, DUPLICATE\n");
    Pad p; p.r.add (0, 36, 59); p.r.add (1, 60, 83); p.r.e.setSlot (0, 1, mk (40, 4)); p.r.e.setSlot (0, 2, mk (41, 8)); p.send();
    p.pad (1, 0); p.r.step (3);
    p.set (J::kDuplicate, true); p.pad (1, 0); p.draw (10000); CHECK (p.led (1, 0) == J::white); p.pad (4, 1); p.pad (2, 0); p.set (J::kDuplicate, false);
    CHECK (p.r.e.tileHasLoop (1, 4) && p.edits == 1 && p.msg.isNotEmpty());                                     // δεν γράφει πάνω σε λούπα
    LoopSlot q; CHECK (p.r.e.getSlot (0, 2, q) && q.beats == 8.0 && p.r.e.getSlot (1, 4, q) && q.beats == 4.0 && q.layers[0].size() == 8);
    p.set (J::kDuplicate, true); p.pad (1, 0); p.pad (0, 1); p.set (J::kDuplicate, false); p.r.step (2);       // σε ζωντανή άδεια γραμμή: σταματημένο
    CHECK (p.r.e.tileHasLoop (1, 0) && p.r.e.loopStoppedOut[1].load() == 1); p.to (p.now() + 5.0); CHECK (p.r.fk[1]->ons (40) == 0);
    p.pad (0, 1); p.to (p.now() + 6.0); CHECK (p.r.fk[1]->ev.size() > 0 && p.r.e.loopStoppedOut[1].load() == 0);
    p.set (J::kClear, true); p.pad (2, 0); p.pad (1, 0); p.pad (6, 0); p.set (J::kClear, false); p.r.step (3); p.draw (10000);
    CHECK (! p.r.e.tileHasLoop (0, 2) && ! p.r.e.tileHasLoop (0, 1) && p.led (1, 0) == 0);
    std::map<int, int> h; for (auto& e : p.r.fk[0]->ev) h[e.note] = e.on ? 1 : 0; int n = 0; for (auto& x : h) n += x.second; CHECK (n == 0);   // καμία νότα δεν κολλάει
    const int before = p.r.fk[0]->ons (40); p.to (p.now() + 5.0); CHECK (p.r.fk[0]->ons (40) == before);
}

static void t_shift()
{
    std::printf ("STEP: πατημένο encoder = ύψος, SHIFT + encoder = 1/16\n");
    Pad p; p.r.add (0, 36, 59); p.send();
    auto up = [&] (int d) { p.set (J::kEncPush, true); p.turn (d); p.set (J::kEncPush, false); }; auto mv = [&] (int d) { p.set (J::kShift, true); p.turn (d); p.set (J::kShift, false); };
    up (1); mv (-1); CHECK (p.edits == 0);                                                      // έξω από το STEP δεν κάνει τίποτα
    p.r.e.setSlot (0, 1, mk (40, 32)); p.pad (1, 0); p.r.step (3); p.tap (J::kStep); p.r.e.pressPlayStop(); p.to (p.now() + 3.0); p.draw (10000);
    CHECK (p.j.keys[27] != 0); for (int l : { 5, 6, 7, 8 }) CHECK (p.j.keys[(size_t) l] == (l == 5 || l == 8 ? 14 : 0));
    LoopNoteRef c; std::vector<LoopNoteRef> v; p.turn (1); CHECK (p.j.stepCursor (c) && c.start == 1.0); const double dur = c.dur;
    up (2); up (-1); CHECK (p.j.stepCursor (c) && c.note == 41 && c.start == 1.0);
    mv (1); p.draw (10000); CHECK (p.j.stepCursor (c) && c.start == 1.25 && c.note == 41 && std::abs (c.dur - dur) < 1.0e-6 && p.led (0, 5) == J::white && p.led (0, 4) != J::white);
    mv (-2); CHECK (p.j.stepCursor (c) && c.start == 0.75);
    up (-1); mv (-3);                                              // στο 0 έχει ίδια νότα: την προσπερνά, και γυρίζει στο τέλος
    CHECK (p.j.stepCursor (c) && c.start == 31.75 && c.note == 40 && p.j.stepPage() == 1);
    mv (1); CHECK (p.j.stepCursor (c) && c.start == 0.25 && p.j.stepPage() == 0);
    p.r.e.getLoopNotes (0, v); CHECK (v.size() == 32); for (auto& x : v) CHECK (std::abs (x.dur - dur) < 1.0e-6);
    p.tap (J::kStep); const int e = p.edits; up (1); mv (1); CHECK (p.edits == e); p.draw (10000); CHECK (p.j.keys[27] == 14);
    p.tap (J::kStep); for (int k : { J::kUp, J::kDown, J::kLeft, J::kRight }) p.tap (k); CHECK (p.edits == e);   // ο σταυρός δεν πειράζει νότες
}

static void t_step()
{
    std::printf ("STEP: βήματα, κέρσορας, ύψος, σελίδες\n");
    Pad p; p.r.add (0, 36, 59); p.r.add (1, 60, 83); p.send();
    p.tap (J::kStep); CHECK (p.j.mode() == J::modeLoops && p.msg.isNotEmpty());                                // χωρίς λούπα δεν ανοίγει
    p.r.e.setSlot (0, 1, mk (40, 32)); p.pad (1, 0); p.r.step (3); p.tap (J::kStep); CHECK (p.j.mode() == J::modeStep);
    p.r.e.pressPlayStop(); p.to (p.now() + 3.0); p.draw (10000);                                               // σταματημένη: δεν φαίνεται η θέση
    CHECK (p.led (0, 0) == J::white && p.led (0, 4) == J::colour (1, 2) && p.led (0, 1) == J::colour (1, 0) && p.led (0, 2) == 0);
    CHECK (p.j.pads[0] == J::white && p.j.pads[1] == J::whiteDim && p.j.pads[2] == 0);                         // 8 μέτρα = 2 σελίδες
    LoopNoteRef c; p.turn (1); CHECK (p.j.stepCursor (c) && c.start == 1.0 && c.note == 40);
    p.set (J::kEncPush, true); p.turn (3); p.turn (-1); p.set (J::kEncPush, false); CHECK (p.j.stepCursor (c) && c.start == 1.0 && c.note == 42);
    p.pad (0, 2); CHECK (p.j.stepCursor (c) && c.start == 0.5 && c.note == 42);                                // η νέα παίρνει το ύψος του κέρσορα
    std::vector<LoopNoteRef> v; p.r.e.getLoopNotes (0, v); CHECK (v.size() == 33);
    p.pad (0, 0); p.r.e.getLoopNotes (0, v); CHECK (v.size() == 32 && v[0].start == 0.5);
    p.tap (J::kScene1 + 1); p.pad (7, 7); p.r.e.getLoopNotes (0, v); CHECK (v.size() == 33 && v.back().start == 31.75);
    p.draw (10000); CHECK (p.led (7, 7) == J::white && p.j.stepPage() == 1);
    p.turn (1); CHECK (p.j.stepPage() == 0);                                                                   // μετά την τελευταία, η πρώτη
    p.tap (J::kScene1 + 5); CHECK (p.j.stepPage() == 0);
    const int e = p.edits; CHECK (e == 5);
    p.r.fk[0]->ev.clear(); p.r.e.pressPlayStop(); p.to (p.now() + 40.0); CHECK (p.r.fk[0]->ons (42) >= 3);
    p.tap (J::kGroupA + 1); p.draw (10000); CHECK (p.j.mode() == J::modeStep && p.led (0, 0) == 0); p.pad (0, 0); CHECK (p.edits == e);
    p.tap (J::kStep); CHECK (p.j.mode() == J::modeLoops);
    // πιο κοντή στρώση: φαίνεται σε κάθε επανάληψη, σβήνει από όλες
    auto L = mk (45, 8); L.nLayers = 2; L.lbeats[1] = 4.0; L.layers[1] = { { 0.5, true, 50, 90 }, { 0.75, false, 50, 0 } };
    p.r.e.setSlot (0, 5, L); p.pad (5, 0); p.to (p.now() + 5.0); p.tap (J::kStep); p.draw (10000); CHECK (p.j.pads[1] == 0);
    p.r.e.pressPlayStop(); p.to (p.now() + 3.0); p.draw (10000);
    CHECK (p.led (0, 2) == J::colour (1, 2) && p.led (2, 2) == J::colour (1, 2)); p.pad (2, 2); p.draw (10000); CHECK (p.led (0, 2) == 0 && p.led (2, 2) == 0);
}

static void t_linear()
{
    std::printf ("Linear: μέρη, μετακίνηση, Rec Audio\n");
    Pad p; p.r.add (0, 36, 59); p.r.add (1, 60, 83); p.send(); p.view = 2; CHECK (p.j.mode() == J::modeLoops);  // χωρίς λήψη: λούπες
    LinearTake::Data d; d.length = 80.0; d.lanes[0].notes.push_back ({ 0.0, 3.0, 40, false }); d.lanes[1].notes.push_back ({ 50.0, 51.0, 70, false });
    p.r.e.linear.restore (d); p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); CHECK (p.j.mode() == J::modeLinear);
    p.draw (10000);                                                                                            // 20 μέτρα: 3 ανά μέρος, 7 μέρη
    CHECK (p.led (0, 0) == J::white && p.led (0, 1) == 0 && p.led (1, 4) == J::colour (2, 0) && p.led (6, 0) == 0);
    CHECK (p.j.pads[0] == J::white && p.j.pads[6] == J::whiteDim && p.j.pads[7] == 0);
    p.pad (1, 4); CHECK (p.r.e.pieceSeek.load() == 48.0); p.draw (10000); CHECK (p.led (1, 4) == J::white && p.led (0, 0) == J::colour (1, 0));
    p.turn (2); CHECK (p.r.e.pieceSeek.load() == 56.0); p.turn (-1); CHECK (p.r.e.pieceSeek.load() == 52.0);
    p.tap (J::kScene1 + 7); CHECK (p.r.e.pieceSeek.load() == 52.0); p.tap (J::kScene1); p.turn (-3); CHECK (p.r.e.pieceSeek.load() == 0.0);
    p.r.step (1); p.r.e.pieceView = 1; p.tap (J::kPlay); p.r.step (4); CHECK (p.r.e.piecePlaying.load() == 1);
    p.r.e.pieceSeek = 0.0; p.tap (J::kRight); p.tap (J::kRight); p.tap (J::kLeft); CHECK (p.r.e.pieceSeek.load() == 4.0);                        // σταυρός: μέτρο μέτρο, και block
    p.r.e.selectedBlock = 0; p.tap (J::kDown); CHECK (p.r.e.selectedBlock.load() == 1); p.tap (J::kDown); CHECK (p.r.e.selectedBlock.load() == 1);
    p.tap (J::kUp); p.tap (J::kUp); CHECK (p.r.e.selectedBlock.load() == 0); p.draw (10000); CHECK (p.j.keys[5] == 14 && p.j.keys[6] == 14);
    p.tap (J::kRec); CHECK (p.recs == 1 && p.r.e.loopStateOut[0].load() == loopOff);                           // εδώ REC = Rec Audio
    p.tap (J::kSong); CHECK (p.view == 0 && p.j.mode() == J::modeLoops);
    p.r.add (6, 36, 59); p.view = 2; p.tap (J::kNext); p.draw (10000); CHECK (p.led (0, 0) == 0);
}

static void t_keys()
{
    std::printf ("οθόνες, set, Audio In, Link, LEVEL, UNDO / REDO στις λούπες\n");
    Pad p; p.r.add (0, 36, 59); p.r.add (1, 60, 83); p.r.e.setSlot (0, 1, mk (40, 4)); p.r.e.setSlot (1, 2, mk (70, 8)); p.send(); p.r.step (2);
    p.tap (J::kNotes); CHECK (p.view == 1); p.draw (10000); CHECK (p.j.keys[23] == 127 && p.j.keys[22] == 14 && p.j.keys[24] == 14);
    p.tap (J::kLock); CHECK (p.view == 2); p.tap (J::kPerform); CHECK (p.view == 0);
    p.tap (J::kGroupA + 6); CHECK (p.saves == 1); p.tap (J::kCue); CHECK (p.links == 1);
    p.tap (J::kIn1); p.draw (10000); CHECK (p.r.e.audioInOn.load() == 1 && p.j.keys[12] == 127); p.tap (J::kIn1); p.draw (10000); CHECK (p.j.keys[12] == 14);
    for (int v = 0; v < 3; ++v) { p.view = v; p.draw (10000); CHECK (p.j.keys[26] == 127); p.tap (J::kSwing); p.draw (10000); CHECK (p.r.e.clickOn.load() == 0 && p.j.keys[26] == 14); p.tap (J::kSwing); CHECK (p.r.e.clickOn.load() == 1); } p.view = 0;
    p.tap (J::kBrowse); p.draw (10000); CHECK (p.list && p.j.keys[16] == 127); const double bpm = p.r.e.tempo.load(); p.turn (2); p.turn (-1); CHECK (p.pick == 1 && p.r.e.tempo.load() == bpm);
    p.tap (J::kEncPush); CHECK (p.loads == 1 && ! p.list); p.tap (J::kBrowse); p.tap (J::kBrowse); CHECK (! p.list && p.loads == 1);
    p.r.e.meterL = 0.1f; p.r.e.meterR = 0.0f; p.draw (10000); CHECK (p.j.keys[37] == 127 && p.j.keys[40] == 127 && p.j.keys[41] == 0 && p.j.keys[45] == 0);
    auto undo = [&] (int c) { p.set (J::kShift, true); p.pad (0, c); p.set (J::kShift, false); };
    undo (0); CHECK (p.msg == "Nothing to undo" && ! p.r.e.tileHasLoop (0, 0));
    p.set (J::kClear, true); p.pad (2, 1); p.set (J::kClear, false); CHECK (! p.r.e.tileHasLoop (1, 2));
    p.set (J::kShift, true); p.draw (10000); CHECK (p.led (0, 0) == J::white && p.led (0, 1) == 0); p.set (J::kShift, false);
    undo (0); LoopSlot q; CHECK (p.r.e.getSlot (1, 2, q) && q.beats == 8.0 && q.layers[0].size() == 16); undo (0); CHECK (p.msg == "Nothing to undo");
    p.pad (1, 0); p.r.step (3); p.r.e.selectedBlock = 0; std::vector<LoopNoteRef> v; p.r.e.getLoopNotes (0, v); const auto n0 = v.size(); CHECK (n0 == 4);      // ζωντανή λούπα: νότα, σβήσιμο, πίσω
    p.r.e.addLoopNote (0, 0.25, 0.2, 50, 100); p.r.e.getLoopNotes (0, v); CHECK (v.size() == n0 + 1);
    undo (0); p.r.e.getLoopNotes (0, v); CHECK (v.size() == n0 && p.msg == "Undo"); undo (1); p.r.e.getLoopNotes (0, v); CHECK (v.size() == n0 + 1 && p.msg == "Redo"); undo (1); CHECK (p.msg == "Nothing to redo");
    undo (0); p.r.e.addLoopNote (0, 0.5, 0.2, 51, 100); undo (1); CHECK (p.msg == "Nothing to redo");                                                       // νέα αλλαγή: δεν υπάρχει πια ξανά
    p.set (J::kClear, true); p.pad (1, 0); p.set (J::kClear, false); p.r.step (3); CHECK (! p.r.e.tileHasLoop (0, 1));
    undo (0); p.r.step (3); CHECK (p.r.e.tileHasLoop (0, 1) && p.r.e.loopStoppedOut[0].load() == 1); p.r.e.getLoopNotes (0, v); CHECK (v.size() == n0 + 1);
    p.r.e.addLoopNote (0, 0.75, 0.2, 52, 100); p.r.e.setSlot (0, 5, mk (44, 4)); p.pad (5, 0); p.to (p.now() + 5.0); CHECK (p.r.e.liveRow[0].load() == 5);                       // άλλη λούπα: η αναίρεση δεν την πειράζει
    undo (0); p.r.e.getLoopNotes (0, v); CHECK (v.size() == 4 && v[0].note == 44 && p.msg == "Nothing to undo");
}

static void t_linear_edit()
{
    std::printf ("Linear: zoom, μαχαιράκι, γόμα, αντιγραφή, σύρσιμο, undo από τα pads\n");
    Pad p; for (int b = 0; b < 3; ++b) p.r.add (b, 0, 127);
    LinearTake::Data d; d.length = 64.0;                                                                       // 16 μέτρα: 2 ανά στήλη
    auto put = [&] (int b, double t, int n) { auto& l = d.lanes[(size_t) b]; l.notes.push_back ({ t, t + 1, n, false }); l.midi.push_back ({ t, 0x90, (uint8_t) n, 99 }); l.midi.push_back ({ t + 1, 0x80, (uint8_t) n, 0 }); };
    for (int i = 0; i < 16; ++i) put (0, i * 4, 40 + i); put (1, 8, 60); put (1, 40, 62);
    auto& L = p.r.e.linear; L.restore (d); p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); p.view = 2; p.send();
    auto at = [&] (int b, int n) { for (const auto& x : L.lane (b).notes) if (x.note == n) return x.t; return -1.0; };
    auto count = [&] (int b) { return (int) L.lane (b).notes.size(); };
    auto undo = [&] { p.set (J::kShift, true); p.pad (0, 0); p.set (J::kShift, false); };
    const int P = J::kPad1;
    p.set (P + 2, true); CHECK (p.r.e.pieceSeek.load() < 0); p.set (P + 2, false); CHECK (p.r.e.pieceSeek.load() == 16.0);   // πηγαίνει στο άφημα
    // γόμα: ένα pad, από ως, και όλα τα blocks. Ένα βήμα το καθένα, η θέση δεν αλλάζει
    p.set (J::kClear, true); p.pad (0, 1); CHECK (count (0) == 14 && at (0, 42) < 0 && p.msg == "Deleted"); p.pad (2, 1); CHECK (p.msg == "Nothing here");
    p.set (P + 3, true); p.tap (P + 5); p.set (P + 3, false); CHECK (count (0) == 8); p.set (J::kClear, false); CHECK (p.r.e.pieceSeek.load() == 16.0);
    undo(); CHECK (count (0) == 14 && p.msg == "Undo"); undo(); CHECK (count (0) == 16); undo(); CHECK (p.msg == "Nothing to undo");
    p.set (J::kShift, true); p.pad (0, 1); p.draw (10000); CHECK (count (0) == 14 && p.led (0, 0) == J::white && p.led (0, 1) == J::white); p.set (J::kShift, false); undo();
    p.set (J::kClear, true); p.tap (J::kScene1 + 1); p.set (J::kClear, false); CHECK (count (0) == 14 && count (1) == 1); undo(); CHECK (count (0) == 16 && count (1) == 2);
    // αντιγραφή: σε άλλο pad, σε κι άλλο, το ίδιο pad ξανά = αμέσως μετά
    p.set (J::kDuplicate, true); p.pad (1, 1); p.draw (10000); CHECK (p.led (1, 1) == J::white); p.pad (1, 3); p.pad (1, 7); CHECK (count (1) == 4 && p.msg == "Pasted"); p.set (J::kDuplicate, false); undo(); undo();
    p.set (J::kDuplicate, true); p.pad (1, 1); p.pad (1, 1); p.pad (1, 1); p.set (J::kDuplicate, false); CHECK (count (1) == 4 && L.lane (1).notes[1].t == 16 && L.lane (1).notes[2].t == 24); undo(); undo();
    p.set (J::kDuplicate, true); p.set (P + 0, true); p.tap (P + 1); p.set (P + 0, false); p.pad (0, 4); p.set (J::kDuplicate, false); CHECK (L.lane (0).notes[8].note == 40 && L.lane (0).notes[11].note == 43 && L.lane (0).notes[12].note == 52); undo();
    // zoom: 1 μέτρο, 1 χτύπος· η σελίδα ακολουθεί τη θέση
    p.tap (J::kEncPush); p.pad (0, 4); CHECK (p.r.e.pieceSeek.load() == 16.0); p.tap (J::kScene1 + 7); CHECK (p.r.e.pieceSeek.load() == 28.0); p.turn (1); p.draw (10000); CHECK (p.r.e.linearWindow.first == 32.0 && p.r.e.linearWindow.second == 64.0 && p.led (1, 2) == J::colour (2, 0) && p.led (1, 3) == 0);
    // μαχαιράκι και σύρσιμο: το κομμάτι από την κοψιά και μετά, ένα βήμα
    p.set (J::kPadMode, true); p.pad (0, 4); p.pad (0, 4); CHECK (p.msg == "Nothing to cut here"); p.set (J::kPadMode, false); CHECK (L.parts (0).size() == 2 && L.parts (0)[1].s == 48.0);
    p.set (P + 5, true); p.turn (-1); p.draw (10000); p.turn (-2); CHECK (p.led (0, 4) == J::white); const double sk = p.r.e.pieceSeek.load(); p.set (P + 5, false); CHECK (at (0, 52) == 45.0 && p.r.e.pieceSeek.load() == sk && ! L.isMoving());
    undo(); CHECK (at (0, 52) == 48.0); p.set (J::kShift, true); p.set (P + 5, true); p.turn (1); p.set (P + 5, false); p.set (J::kShift, false); CHECK (at (0, 52) == 48.25); undo();
    p.set (P + 8 + 2, true); p.tap (P + 8 + 3); p.turn (4); p.set (P + 8 + 2, false); CHECK (at (1, 62) == 44.0 && at (1, 60) == 8.0); undo();    // δύο pads: ακριβώς αυτά τα μέτρα
    p.tap (J::kEncPush); p.r.e.pieceSeek = 40.0; p.draw (10000); CHECK (p.r.e.linearWindow.first == 40.0 && p.r.e.linearWindow.second == 48.0 && p.led (1, 0) == J::white && p.led (1, 1) == 0); p.turn (1); CHECK (p.r.e.pieceSeek.load() == 41.0);
    p.set (J::kDuplicate, true); p.pad (1, 0); p.turn (1); p.pad (1, 2); p.set (J::kDuplicate, false); CHECK (count (1) == 3 && L.lane (1).notes[2].t == 50.0); undo();                // επικόλληση σε άλλη σελίδα
    p.tap (J::kEncPush); p.draw (10000); CHECK (p.r.e.linearWindow.first == p.r.e.linearWindow.second);
    // όσο κρατάς pad αλλάζει η οθόνη, βγαίνει το καλώδιο: τίποτα δεν μένει πιασμένο
    p.set (P, true); p.turn (1); p.tap (J::kSong); p.set (P, false); CHECK (! L.isMoving()); p.view = 2; p.set (P, true); p.turn (1); p.j.disconnected(); CHECK (! L.isMoving());
}

static void t_linear_mark()
{
    std::printf ("Linear: SELECT διαλέγει μέρος, CLEAR / DUPLICATE / encoder πιάνουν όλο το μέρος, NOTE REPEAT το παίζει σε κύκλο\n");
    Pad p; for (int b = 0; b < 2; ++b) p.r.add (b, 0, 127);
    LinearTake::Data d; d.length = 64.0;
    for (int b = 0; b < 2; ++b) for (int i = 0; i < 16; ++i) { auto& l = d.lanes[(size_t) b]; l.notes.push_back ({ i * 4.0, i * 4.0 + 1, 40 + i, false }); l.midi.push_back ({ i * 4.0, 0x90, (uint8_t) (40 + i), 99 }); l.midi.push_back ({ i * 4.0 + 1, 0x80, (uint8_t) (40 + i), 0 }); }
    auto& L = p.r.e.linear; L.restore (d); p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); p.view = 2; p.send(); auto& K = p.r.e.linearMark;
    auto at = [&] (int b, int n) { for (const auto& x : L.lane (b).notes) if (x.note == n) return x.t; return -1.0; };
    auto count = [&] (int b) { return (int) L.lane (b).notes.size(); };
    auto undo = [&] { p.set (J::kShift, true); p.pad (0, 0); p.set (J::kShift, false); };
    p.tap (J::kNoteRepeat); CHECK (! p.r.e.cycleOn() && p.msg.startsWith ("Hold SELECT"));
    p.set (J::kSelect, true); p.pad (0, 4); p.pad (0, 2); p.set (J::kSelect, false); CHECK (K.on() && K.lane == 0 && K.s == 16 && K.e == 40 && p.r.e.pieceSeek.load() < 0 && count (0) == 16);
    p.draw (10000); CHECK (p.led (0, 2) == J::colour (1, 3) && p.led (0, 5) == J::colour (1, 0) && p.led (1, 2) == J::colour (2, 0) && p.j.keys[36] == 127 && p.j.keys[9] == 14);
    p.tap (J::kNoteRepeat); CHECK (p.r.e.cycleOn() && p.r.e.pieceCycle.first == 16 && p.r.e.pieceCycle.second == 40); p.draw (10000); CHECK (p.j.keys[9] == 127 && p.j.pads[3] == J::white && p.j.pads[6] == J::whiteDim);
    p.r.e.pieceView = 1; p.r.e.pressPlayStop(); p.r.step (4); CHECK (p.r.e.piecePos.load() >= 16.0 && p.r.e.piecePos.load() < 17.0); p.r.e.pressPlayStop(); p.r.step (2);
    p.set (J::kClear, true); p.pad (0, 3); p.set (J::kClear, false); CHECK (count (0) == 10 && count (1) == 16 && at (0, 43) == 12 && at (0, 50) == 40); undo(); CHECK (count (0) == 16);
    p.set (J::kDuplicate, true); p.pad (0, 3); p.pad (0, 5); p.set (J::kDuplicate, false); CHECK (at (0, 50) < 0 && L.lane (0).notes[10].note == 44 && L.lane (0).notes[10].t == 40); undo();
    p.set (J::kPad1 + 3, true); p.turn (1); p.set (J::kPad1 + 3, false); CHECK (at (0, 44) == 20 && at (0, 49) == 40 && K.s == 20 && K.e == 44); undo();
    p.set (J::kSelect, true); p.tap (J::kScene1); p.set (J::kSelect, false); CHECK (K.lane == LinearTake::all && K.s == 0 && K.e == 8 && p.r.e.pieceCycle.second == 8);                 // κουμπιά 1-8: όλα, ο κύκλος ακολουθεί
    p.set (J::kDuplicate, true); p.pad (0, 0); p.pad (1, 7); p.set (J::kDuplicate, false); CHECK (at (0, 54) < 0 && at (1, 54) < 0 && count (0) == 16); undo();
    p.set (J::kClear, true); p.pad (1, 0); p.set (J::kClear, false); CHECK (count (0) == 14 && count (1) == 14); undo();
    p.set (J::kPad1 + 8, true); p.turn (1); p.set (J::kPad1 + 8, false); CHECK (at (0, 40) == 4 && at (1, 40) == 4); undo();
    p.tap (J::kNoteRepeat); CHECK (! p.r.e.cycleOn()); p.tap (J::kSelect); CHECK (! K.on());
    p.set (J::kClear, true); p.pad (0, 0); p.set (J::kClear, false); CHECK (count (0) == 14); undo();
    // σε άλλη σελίδα: zoom, πρώτο pad, encoder, τελευταίο pad
    p.r.e.pieceSeek = 0; p.tap (J::kEncPush); p.set (J::kSelect, true); p.pad (0, 6); p.turn (1); p.pad (0, 1); p.set (J::kSelect, false); CHECK (K.s == 24 && K.e == 40);
    p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); CHECK (! K.on());
}

static void t_linear_time()
{
    std::printf ("Linear: SOLO βγάζει χρόνο, MUTE βάζει, H σημάδια, MACRO ξαναγράφει\n");
    Pad p; for (int b = 0; b < 2; ++b) p.r.add (b, 0, 127);
    LinearTake::Data d; d.length = 64.0;
    for (int b = 0; b < 2; ++b) for (int i = 0; i < 16; ++i) { auto& l = d.lanes[(size_t) b]; l.notes.push_back ({ i * 4.0, i * 4.0 + 1, 40 + i, false }); l.midi.push_back ({ i * 4.0, 0x90, (uint8_t) (40 + i), 99 }); l.midi.push_back ({ i * 4.0 + 1, 0x80, (uint8_t) (40 + i), 0 }); }
    auto& L = p.r.e.linear; L.restore (d); p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); p.view = 2; p.send(); auto& K = p.r.e.linearMark;
    auto at = [&] (int b, int n) { for (const auto& x : L.lane (b).notes) if (x.note == n) return x.t; return -1.0; };
    auto undo = [&] { p.set (J::kShift, true); p.pad (0, 0); p.set (J::kShift, false); };
    auto pick = [&] (int row, int a, int b) { p.set (J::kSelect, true); p.pad (row, a); if (b != a) p.pad (row, b); p.set (J::kSelect, false); };
    for (int k : { (int) J::kSolo, (int) J::kMute, (int) J::kMacro }) { p.msg = {}; p.tap (k); CHECK (p.msg.startsWith ("Hold SELECT") && ! L.canUndo() && ! p.r.e.punch.on()); }
    pick (0, 1, 2); p.tap (J::kSolo); CHECK (L.length() == 48 && at (1, 46) == 8 && at (1, 42) < 0 && ! K.on()); undo(); CHECK (L.length() == 64 && at (1, 46) == 24);
    pick (0, 1, 2); p.tap (J::kMute); CHECK (L.length() == 80 && at (1, 42) == 24 && K.on() && K.s == 8 && K.e == 24); undo(); CHECK (L.length() == 64); p.tap (J::kSelect);
    // σημάδια
    p.r.e.pieceSeek = 17.0; p.tap (J::kMarker); CHECK (L.markers() == std::vector<double> { 16.0 } && p.msg == "Marker"); p.r.e.pieceSeek = 40.0; p.tap (J::kMarker); p.r.e.pieceSeek = 0.0; p.tap (J::kMarker); CHECK (L.markers().size() == 3);
    p.draw (10000); CHECK (p.j.pads[79] == J::white);
    p.set (J::kMarker, true); p.draw (10000); CHECK (p.j.pads[0] == J::white && p.j.pads[2] == J::white && p.j.pads[5] == J::white && p.j.pads[1] == 0);
    p.tap (J::kRight); CHECK (p.r.e.pieceSeek.load() == 16.0 && p.msg == "Marker B"); p.tap (J::kRight); p.tap (J::kRight); CHECK (p.r.e.pieceSeek.load() == 40.0 && p.msg == "Last marker"); p.tap (J::kLeft); CHECK (p.r.e.pieceSeek.load() == 16.0);
    p.set (J::kMarker, false); CHECK (L.markers().size() == 3); p.tap (J::kRight); CHECK (p.r.e.pieceSeek.load() == 20.0); p.draw (10000); CHECK (p.j.pads[79] == J::whiteDim);
    p.r.e.pieceSeek = 16.0; p.tap (J::kMarker); CHECK (L.markers().size() == 2 && p.msg == "Marker removed"); undo(); CHECK (L.markers().size() == 3);
    // ξαναγράψιμο: στο block που διάλεξες, με κόκκινο
    p.r.e.selectedBlock = 0; pick (1, 2, 2); p.tap (J::kMacro); CHECK (p.r.e.punch.on() && p.r.e.punch.b == 1 && p.r.e.punch.s == 16 && p.r.e.punch.e == 24 && p.r.e.selectedBlock.load() == 1); p.r.step (1); CHECK (p.r.e.piecePos.load() < 12.1);
    p.draw (10000); CHECK (p.led (1, 2) == J::red && p.led (0, 2) != J::red && p.j.keys[17] == 127); p.draw (10250); CHECK (p.led (1, 2) == J::redDim && p.j.keys[17] == 0);
    p.r.e.pieceView = 1; p.tap (J::kMacro); p.r.step (2); CHECK (! p.r.e.punch.on() && p.r.e.piecePlaying.load() == 0);
    p.view = 1; p.send(); p.tap (J::kMacro); p.tap (J::kSolo); p.tap (J::kMarker); CHECK (! p.r.e.punch.on() && L.length() == 64 && L.markers().size() == 3);   // μόνο στο Linear
}

static void t_level()
{
    std::printf ("LEVEL: φέρνει ό,τι έπαιξες, LEVEL + ◄ ► τα προηγούμενα\n");
    Pad p; p.r.add (0, 0, 127); auto& e = p.r.e; e.onCaptured = [&] (bool ok) { p.j.captured (ok); };
    auto poll = [&] { e.pollHeard(); };
    auto play = [&] (int n) { for (int i = 0; i < 4; ++i) { p.r.on (n + i); p.r.step (20); p.r.off (n + i); p.r.step (20); poll(); } };
    p.view = 1; p.send(); p.draw (10000); CHECK (p.j.keys[18] == 14); p.tap (J::kLevel); CHECK (p.msg == "Nothing played yet" && p.view == 1);
    play (60); p.draw (10000); CHECK (p.j.keys[18] == 127); p.tap (J::kLevel); p.r.step (4); poll(); CHECK (p.msg == "Captured" && p.view == 2 && e.linear.lane (0).notes.size() == 4); p.draw (10000); CHECK (p.j.keys[18] == 14);
    p.tap (J::kLevel); CHECK (p.msg == "Nothing new"); p.r.step (4); poll(); play (70); p.tap (J::kLevel); p.r.step (4); poll(); CHECK (e.linear.lane (0).notes[0].note == 70 && e.takes.size() == 2);
    p.view = 1; p.set (J::kLevel, true); p.tap (J::kLeft); CHECK (p.msg == "Piece 2 / 2" && p.view == 2 && e.linear.lane (0).notes[0].note == 60); p.tap (J::kLeft); CHECK (p.msg == "Oldest piece"); p.tap (J::kRight); CHECK (p.msg == "Piece 1 / 2"); p.tap (J::kRight); CHECK (p.msg == "Newest piece"); p.set (J::kLevel, false); CHECK (p.msg == "Newest piece" && e.linear.lane (0).notes[0].note == 70);
}

static void t_linear_curves()
{
    std::printf ("Linear: AUTO, τα strips κουνούν την καμπύλη του επιλεγμένου block\n");
    Pad p; for (int b = 0; b < 2; ++b) p.r.add (b, 0, 127);
    LinearTake::Data d; d.length = 64.0;
    for (int b = 0; b < 2; ++b) for (int i = 0; i < 16; ++i) { auto& l = d.lanes[(size_t) b]; l.notes.push_back ({ i * 4.0, i * 4.0 + 1, 60, false }); l.midi.push_back ({ i * 4.0, 0x90, 60, 99 }); l.midi.push_back ({ i * 4.0 + 1, 0x80, 60, 0 }); }
    for (int j = 0; j < 2; ++j) { LinearCurve c; c.slot = j - 1; c.name = j == 0 ? "Volume" : "Cutoff"; c.now = c.played = std::make_shared<const LinearCurve::Line> (LinearCurve::count (64), 0.5f); d.lanes[0].curves.push_back (c); }
    auto& L = p.r.e.linear; L.restore (d); p.r.e.setPiece (std::make_shared<const LinearTake::Data> (d)); p.view = 2; p.r.e.selectedBlock = 0; p.r.e.volPos[1] = 0.8f; p.send();
    uint8_t s[49] { 2 }; auto touch = [&] (int c, int pos) { s[1 + 6 * c + 2] = (uint8_t) pos; s[1 + 6 * c + 3] = (uint8_t) (pos >> 8); p.j.report (s, 49, p.ms += 10); };
    auto at = [&] (int b, int j, double t) { return L.lane (b).curves[(size_t) j].at (t); };
    auto lit = [&] (int c) { int n = 0; for (int j = 0; j < 11; ++j) n += p.j.strips[(size_t) (11 * c + j)] != 0; return n; };
    touch (2, 500); touch (2, 900); touch (2, 0); CHECK (! L.canUndo());                                          // χωρίς AUTO δεν κάνουν τίποτα
    p.tap (J::kAuto); CHECK (p.msg == "Volume"); p.draw (10000); CHECK (p.j.keys[21] == 127 && lit (0) == 6 && p.j.strips[0] == J::colour (1, 2));
    touch (2, 800); p.draw (10000); CHECK (p.j.strips[22] == J::white && at (0, 0, 20) == 0.5f);                     // ακουμπάς: τίποτα δεν πηδά
    for (int x = 795; x >= 492; x -= 7) touch (2, x); CHECK (eq (at (0, 0, 20), 0.2, 0.02) && eq (at (0, 0, 33), 0.5, 1e-6) && eq (at (0, 0, 7), 0.5, 1e-6) && L.isShaping()); p.draw (10000); CHECK (lit (2) == 2 && lit (5) == 6);
    touch (5, 100); touch (5, 105 + 307); touch (2, 0); CHECK (L.isShaping()); touch (5, 0); CHECK (! L.isShaping() && eq (at (0, 0, 44), 0.8, 0.02) && eq (at (0, 0, 20), 0.2, 0.02));
    { const auto& l = *L.lane (0).curves[0].now; float m = 0; for (size_t i = 1; i < l.size(); ++i) m = std::max (m, std::abs (l[i] - l[i - 1])); CHECK (m < 0.003f); }   // πουθενά σκαλί
    p.set (J::kShift, true); p.pad (0, 0); p.set (J::kShift, false); CHECK (at (0, 0, 20) == 0.5f && ! L.canUndo()); p.set (J::kShift, true); p.pad (0, 1); p.set (J::kShift, false);          // δύο δάχτυλα = ένα βήμα
    p.set (J::kClear, true); touch (2, 300); touch (2, 700); touch (2, 0); p.set (J::kClear, false); CHECK (p.msg == "As played" && eq (at (0, 0, 20), 0.5, 1e-3) && eq (at (0, 0, 44), 0.8, 0.02));
    p.set (J::kShift, true); p.tap (J::kClear); p.set (J::kShift, false); CHECK (! L.lane (0).curves[0].edited());
    p.set (J::kShift, true); touch (0, 100); touch (0, 105 + 409); touch (0, 0); p.set (J::kShift, false); CHECK (eq (at (0, 0, 4), 0.6, 0.01));                                  // SHIFT = το ένα τέταρτο
    touch (0, 10); touch (0, 1020); touch (0, 900); touch (0, 0); CHECK (at (0, 0, 4) < 0.95f && at (0, 0, 4) > 0.8f);      // πάνω από το τέρμα δεν μαζεύει
    p.tap (J::kRight); CHECK (p.msg == "Cutoff"); touch (7, 500); touch (7, 200); touch (7, 0); CHECK (at (0, 1, 60) < 0.25f); p.tap (J::kRight); CHECK (p.msg == "Volume"); p.tap (J::kLeft); CHECK (p.msg == "Cutoff");
    p.tap (J::kGroupA + 1); p.draw (10000); CHECK (lit (0) == 9 && L.lane (1).curves.empty()); touch (1, 800); touch (1, 395); touch (1, 0); CHECK (L.lane (1).curves.size() == 1 && eq (at (1, 0, 12), 0.4, 0.03) && eq (at (1, 0, 40), 0.8, 1e-4));   // block χωρίς καμπύλη: ίσια στην τωρινή ένταση
    // σειρά 7: ο ήχος του Audio In, ίδια στα δύο sets
    { auto q = L.snapshot(); q.lanes[LinearTake::audio].clips = { { 0, 16, 0, 0 } }; L.restore (q); } p.r.e.pieceSeek = 40.0; p.draw (10000); CHECK (p.led (6, 0) == J::whiteDim && p.led (6, 1) == J::whiteDim && p.led (6, 2) == 0);
    p.set (J::kDuplicate, true); p.pad (6, 0); p.pad (6, 4); p.set (J::kDuplicate, false); p.r.e.activeSet = 1; p.draw (10000); CHECK (L.lane (LinearTake::audio).clips.size() == 2 && p.led (6, 4) == J::whiteDim); p.r.e.activeSet = 0;
    p.set (J::kClear, true); p.pad (6, 0); p.set (J::kClear, false); CHECK (eq (L.lane (LinearTake::audio).clips[0].s, 8, 1e-6) && eq (L.lane (LinearTake::audio).clips[0].from, 8, 1e-6));
    p.set (J::kPad1 + 48 + 4, true); p.turn (1); p.set (J::kPad1 + 48 + 4, false); CHECK (eq (L.lane (LinearTake::audio).clips.back().s, 36, 1e-6));
    // αλλάζει οθόνη, βγαίνει το καλώδιο: τίποτα πιασμένο
    touch (1, 300); touch (1, 400); p.view = 0; p.draw (10000); CHECK (! L.isShaping()); touch (1, 600); touch (1, 0); p.view = 2; p.draw (10000); CHECK (p.j.keys[21] == 14);
    p.tap (J::kAuto); touch (1, 300); touch (1, 400); p.j.disconnected(); CHECK (! L.isShaping());
}

static void t_reports()
{
    std::printf ("reports: πολλά πλήκτρα μαζί, encoder που γυρίζει από το 15 στο 0, άσχετα reports\n");
    Pad p; p.r.add (0, 36, 59); p.r.e.setSlot (0, 1, mk (40, 4)); p.d[1] = 14; p.send();
    p.raw (J::kClear, true); p.raw (J::kPad1 + 8, true); p.send(); CHECK (! p.r.e.tileHasLoop (0, 1));          // CLEAR και pad στο ίδιο report
    p.raw (J::kClear, false); p.raw (J::kPad1 + 8, false); p.send();
    p.set (J::kTempo, true); p.d[1] = 1; p.send(); CHECK (p.r.e.tempo.load() == 123.0);
    p.j.disconnected(); p.d[1] = 9; p.send(); CHECK (p.r.e.tempo.load() == 123.0);                              // επανασύνδεση: ο encoder δεν πηδάει
    uint8_t s[49] { 2, 1, 1, 200 }; p.j.report (s, 49, 1); p.j.report (nullptr, 0, 1); p.j.report (p.d, 5, 1); CHECK (p.r.e.tempo.load() == 123.0);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_loops(); t_rec(); t_clear_copy(); t_step(); t_shift(); t_keys(); t_linear(); t_linear_edit(); t_linear_mark(); t_linear_time(); t_level(); t_linear_curves(); t_reports();
    std::printf ("\n%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    return fails ? 1 : 0;
}
