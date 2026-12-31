// Headless tests για το Linear (LinearTake + Engine). Χρησιμοποιεί το Rig του engine_tests.cpp και το πραγματικό Rec Audio.
#define main engine_tests_main
#include "engine_tests.cpp"
#undef main
#include "../Source/LinearXml.h"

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
    r.e.blocks[0].autoPaused = false; r.e.pressMain (0); r.step (2); r.on (52); r.step (20); r.off (52); r.step (2); poll (r);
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
    r.e.pieceView = 0; r.e.tempo = 120.0; r.e.pressMain (1); r.step (2); r.on (70); r.step (20); r.off (70); const double q = now (r); to (r, q + 3); r.e.pressMain (1); to (r, q + 6); tp[1]->got.clear(); to (r, q + 12);
    CHECK (tp[1]->got.size() >= 2 && r.e.loopsStopped.load() == 0 && r.e.loopStoppedOut[0].load() != 0);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_free_and_loop(); t_mute_switch(); t_shift_and_order(); t_save_and_midi(); t_play();
    dir().deleteRecursively();
    std::printf ("%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    std::fflush (stdout); _exit (fails ? 1 : 0);
}
