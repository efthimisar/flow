// Headless tests για τα λούπες του Loop view (Engine: pressTile, launchRow, pressRec, σκηνές). Χρησιμοποιεί το Rig του engine_tests.cpp.
#define main engine_tests_main
#include "engine_tests.cpp"
#undef main
#include "../Source/SlotXml.h"

static const double BPS = 256.0 / 48000.0 * 2.0;   // beats ανά buffer στα 120 bpm

static LoopSlot mk (int note, double beats)
{
    LoopSlot x; x.nLayers = 1; x.beats = beats; x.lbeats[0] = beats;
    for (int i = 0; i < (int) beats; ++i) { x.layers[0].push_back ({ (double) i, true, note, 100 }); x.layers[0].push_back ({ i + 0.5, false, note, 0 }); }
    return x;
}
static double now (Rig& r) { return r.e.beatPosOut.load(); }
static void to (Rig& r, double beat) { while (now (r) < beat) r.step (1); }
static int hung (Fake* f) { std::map<int, int> h; for (auto& e : f->ev) h[e.note] = e.on ? 1 : 0; int n = 0; for (auto& x : h) n += x.second; return n; }
static int row (Rig& r, int b) { return r.e.liveRow[(size_t) b].load(); }

static void t_launch()
{
    std::printf ("πλακίδιο: πρώτο αμέσως, επόμενο στο μέτρο, οι άλλες στήλες συνεχίζουν, καμία νότα δεν κολλάει\n");
    Rig r; r.add (0, 36, 59); r.add (1, 60, 83);
    r.e.setSlot (0, 1, mk (40, 4)); r.e.setSlot (0, 2, mk (45, 8)); r.e.setSlot (1, 1, mk (70, 4));
    to (r, 1.3);
    r.e.pressTile (0, 1); r.step (2);
    CHECK (row (r, 0) == 1);
    CHECK (r.fk[0]->ons (40) == 1);                                   // η πρώτη νότα της λούπας δεν χάνεται
    const double a = r.e.blocks[0].loopAnchor;
    r.e.pressTile (1, 1); r.step (2);
    CHECK (row (r, 1) == 0 && r.e.rowPend[1].load() == 1);            // περιμένει
    to (r, a + 4.0 + 2 * BPS);
    CHECK (row (r, 1) == 1 && r.fk[1]->ons (70) == 1);
    CHECK (std::abs (r.e.blocks[1].loopAnchor - (a + 4.0)) < 1e-9);   // ακριβώς στο μέτρο
    to (r, a + 5.2);
    r.e.pressTile (0, 2);
    to (r, a + 7.9); CHECK (row (r, 0) == 1);
    const int n70 = r.fk[1]->ons (70);
    to (r, a + 8.0 + 2 * BPS);
    CHECK (row (r, 0) == 2 && r.fk[0]->ons (45) == 1);
    CHECK (r.e.tileHasLoop (0, 1));                                   // η παλιά φυλάχτηκε
    to (r, a + 8.7);
    CHECK (r.fk[1]->ons (70) == n70 + 1);
    CHECK (hung (r.fk[0]) == 0 && hung (r.fk[1]) == 0);
    const int n40 = r.fk[0]->ons (40);
    to (r, a + 16.1); CHECK (r.fk[0]->ons (40) == n40);
    r.e.pressTile (0, 2); r.step (1); r.e.pressTile (0, 2); r.step (1);   // στοπ και ακύρωση
    to (r, a + 21.0); CHECK (! r.e.blocks[0].stopped);
    r.e.pressTile (0, 2); to (r, a + 25.0);
    CHECK (r.e.blocks[0].stopped && ! r.e.blocks[1].stopped);
    r.e.pressTile (0, 2); to (r, a + 28.0 + 2 * BPS);
    CHECK (! r.e.blocks[0].stopped && std::abs (r.e.blocks[0].loopAnchor - (a + 28.0)) < 1e-9);
}

static void t_cut_long_note()
{
    std::printf ("αλλαγή ενώ κρατιέται νότα: το note-off φτάνει στο plugin (και στην αλλαγή σκηνής)\n");
    for (int scene = 0; scene < 2; ++scene)
    {
        Rig r; r.add (0, 36, 59);
        LoopSlot x; x.nLayers = 1; x.beats = 8; x.lbeats[0] = 8; x.layers[0] = { { 0.0, true, 40, 100 }, { 7.9, false, 40, 0 } };
        r.e.setSlot (0, 1, x); r.e.setSlot (0, 2, mk (45, 4));
        r.e.pressTile (0, 1); r.step (3);
        CHECK (hung (r.fk[0]) == 1);
        SceneData sd; sd.b[0].vol = 0.5f;
        if (scene) { r.e.sceneIndexReq = 2; CHECK (r.e.sceneRequestSwap (&sd)); } else r.e.pressTile (0, 2);
        to (r, scene ? 17.0 : 5.0);
        CHECK (row (r, 0) == 2);
        CHECK (r.fk[0]->offs (40) >= 1);
        if (scene) CHECK (std::abs (r.e.volPos[0].load() - 0.5f) < 1e-6);
    }
}

