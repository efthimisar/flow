// Headless tests για το Linear (LinearTake + Engine). Χρησιμοποιεί το Rig του engine_tests.cpp και το πραγματικό Rec Audio.
#define main engine_tests_main
#include "engine_tests.cpp"
#undef main
#include "../Source/LinearXml.h"
#include "../Source/LinearView.h"

static const double BPS = 256.0 / 48000.0 * 2.0;   // beats ανά buffer στα 120 bpm
static double now (Rig& r) { return r.e.beatPosOut.load(); }
static void poll (Rig& r) { r.e.linear.poll (now (r), [&] (int b) { return r.e.liveLoopNotes (b); }); }
static void to (Rig& r, double beat) { while (now (r) < beat - 1e-9) { r.step (1); poll (r); } }
static void recTo (Rig& r, bool on)   // Rec Audio, και περιμένει το νήμα της εγγραφής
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

static void rec (Rig& r, int b)   // Rec MIDI loop: μετρά ένα μέτρο και αρχίζει
{
    r.e.pressMain (b); const double lim = now (r) + 6.0; while (r.e.loopStateOut[(size_t) b].load() != loopRec && now (r) < lim) { r.step (1); poll (r); }
    r.step (2); poll (r);
}

static void t_free_and_loop()
{
    std::printf ("ελεύθερο παίξιμο, εγγραφή λούπας, επαναλήψεις, στοπ, συνεχόμενο παίξιμο\n");
    Rig r; r.add (0, 36, 59); r.add (1, 60, 83); r.e.recorder.setFolder (dir());
    r.on (72); r.off (72); r.step (3); poll (r);
    CHECK (r.e.linear.empty());                                         // πριν από το Rec Audio δεν γράφεται τίποτα
    recTo (r, true);
    auto& L = r.e.linear; const double o = L.originBeat();
    CHECK (L.isOn() && eq (o, now (r), 0.05) && L.lane (1).notes.empty());
    to (r, o + 1); r.on (74); to (r, o + 2); r.off (74); r.step (1); poll (r);
    CHECK (L.lane (1).notes.size() == 1 && eq (L.lane (1).notes[0].t, o + 1) && eq (L.lane (1).notes[0].e, o + 2));
    // λούπα στο block 1
    rec (r, 0);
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

static void t_mute_switch()
{
    std::printf ("σίγαση, αλλαγή πλακιδίου, ακύρωση εγγραφής\n");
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
    r.e.pressMain (0); r.step (2); r.on (50); r.step (20); r.off (50); r.step (2); poll (r);   // δεν υπάρχει overdub: το πάτημα δεν αλλάζει τίποτα (και όσο παίζει η λούπα, το block μένει σιωπηλό στο live)
    CHECK (r.e.loopStateOut[0].load() == loopPlay && L.lane (0).notes.empty() && L.lane (0).segs.back().open);
    to (r, now (r) + 5);
    CHECK (r.e.loopLayersOut[0].load() == 1 && L.lane (0).segs.back().notes.size() == 8 && L.lane (0).notes.empty());
    r.e.pressUndo (0); to (r, now (r) + 2); CHECK (! L.lane (0).segs.back().open);
    const size_t n = L.lane (0).segs.size();
    rec (r, 0); r.on (52); r.step (20); r.off (52); r.step (2); poll (r);
    CHECK (L.lane (0).segs.back().rec);
    r.e.pressUndo (0); to (r, now (r) + 2);
    CHECK (L.lane (0).segs.size() == n && L.lane (0).notes.size() == 1);   // ακυρώθηκε: μένει ό,τι ακούστηκε, ως ελεύθερο παίξιμο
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

// παίζει ξανά το MIDI που κρατήθηκε και το συγκρίνει με ό,τι πήρε πραγματικά το όργανο
static void t_save_and_midi()
{
    std::printf ("αποθήκευση και φόρτωση, το MIDI είναι ό,τι ακούστηκε, αναδιάταξη blocks\n");
    Rig r; r.add (0, 36, 59); r.add (1, 60, 83); r.e.recorder.setFolder (dir()); r.e.transpose[1] = 5;
    r.e.setSlot (0, 1, mk (40, 4));
    recTo (r, true); auto& L = r.e.linear; const size_t n0 = r.fk[0]->ev.size(), n1 = r.fk[1]->ev.size(); const double o = L.originBeat();
    r.e.pressTile (0, 1); r.on (72); r.step (20); r.off (72); r.run (juce::MidiMessage::pitchWheel (1, 9000)); r.on (74); r.step (9); r.off (74); r.run (juce::MidiMessage::pitchWheel (1, 8192));
    to (r, o + 9); r.e.tempo = 90.0; to (r, o + 10); r.e.pluginsRun = 0; to (r, o + 11); r.e.pluginsRun = 1; to (r, o + 13);
    {   // στη μέση της εγγραφής: το αντίγραφο είναι κλειστό, η λήψη συνεχίζει
        juce::XmlElement x ("Set"); linearToXml (L, x); LinearTake q; linearFromXml (q, x, [] (int i) { return i; });
        CHECK (L.isOn() && ! q.isOn() && eq (q.length(), L.length()) && q.lane (0).segs.size() == 1 && ! q.lane (0).segs[0].open);
        L.clear(); CHECK (L.lane (0).segs.size() == 1);                 // clear δεν πειράζει λήψη που γράφεται
    }
    recTo (r, false);
    for (int b = 0; b < 2; ++b)
    {
        std::vector<Fake::Ev> got; double prev = -1; bool mono = true;
        for (const auto& m : L.lane (b).midi) { mono = mono && m.t >= prev; prev = m.t; if ((m.b0 & 0xe0) == 0x80) got.push_back ({ m.b1, (m.b0 & 0xf0) == 0x90 && m.b2 > 0 }); }
        const auto& ev = r.fk[b]->ev; const size_t from = b == 0 ? n0 : n1;
        CHECK (mono && got.size() > 3 && ev.size() >= from + got.size());
        bool same = true; for (size_t i = 0; i < got.size() && from + i < ev.size(); ++i) same = same && got[i].note == ev[from + i].note && got[i].on == ev[from + i].on;
        CHECK (same);
    }
    CHECK (L.lane (1).midi[0].b1 == 77 && L.lane (1).notes[0].note == 72);   // το όργανο πήρε μεταφερμένη νότα, η οθόνη δείχνει το πλήκτρο
    int bend = 0; for (const auto& m : L.lane (1).midi) bend += m.b0 == 0xe0; CHECK (bend == 2);
    CHECK (L.tempoMap().size() == 2 && eq (L.tempoMap()[1].bpm, 90, 1e-6));
    CHECK (L.runMap().size() == 3 && L.runMap()[0].on && ! L.runMap()[1].on && L.runMap()[2].on && eq (L.runMap()[1].t, L.originBeat() + 10) && eq (L.runMap()[2].t, L.originBeat() + 11));
    CHECK (eq (L.seconds(), 9 * 0.5 + (L.length() - 9) * 60.0 / 90, 0.05));

    juce::XmlElement x ("Set"); linearToXml (L, x);
    auto re = juce::XmlDocument::parse (x.toString()); CHECK (re != nullptr);
    LinearTake q; linearFromXml (q, *re, [] (int i) { return i == 0 ? 3 : i; });
    CHECK (eq (q.length(), L.length(), 1e-3) && eq (q.seconds(), L.seconds(), 1e-2) && eq (q.barOffset(), L.barOffset(), 1e-3));
    CHECK (q.runMap().size() == 3 && ! q.runMap()[1].on && eq (q.runMap()[1].t, 10) && eq (q.clockAtStart(), L.clockAtStart(), 1e-6));
    CHECK (q.lane (0).segs.empty() && q.lane (3).segs.size() == L.lane (0).segs.size() && q.lane (1).notes.size() == L.lane (1).notes.size());
    CHECK (q.lane (3).midi.size() == L.lane (0).midi.size() && q.lane (1).midi.size() == L.lane (1).midi.size());
    bool ok = true; for (size_t i = 0; i < q.lane (1).midi.size(); ++i) { const auto& a = q.lane (1).midi[i]; const auto& c = L.lane (1).midi[i]; ok = ok && a.b0 == c.b0 && a.b1 == c.b1 && a.b2 == c.b2 && eq (a.t, c.t - L.originBeat(), 1e-3); } CHECK (ok);
    { const auto& a = q.lane (3).segs[0]; const auto& c = L.lane (0).segs[0]; CHECK (a.first == c.first && eq (a.L, c.L, 1e-6) && eq (a.a, c.a - L.originBeat(), 1e-6) && a.notes.size() == c.notes.size()); }
    { LinearXmlCache c; juce::XmlElement y1 ("Set"), y2 ("Set"); linearToXml (L, y1, &c); r.on (70); r.off (70); r.step (2); poll (r); linearToXml (L, y2, &c); CHECK (c.rev == L.revision() && y1.isEquivalentTo (&y2, false) && y1.isEquivalentTo (&x, false)); }
    std::array<int, 12> d; for (int i = 0; i < 12; ++i) d[(size_t) i] = i; d[3] = 1; d[1] = 3; q.permute (d);
    CHECK (q.lane (1).segs.size() == 1 && q.lane (3).segs.empty());
    linearFromXml (q, juce::XmlElement ("Set"), [] (int i) { return i; }); CHECK (q.empty() && q.lane (1).segs.empty());   // παλιό set
    juce::XmlElement none ("Set"); linearToXml (q, none); CHECK (none.getNumChildElements() == 0);
    // χαλασμένο αρχείο: δεν πέφτει
    juce::XmlElement bad ("Set"); auto* lb = bad.createNewChildElement ("Linear"); lb->setAttribute ("beats", 8); auto* ln = lb->createNewChildElement ("Lane"); ln->setAttribute ("b", 0);
    ln->createNewChildElement ("Midi")->addTextElement ("xxxx"); ln->createNewChildElement ("Notes")->addTextElement ("a:b 1:2:3 5"); auto* lo = ln->createNewChildElement ("Loop"); lo->setAttribute ("beats", 0);
    linearFromXml (q, bad, [] (int i) { return i; }); CHECK (q.lane (0).notes.size() == 1 && q.lane (0).segs.empty() && q.lane (0).midi.empty());
}

// όργανο που θυμάται πότε ακριβώς πήρε τι, και τι του είπε ο host
struct Tap : public Fake
{
    struct E { juce::int64 at; int a, b, c; };
    std::vector<E> got; juce::int64 now = 0; bool playing = false; double bpm = 0, ppq = 0;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        if (auto* h = getPlayHead()) if (auto p = h->getPosition()) { playing = p->getIsPlaying(); bpm = *p->getBpm(); ppq = *p->getPpqPosition(); }
        for (auto x : m) got.push_back ({ now + x.samplePosition, x.data[0], x.data[1], x.numBytes > 2 ? x.data[2] : 0 });
        now += b.getNumSamples(); Fake::processBlock (b, m);
    }
};
static void t_play()
{
    std::printf ("Play του κομματιού: ίδιο MIDI την ίδια στιγμή, tempo, από τη μέση, στοπ, τέλος\n");
    Rig r; std::array<Tap*, 2> tp {};
    for (int b = 0; b < 2; ++b) { r.add (b, 36 + 24 * b, 59 + 24 * b); auto t = std::make_unique<Tap>(); tp[(size_t) b] = t.get(); r.e.swapPlugin (b, std::move (t), false); }
    r.e.recorder.setFolder (dir()); r.e.setSlot (0, 1, mk (40, 4)); r.step (4);
    auto& L = r.e.linear; auto& P = r.e.piece;
    r.e.pieceView = 1; r.e.pressPlayStop(); r.step (2); CHECK (! P.playing); r.e.pieceView = 0;           // χωρίς κομμάτι δεν παίζει τίποτα
    for (int i = 0; i < 100; ++i) { r.step (1); juce::Thread::sleep (5); }
    if (r.e.loopsStopped.load() != 0) { r.e.pressPlayStop(); for (int i = 0; i < 100; ++i) { r.step (1); juce::Thread::sleep (5); } }
    CHECK (r.e.pluginsRun.load() == 1);
    recTo (r, true); const double o = L.originBeat(); std::array<juce::int64, 2> z {}; std::array<size_t, 2> n0 {};
    const double back = (now (r) - o) / BPS * 256; for (size_t b = 0; b < 2; ++b) { z[b] = tp[b]->now - (juce::int64) (back + 0.5); n0[b] = tp[b]->got.size(); }
    r.e.pressTile (0, 1); to (r, o + 1); r.on (72); to (r, o + 2.6); r.off (72); r.run (juce::MidiMessage::pitchWheel (1, 9000));
    to (r, o + 5); r.e.tempo = 90.0; r.on (74); to (r, o + 7); r.e.pluginsRun = 0; to (r, o + 9); r.off (74); r.run (juce::MidiMessage::pitchWheel (1, 8192)); r.e.pluginsRun = 1; to (r, o + 13);
    std::array<std::vector<Tap::E>, 2> was; recTo (r, false);
    const double len = L.length();
    r.e.pressPlayStop(); for (int i = 0; i < 100; ++i) { r.step (1); juce::Thread::sleep (5); }           // σε άλλη οθόνη: το ίδιο κουμπί σταματά τις λούπες
    CHECK (r.e.loopsStopped.load() != 0 && ! P.playing);
    for (size_t b = 0; b < 2; ++b) was[b].assign (tp[b]->got.begin() + (long) n0[b], tp[b]->got.end());
    r.e.setPiece (std::make_shared<const LinearTake::Data> (L.snapshot())); r.e.pieceView = 1;
    r.e.tempo = 150.0;                                                                                  // το κομμάτι κρατά το δικό του tempo
    std::array<juce::int64, 2> y {}; for (size_t b = 0; b < 2; ++b) { y[b] = tp[b]->now; tp[b]->got.clear(); }
    r.e.pressPlayStop(); r.step (1); CHECK (P.playing && r.e.piecePlaying.load() == 1 && tp[0]->playing && std::abs (tp[0]->ppq - o) < 1e-6 && std::abs (tp[0]->bpm - 120) < 1e-6);
    bool sawStop = false, saw90 = false; bool ran = true; int blocks = 0;
    while (P.playing && ++blocks < 20000) { r.step (1); poll (r); if (P.playing) { const double at = P.from(); if (at > 7.1 && at < 8.9) sawStop = sawStop || ! tp[1]->playing; if (at > 5.1) saw90 = saw90 || std::abs (tp[1]->bpm - 90) < 1e-6; if (at < 6.9 || at > 9.1) ran = ran && tp[1]->playing; } }
    CHECK (ran && sawStop && saw90 && ! P.playing && P.pos == 0.0 && ! tp[0]->playing);
    for (size_t b = 0; b < 2; ++b)
    {
        const auto& a = was[b]; const auto& c = tp[b]->got; bool same = c.size() >= 6; juce::int64 worst = 0; size_t n = 0;
        for (size_t i = 0; i < a.size() && a[i].at - z[b] < (juce::int64) (P.score->length > 0 ? c.empty() ? 0 : c.back().at - y[b] - 600 : 0); ++i, ++n)
        {
            if (i >= c.size() || a[i].a != c[i].a || a[i].b != c[i].b || a[i].c != c[i].c) { same = false; break; }
            worst = std::max (worst, std::abs ((a[i].at - z[b]) - (c[i].at - y[b])));
        }
        std::printf ("  block %d: %d γεγονότα, μεγαλύτερη απόκλιση %d δείγματα\n", (int) b + 1, (int) n, (int) worst);
        CHECK (same && n >= 5 && worst <= 2);
        std::array<int, 128> h {}; for (const auto& e : c) { if ((e.a & 0xf0) == 0x90) ++h[(size_t) e.b]; if ((e.a & 0xf0) == 0x80) --h[(size_t) e.b]; } CHECK (std::all_of (h.begin(), h.end(), [] (int k) { return k == 0; }));
    }
    // από τη μέση: η κρατημένη νότα 74 και το bend ακούγονται αμέσως, στο στοπ σβήνουν
    r.e.pieceSeek = 6.0; r.step (1); CHECK (eq (r.e.piecePos.load(), 6.0, 1e-9));
    tp[1]->got.clear(); r.e.pressPlayStop(); r.step (1);
    CHECK (tp[1]->got.size() == 2 && tp[1]->got[0].a == 0xe0 && tp[1]->got[1].a == 0x90 && tp[1]->got[1].b == 74);
    r.on (76); r.step (2); CHECK (tp[1]->got.back().b == 76);                                               // παίζεις από πάνω
    r.off (76); r.e.pressPlayStop(); r.step (1);
    CHECK (! P.playing && tp[1]->got.size() == 6 && tp[1]->got[4].a == 0x80 && tp[1]->got[4].b == 74 && tp[1]->got[5].a == 0xe0 && tp[1]->got[5].c == 64);
    const double stay = P.pos; r.step (20); CHECK (P.pos == stay && stay > 6.0 && tp[1]->got.size() == 6);  // μένει εκεί που σταμάτησε
    // άλμα όσο παίζει, νέο κομμάτι όσο παίζει, Rec Audio όσο παίζει
    r.e.pressPlayStop(); r.step (2); r.e.pieceSeek = 1.0; r.step (2); CHECK (P.playing && P.pos < 1.1);
    CHECK (L.length() == len);
    recTo (r, true); r.step (2); CHECK (! P.playing); recTo (r, false);
    r.e.pressPlayStop(); r.step (2); CHECK (P.playing); tp[1]->got.clear(); r.e.setPiece (nullptr); r.step (2); CHECK (! P.playing);
    bool on = false; for (const auto& e : tp[1]->got) on = on || (e.a & 0xf0) == 0x90; CHECK (! on);
    // μετά το κομμάτι: μια νέα λούπα ακούγεται
    r.e.pieceView = 0; r.e.tempo = 120.0; rec (r, 1); r.on (70); r.step (20); r.off (70); const double q = now (r); to (r, q + 3); r.e.pressMain (1); to (r, q + 6); tp[1]->got.clear(); to (r, q + 12);
    CHECK (tp[1]->got.size() >= 2 && r.e.loopsStopped.load() == 0 && r.e.loopStoppedOut[0].load() != 0);
}

// ---- διορθώσεις
static LinearTake::Data piece()   // block 0: κρατημένη συγχορδία και πετάλι · block 1: λούπα 4 beats από το 8 ως το 24 · 32 beats
{
    LinearTake::Data d; d.length = 32; d.tempo.push_back ({ 0, 120 }); d.runs.push_back ({ 0, true });
    auto note = [] (LinearTake::Lane& l, double t, double e, int n, bool view) { l.midi.push_back ({ t, 0x90, (uint8_t) n, 100 }); l.midi.push_back ({ e, 0x80, (uint8_t) n, 0 }); if (view) l.notes.push_back ({ t, e, n, false }); };
    auto& a = d.lanes[0]; note (a, 0, 1, 60, true); note (a, 3.95, 15.9, 62, true); note (a, 16, 17, 64, true); note (a, 24, 25, 65, true);
    a.midi.push_back ({ 3.0, 0xb0, 64, 127 }); a.midi.push_back ({ 18.0, 0xb0, 64, 0 }); a.midi.push_back ({ 9.0, 0xe0, 0, 90 }); a.midi.push_back ({ 10.0, 0xe0, 0, 64 });
    auto& b = d.lanes[1]; LinearTake::Seg s; s.s = s.a = 8; s.e = 24; s.L = 4; s.first = true; s.open = false; for (int i = 0; i < 4; ++i) s.notes.push_back ({ (float) i, 0.5f, 70 + i }); b.segs.push_back (s);
    for (int i = 0; i < 16; ++i) note (b, 8 + i, 8.5 + i, 70 + i % 4, false);
    for (auto& l : d.lanes) std::stable_sort (l.midi.begin(), l.midi.end(), [] (auto& x, auto& y) { return x.t < y.t; });
    return d;
}
static bool sane (const LinearTake& t)   // σε χρονική σειρά, καμία νότα κολλημένη ή σβησμένη δύο φορές
{
    for (int b = 0; b < LinearTake::kBlocks; ++b)
    {
        std::array<int, 128> h {}; double last = -1;
        for (const auto& m : t.lane (b).midi) { if (m.t < last - 1e-9 || m.t < 0) return false; last = m.t; if ((m.b0 & 0xf0) == 0x90 && ++h[m.b1] > 1) return false; if ((m.b0 & 0xf0) == 0x80 && --h[m.b1] < 0) return false; }
        for (int k : h) if (k != 0) return false;
    }
    return true;
}
static std::vector<double> ons (const LinearTake& t, int b, int n) { std::vector<double> v; for (const auto& m : t.lane (b).midi) if ((m.b0 & 0xf0) == 0x90 && m.b1 == n) v.push_back (m.t); return v; }
static std::vector<double> offs (const LinearTake& t, int b, int n) { std::vector<double> v; for (const auto& m : t.lane (b).midi) if ((m.b0 & 0xf0) == 0x80 && m.b1 == n) v.push_back (m.t); return v; }
static int ctlAt (const LinearTake& t, int b, double at, int st, int num, int def) { for (const auto& m : t.lane (b).midi) if (m.t <= at + 1e-9 && (m.b0 & 0xf0) == st && (st == 0xe0 || m.b1 == num)) def = m.b2; return def; }
static bool sameData (const LinearTake::Data& a, const LinearTake::Data& b)
{
    if (a.length != b.length) return false;
    for (size_t i = 0; i < a.lanes.size(); ++i)
    {
        const auto& x = a.lanes[i]; const auto& y = b.lanes[i];
        if (x.midi.size() != y.midi.size() || x.notes.size() != y.notes.size() || x.segs.size() != y.segs.size() || x.cuts != y.cuts) return false;
        for (size_t k = 0; k < x.midi.size(); ++k) if (x.midi[k].t != y.midi[k].t || x.midi[k].b0 != y.midi[k].b0 || x.midi[k].b1 != y.midi[k].b1 || x.midi[k].b2 != y.midi[k].b2) return false;
        for (size_t k = 0; k < x.segs.size(); ++k) if (x.segs[k].s != y.segs[k].s || x.segs[k].e != y.segs[k].e || x.segs[k].a != y.segs[k].a) return false;
    }
    return true;
}
static void t_edit()
{
    std::printf ("Διορθώσεις: γόμα, αντιγραφή, μαχαιράκι, σύρσιμο, αναίρεση\n");
    LinearTake t; t.restore (piece()); const auto base = t.snapshot(); CHECK (sane (t) && ! t.canUndo() && ! t.undo());
    // γόμα στη μέση κρατημένης νότας: μένει το πριν και το μετά, το πετάλι σηκώνεται και ξαναπατιέται
    CHECK (t.erase (0, 8, 12) && sane (t));
    CHECK (ons (t, 0, 62) == (std::vector<double> { 3.95, 12 }) && offs (t, 0, 62) == (std::vector<double> { 8, 15.9 }));
    CHECK (ctlAt (t, 0, 7.9, 0xb0, 64, 0) == 127 && ctlAt (t, 0, 8, 0xb0, 64, 0) == 0 && ctlAt (t, 0, 12, 0xb0, 64, 0) == 127 && ctlAt (t, 0, 18, 0xb0, 64, 0) == 0);
    CHECK (ctlAt (t, 0, 9.5, 0xe0, 0, 64) == 64 && t.lane (1).midi.size() == 32);
    CHECK (t.undo() && sameData (t.snapshot(), [&] { auto d = base; d.bar = 0; return d; }()) && t.canRedo() && t.redo() && ons (t, 0, 62).size() == 2 && t.undo());
    // νότα λίγο πριν από το μέτρο φεύγει μαζί του· άδειο σημείο δεν γράφει βήμα
    CHECK (t.erase (0, 4, 8) && ons (t, 0, 62) == (std::vector<double> { 8 }) && t.undo());
    CHECK (! t.erase (3, 0, 8) && ! t.erase (0, 28, 32) && ! t.canUndo());
    // όλα τα blocks, ένα βήμα
    CHECK (t.erase (LinearTake::all, 8, 16) && sane (t) && ons (t, 1, 70).front() == 16 && t.lane (1).segs.front().s == 16 && t.lane (1).segs.front().a == 8 && t.undo() && ! t.canUndo() && sameData (t.snapshot(), base));
    // αντιγραφή λούπας, και πέρα από το τέλος
    CHECK (t.copy (1, 8, 12, 0) && sane (t) && ons (t, 1, 70).front() == 0 && ons (t, 1, 73).front() == 3 && t.lane (1).segs.size() == 2 && ! t.lane (1).segs[0].first);
    CHECK (t.copy (1, 20, 24, 32) && t.length() == 36 && ons (t, 1, 70).back() == 32 && t.undo() && t.length() == 32 && t.undo());
    // αντιγραφή με bend και πετάλι: η κατάσταση μετά μένει όπως ήταν
    CHECK (t.copy (0, 8, 10, 20) && sane (t) && ctlAt (t, 0, 21, 0xe0, 0, 64) == 90 && ctlAt (t, 0, 22, 0xe0, 0, 64) == 64 && ctlAt (t, 0, 20, 0xb0, 64, 0) == 127 && ctlAt (t, 0, 22, 0xb0, 64, 0) == 0 && ons (t, 0, 62).back() == 20 && offs (t, 0, 62).back() == 22 && t.undo());
    // κομμάτια και μαχαιράκι
    auto p = t.parts (0); CHECK (p.size() == 2 && p[0].s == 0 && p[0].e == 20 && p[1].s == 24 && p[1].e == 28);
    p = t.parts (1); CHECK (p.size() == 1 && p[0].loop && p[0].s == 8 && p[0].e == 24);
    CHECK (t.split (1, 16) && ! t.split (1, 16) && ! t.split (1, 4) && t.parts (1).size() == 2 && t.lane (1).midi.size() == 32);
    LinearTake::Part q; CHECK (t.partAt (1, 16, 20, q) && q.s == 16 && q.e == 24 && ! t.partAt (1, 0, 4, q));
    // σύρσιμο: πολλές θέσεις, ένα βήμα, ό,τι πατήθηκε στη διαδρομή μένει άθικτο
    CHECK (t.beginMove (1, 16, 24) && t.moveTo (-4) && t.moveTo (-10) && t.moveTo (4)); t.endMove();
    CHECK (sane (t) && ons (t, 1, 70) == (std::vector<double> { 8, 12, 20, 24 }) && t.parts (1).size() == 2 && t.undo() && t.lane (1).segs.size() == 1 && t.undo() && ! t.canUndo() && sameData (t.snapshot(), base));
    CHECK (t.beginMove (1, 16, 24) && t.moveTo (-4) && t.moveTo (0)); t.endMove(); CHECK (! t.canUndo() && ! t.canRedo() && sameData (t.snapshot(), base));
    CHECK (t.beginMove (0, 0, 20) && ! t.moveTo (-3)); t.endMove();
    // η λούπα μακραίνει και κονταίνει
    CHECK (t.setLoopEnd (1, 8, 24, 30) && sane (t) && ons (t, 1, 70).back() == 28 && ons (t, 1, 73).back() == 27 && t.undo());
    CHECK (t.setLoopEnd (1, 8, 24, 12) && sane (t) && ons (t, 1, 70).size() == 1 && t.undo());
    // σώσιμο μαζί με τις κοψιές, τυχαίες πράξεις και πλήρης αναίρεση
    CHECK (t.split (1, 12)); juce::XmlElement root ("F"); linearToXml (t, root); LinearTake u; linearFromXml (u, root, [] (int i) { return i; }); CHECK (u.parts (1).size() == 2 && ! u.canUndo() && u.barOffset() == 0.0); t.undo();
    juce::Random rnd (5); int steps = 0; bool ok = true;
    for (int i = 0; i < 400; ++i)
    {
        const int b = rnd.nextInt (4) == 0 ? LinearTake::all : rnd.nextInt (2); const double a = rnd.nextInt (120) * 0.25, n = 0.25 + rnd.nextInt (40) * 0.25, d = rnd.nextInt (150) * 0.25;
        bool done = false;
        switch (rnd.nextInt (5)) { case 0: done = t.erase (b, a, a + n); break; case 1: done = t.copy (b, a, a + n, d); break; case 2: done = t.split (b, a); break;
            case 3: if (t.beginMove (b, a, a + n)) { t.moveTo (d - a); t.moveTo (a - d); done = t.moveTo (1.5); } t.endMove(); break; default: if (rnd.nextBool() && t.canUndo()) { t.undo(); t.redo(); } break; }
        steps += done; ok = ok && sane (t); if (steps >= 60) { while (t.undo()) {} steps = 0; ok = ok && sameData (t.snapshot(), base); }
    }
    CHECK (ok);
}
static void t_edit_play()
{
    std::printf ("Διόρθωση όσο παίζει: δεν σταματά, τα άλλα blocks δεν διακόπτονται\n");
    Rig r; std::array<Tap*, 2> tp {};
    for (int b = 0; b < 2; ++b) { r.add (b, 0, 127); auto t = std::make_unique<Tap>(); tp[(size_t) b] = t.get(); r.e.swapPlugin (b, std::move (t), false); }
    auto& L = r.e.linear; L.restore (piece()); 
    LinearView v (r.e); v.poll (true); r.e.pieceSeek = 6.0; r.step (1); r.e.pressPlayStop(); r.step (4); CHECK (r.e.piece.playing);
    while (r.e.piecePos.load() < 9.2) r.step (1);
    tp[0]->got.clear(); tp[1]->got.clear(); const double at = r.e.piecePos.load(); const int cc = r.e.changeCount.load();
    L.erase (1, 8, 16); v.poll (true); CHECK (std::abs (r.e.piecePos.load() - at) < 1e-9 && r.e.changeCount.load() != cc); r.step (1);
    CHECK (r.e.piece.playing && tp[0]->got.empty() && ! tp[1]->got.empty() && (tp[1]->got[0].a & 0xf0) == 0x80);
    tp[1]->got.clear(); while (r.e.piecePos.load() < 15.5) r.step (1); CHECK (tp[1]->got.empty()); while (r.e.piecePos.load() < 16.5) r.step (1); CHECK (! tp[1]->got.empty());
    L.restore (piece()); v.poll (true); r.step (1); CHECK (! r.e.piece.playing && r.e.piecePos.load() == 0.0);
}

// όργανο με δύο knobs και έναν διακόπτη
struct Knobby : public Tap
{
    struct K : public juce::HostedAudioProcessorParameter
    {
        juce::String i, n; std::atomic<float> v; bool sw;
        K (juce::String id, juce::String nm, float x, bool s = false) : i (id), n (nm), v (x), sw (s) {}
        juce::String getParameterID() const override { return i; }
        float getValue() const override { return v; }
        void setValue (float x) override { v = x; }
        float getDefaultValue() const override { return 0.0f; }
        juce::String getName (int m) const override { return n.substring (0, m); }
        juce::String getLabel() const override { return {}; }
        float getValueForText (const juce::String&) const override { return 0.0f; }
        bool isBoolean() const override { return sw; }
    };
    K* cut; K* sw; std::vector<float> seen;
    K* add (K* k) { addHostedParameter (std::unique_ptr<K> (k)); return k; }
    Knobby()
    {
        cut = add (new K ("cut", "Cutoff", 0.2f)); add (new K ("rev", "Reverb", 0.5f)); sw = add (new K ("sw", "Mono", 0.0f, true));
        for (int q = 0; q < 12; ++q) add (new K ("x" + juce::String (q), "X", 0.0f));
    }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { Tap::processBlock (b, m); seen.push_back (cut->getValue()); for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, 0.5f); }
};
static float rough (const std::vector<float>& l) { float m = 0; for (size_t i = 1; i < l.size(); ++i) m = std::max (m, std::abs (l[i] - l[i - 1])); return m; }
static void t_curves()
{
    std::printf ("Καμπύλες: γράφονται ένταση και knobs, παίζουν χωρίς σκαλιά, πιάσιμο, γυρισμός, σώσιμο\n");
    Rig r; r.add (0, 0, 127); auto kn = std::make_unique<Knobby>(); auto* k = kn.get(); r.e.swapPlugin (0, std::move (kn), false); r.e.recorder.setFolder (dir());
    LinearView v (r.e); auto& L = r.e.linear; auto& P = r.e.piece;
    auto run = [&] (double beat) { while (now (r) < beat - 1e-9) { r.step (1); v.poll (true); } };
    r.e.volPos[0] = 1.0f; run (1);
    r.e.recorder.pressButton(); for (int i = 0; i < 400 && r.e.recorder.getState() != RecorderEngine::State::Recording; ++i) juce::Thread::sleep (5); r.step (1); v.poll (true); r.step (1); v.poll (true); CHECK (L.isOn());
    const double o = L.originBeat(); r.on (60);
    // πετάλι: 128 σκαλιά, αργά προς τα κάτω σε 8 beats · knob: 30 φορές το δευτερόλεπτο προς τα πάνω · διακόπτης · preset (όλα μαζί) αγνοείται
    for (int i = 0; i <= 64; ++i) { run (o + 2 + i / 8.0); r.e.volPos[0] = (float) (127 - i) / 127.0f; if (i == 20) k->sw->setValueNotifyingHost (1.0f); if (i >= 32) k->cut->setValueNotifyingHost (0.2f + 0.6f * (float) (i - 32) / 32.0f); }
    run (o + 12); for (auto* p : k->getParameters()) p->setValueNotifyingHost (0.3f); run (o + 16); r.off (60);
    r.e.recorder.pressButton(); for (int i = 0; i < 400 && r.e.recorder.getState() == RecorderEngine::State::Recording; ++i) juce::Thread::sleep (5); r.step (1); v.poll (true); CHECK (! L.isOn());
    const auto& C = L.lane (0).curves; CHECK (C.size() == 3 && C[0].name == "Volume" && C[1].name == "Mono" && C[1].stepped && C[2].name == "Cutoff" && C[2].id == "cut");
    if (C.size() != 3) return;
    CHECK (eq (C[0].at (1), 1.0, 0.002) && eq (C[0].at (6), 95.0 / 127, 0.01) && eq (C[0].at (15), 63.0 / 127, 0.002) && rough (*C[0].now) < 0.0045f);        // 1/127 = 0.0079: κανένα σκαλί
    CHECK (eq (C[2].at (3), 0.2, 0.002) && eq (C[2].at (8), 0.5, 0.02) && eq (C[2].at (11.5), 0.8, 0.002) && C[1].at (4.3) == 0.0f && C[1].at (5) == 1.0f);
    CHECK (L.lane (1).curves.empty());
    // παίζει: το knob και η ένταση ακολουθούν, ομαλά· στο Stop γυρίζουν
    r.e.volPos[0] = 0.25f; k->cut->setValueNotifyingHost (0.33f); r.step (2); v.poll (true); r.e.pieceSeek = 7.0; r.step (1); k->seen.clear(); r.e.pressPlayStop();
    std::vector<float> g; while (r.e.piecePos.load() < 10.5) { r.step (1); v.poll (true); g.push_back (r.e.gainOut[0].load()); }
    CHECK (k->seen.size() > 300 && rough ({ k->seen.begin() + 2, k->seen.end() }) < 0.002f && k->seen.back() > 0.75f); CHECK (rough ({ g.begin() + 2, g.end() }) < 0.001f && eq (g.back(), C[0].at (10.5), 0.01));
    r.e.pressPlayStop(); r.step (3); CHECK (! P.playing && eq (k->cut->getValue(), 0.33, 1e-4) && eq (r.e.gainOut[0].load(), 0.25, 1e-4));
    // πιάνεις knob και πετάλι όσο παίζει: μένουν σε σένα ως το Stop
    r.e.pieceSeek = 7.0; r.step (1); r.e.pressPlayStop(); r.step (4); v.poll (true); k->cut->setValueNotifyingHost (0.95f); v.poll (true); r.e.volPos[0] = 0.6f; r.step (40); v.poll (true); CHECK (eq (k->cut->getValue(), 0.95, 1e-4) && eq (r.e.gainOut[0].load(), 0.6, 1e-4)); r.e.pressPlayStop(); r.step (3); CHECK (eq (k->cut->getValue(), 0.95, 1e-4));
    // πιάσιμο: λυγίζει μαλακά, έξω από τον λόφο δεν αλλάζει, ένα βήμα
    const auto was = C[2].now; const float a0 = C[2].at (8);
    CHECK (L.beginCurve (0, 2) && L.shapeCurve ({ { 8, 3, 3, 0.1f } }) && L.shapeCurve ({ { 8, 3, 3, 0.3f } })); L.endCurve();
    CHECK (eq (C[2].at (8), a0 + 0.3, 0.02) && C[2].at (4.9) == LinearCurve::at (*was, 4.9, false) && rough (*C[2].now) < 0.03f && C[2].edited() && L.undo() && L.lane (0).curves[2].now == was && ! L.canUndo() && L.redo());
    CHECK (L.healCurve (0, 2, 0, L.length(), true) && ! L.lane (0).curves[2].edited() && ! L.healCurve (0, 2, 0, L.length(), true));
    CHECK (L.beginCurve (0, 2) && L.shapeCurve ({ { 6, 2, 2, 0.9f }, { 8, 2, 2, -0.9f }, { 0, 0, 0, 0.1f } })); L.endCurve(); { const auto m = std::minmax_element (L.lane (0).curves[2].now->begin(), L.lane (0).curves[2].now->end()); CHECK (*m.first >= 0 && *m.second <= 1); }
    // όσο παίζει ακούγεται αμέσως
    r.e.pieceSeek = 1.0; r.step (1); r.e.pressPlayStop(); r.step (4); CHECK (L.beginCurve (0, 0) && L.shapeCurve ({ { 2, 4, 4, -0.5f } })); L.endCurve(); v.poll (true); r.step (4); CHECK (P.playing && eq (r.e.gainOut[0].load(), L.lane (0).curves[0].at (P.pos), 0.01) && r.e.gainOut[0].load() < 0.8f);
    // αλλάζει το όργανο όσο παίζει: δεν πέφτει
    { auto n = std::make_unique<Knobby>(); k = n.get(); r.e.swapPlugin (0, std::move (n), false); } r.step (4); CHECK (eq (k->cut->getValue(), L.lane (0).curves[2].at (P.pos), 0.01)); r.e.swapPlugin (0, nullptr, false); r.step (4); v.poll (true);
    // μαζί με τις νότες, σώσιμο
    const float at9 = C[0].at (9); CHECK (L.copy (0, 8, 12, 16) && eq (L.lane (0).curves[0].at (17), at9, 0.01) && L.length() == 20);
    juce::XmlElement root ("F"); linearToXml (L, root); LinearTake u; linearFromXml (u, root, [] (int i) { return i; }); CHECK (u.lane (0).curves.size() == 3);
    bool ok = true; for (size_t j = 0; j < 3; ++j) for (double t = 0; t < 20; t += 0.1) ok = ok && std::abs (u.lane (0).curves[j].at (t) - L.lane (0).curves[j].at (t)) < 1e-4f; CHECK (ok && u.lane (0).curves[1].stepped && u.lane (0).curves[2].id == "cut" && u.lane (0).curves[2].edited());
    std::printf ("  <Linear> %d bytes\n", root.toString().length());
    // παλιό κομμάτι χωρίς καμπύλη: φτιάχνεται μόνο αν την πιάσεις
    LinearTake w; w.restore (piece()); CHECK (w.lane (0).curves.empty() && w.beginCurve (0, 0, 0.7f) && ! w.canUndo() && w.shapeCurve ({ { 8, 4, 4, 0.2f } }) && eq (w.lane (0).curves[0].at (8), 0.9, 1e-3) && eq (w.lane (0).curves[0].at (20), 0.7, 1e-4)); w.endCurve(); CHECK (w.undo() && w.lane (0).curves.empty());
}