static void note (Rig& r, int n, double at, double len = 0.3) { to (r, at); r.on (n); to (r, at + len); r.off (n); }

static void t_record_pad()
{
    std::printf ("άδεια θέση: ένα πάτημα, αναβοσβήνει, μετρά ένα μέτρο, γράφει. Δεύτερο πάτημα κλείνει στο μέτρο και παίζει\n");
    Rig r; r.e.clickOn = 0; r.add (0, 36, 59); r.add (1, 60, 83);
    to (r, 1.3); const double p = now (r);
    r.e.pressTile (0, 3); r.step (1);
    CHECK (r.e.loopStateOut[0].load() == loopOff && r.e.rowPendRec[0].load() == 1 && std::abs (r.e.startAtOut[0].load() - (p + 4.0)) < 0.02);
    { int flips = 0; bool was = r.e.countBlink (0); while (now (r) < p + 3.9) { r.step (1); const bool q = r.e.countBlink (0); flips += q != was; was = q; } CHECK (flips >= 7 && flips <= 8); }   // 4 φορές, μία σε κάθε beat
    CHECK (r.e.loopStateOut[0].load() == loopOff);
    to (r, p + 4.1); CHECK (row (r, 0) == 3 && r.e.loopStateOut[0].load() == loopRec && std::abs (r.e.blocks[0].recStart - (p + 4.0)) < 0.02);
    const double st = r.e.blocks[0].recStart;
    note (r, 40, st + 1.0);
    to (r, st + 3.0); r.e.pressTile (0, 3); r.step (2); CHECK (r.e.loopStateOut[0].load() == loopRec && r.e.recClosing[0].load() == 1);
    r.e.pressTile (0, 3); r.step (2); CHECK (r.e.loopStateOut[0].load() == loopRec);   // διπλό πάτημα: δεν χαλάει τίποτα
    TileInfo ti; const int v = r.e.slotVer.load(); to (r, st + 4.2);
    CHECK (r.e.loopStateOut[0].load() == loopPlay && r.e.tileHasLoop (0, 3) && r.e.recClosing[0].load() == 0);
    CHECK (r.e.slotVer.load() != v && r.e.getTile (0, 3, ti) && ti.notes.size() == 1 && std::abs (ti.notes[0].x - 0.25f) < 0.01f);   // η οθόνη μαθαίνει ότι έκλεισε
    CHECK (std::abs (r.e.blocks[0].loopBeats - 4.0) < 1e-9);
    // νέα θέση στην ίδια στήλη ενώ παίζει: περιμένει το μέτρο, η παλιά μένει στη θέση της
    r.e.pressTile (0, 4); r.step (2);
    CHECK (row (r, 0) == 3 && r.e.rowPendRec[0].load() == 1);
    to (r, st + 8.0 + 3 * BPS);
    CHECK (row (r, 0) == 4 && r.e.loopStateOut[0].load() == loopRec && r.e.tileHasLoop (0, 3));
    r.on (42); r.step (10); r.off (42);
    to (r, r.e.blocks[0].recStart + 3.0); r.e.pressTile (0, 4); to (r, r.e.blocks[0].recStart + 4.5);
    CHECK (r.e.loopStateOut[0].load() == loopPlay && r.e.tileHasLoop (0, 4));
    // το πετάλι κάνει το ίδιο: ενώ παίζει λούπα, στην επόμενη άδεια από κάτω. Ξανά πριν το μέτρο = ακύρωση
    r.on (41); r.off (41); r.e.pressRec (true); r.step (3);
    CHECK (r.e.loopStateOut[0].load() == loopPlay && row (r, 0) == 4 && r.e.rowPend[0].load() == 5 && r.e.rowPendRec[0].load() == 1);
    r.e.pressRec (true); to (r, now (r) + 5.0);
    CHECK (r.e.loopStateOut[0].load() == loopPlay && row (r, 0) == 4 && r.e.loopLayersOut[0].load() == 1);
    // ακύρωση με το ίδιο pad, και πάτημα άλλης θέσης ενώ γράφει: κλείνει στο μέτρο και κρατιέται
    r.e.pressTile (0, 5); r.step (2); r.e.pressTile (0, 5); to (r, now (r) + 5.0); CHECK (row (r, 0) == 4);
    r.e.pressTile (0, 5); to (r, now (r) + 5.0);
    r.on (43); r.step (10); r.off (43);
    CHECK (row (r, 0) == 5);
    r.e.pressTile (0, 3); to (r, now (r) + 9.0);
    CHECK (row (r, 0) == 3 && r.e.tileHasLoop (0, 5) && r.e.tileHasLoop (0, 4));
    CHECK (hung (r.fk[0]) <= 1);
}

// πετάλι: μετρά ένα μέτρο, γράφει μία νότα ανά μέτρο, πατά Rec στα presses (beats από την αρχή). Επιστρέφει την αρχή της εγγραφής
static double take (Rig& r, std::vector<double> presses, double until)
{
    to (r, 0.7); const double p = now (r);
    r.e.pressRec (true); to (r, p + 4.05);
    const double st = r.e.blocks[0].recStart; CHECK (std::abs (st - p - 4.0) < 0.02);
    size_t k = 0;
    for (int bar = 0; bar < 17 && 4.0 * bar < until; ++bar)
    {
        for (; k < presses.size() && presses[k] < 4.0 * bar; ++k) { to (r, st + presses[k]); r.e.pressRec (true); }
        note (r, 40 + bar % 8, st + 4.0 * bar + 0.05);
    }
    for (; k < presses.size(); ++k) { to (r, st + presses[k]); r.e.pressRec (true); }
    to (r, st + until);
    return st;
}

static void t_lengths()
{
    std::printf ("μήκος λούπας: όσα μέτρα έγραψες, κλείνει στο μέτρο, στη φάση της, χωρίς νότα που κολλάει\n");
    struct T { std::vector<double> press; double until, before, beats; };   // before: στιγμή που γράφει ακόμα (0 = καμία)
    const T all[] { { { 3.0 }, 4.1, 3.9, 4 }, { { 4.8 }, 5.0, 0, 4 }, { { 5.5 }, 8.1, 7.9, 8 }, { { 11.0 }, 12.1, 11.9, 12 },
                    { { 19.5 }, 20.1, 19.9, 20 }, { { 22.0, 22.3 }, 24.1, 23.9, 24 }, { { 54.0 }, 56.1, 55.9, 56 }, { {}, 64.1, 63.9, 64 } };
    for (const auto& t : all)
    {
        if (t.before > 0) { Rig q; q.add (0, 36, 59); take (q, t.press, t.before); CHECK (q.e.loopStateOut[0].load() == loopRec); }
        Rig r; r.add (0, 36, 59);
        const double st = take (r, t.press, t.until);
        CHECK (r.e.loopStateOut[0].load() == loopPlay);
        CHECK (std::abs (r.e.blocks[0].loopBeats - t.beats) < 1e-9 && std::abs (r.e.blocks[0].loopAnchor - st) < 1e-9);
        CHECK (r.e.blocks[0].layerEv[0].size() == (size_t) (t.beats / 2));   // μία νότα ανά μέτρο (on + off), τίποτα από το μετά
        const double n = st + t.beats * std::ceil ((now (r) - st) / t.beats);
        to (r, n - 0.1); const int c = r.fk[0]->ons (40); to (r, n + 0.1); CHECK (r.fk[0]->ons (40) == c + 1);
        CHECK (hung (r.fk[0]) <= 1); to (r, n + 1.0); CHECK (hung (r.fk[0]) == 0);
    }
    {   // νότα που κρατιέται πάνω από το τέλος και αφήνεται μετά: η λούπα τη σταματά στο τέλος της
        Rig r; r.add (0, 36, 59); r.e.pressRec (true); to (r, 4.1); const double st = r.e.blocks[0].recStart; note (r, 40, st + 0.2);
        to (r, st + 3.0); r.on (45); to (r, st + 4.5); r.off (45); to (r, st + 4.8); r.e.pressRec (true); r.step (2);
        CHECK (r.e.loopStateOut[0].load() == loopPlay && r.e.blocks[0].loopBeats == 4.0 && r.e.blocks[0].layerEv[0].size() == 4);
        to (r, st + 14.5); CHECK (hung (r.fk[0]) == 0);
    }
    {   // ο αριθμός στην οθόνη: το μέτρο που γράφεται
        Rig r; r.add (0, 36, 59); r.e.pressRec (true); r.step (3); CHECK (r.e.recBarsOut[0].load() == 0);
        to (r, 4.2); const double st = r.e.blocks[0].recStart;
        for (auto [at, n] : { std::pair<double, int> { 2, 1 }, { 5, 2 }, { 9, 3 }, { 17, 5 } }) { to (r, st + at); CHECK (r.e.recBarsOut[0].load() == n); }
    }
    {   // δεν παίχτηκε τίποτα: δεν μένει λούπα, ούτε εγγραφή που κρέμεται
        Rig r; r.add (0, 36, 59); r.e.pressRec (true); to (r, 5.0); CHECK (r.e.loopStateOut[0].load() == loopRec);
        r.e.pressRec (true); to (r, 8.2); CHECK (r.e.loopStateOut[0].load() == loopOff && ! r.e.tileHasLoop (0, 0));
    }
}