static void t_sound()
{
    std::printf ("Audio In: γράφεται, ξαναπαίζει στο δείγμα, κόβεται χωρίς κλικ, το ένα μέσα στο άλλο, αρχείο\n");
    Rig r; r.add (0, 0, 127); r.e.recorder.setFolder (dir()); LinearView v (r.e); auto& L = r.e.linear; auto& P = r.e.piece;
    const int A = LinearTake::audio; r.e.audioInOn = 1; r.e.audioInLevel = 1.0f;
    juce::AudioBuffer<float> in (2, 128), out (2, 128); juce::int64 n = 0; double f = 220; float amp = 0.0f; std::vector<float> got;
    auto run = [&] (int blocks, bool sound)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 128; ++i, ++n) { amp += (sound ? 0.5f : 0.0f) > amp ? 0.0005f : amp > 0.0005f && ! sound ? -0.0005f : amp < 0.0004f ? -amp : 0.0f; for (int c = 0; c < 2; ++c) in.setSample (c, i, amp * (float) std::sin (2 * 3.14159265358979 * f * (double) n / 48000.0)); }
            out.clear(); const float* ip[2] { in.getReadPointer (0), in.getReadPointer (1) }; float* op[2] { out.getWritePointer (0), out.getWritePointer (1) };
            r.e.audioDeviceIOCallbackWithContext (ip, 2, op, 2, 128, {}); for (int i = 0; i < 128; ++i) got.push_back (out.getSample (0, i));
            if (b % 8 == 7) v.poll (true);
        }
    };
    auto jump = [&] { float m = 0; for (size_t i = 1; i < got.size(); ++i) m = std::max (m, std::abs (got[i] - got[i - 1])); return m; };
    r.e.limiterOn = 0; run (40, false);
    r.e.recorder.pressButton(); for (int i = 0; i < 400 && r.e.recorder.getState() != RecorderEngine::State::Recording; ++i) juce::Thread::sleep (5);
    run (16, false); CHECK (L.isOn()); run (375, false); run (1125, true); CHECK (! r.e.linearCapture.livePeaks().empty() && r.e.linearCapture.livePeaks().back() > 150);   // 1 δλ σιωπή, 3 δλ ήχος, 4 δλ σιωπή, 2 δλ άλλος τόνος
    run (1500, false); f = 330; run (750, true); run (188, false);
    r.e.recorder.pressButton(); for (int i = 0; i < 400 && r.e.recorder.getState() == RecorderEngine::State::Recording; ++i) juce::Thread::sleep (5); run (16, false); CHECK (! L.isOn());
    const auto& C = L.lane (A).clips; const double bps = r.e.tempo.load() / 60.0;
    for (auto& k : C) std::printf ("  [%.2f %.2f]", k.s, k.e); std::printf (" len %.2f sound %d started\n", L.length(), L.getSound() != nullptr);
    CHECK (C.size() == 2); if (C.size() != 2) return;
    std::printf ("  clips %.3f-%.3f, %.3f-%.3f beats\n", C[0].s, C[0].e, C[1].s, C[1].e);
    CHECK (std::abs ((C[0].e - C[0].s) / bps - 3.35) < 0.05 && std::abs ((C[1].s - C[0].s) / bps - 7.0) < 0.03 && L.parts (A).size() == 2);
    // παίζει ακριβώς το ίδιο
    f = 220; r.e.pieceSeek = 0.0; run (1, false); got.clear(); r.e.pressPlayStop(); run (3600, false); CHECK (r.e.piecePlaying.load() != 0);
    { auto s = L.getSound(); double e = 0; juce::int64 from = (juce::int64) ((C[0].s / bps + 1.0) * 48000); float top = 0;
      for (juce::int64 off = -256; off <= 256; ++off) { double d = 0; for (int i = 0; i < 2000; ++i) d += std::abs (got[(size_t) (from + off + i)] - r.e.masterPos.load() * r.e.masterPos.load() * s->at (from + i, 0)); if (off == -256 || d < e) e = d; } for (float x : got) top = std::max (top, std::abs (x)); CHECK (e / 2000 < 1e-3 && top > 0.3f); }
    CHECK (jump() < 0.023f); r.e.pressPlayStop(); run (20, false); got.clear(); run (4, false); CHECK (std::abs (got.back()) < 1e-6f);
    // μια κοψιά δεν ακούγεται, ένα σβήσιμο στη μέση δεν κάνει κλικ
    const double m = C[0].s + 2.0; CHECK (L.split (A, m) && L.parts (A).size() == 3); r.e.pieceSeek = m - 0.5; run (1, false); v.poll (true); got.clear(); r.e.pressPlayStop(); run (300, false); CHECK (jump() < 0.017f); r.e.pressPlayStop(); run (20, false);
    CHECK (L.erase (A, m, m + 0.7) && L.lane (A).clips.size() == 3); r.e.pieceSeek = m - 0.5; run (1, false); v.poll (true); got.clear(); r.e.pressPlayStop(); run (500, false); CHECK (jump() < 0.03f); r.e.pressPlayStop(); run (20, false); L.undo(); L.undo(); CHECK (L.lane (A).clips.size() == 2 && ! L.canUndo());
    // σέρνω το δεύτερο πάνω στο τέλος του πρώτου: πέρασμα, όχι διακοπή
    { const double by = C[0].e - 2.0 - C[1].s; CHECK (L.beginMove (A, C[1].s, C[1].e) && L.moveTo (by)); L.endMove(); }
    CHECK (L.lane (A).clips.size() == 2 && eq (L.lane (A).clips[1].in, 2.0, 0.01) && eq (L.lane (A).clips[0].e, L.lane (A).clips[1].s, 1e-9));
    { const double s = L.lane (A).clips[1].s; r.e.pieceSeek = s - 0.5; run (1, false); v.poll (true); got.clear(); r.e.pressPlayStop(); run ((int) (2.4 / bps * 375), false); CHECK (jump() < 0.03f); float lo = 9; for (size_t a = 2000; a + 2400 < got.size(); a += 800) { float t = 0; for (size_t i = a; i < a + 2400; ++i) t = std::max (t, std::abs (got[i])); lo = std::min (lo, t); } CHECK (lo > 0.25f); r.e.pressPlayStop(); run (20, false); }
    L.undo();
    // το αντίστροφο: το πρώτο πάνω στην αρχή του δεύτερου
    { const double by = C[1].s + 1.0 - C[0].e; CHECK (L.beginMove (A, C[0].s, C[0].e) && L.moveTo (by)); L.endMove(); CHECK (L.lane (A).clips.size() == 2 && eq (L.lane (A).clips[1].in, 1.0, 0.01)); L.undo(); }
    // μαζί με όλα τα blocks, και αρχείο
    CHECK (L.copy (LinearTake::all, 0, 8, 24)); L.undo();
    juce::XmlElement root ("F"); linearToXml (L, root); LinearTake u; linearFromXml (u, root, [] (int i) { return i; }); CHECK (u.lane (A).clips.size() == 2 && eq (u.lane (A).clips[1].s, C[1].s, 1e-6) && u.getSoundName() == L.getSoundName() && u.getSound() == nullptr);
    const auto file = dir().getChildFile (juce::String (L.getSoundName())); CHECK (L.getSound()->write (file)); auto back = LinearSound::read (file);
    CHECK (back != nullptr && back->length == L.getSound()->length && u.setSound (back, back->name)); bool same = back != nullptr; if (same) for (juce::int64 i = 0; i < back->length; i += 37) same = same && std::abs (back->at (i, 1) - L.getSound()->at (i, 1)) < 1e-6f; CHECK (same);
    std::printf ("  αρχείο %d KB για %.1f δλ\n", (int) (file.getSize() / 1024), (double) back->length / back->rate); juce::ignoreUnused (P);
}