static void t_tile_notes()
{
    std::printf ("οι νότες που φαίνονται: η θέση τους είναι η στιγμή που ακούγονται\n");
    Rig r; r.add (0, 36, 59); auto x = mk (40, 4); x.nLayers = 2; x.beats = 8; x.lbeats[1] = 8; x.layers[1] = { { 7.5, true, 45, 100 }, { 0.5, false, 45, 0 } }; r.e.setSlot (0, 1, x);
    r.e.pressTile (0, 1); r.step (2); const double a = r.e.blocks[0].loopAnchor;
    TileInfo t; CHECK (r.e.getTile (0, 1, t) && t.beats == 8.0 && t.notes.size() == 10);   // 4 × 2 επαναλήψεις + η νότα που περνά την αρχή, σε δύο κομμάτια
    for (const auto& n : t.notes)
    {
        const double at = a + 8.0 + n.x * 8.0; Rig* q = &r; if (n.x == 0.0f || now (*q) > at - 0.05) continue;
        to (r, at - 0.04); const auto c = r.fk[0]->ev.size(); to (r, at + 0.04); CHECK (r.fk[0]->ev.size() > c);
    }
}

static void t_rec_waits()
{
    // σβηστός μετρονόμος: γράφει στο αμέσως επόμενο μέτρο. Το ολόκληρο μέτρημα ελέγχεται στο t_click
    std::printf ("Rec MIDI loop: περιμένει το μέτρο άλλης στήλης, πάει στην επόμενη άδεια, ποτέ πάνω σε λούπα\n");
    {
        Rig r; r.e.clickOn = 0; r.add (0, 36, 59); r.add (1, 60, 83); r.e.setSlot (0, 1, mk (40, 4));
        to (r, 1.3); r.e.pressTile (0, 1); r.step (2); const double a = r.e.blocks[0].loopAnchor;
        r.on (70); r.off (70);
        to (r, a + 1.0); r.e.pressRec (true); r.step (2);
        CHECK (r.e.loopStateOut[1].load() == loopOff && r.e.rowPendRec[1].load() == 1 && std::abs (r.e.startAtOut[1].load() - (a + 4)) < 1e-6);
        r.e.pressRec (true); to (r, a + 4.5); CHECK (r.e.loopStateOut[1].load() == loopOff && r.e.startFromOut[1].load() < 0.0);   // ακύρωση
        r.e.pressRec (true); to (r, a + 7.9); r.on (72); to (r, a + 8.1); r.off (72);     // η πρώτη νότα λίγο πριν το μέτρο
        CHECK (r.e.loopStateOut[1].load() == loopRec && std::abs (r.e.blocks[1].recStart - (a + 8.0)) < 1e-9);
        to (r, a + 10.2); r.on (74); r.step (5); r.off (74); r.e.pressRec (true); to (r, a + 12.1);
        CHECK (r.e.loopStateOut[1].load() == loopPlay && r.e.blocks[1].loopBeats == 4.0 && std::abs (r.e.blocks[1].loopAnchor - (a + 8.0)) < 1e-9);
        CHECK (r.e.blocks[1].layerEv[0].size() == 4);
        // το block παίζει ήδη: η επόμενη άδεια από κάτω, η παλιά παίζει ως το μέτρο και μένει
        r.e.pressRec (true); to (r, a + 15.0); CHECK (row (r, 1) == 0 && r.e.loopStateOut[1].load() == loopPlay);
        to (r, a + 15.9); r.on (76); r.step (1); CHECK (r.fk[1]->ons (76) == 1); to (r, a + 16.05); r.off (76);
        to (r, a + 16.1); CHECK (row (r, 1) == 1 && r.e.loopStateOut[1].load() == loopRec && r.e.tileHasLoop (1, 0) && r.e.blocks[1].rec.size() == 2);
        r.e.pressUndo (1); to (r, now (r) + 1.5); CHECK (r.e.loopStateOut[1].load() == loopOff && r.e.tileHasLoop (1, 0));
    }
    {   // μετρονόμος, τίποτα δεν παίζει
        Rig r; r.e.clickOn = 0; r.add (0, 36, 59); r.e.metroOn = true; to (r, 5.3); r.e.pressRec (true); to (r, 7.9); CHECK (r.e.loopStateOut[0].load() == loopOff);
        to (r, 8.1); CHECK (r.e.loopStateOut[0].load() == loopRec && std::abs (r.e.blocks[0].recStart - 8.0) < 1e-9);
        note (r, 40, 9.0); CHECK (std::abs (r.e.blocks[0].recStart - 8.0) < 1e-9);          // η παύση στην αρχή μένει
        r.e.pressRec (true); to (r, 12.1); CHECK (r.e.loopStateOut[0].load() == loopPlay && r.e.blocks[0].loopAnchor == 8.0 && std::abs (r.e.blocks[0].layerEv[0][0].phase - 1.0) < 0.05);
    }
    {   // γεμάτη στήλη: δεν γράφει τίποτα, το λέει. Μόνο από πάνω άδεια: πάει εκεί
        Rig r; r.e.clickOn = 0; r.add (0, 36, 59); for (int i = 1; i < numRows; ++i) r.e.setSlot (0, i, mk (40, 4));
        r.e.pressTile (0, 7); r.step (2); CHECK (row (r, 0) == 7);
        const double a = r.e.blocks[0].loopAnchor;
        r.e.pressRec (true); to (r, a + 4.1); CHECK (row (r, 0) == 0 && r.e.loopStateOut[0].load() == loopRec);
        r.on (41); r.step (5); r.off (41); r.e.pressRec (true); to (r, a + 8.1); CHECK (r.e.loopStateOut[0].load() == loopPlay);
        const int f = r.e.recFull.load(); r.e.pressRec (true); to (r, a + 13.0);
        CHECK (r.e.recFull.load() == f + 1 && row (r, 0) == 0 && r.e.loopLayersOut[0].load() == 1);
        for (int i = 0; i < numRows; ++i) CHECK (r.e.tileHasLoop (0, i));
    }
    {   // παλιό σετ με στρώσεις: παίζει όπως πριν, το Rec δεν προσθέτει άλλη
        Rig r; r.e.clickOn = 0; r.add (0, 36, 59); auto x = mk (40, 4); x.nLayers = 2; x.layers[1] = mk (45, 8).layers[0]; x.lbeats[1] = 8; x.beats = 8; r.e.setSlot (0, 1, x);
        r.e.pressTile (0, 1); r.step (2); const double a = r.e.blocks[0].loopAnchor; to (r, a + 7.9);
        CHECK (r.fk[0]->ons (40) == 8 && r.fk[0]->ons (45) == 8 && r.e.loopLayersOut[0].load() == 2);
        r.e.pressRec (true); to (r, a + 8.1); CHECK (row (r, 0) == 2 && r.e.loopStateOut[0].load() == loopRec);
        CHECK (hung (r.fk[0]) == 0);
    }
}

static void t_rows()
{
    std::printf ("σειρά: μπαίνουν όλες μαζί, άδεια στήλη σταματά, ▶ στην ίδια σκηνή ξαναφέρνει τη σειρά\n");
    Rig r; for (int b = 0; b < 3; ++b) r.add (b, 36 + 12 * b, 47 + 12 * b);
    r.e.setSlot (0, 1, mk (40, 4)); r.e.setSlot (1, 1, mk (50, 8)); r.e.setSlot (2, 2, mk (60, 4));
    r.e.pressTile (2, 2); r.step (3);
    SceneData sd; r.e.sceneIndexReq = 1; r.e.sceneRequestSwap (&sd);
    to (r, 17.0);
    CHECK (row (r, 0) == 1 && row (r, 1) == 1 && row (r, 2) == 1);
    CHECK (r.e.loopStateOut[2].load() == loopOff && r.e.tileHasLoop (2, 2));
    CHECK (std::abs (r.e.blocks[0].loopAnchor - r.e.blocks[1].loopAnchor) < 1e-9);
    r.e.pressTile (2, 2); r.e.pressTile (0, 1); to (r, 25.0);
    CHECK (row (r, 2) == 2 && r.e.blocks[0].stopped);
    r.e.launchRow (1); to (r, 33.0);
    CHECK (! r.e.blocks[0].stopped && r.e.blocks[2].stopped && ! r.e.blocks[1].stopped);
    r.e.loopsStopped = 1; r.step (2);
    r.e.pressTile (2, 2); r.step (3);                                  // όλα σταματημένα: μπαίνει αμέσως, οι άλλες μένουν σταματημένες
    CHECK (! r.e.blocks[2].stopped && r.e.blocks[0].stopped && r.e.blocks[1].stopped);
    TileInfo t; CHECK (r.e.getTile (1, 1, t) && t.notes.size() == 8 && t.beats == 8.0);
    r.e.clearSlots (0); CHECK (! r.e.slotFull[0][1].load());
}