static void t_cycle()
{
    std::printf ("Κύκλος: γυρίζει στο ακριβές δείγμα, οι νότες κλείνουν, άλμα έξω, διόρθωση όσο γυρίζει\n");
    LinearPlayer P; auto d = std::make_shared<LinearTake::Data>(); d->length = 32; d->tempo = { { 0, 120 } };
    for (int i = 0; i < 32; ++i) { d->lanes[0].midi.push_back ({ (double) i, 0x90, (uint8_t) (40 + i), 100 }); d->lanes[0].midi.push_back ({ i + 1.5, 0x80, (uint8_t) (40 + i), 0 }); }
    std::stable_sort (d->lanes[0].midi.begin(), d->lanes[0].midi.end(), [] (auto& a, auto& b) { return a.t < b.t; });
    P.score = d; P.setCycle (8, 12); P.start(); CHECK (P.pos == 8.0);
    std::vector<std::pair<long, int>> ons; long n = 0; std::bitset<128> down; bool ok = true;
    auto run = [&] (long samples) { for (const long e = n + samples; n < e; n += 500) { P.begin (500, 48000); P.render (0, [&] (int at, uint8_t a, uint8_t k, uint8_t v) { if ((a & 0xf0) == 0x90 && v > 0) { ok = ok && ! down[k]; down.set (k); ons.push_back ({ n + at, k }); } else if ((a & 0xf0) == 0x80 || (a & 0xf0) == 0x90) down.reset (k); }); } };
    run (24000 * 12);
    std::vector<long> t48, t51; for (auto& x : ons) { if (x.second == 48) t48.push_back (x.first); if (x.second == 51) t51.push_back (x.first); if (x.second == 47) ok = ok && x.first % 96000 < 2; else ok = ok && x.second >= 48 && x.second <= 51; }
    CHECK (ok && t48.size() == 3 && std::abs (t48[1] - 96000) <= 1 && std::abs (t48[2] - 192000) <= 2 && t51.size() == 3 && std::abs (t51[2] - 264000) <= 2);
    CHECK (down.count() <= 2); P.replaced (1); run (24000); CHECK (P.playing && ok);
    P.seek (20); run (24000 * 3); CHECK (P.pos > 22.9 && P.pos < 23.1); P.setCycle (8, 12); CHECK (P.pos == 8.0); P.setCycle (-1, -1); run (24000 * 6); CHECK (P.pos > 13.9);
    P.setCycle (28, 40); P.seek (30); run (24000 * 4); CHECK (P.playing && std::abs (P.pos - 30) < 0.02);       // ως το τέλος του κομματιού
    P.stop(); run (500); CHECK (down.none());
}