static void t_stop_row()
{
    std::printf ("■ σειράς: σταματά μόνο ό,τι παίζει εκεί, στο μέτρο, και δεύτερο πάτημα ακυρώνει\n");
    Rig r; for (int b = 0; b < 3; ++b) r.add (b, 36 + 12 * b, 47 + 12 * b);
    r.e.setSlot (0, 1, mk (40, 4)); r.e.setSlot (1, 1, mk (50, 8)); r.e.setSlot (2, 2, mk (60, 4));
    r.e.pressTile (0, 1); r.e.pressTile (1, 1); r.e.pressTile (2, 2); r.step (3);
    const double a = r.e.blocks[0].loopAnchor;
    CHECK (r.e.rowPlaying (1) == 1 && r.e.rowPlaying (2) == 1 && r.e.rowPlaying (0) == 0);
    to (r, a + 1.0); r.e.stopRow (1); r.step (1); CHECK (r.e.rowPlaying (1) == 2);
    r.e.stopRow (1); r.step (1); CHECK (r.e.rowPlaying (1) == 1);
    to (r, a + 5.0); CHECK (! r.e.blocks[0].stopped);
    r.e.stopRow (1); to (r, a + 7.8); CHECK (! r.e.blocks[0].stopped);
    to (r, a + 8.2);
    CHECK (r.e.blocks[0].stopped && r.e.blocks[1].stopped && ! r.e.blocks[2].stopped && r.e.rowPlaying (1) == 0 && r.e.rowPlaying (2) == 1);
    CHECK (hung (r.fk[0]) == 0 && hung (r.fk[1]) == 0 && r.e.tileHasLoop (0, 1));
    r.e.launchRow (1); to (r, a + 12.2); CHECK (r.e.rowPlaying (1) == 1 && r.e.blocks[2].stopped);
}

static void t_scene_from_stop()
{
    std::printf ("όλες σταματημένες: ▶ σειράς ξεκινά τη νέα γραμμή\n");
    Rig r; r.add (0, 36, 59); r.add (1, 60, 83);
    r.e.setSlot (0, 0, mk (40, 4)); r.e.setSlot (0, 1, mk (45, 4)); r.e.setSlot (1, 1, mk (70, 4));
    r.e.loopsStopped = 1; r.step (2);
    SceneData sd; r.e.sceneGridBars = 1; r.e.scenePlay = 1; r.e.sceneIndexReq = 1; r.e.sceneRequestSwap (&sd);
    to (r, now (r) + 6.0);
    CHECK (row (r, 0) == 1 && ! r.e.blocks[0].stopped && r.fk[0]->ons (45) > 0 && r.fk[1]->ons (70) > 0);
}

static void t_xml()
{
    std::printf ("set: αποθήκευση και φόρτωση πλακιδίων, παλιό set με λούπες στις σκηνές\n");
    auto id = [] (int s) { return s; };
    auto pa = std::make_unique<Engine>(), pc = std::make_unique<Engine>(); auto& a = *pa; auto& c = *pc;
    auto L = mk (40, 8); L.nLayers = 2; L.lbeats[1] = 4.0; L.lmode[1] = 1; L.mute = 2; L.layers[1] = { { 0.25, true, 50, 90 }, { 1.0, true, 176, 1, true, 64 } };
    a.setSlot (0, 5, L); a.setSlot (7, 1, mk (60, 4)); a.liveRow[0] = 3; a.liveRow[7] = 2;
    juce::XmlElement x ("FlowSet"); slotsToXml (a, x, true);
    auto back = juce::parseXML (x.toString());
    c.setSlot (4, 4, mk (1, 4));                               // ό,τι υπήρχε πριν φεύγει
    slotsFromXml (c, *back, 0, id);
    LoopSlot q;
    CHECK (c.liveRow[0].load() == 3 && c.liveRow[7].load() == 2 && c.liveRow[1].load() == 0 && ! c.slotFull[4][4].load());
    CHECK (c.getSlot (0, 5, q) && q.nLayers == 2 && q.beats == 8.0 && q.lbeats[1] == 4.0 && q.lmode[1] == 1 && q.mute == 2);
    CHECK (q.layers[0].size() == 16 && q.layers[1].size() == 2 && q.layers[1][1].isRaw && q.layers[1][1].d2 == 64);
    CHECK (c.getSlot (7, 1, q) && q.layers[0][0].note == 60);
    juce::XmlElement x2 ("FlowSet"); slotsToXml (c, x2, true);
    CHECK (x2.toString() == x.toString());
    auto old = juce::parseXML ("<FlowSet><Scenes current=\"1\"><Scene idx=\"0\"><B s=\"0\" vol=\"0.5\"><Loop beats=\"4.0\" anchor=\"0\" layerBeats=\"4.0\" layerMode=\"0\" mute=\"0\"><Layer>0.0:1:40:100 0.5:0:40:0</Layer></Loop></B><B s=\"14\"><Loop beats=\"8\"><Layer>0.0:1:41:100</Layer></Loop></B></Scene><Scene idx=\"2\"><B s=\"3\"/></Scene></Scenes></FlowSet>");
    slotsFromXml (c, *old, 1, [] (int s) { return s == 14 ? 9 : s < 12 ? s : -1; });
    CHECK (c.getSlot (0, 0, q) && q.layers[0].size() == 2 && q.beats == 4.0);
    CHECK (c.getSlot (9, 0, q) && q.lbeats[0] == 8.0);
    CHECK (c.liveRow[0].load() == 1 && ! c.slotFull[0][5].load() && ! c.slotFull[3][2].load());
}