// ---- export: το Rec Audio δεν αφήνει αρχείο, το export γράφει το κομμάτι όπως είναι τώρα
struct Beep : public Fake   // τόνος όσο κρατιέται νότα, με ουρά 0.3 δλ
{
    std::bitset<128> on; float env = 0, ph = 0; bool drone = false;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        for (const auto x : m) { const auto e = x.getMessage(); if (e.isNoteOn()) on.set ((size_t) e.getNoteNumber()); else if (e.isNoteOff()) on.reset ((size_t) e.getNoteNumber()); else if (e.isAllNotesOff()) on.reset(); }
        for (int i = 0; i < b.getNumSamples(); ++i) { env = on.any() || drone ? 0.5f : env * 0.99952f; ph += 0.05f; for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, env * std::sin (ph)); }
        m.clear();
    }
};
static void t_export()
{
    std::printf ("Export: μόνο όταν το ζητάς, από την αρχή ως να σβήσει, χωρίς ό,τι παίζεις\n");
    using X = RecorderEngine::ExportState; using S = Engine::ExportStart;
    Rig r; r.add (0, 0, 127); auto bp = std::make_unique<Beep>(); auto* P = bp.get(); r.e.swapPlugin (0, std::move (bp), false); r.e.limiterOn = 0;
    const auto d = dir().getChildFile ("export"); d.deleteRecursively(); r.e.recorder.setFolder (d);
    auto files = [&] { return d.findChildFiles (juce::File::findFiles, false).size(); };
    LinearView v (r.e);
    CHECK (r.e.startExport() == S::NoPiece);
    recTo (r, true); r.on (60); for (int i = 0; i < 60; ++i) { r.step (5); juce::Thread::sleep (2); } r.off (60); CHECK (r.e.startExport() == S::Recording); recTo (r, false); v.poll (true);
    CHECK (r.e.recorder.getState() == RecorderEngine::State::Stopped && r.e.recorder.getElapsedSeconds() > 1.0 && files() == 0);
    LinearTake::Data k; k.length = 8; k.tempo.push_back ({ 0, 120 }); k.runs.push_back ({ 0, true });
    for (double t : { 0.0, 4.0 }) { k.lanes[0].midi.push_back ({ t, 0x90, 60, 100 }); k.lanes[0].midi.push_back ({ t + 1, 0x80, 60, 0 }); k.lanes[0].notes.push_back ({ t, t + 1, 60, false }); }
    auto& L = r.e.linear; L.restore (k); v.poll (true); r.step (1);
    auto pump = [&] (int n) { for (int i = 0; i < n && r.e.recorder.getExport() == X::Running; ++i) { r.step (1); if (i % 8 == 0) juce::Thread::sleep (1); } };
    auto finish = [&] { for (int i = 0; i < 6000 && r.e.recorder.getExport() == X::Running; ++i) { r.step (1); juce::Thread::sleep (1); } };
    juce::AudioBuffer<float> w; double rate = 0;
    auto load = [&] { juce::WavAudioFormat f; std::unique_ptr<juce::AudioFormatReader> rd (f.createReaderFor (r.e.recorder.getExportFile().createInputStream().release(), true)); if (rd == nullptr) { w.setSize (2, 0); return; } rate = rd->sampleRate; CHECK (rd->bitsPerSample == 24 && rd->numChannels == 2); w.setSize (2, (int) rd->lengthInSamples); rd->read (&w, 0, w.getNumSamples(), 0, true, true); };
    auto pk = [&] (double a, double b) { return w.getMagnitude (0, (int) (a * rate), (int) ((b - a) * rate)); };
    // διορθωμένο: η νότα στο 4 σβήνει, μπαίνει αντίγραφο στο 6. Κύκλος, κρατημένη νότα και ό,τι παίζεις δεν μπαίνουν
    CHECK (L.erase (0, 4, 6) && L.copy (0, 0, 2, 6)); v.poll (true); const float vol = r.e.volPos[0].load();
    r.e.setPieceCycle (0, 2); r.on (70); r.step (20);
    CHECK (r.e.startExport() == S::Ok && r.e.exporting() && files() == 1); pump (700); CHECK (r.e.piecePlaying.load() != 0); r.on (72); pump (20); r.off (72); r.off (70); r.e.pieceSeek = 7.0; r.e.pressTile (0, 0); finish();
    CHECK (r.e.recorder.getExport() == X::Done && ! r.e.exporting() && files() == 1 && r.e.cycleOn() && r.e.piece.cycling() && r.e.volPos[0].load() == vol);
    load(); const double len = w.getNumSamples() / juce::jmax (1.0, rate); std::printf ("  %.2f δλ\n", len);
    CHECK (len > 4.4 && len < 5.5 && pk (0.0, 0.02) > 0.1f && pk (0.1, 0.45) > 0.2f); if (len < 4.4) return;
    CHECK (pk (1.2, 2.9) < 0.002f && pk (3.05, 3.45) > 0.2f && pk (len - 0.4, len) < 1e-3f);
    // Play/Stop, Panic, Rec: ακυρώνεται, δεν μένει τίποτα μισό
    for (int c = 0; c < 4; ++c)
    {
        CHECK (r.e.startExport() == S::Ok); pump (c == 3 ? 5 : 300); CHECK (r.e.exporting());
        if (c == 0) r.e.pressPlayStop(); else if (c == 1) r.e.panic(); else if (c == 2) recTo (r, true); else r.e.cancelExport();
        finish(); CHECK (r.e.recorder.getExport() == X::Idle && ! r.e.exporting() && files() == 1 && ! r.e.piece.playing); if (c == 2) { recTo (r, false); L.restore (k); v.poll (true); r.step (1); }
    }
    // κάτι που ηχεί μόνο του: 10 δλ μετά το τέλος, χαμηλώνοντας
    P->drone = true; CHECK (r.e.startExport() == S::Ok); finish(); CHECK (r.e.recorder.getExport() == X::Done && files() == 2); load();
    const double l2 = w.getNumSamples() / juce::jmax (1.0, rate); CHECK (std::abs (l2 - 14.0) < 0.1); if (l2 > 13.5) { CHECK (pk (12.5, 12.9) > 0.2f && pk (l2 - 0.02, l2) < 0.03f); }
    P->drone = false;
    // MP3: ίδιο κομμάτι
    CHECK (r.e.startExport (RecorderEngine::Format::Mp3) == S::Ok); finish(); CHECK (r.e.recorder.getExport() == X::Done && files() == 3);
    { const auto f = r.e.recorder.getExportFile(); CHECK (f.hasFileExtension ("mp3") && f.getSize() > 150000 && f.getSize() < 230000); }
    d.deleteRecursively();
}

// ---- χρόνος που φεύγει ή μπαίνει, σημάδια, ξαναγράψιμο
static LinearTake::Data piece16()
{
    LinearTake::Data d; d.length = 64; d.tempo = { { 0, 120 }, { 32, 90 } }; d.runs = { { 0, true } }; d.bar = 0;
    for (int b = 0; b < 2; ++b) for (int i = 0; i < 16; ++i) { auto& l = d.lanes[(size_t) b]; const double t = i * 4.0; const int n = 40 + i; l.notes.push_back ({ t, t + 1, n, false }); l.midi.push_back ({ t, 0x90, (uint8_t) n, 99 }); l.midi.push_back ({ t + 1, 0x80, (uint8_t) n, 0 }); }
    LinearTake::Seg s; s.s = 0; s.e = 64; s.a = 0; s.L = 4; s.open = false; s.notes = { { 0, 1, 50 } }; d.lanes[2].segs = { s };
    d.lanes[2].midi = { { 2, 0xb0, 64, 127 }, { 3, 0x90, 70, 90 }, { 30, 0x80, 70, 0 }, { 50, 0xb0, 64, 0 } };
    LinearCurve c; c.name = "Volume"; auto line = std::make_shared<LinearCurve::Line> (LinearCurve::count (64)); for (size_t i = 0; i < line->size(); ++i) (*line)[i] = (float) i / (64.0f * 24.0f); c.now = c.played = line; d.lanes[0].curves = { c };
    d.lanes[LinearTake::audio].clips = { { 4, 20, 4, 0 }, { 40, 60, 40, 0 } };
    return d;
}
static void t_time()
{
    std::printf ("Χρόνος: τα μέτρα φεύγουν ή ανοίγουν σε όλο το κομμάτι, μαζί tempo, ήχος, καμπύλες, σημάδια. Αναίρεση\n");
    LinearTake t; t.restore (piece16()); const auto was = t.snapshot();
    auto at = [&] (int b, int n) { for (const auto& x : t.lane (b).notes) if (x.note == n) return x.t; return -1.0; };
    auto same = [&] { const auto d = t.snapshot(); bool ok = d.length == was.length && d.tempo.size() == 2 && d.tempo[1].t == 32 && d.bar == 0; for (size_t i = 0; i < d.lanes.size(); ++i) ok = ok && d.lanes[i].midi.size() == was.lanes[i].midi.size() && d.lanes[i].notes.size() == was.lanes[i].notes.size() && d.lanes[i].segs.size() == was.lanes[i].segs.size() && d.lanes[i].clips.size() == was.lanes[i].clips.size() && d.lanes[i].cuts.empty(); return ok; };
    CHECK (t.toggleMarker (48) == 1 && t.toggleMarker (8) == 1 && t.toggleMarker (16) == 1 && t.markers() == (std::vector<double> { 8, 16, 48 }));
    CHECK (t.toggleMarker (16) == -1 && t.markers().size() == 2 && t.undo() && t.markers().size() == 3 && t.redo() && t.undo());
    t.takeMoves(); t.takeDirty();
    // φεύγει το [16, 32): το tempo 90 έρχεται στο 16
    CHECK (t.removeTime (16, 32) && t.length() == 48 && at (0, 43) == 12 && at (0, 44) < 0 && at (0, 48) == 16 && at (1, 55) == 44);
    CHECK (t.tempoMap().size() == 2 && t.tempoMap()[1].t == 16 && t.tempoMap()[1].bpm == 90 && t.markers() == (std::vector<double> { 8, 32 }));
    { const auto& l = t.lane (2); CHECK (l.segs.size() == 2 && l.segs[0].e == 16 && l.segs[1].s == 16 && l.segs[1].e == 48); double off = -1, up = -1; for (auto& m : l.midi) { if ((m.b0 & 0xf0) == 0x80) off = m.t; if (m.b0 == 0xb0 && m.b2 == 0) up = m.t; } CHECK (off == 16 && up == 34); }
    { const auto& c = t.lane (LinearTake::audio).clips; CHECK (c.size() == 2 && c[0].s == 4 && c[0].e == 16 && c[1].s == 24 && c[1].e == 44 && c[1].from == 40); }
    { const auto& c = t.lane (0).curves[0]; CHECK (c.now->size() == LinearCurve::count (48) && std::abs (c.at (15) - 15 / 64.f) < 0.01f && std::abs (c.at (16.02) - 0.25f) < 0.01f && std::abs (c.at (20) - 36 / 64.f) < 0.01f); }
    { const auto m = t.takeMoves(); CHECK (m.size() == 1 && m[0].at == 16 && m[0].len == -16 && t.takeDirty() == 0x1fffu); }
    CHECK (t.undo() && same() && t.markers().size() == 3); { const auto m = t.takeMoves(); CHECK (m.size() == 1 && m[0].len == 16); }
    CHECK (t.redo() && t.length() == 48 && t.undo() && same()); t.takeMoves();
    // ανοίγει κενό 8 στο 16: η κρατημένη νότα κόβεται, ξαναπιάνει μετά, και κανένα πετάλι δεν μένει κάτω στο κενό
    CHECK (t.insertTime (16, 8) && t.length() == 72 && at (0, 43) == 12 && at (0, 44) == 24 && t.tempoMap()[1].t == 40 && t.markers() == (std::vector<double> { 8, 24, 56 }));
    { bool quiet = true; for (int b = 0; b < 3; ++b) for (auto& m : t.lane (b).midi) if (m.t >= 16.01 && m.t < 23.99) quiet = false; CHECK (quiet && ! t.hasContent (LinearTake::all, 16.1, 23.9)); }
    { std::vector<double> on; int pedal = -1; for (auto& m : t.lane (2).midi) { if ((m.b0 & 0xf0) == 0x90) on.push_back (m.t); if (m.b0 == 0xb0 && m.t < 23) pedal = m.b2; } CHECK (on == (std::vector<double> { 3, 24 }) && pedal == 0); }
    { const auto& c = t.lane (LinearTake::audio).clips; CHECK (c.size() == 3 && c[0].e == 16 && c[1].s == 24 && c[1].e == 28 && c[1].from == 16 && c[2].s == 48); }
    CHECK (t.undo() && same());
    // στην αρχή: τα μέτρα μετρούν από ό,τι έμεινε. Όλο το κομμάτι δεν φεύγει
    CHECK (! t.removeTime (0, 64) && ! t.insertTime (64, 4) && t.removeTime (0, 2) && std::abs (t.barOffset() - 2) < 1e-9 && at (0, 41) == 2 && t.undo() && t.barOffset() == 0);
    CHECK (t.insertTime (0, 4) && at (0, 40) == 4 && t.tempoMap()[0].t == 0 && t.undo() && same());
    // μαζί με το set
    juce::XmlElement root ("Set"); linearToXml (t, root); LinearTake u; linearFromXml (u, root, [] (int b) { return b; }); CHECK (u.markers() == t.markers() && u.length() == 64);
    // η θέση του Play πηγαίνει μαζί
    LinearPlayer P; P.score = std::make_shared<LinearTake::Data> (t.snapshot()); P.pos = 40; P.start(); P.replaced (7, { { 16, -16 } }); CHECK (P.pos == 24); P.replaced (7, { { 16, 16 } }); CHECK (P.pos == 40); P.pos = 20; P.replaced (7, { { 16, -16 } }); CHECK (P.pos == 16);
}
struct Ear : public Fake   // τι άκουσε το όργανο, και πότε
{
    Engine* e = nullptr; struct H { double t; int n; bool on; }; std::vector<H> got;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { b.clear(); for (const auto x : m) { const auto q = x.getMessage(); if (q.isNoteOnOrOff()) got.push_back ({ e->piece.from(), q.getNoteNumber(), q.isNoteOn() }); } m.clear(); }
    int ons (double a, double b, int lo, int hi) const { int k = 0; for (auto& h : got) if (h.on && h.t >= a && h.t < b && h.n >= lo && h.n < hi) ++k; return k; }
};
static void t_punch()
{
    std::printf ("Ξαναγράψιμο: ένα μέτρο πριν, το block σιωπά στο κόκκινο, μένει ό,τι έπαιξες\n");
    Rig r; for (int b = 0; b < 2; ++b) r.add (b, b == 0 ? 0 : 100, b == 0 ? 99 : 127);
    Ear* ear[2]; for (int b = 0; b < 2; ++b) { auto q = std::make_unique<Ear>(); q->e = &r.e; ear[b] = q.get(); r.e.swapPlugin (b, std::move (q), false); }
    LinearView v (r.e); auto& L = r.e.linear; L.restore (piece16()); v.poll (true); r.step (1);
    auto at = [&] (int b, int n) { for (const auto& x : L.lane (b).notes) if (x.note == n) return x.t; return -1.0; };
    auto to = [&] (double beat) { for (int i = 0; i < 20000 && r.e.piecePlaying.load() != 0 && r.e.piecePos.load() < beat; ++i) { r.step (1); if (i % 4 == 0) v.poll (true); } };
    auto reset = [&] { for (auto* q : ear) q->got.clear(); };
    CHECK (r.e.startPunch (0, 16, 24)); r.step (1); CHECK (r.e.piecePos.load() < 12.1 && r.e.piecePos.load() >= 12.0 && r.e.piecePlaying.load() != 0);
    to (15.95); r.on (80); to (17); r.off (80); to (20); r.on (81); to (24.2); r.off (81); to (25); CHECK (! r.e.punch.on() && r.e.piecePlaying.load() != 0);
    CHECK (ear[0]->ons (12, 15.8, 43, 44) == 1 && ear[0]->ons (15.8, 23.5, 40, 60) == 0 && ear[1]->ons (15.8, 23.5, 40, 60) == 2);
    CHECK (at (0, 44) < 0 && at (0, 45) < 0 && at (0, 43) == 12 && at (0, 46) == 24 && std::abs (at (0, 80) - 15.95) < 0.05 && std::abs (at (0, 81) - 20) < 0.05 && at (1, 44) == 16 && L.lane (0).notes.size() == 16);
    to (29); CHECK (ear[0]->ons (27.5, 29, 47, 48) == 1); r.e.pressPlayStop(); r.step (2); v.poll (true);
    // ξαναπαίζει αυτό που γράφτηκε
    reset(); r.e.pieceSeek = 14; r.e.pressPlayStop(); r.step (1); to (22); CHECK (ear[0]->ons (15.5, 17, 80, 81) == 1 && ear[0]->ons (19, 21, 81, 82) == 1 && ear[0]->ons (15, 22, 40, 60) == 0); r.e.pressPlayStop(); r.step (2);
    CHECK (L.undo() && ! L.canUndo() && at (0, 44) == 16 && at (0, 80) < 0); v.poll (true);
    // δεν έπαιξες τίποτα: μένει το παλιό
    CHECK (r.e.startPunch (0, 16, 24)); r.step (1); to (26); CHECK (! r.e.punch.on() && ! L.canUndo() && at (0, 44) == 16);
    // Stop στη μέση: γράφεται ως εκεί
    CHECK (r.e.startPunch (0, 16, 24)); r.step (1); to (17); r.on (82); to (18); r.off (82); to (19); r.e.pressPlayStop(); r.step (2); v.poll (true); CHECK (! r.e.punch.on() && at (0, 44) < 0 && at (0, 45) == 20 && at (0, 82) > 16.9); L.undo(); v.poll (true);
    // άλμα αλλού: τελειώνει. Άλλο κομμάτι: τελειώνει χωρίς να γράψει
    CHECK (r.e.startPunch (0, 16, 24)); r.step (1); to (17); r.e.pieceSeek = 40; r.step (2); v.poll (true); CHECK (! r.e.punch.on() && r.e.piece.punchBlock() < 0 && ! L.canUndo());
    CHECK (r.e.startPunch (0, 16, 24)); L.restore (piece16()); v.poll (true); CHECK (! r.e.punch.on() && r.e.piece.punchBlock() < 0); r.step (1);
    // κύκλος: κάθε γύρος με νότες ένα βήμα, η νότα λίγο πριν το γύρισμα είναι η πρώτη του επόμενου
    r.e.setPieceCycle (16, 24); CHECK (r.e.startPunch (0, 16, 24)); r.step (1); CHECK (r.e.piecePos.load() < 12.1);
    to (18); r.on (83); to (19); r.off (83); to (23.93); r.on (84); for (int i = 0; i < 40; ++i) { r.step (1); v.poll (true); } r.off (84); CHECK (r.e.punch.on() && r.e.piecePos.load() < 18 && at (0, 83) > 17.9 && at (0, 84) < 0);
    to (23.5); for (int i = 0; i < 120; ++i) { r.step (1); v.poll (true); } CHECK (at (0, 83) < 0 && std::abs (at (0, 84) - 15.95) < 0.06 && r.e.punch.on());
    to (23.5); for (int i = 0; i < 120; ++i) { r.step (1); v.poll (true); } CHECK (at (0, 84) > 0);   // άδειος γύρος: μένει το τελευταίο
    r.e.stopPunch(); r.e.pressPlayStop(); r.step (2); v.poll (true); CHECK (! r.e.punch.on() && r.e.piecePlaying.load() == 0 && L.undo() && at (0, 83) > 17.9 && L.undo() && at (0, 44) == 16); v.poll (true); r.e.setPieceCycle (-1, -1);
    // από την αρχή: ένα μέτρο μετρά πριν από το 0
    CHECK (r.e.startPunch (0, 0, 4)); r.step (1); CHECK (r.e.piecePos.load() < -3.9); to (1); r.on (85); to (2); r.off (85); to (6); CHECK (! r.e.punch.on() && at (0, 40) < 0 && std::abs (at (0, 85) - 1) < 0.05); r.e.pressPlayStop(); r.step (2);
}