// μετρονόμος: 4 κανάλια, μετρά πού χτυπά το κλικ στο 3-4 και ότι δεν φτάνει ποτέ στο 1-2
struct Dev4 : public FakeDev { juce::BigInteger on; juce::BigInteger getActiveOutputChannels() const override { return on; } };
struct Ears
{
    Rig& r; int nch; float ch[6][256]; std::vector<double> hits; std::vector<float> loud; float spk = 0.0f, phones = 0.0f, diff = 0.0f; double lastLoud = -1.0;
    Ears (Rig& x, int n = 4) : r (x), nch (n) {}
    void step()
    {
        float* o[6]; for (int c = 0; c < 6; ++c) o[c] = ch[c];
        const double b0 = r.e.beatPosOut.load();
        r.e.audioDeviceIOCallbackWithContext (nullptr, 0, o, nch, 256, {});
        for (int i = 0; i < 256; ++i)
        {
            spk = std::max ({ spk, std::abs (ch[0][i]), std::abs (ch[1][i]) });
            if (nch < 4) continue;
            const float v = std::abs (ch[2][i]); phones = std::max (phones, v); diff = std::max (diff, std::abs (ch[2][i] - ch[3][i]));
            const double at = b0 + i * 2.0 / 48000.0;
            if (v > 0.002f) { if (at - lastLoud > 0.2) { hits.push_back (at); if (hits.size() == 1) loud.clear(); loud.push_back (0.0f); } lastLoud = at; if (! loud.empty()) loud.back() = std::max (loud.back(), v); }
        }
    }
    void to (double beat) { while (now (r) < beat) step(); }
};
static void t_click()
{
    std::printf ("μετρονόμος: χτυπά σε κάθε beat όσο η λούπα περιμένει και γράφει, μόνο στα ακουστικά\n");
    Rig r; Dev4 d; d.on.setRange (0, 4, true); r.e.audioDeviceAboutToStart (&d); r.add (0, 36, 59); r.add (1, 60, 83);
    Ears q (r); q.to (1.3); CHECK (q.hits.empty() && r.e.phonesReady());
    const double p = now (r); r.e.pressTile (0, 0); q.step(); CHECK (r.e.countLeft (0) == 4);
    q.to (p + 2.5); CHECK (r.e.countLeft (0) == 2); q.to (p + 3.5); CHECK (r.e.countLeft (0) == 1);
    q.to (p + 4.1); const double st = r.e.blocks[0].recStart; CHECK (r.e.loopStateOut[0].load() == loopRec && r.e.countLeft (0) == 0);
    q.to (st + 1.2); r.on (40); r.off (40); q.to (st + 6.5); r.e.pressTile (0, 0); q.to (st + 11.0);
    CHECK (r.e.loopStateOut[0].load() == loopPlay);
    CHECK (q.hits.size() == 12);   // 4 πριν, 8 όσο γράφει, κανένα μετά
    for (size_t i = 0; i < q.hits.size(); ++i) CHECK (std::abs (q.hits[i] - (st - 4.0 + (double) i)) < 0.03);
    CHECK (q.spk == 0.0f && q.diff == 0.0f && q.phones > 0.05f && q.phones <= 0.971f);
    // ενώ παίζει ήδη λούπα: σιωπή ως το μέτρο, ολόκληρο μέτρημα από το 1, και γράφει στο επόμενο. Από pad και από πετάλι, όπου κι αν πατηθεί
    double at = st + 12.0;
    for (double press : { 0.5, 1.9, 2.6, 3.95, 0.1 })
        for (int pedal = 0; pedal < 2; ++pedal)
        {
            r.e.selectedBlock = 1; q.to (at + press); q.hits.clear(); q.step();
            if (pedal) r.e.pressRec (true); else { int row = 0; while (r.e.tileHasLoop (1, row)) ++row; r.e.pressTile (1, row); }
            const double one = press <= 0.2 ? at : at + 4.0;   // μια ιδέα μετά την αρχή του μέτρου: αυτό το μέτρο μετρά
            q.step(); q.step();
            if (one > at) { CHECK (r.e.countLeft (1) > 4 && ! r.e.countBlink (1)); q.to (one - 0.02); CHECK (q.hits.empty()); }
            q.to (one + 0.3); CHECK (r.e.countLeft (1) == 4);
            q.to (one + 4.1); CHECK (r.e.loopStateOut[1].load() == loopRec && std::abs (r.e.blocks[1].recStart - (one + 4.0)) < 1e-6);
            CHECK (q.hits.size() == 5); for (size_t i = 0; i < q.hits.size(); ++i) CHECK (std::abs (q.hits[i] - (one + (double) i)) < (i == 0 && press <= 0.2 ? 0.15 : 0.03));
            CHECK (q.loud.size() == 5 && q.loud[0] > 1.3f * q.loud[1] && q.loud[4] > 1.3f * q.loud[3] && q.loud[2] < 1.1f * q.loud[1]);   // τικ τακ τακ τακ, τικ
            q.to (one + 5.2); r.on (70); r.off (70); q.to (one + 6.5); if (pedal) r.e.pressRec (true); else r.e.pressTile (1, row (r, 1));
            q.to (one + 8.5); CHECK (r.e.loopStateOut[1].load() == loopPlay && std::abs (r.e.blocks[1].loopBeats - 4.0) < 1e-9);
            at = one + 12.0; if (r.e.tileHasLoop (1, 6)) { for (int k = 0; k < numRows; ++k) r.e.clearTile (1, k); }
        }
    // σβηστός μετρονόμος: γράφει στο αμέσως επόμενο μέτρο. Όσο γράφει άλλη λούπα το κλικ ακούγεται ήδη: επίσης στο επόμενο
    q.to (at + 1.5); r.e.clickOn = 0; r.e.pressTile (0, 5); q.to (at + 4.1); CHECK (r.e.loopStateOut[0].load() == loopRec); r.e.clickOn = 1;
    q.to (at + 5.5); { int row = 0; while (r.e.tileHasLoop (1, row)) ++row; r.e.pressTile (1, row); } q.to (at + 8.1); CHECK (r.e.loopStateOut[1].load() == loopRec);
    q.to (at + 9.0); r.on (40); r.off (40); r.on (70); r.off (70); r.e.pressTile (0, row (r, 0)); r.e.pressTile (1, row (r, 1)); q.to (at + 12.3); CHECK (r.e.loopStateOut[0].load() == loopPlay && r.e.loopStateOut[1].load() == loopPlay);
    // ακύρωση: σταματά
    q.hits.clear(); r.e.pressTile (0, 3); q.step(); r.e.pressTile (0, 3); q.to (now (r) + 9.0); CHECK (q.hits.size() <= 1);

    std::printf ("ακουστικά: σωστό ζεύγος, ποτέ στα ηχεία, και όταν η κάρτα δεν το έχει\n");
    r.e.clickOn = 0; q.hits.clear(); const double off = now (r); r.e.pressTile (0, 3); q.to (off + 8.5); CHECK (q.hits.empty() && r.e.loopStateOut[0].load() == loopRec); r.e.clickOn = 1;
    r.e.setPhonesPair (2); CHECK (! r.e.phonesReady());
    d.on.clear(); d.on.setRange (0, 2, true); d.on.setRange (4, 2, true); r.e.audioDeviceAboutToStart (&d); CHECK (r.e.phonesCh.load() == 2 && r.e.phonesReady());
    d.on.clear(); d.on.setRange (2, 2, true); r.e.setPhonesPair (1); r.e.audioDeviceAboutToStart (&d); CHECK (r.e.phonesCh.load() == -1);   // μόνο το 3-4 ανοιχτό: εκεί βγαίνει ο κύριος ήχος
    { Rig s; s.add (0, 36, 59); Ears z (s, 2); z.to (1.0); s.e.pressTile (0, 0); z.to (9.0); CHECK (s.e.loopStateOut[0].load() == loopRec && z.spk == 0.0f && ! s.e.phonesReady() && s.e.sawClick.load() == 1); }
    r.e.setPhonesPair (0); CHECK (r.e.phonesCh.load() == -1);
    for (double sr : { 44100.0, 96000.0 }) for (int a = 0; a < 2; ++a) { const auto w = clickSound (a != 0, sr); float pk = 0; for (float v : w) pk = std::max (pk, std::abs (v)); CHECK (pk > 0.3f && pk < 0.8f && std::abs (w.back()) < 0.01f && std::abs (w[1]) < 0.02f); }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_launch(); t_cut_long_note(); t_click(); t_record_pad(); t_lengths(); t_tile_notes(); t_rec_waits(); t_rows(); t_stop_row(); t_scene_from_stop(); t_xml();
    std::printf ("\n%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    return fails ? 1 : 0;
}