// ---- Capture: το Flow ακούει πάντα, το LEVEL φέρνει στο Linear ό,τι παίχτηκε χωρίς Rec Audio
static void t_capture()
{
    std::printf ("Capture: ακούει χωρίς Rec Audio, τα τελευταία 5, οι διορθώσεις μένουν, το Rec δεν σβήνει\n");
    using C = Engine::Capture;
    Rig r; r.add (0, 0, 127); auto& e = r.e; auto& L = e.linear; LinearView v (e); int ok = 0, no = 0; e.onCaptured = [&] (bool x) { ++(x ? ok : no); };
    auto run = [&] (double sec) { const auto to = e.beatPosOut.load() + sec * 2.0; for (int i = 0; e.beatPosOut.load() < to; ++i) { r.step (1); if (i % 5 == 0) v.poll (true); } v.poll (true); };
    auto play = [&] (int from, int n) { for (int i = 0; i < n; ++i) { r.on (from + i); run (0.25); r.off (from + i); run (0.25); } };
    auto has = [&] (int n) { for (const auto& x : L.lane (0).notes) if (x.note == n) return true; return false; };
    auto count = [&] { return (int) L.lane (0).notes.size(); };
    run (1); CHECK (! e.heard.isOn() && ! e.captureReady() && e.capture() == C::Nothing && L.length() == 0);
    // παίζεις και το φέρνεις: η πρώτη νότα είναι η αρχή
    run (1.3); play (60, 4); CHECK (e.heard.isOn() && e.captureReady() && L.length() == 0);
    CHECK (e.capture() == C::Opening); run (0.1); CHECK (ok == 1 && count() == 4 && std::abs (L.lane (0).notes[0].t) < 0.03 && std::abs (L.lane (0).notes[1].t - 1) < 0.08 && L.barOffset() == 0 && e.takes.size() == 1 && e.takes.current() == 0 && ! e.captureReady());
    CHECK (L.length() > 3.5 && L.length() < 5.0 && ! L.canUndo());
    // παίζει όπως κάθε κομμάτι, και όσο παίζει δεν ακούει
    e.pieceView = 1; e.pressPlayStop(); run (0.5); CHECK (e.piecePlaying.load() != 0); r.on (90); run (0.1); r.off (90); CHECK (! e.heard.isOn()); e.pressPlayStop(); run (0.1);
    // διόρθωση, μετά καινούριο, και πίσω: η διόρθωση μένει
    CHECK (L.erase (0, 0.9, 1.9)); run (0.05); const int left = count(); CHECK (left == 3);
    play (70, 5); CHECK (e.capture() == C::Opening); run (0.1); CHECK (ok == 2 && has (70) && count() == 5 && e.takes.size() == 2 && e.takes.current() == 0);
    CHECK (e.openTake (1)); run (0.05); CHECK (count() == left && has (60) && e.takes.current() == 1 && L.erase (0, 0, 0.9)); CHECK (e.openTake (0) && has (70)); run (0.05); CHECK (e.openTake (1) && count() == left - 1); run (0.05);
    // ένα λεπτό ησυχίας το κλείνει μόνο του· μια νότα κατά λάθος δεν κρατιέται
    play (80, 3); run (58); CHECK (e.heard.isOn()); run (4); CHECK (! e.heard.isOn() && e.takes.size() == 3 && e.takes.fresh() && e.captureReady() && e.takes.current() == 2 && count() == left - 1);
    { const auto d = e.takes.at (0); CHECK (d->length < 10 && LinearTakes::notes (*d) == 3); }
    r.on (99); run (0.1); r.off (99); run (61); CHECK (e.takes.size() == 3); CHECK (e.capture() == C::Opened); run (0.05); CHECK (has (80) && e.takes.current() == 0);
    // Rec Audio: το παλιό μένει στα προηγούμενα, ό,τι έπαιζες πριν από το Rec επίσης
    play (40, 3); recTo (r, true); run (0.1); CHECK (! e.heard.isOn() && e.capture() == C::Busy && ! e.openTake (1)); play (50, 2); CHECK (! e.heard.isOn()); recTo (r, false); run (0.1);
    CHECK (has (50) && ! has (40) && e.takes.size() == 5 && e.takes.current() == 0 && LinearTakes::notes (*e.takes.at (1)) == 3);
    // έως πέντε: φεύγει το πιο παλιό, όχι αυτό που φαίνεται
    CHECK (e.openTake (4)); run (0.05); const int old = count(); play (30, 3); CHECK (e.capture() == C::Opening); run (0.1); CHECK (e.takes.size() == 5 && has (30)); CHECK (e.openTake (4) && count() == old); run (0.05);
    // λούπα που παίζει: τα μέτρα είναι τα δικά της, και μετά το LEVEL δεν ξαναρχίζει μόνη της
    { LoopSlot x; x.nLayers = 1; x.beats = 4; x.lbeats[0] = 4; for (int i = 0; i < 4; ++i) { x.layers[0].push_back ({ (double) i, true, 45, 100 }); x.layers[0].push_back ({ i + 0.5, false, 45, 0 }); } e.setSlot (0, 1, std::move (x)); }
    e.pressTile (0, 1); run (8); CHECK (e.heard.isOn() && e.captureReady()); CHECK (e.capture() == C::Opening); run (0.1); CHECK (L.lane (0).segs.size() == 1 && ! L.lane (0).midi.empty()); run (2); CHECK (! e.heard.isOn() && ! e.captureReady());
    r.on (62); run (0.2); r.off (62); CHECK (e.heard.isOn()); e.pressTile (0, 1); run (3); e.liveSilent[0] = 0;   // αλλιώς το block με λούπα δεν ακούγεται ζωντανά
    // άλλο set: τα κομμάτια μένουν στο δικό τους
    const int had = e.takes.size(); e.leaveSet ("Ένα"); L.clear(); run (0.1); CHECK (e.takes.size() == 0 && ! e.heard.isOn()); e.takes.enter ("Άλλο"); CHECK (e.takes.size() == 0); play (60, 3); e.capture(); run (0.1); CHECK (e.takes.size() == 1);
    e.leaveSet ("Άλλο"); L.clear(); e.takes.enter ("Ένα"); run (0.1); CHECK (e.takes.size() == had && e.takes.current() == -1); { const auto d = e.takes.at (1); L.restore (*d); } run (0.05); CHECK (e.takes.size() == had && e.takes.current() == 1);
    // με μετρονόμο, τα μέτρα είναι τα δικά του
    e.metroOn = 1; run (0.37); play (60, 3); e.capture(); run (0.1); { const double want = std::fmod (L.clockAtStart() + L.barOffset(), 4.0); CHECK (L.barOffset() >= 0 && L.barOffset() < 4 && (want < 0.03 || want > 3.97)); } e.metroOn = 0;
    // ήχος στην είσοδο χωρίς νότες
    float I[256]; const float* ip[2] { I, I }; e.audioInOn = 1; e.audioInLevel = 1.0f; double ph = 0;
    auto sing = [&] (double sec, float g) { for (int i = 0; i < (int) (sec * 48000 / 256); ++i) { for (auto& x : I) { x = g * (float) std::sin (ph); ph += 0.05; } e.audioDeviceIOCallbackWithContext (ip, 2, r.outp, 2, 256, {}); if (i % 5 == 0) v.poll (true); } v.poll (true); };
    sing (1, 0.002f); CHECK (! e.heard.isOn()); sing (4, 0.5f); CHECK (e.heard.isOn() && e.captureReady()); CHECK (e.capture() == C::Opening); sing (0.1, 0); CHECK (L.lane (LinearTake::audio).clips.size() == 1 && L.getSound() != nullptr && L.lane (LinearTake::audio).clips[0].e > 6.5);
    { const auto s = L.getSound(); CHECK (e.openTake (1)); sing (0.05, 0); CHECK (L.getSound() != s && e.openTake (0) && L.getSound() == s); }
    // 12 λεπτά: κλείνει και συνεχίζει σε επόμενο
    e.audioInOn = 0; run (0.1); play (60, 3); CHECK (e.heard.isOn()); e.hearLong = RecorderEngine::kMaxTakeSeconds - 0.5; const int id = e.hearEnded.load(); r.on (64); run (1); r.off (64); run (0.2); CHECK (e.hearEnded.load() == id + 1 && e.heard.isOn() && e.takes.fresh());
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_free_and_loop(); t_mute_switch(); t_shift_and_order(); t_save_and_midi(); t_play(); t_edit(); t_edit_play(); t_curves(); t_sound(); t_cycle(); t_time(); t_punch(); t_capture(); t_export();
    dir().deleteRecursively();
    std::printf ("%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    std::fflush (stdout); _exit (fails ? 1 : 0);
}
