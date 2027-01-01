// Headless λογικά tests του Engine (Linux, χωρίς ήχο / plugins). Δεν μπαίνουν στο build της εφαρμογής.
#include <juce_audio_utils/juce_audio_utils.h>
#include <sstream>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <vector>
#include <atomic>
#include <array>
#include <functional>
#include <string>
#include <algorithm>
#include <bitset>
#include <cmath>
#define private public
#include "../Source/Engine.h"
#include "../Source/SlotXml.h"
#undef private
#include <cstdio>
#include <mutex>
#include <set>

using namespace flow;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// ψεύτικο instrument: καταγράφει τα MIDI που δέχεται
struct Fake : public juce::AudioPluginInstance
{
    struct Ev { int note; bool on; };
    std::vector<Ev> ev;
    std::vector<int> ccs;
    Fake() : juce::AudioPluginInstance (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}
    void fillInPluginDescription (juce::PluginDescription& d) const override { d.name = "Fake"; }
    const juce::String getName() const override { return "Fake"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        b.clear();
        for (auto md : m) { auto x = md.getMessage();
            if (x.isNoteOn()) ev.push_back ({ x.getNoteNumber(), true });
            else if (x.isNoteOff()) ev.push_back ({ x.getNoteNumber(), false });
            else if (x.isController()) ccs.push_back (x.getControllerNumber()); }
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
    int ons (int n) const { int c = 0; for (auto& e : ev) if (e.note == n && e.on) ++c; return c; }
    int offs (int n) const { int c = 0; for (auto& e : ev) if (e.note == n && ! e.on) ++c; return c; }
};


struct FakeDev : public juce::AudioIODevice
{
    FakeDev() : juce::AudioIODevice ("fake", "fake") {}
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 256 }; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start (juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return false; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setRange (0, 2, true); return b; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

struct Rig
{
    Engine e;
    FakeDev dev;
    Fake* fk[numBlocks] {};
    float L[256], R[256];
    float* outp[2] { L, R };
    Rig()
    {
        e.audioDeviceAboutToStart (&dev);
        e.tempo = 120.0;
    }
    // block b: ψεύτικο plugin με ζώνη [lo,hi]
    void add (int b, int lo, int hi)
    {
        auto f = std::make_unique<Fake>();
        fk[b] = f.get();
        e.swapPlugin (b, std::move (f), false);
        e.lo[(size_t) b] = lo; e.hi[(size_t) b] = hi;
        e.zoneSeq[(size_t) b] = b + 1;
    }
    void run (const juce::MidiMessage& m)
    {
        e.incoming.addMessageToQueue (m);
        step();
    }
    void step (int n = 3)
    {
        for (int i = 0; i < n; ++i)
        {
            std::fill (L, L + 256, 0.0f); std::fill (R, R + 256, 0.0f);
            e.audioDeviceIOCallbackWithContext (nullptr, 0, outp, 2, 256, {});
        }
    }
    void on (int n)  { run (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100)); }
    void off (int n) { run (juce::MidiMessage::noteOff (1, n)); }
    void sus (bool d) { run (juce::MidiMessage::controllerEvent (1, 64, d ? 127 : 0)); }
    void cc (int c, int v) { run (juce::MidiMessage::controllerEvent (1, c, v)); }
};

static void t_sets_routing()
{
    std::printf("sets: δρομολόγηση νότας ανά set\n");
    Rig r;
    r.add (0, 36, 59); r.add (1, 60, 83);       // set 1
    r.add (6, 36, 59);                          // set 2 (ίδια ζώνη με το block 0)
    CHECK (r.e.activeSet.load() == 0);
    CHECK (r.e.blockForNote (40) == 0);
    CHECK (r.e.blockForNote (70) == 1);
    CHECK (r.e.blockForNote (100) == -1);
    r.on (40); r.off (40);
    CHECK (r.fk[0]->ons (40) == 1 && r.fk[6]->ons (40) == 0);
    r.sus (true); r.sus (false);
    CHECK (r.e.activeSet.load() == 1);
    CHECK (r.e.blockForNote (40) == 6);
    CHECK (r.e.blockForNote (70) == -1);        // το block 1 είναι στο set 1, όχι ενεργό
    r.on (40); r.off (40);
    CHECK (r.fk[6]->ons (40) == 1 && r.fk[0]->ons (40) == 1);
    r.sus (true); r.sus (false);
    CHECK (r.e.activeSet.load() == 0);
    CHECK (r.e.blockForNote (40) == 0);
}

static void t_sustain_toggle()
{
    std::printf("sustain: toggle στο πάτημα, καμία διέλευση στα plugins\n");
    Rig r;
    r.add (0, 36, 59); r.add (6, 36, 59);
    const int c0 = r.e.setChangeCount.load();
    r.sus (true);
    CHECK (r.e.activeSet.load() == 1);
    r.sus (true);                                // συνεχόμενο «πατημένο» δεν ξανα-αλλάζει
    CHECK (r.e.activeSet.load() == 1);
    r.sus (false);
    CHECK (r.e.activeSet.load() == 1);
    r.sus (true);
    CHECK (r.e.activeSet.load() == 0);
    r.sus (false);
    CHECK (r.e.setChangeCount.load() == c0 + 2);
    for (int f : { 0, 6 }) for (int c : r.fk[f]->ccs) { if (c == 64) { CHECK (false && "CC64 έφτασε σε plugin"); } }
    std::printf("  (CC που είδαν τα plugins:"); for (int c : r.fk[0]->ccs) std::printf(" %d", c); std::printf(")\n");
}

static void t_held_notes_no_stuck()
{
    std::printf("νότες που κρατιούνται στην αλλαγή set: note-off πηγαίνει στο σωστό block\n");
    Rig r;
    r.add (0, 36, 59); r.add (6, 36, 59);
    r.on (40);                                   // πάει στο block 0
    r.sus (true); r.sus (false);                 // set 2
    r.off (40);                                  // το off πρέπει να πάει στο block 0 (όχι 6)
    CHECK (r.fk[0]->ons (40) == 1);
    CHECK (r.fk[0]->offs (40) == 1);
    CHECK (r.fk[6]->offs (40) == 0 && r.fk[6]->ons (40) == 0);
    // ανάποδα
    r.on (41);                                   // set 2 → block 6
    r.sus (true); r.sus (false);                 // πίσω set 1
    r.off (41);
    CHECK (r.fk[6]->ons (41) == 1 && r.fk[6]->offs (41) == 1);
    CHECK (r.fk[0]->ons (41) == 0);
}

static void t_pedals()
{
    std::printf("πετάλια: πετάλι i → block activeSet*6+i\n");
    Rig r;
    for (int b : { 0, 1, 6, 7 }) r.add (b, 36 + b, 36 + b);
    r.e.volPos[0] = r.e.volPos[1] = r.e.volPos[6] = r.e.volPos[7] = 1.0f;
    r.cc (20, 0);                                // πετάλι 0, set 1
    CHECK (r.e.volPos[0].load() == 0.0f);
    CHECK (r.e.volPos[6].load() == 1.0f);
    r.cc (21, 64);
    CHECK (std::abs (r.e.volPos[1].load() - 64.0f / 127.0f) < 1e-4f);
    r.sus (true); r.sus (false);                 // set 2
    r.cc (20, 127);
    CHECK (r.e.volPos[6].load() == 1.0f && r.e.volPos[0].load() == 0.0f);
    r.cc (21, 0);
    CHECK (r.e.volPos[7].load() == 0.0f);
    CHECK (std::abs (r.e.volPos[1].load() - 64.0f / 127.0f) < 1e-4f);   // το 1 δεν άλλαξε
}

static void t_zone_priority()
{
    std::printf("επικαλυπτόμενες ζώνες: κερδίζει το νεότερο (zoneSeq) μέσα στο ίδιο set\n");
    Rig r;
    r.add (0, 36, 72); r.add (1, 48, 60);
    r.e.zoneSeq[0] = 1; r.e.zoneSeq[1] = 2;
    CHECK (r.e.blockForNote (50) == 1);
    CHECK (r.e.blockForNote (40) == 0);
    CHECK (r.e.blockForNote (70) == 0);
}


// τα ίδια helpers με Views.h (αντιγραφή 3 γραμμών· ο έλεγχος είναι ότι η αριθμητική κρατά 0..11 και αντιστρέφεται)
static int trOctaves (int t) { return t >= 0 ? t / 12 : -((-t + 11) / 12); }
static int trSemis (int t) { return t - 12 * trOctaves (t); }

static void t_transpose()
{
    std::printf("transpose: ημιτόνια στο Engine + αριθμητική οκτάβας/ημιτονίου\n");
    Rig r;
    r.add (0, 36, 59);
    r.e.transpose[0] = 1;
    r.on (40); r.off (40);
    CHECK (r.fk[0]->ons (41) == 1 && r.fk[0]->offs (41) == 1 && r.fk[0]->ons (40) == 0);
    r.e.transpose[0] = -14;                       // 2 οκτάβες κάτω και 2 ημιτόνια
    r.on (50); r.off (50);
    CHECK (r.fk[0]->ons (36) == 1);
    r.e.transpose[0] = 5;
    r.on (42);                                    // αλλαγή transpose ενώ κρατιέται: το off πρέπει να σβήσει την ίδια νότα
    r.e.transpose[0] = 0;
    r.off (42);
    CHECK (r.fk[0]->ons (47) == 1 && r.fk[0]->offs (47) == 1);
    for (int t = -59; t <= 59; ++t)
    {
        CHECK (trSemis (t) >= 0 && trSemis (t) <= 11);
        CHECK (trOctaves (t) * 12 + trSemis (t) == t);
    }
    // κύκλος +1 στα ημιτόνια, οκτάβα μένει
    int t = 12 * 2 + 11; int oct = trOctaves (t);
    t = oct * 12 + (trSemis (t) + 1) % 12;
    CHECK (t == 24 && trOctaves (t) == 2);
    t = -12 + 0; oct = trOctaves (t); CHECK (oct == -1 && trSemis (t) == 0);
}

static void t_all_keys()
{
    std::printf("όλα τα πλήκτρα παίζουν, και τα A0, A#0, B0, C8 που ήταν δεσμευμένα\n");
    Rig r;
    r.add (0, 21, 108);
    const double tempo = r.e.tempo.load();
    for (int n : { 21, 22, 23, 108 })
    {
        r.on (n); r.step (2);
        CHECK (((r.e.pressBits[(size_t) (n >> 6)].load() >> (n & 63)) & 1) != 0);
        r.off (n); r.step (2);
        CHECK (r.fk[0]->ons (n) == 1);
        CHECK (((r.e.pressBits[(size_t) (n >> 6)].load() >> (n & 63)) & 1) == 0);
    }
    for (int k = 0; k < 4; ++k) { r.on (21); r.step (40); r.off (21); r.step (40); }   // επαναλήψεις στο A0: δεν είναι tap
    CHECK (r.e.tempo.load() == tempo);
    CHECK (r.e.recorder.getState() != RecorderEngine::State::Recording);
}

static void t_empty_set()
{
    std::printf("άδειο set: οι νότες δεν σκάνε, κανένα block δεν τις παίρνει\n");
    Rig r;
    r.add (0, 36, 59);
    r.sus (true); r.sus (false);                  // set 2 άδειο
    CHECK (r.e.blockForNote (40) == -1);
    r.on (40); r.off (40);
    CHECK (r.fk[0]->ons (40) == 0);
    r.sus (true); r.sus (false);
    r.on (40); r.off (40);
    CHECK (r.fk[0]->ons (40) == 1 && r.fk[0]->offs (40) == 1);
}

static void t_many_switches()
{
    std::printf("πολλές εναλλαγές με κρατημένες νότες: καμία κολλημένη (ons == offs)\n");
    Rig r;
    r.add (0, 36, 72); r.add (6, 36, 72); r.add (1, 73, 90); r.add (7, 73, 90);
    unsigned seed = 12345;
    auto rnd = [&seed] (int n) { seed = seed * 1664525u + 1013904223u; return (int) ((seed >> 8) % (unsigned) n); };
    std::set<int> held;
    for (int i = 0; i < 400; ++i)
    {
        const int act = rnd (4);
        if (act == 0) { r.sus (true); r.sus (false); }
        else if (act == 1 || act == 2) { const int n = 36 + rnd (55); if (! held.count (n)) { held.insert (n); r.on (n); } }
        else if (! held.empty()) { auto it = held.begin(); std::advance (it, rnd ((int) held.size())); r.off (*it); held.erase (it); }
    }
    for (int n : held) r.off (n);
    int on = 0, off = 0;
    for (int b : { 0, 6, 1, 7 }) for (auto& e : r.fk[b]->ev) (e.on ? on : off)++;
    std::printf("  (%d note-on, %d note-off)\n", on, off);
    CHECK (on == off && on > 50);
    for (int b : { 0, 6, 1, 7 })
    {
        std::map<int,int> bal;
        for (auto& e : r.fk[b]->ev) bal[e.note] += e.on ? 1 : -1;
        for (auto& kv : bal) CHECK (kv.second == 0);
    }
}


static void t_loop_edit()
{
    std::printf("επεξεργασία νοτών λούπας: λίστα, σβήσιμο, ημιτόνιο, χρόνος (με wrap), αναίρεση\n");
    Rig r;
    r.add (0, 36, 72);
    auto& B = r.e.blocks[0];
    B.nLayers = 2; B.loopBeats = 8.0; B.layerBeats[0] = 8.0; B.layerBeats[1] = 4.0;
    B.layerEv[0] = { { 0.0, true, 60, 100 }, { 1.0, false, 60, 0 }, { 2.0, true, 64, 100 }, { 3.0, false, 64, 0 },
                     { 7.5, true, 67, 100 }, { 0.5, false, 67, 0 } };            // η 67 τυλίγεται (7.5 → 0.5)
    B.layerEv[1] = { { 1.0, true, 48, 90 }, { 2.0, false, 48, 0 } };
    std::vector<LoopNoteRef> nl;
    CHECK (r.e.getLoopNotes (0, nl));
    CHECK (nl.size() == 4);
    CHECK (nl[0].note == 60 && nl[0].start == 0.0 && std::abs (nl[0].dur - 1.0) < 1e-9);
    CHECK (nl[1].note == 48 && nl[1].layer == 1);
    CHECK (nl[3].note == 67 && std::abs (nl[3].dur - 1.0) < 1e-9);              // 7.5 → 8.5 = διάρκεια 1.0 (wrap)
    // ημιτόνιο
    LoopNoteRef nr;
    CHECK (r.e.editLoopNote (0, nl[0], 1, 0.0, false, &nr) && nr.note == 61);
    r.e.getLoopNotes (0, nl);
    CHECK (nl[0].note == 61);
    // χρόνος: +0.25 και -0.25 από την αρχή (wrap προς το τέλος)
    CHECK (r.e.editLoopNote (0, nl[0], 0, -0.25, false, &nr) && std::abs (nr.start - 7.75) < 1e-9);
    r.e.getLoopNotes (0, nl);
    int found = 0; for (auto& n : nl) if (n.note == 61 && std::abs (n.start - 7.75) < 1e-9 && std::abs (n.dur - 1.0) < 1e-9) ++found;
    CHECK (found == 1);
    // σβήσιμο
    CHECK (r.e.getLoopNotes (0, nl));
    LoopNoteRef del; for (auto& n : nl) if (n.note == 64) del = n;
    const size_t before = nl.size();
    CHECK (r.e.editLoopNote (0, del, 0, 0.0, true));
    r.e.getLoopNotes (0, nl);
    CHECK (nl.size() == before - 1);
    for (auto& n : nl) CHECK (n.note != 64);
    CHECK (B.layerEv[0].size() == 4);                                           // βγήκαν και τα δύο events
    // όρια ύψους
    LoopNoteRef lo; for (auto& n : nl) if (n.note == 48) lo = n;
    CHECK (! r.e.editLoopNote (0, lo, -100, 0.0, false));
    // αναίρεση: 3 αλλαγές έγιναν (ημιτόνιο, χρόνος, σβήσιμο)
    CHECK (r.e.undoLoopEdit (0));
    r.e.getLoopNotes (0, nl);
    int n64 = 0; for (auto& n : nl) if (n.note == 64) ++n64;
    CHECK (n64 == 1);
    CHECK (r.e.undoLoopEdit (0));
    CHECK (r.e.undoLoopEdit (0));
    r.e.getLoopNotes (0, nl);
    CHECK (nl[0].note == 60 && nl[0].start == 0.0);
    CHECK (! r.e.undoLoopEdit (0));
    // νότα που παίζει δεν μένει κολλημένη: το edit κόβει τις νότες της λούπας
    r.e.clearLoopEditHist (0);
    CHECK (! r.e.canUndoLoopEdit (0));
}

static void t_live_note()
{
    std::printf("ζωντανή νότα (επιλογή ήχου του plugin): με transpose, όχι από λούπα\n");
    Rig r;
    r.add (0, 36, 59); r.add (1, 60, 83);
    r.on (38);
    CHECK (r.e.liveNote[0].exchange (0) == 39);                                  // +1: το 0 σημαίνει «καμία»
    CHECK (r.e.liveNote[1].load() == 0);
    r.off (38);
    CHECK (r.e.liveNote[0].load() == 0);                                         // το note-off δεν μετράει
    r.e.transpose[0] = -12;
    r.on (50);
    CHECK (r.fk[0]->ons (38) == 2 && r.e.liveNote[0].exchange (0) == 39);        // ό,τι ακούει το plugin
    r.off (50);
    r.e.transpose[0] = 0;
    auto& B = r.e.blocks[0];
    B.nLayers = 1; B.loopBeats = 4.0; B.layerBeats[0] = 4.0;
    B.layerEv[0].clear();
    for (int i = 0; i < 16; ++i) { B.layerEv[0].push_back ({ i * 0.25, true, 41, 100 }); B.layerEv[0].push_back ({ i * 0.25 + 0.1, false, 41, 0 }); }
    B.loopState = loopPlay;
    r.step (400);
    CHECK (r.fk[0]->ons (41) > 0);                                               // η λούπα παίζει
    CHECK (r.e.liveNote[0].load() == 0);                                         // και δεν αλλάζει τον ήχο
}

struct HeadFake : public Fake   // βλέπει ό,τι λέει ο host
{
    juce::String maker; bool playing = false; double ppq = 0.0;
    explicit HeadFake (juce::String m = {}) : maker (m) {}
    void fillInPluginDescription (juce::PluginDescription& d) const override { d.name = "Fake"; d.manufacturerName = maker; }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        if (auto* h = getPlayHead()) if (auto p = h->getPosition()) { playing = p->getIsPlaying(); ppq = *p->getPpqPosition(); }
        Fake::processBlock (b, m);
    }
};

static void t_play_stop_all()
{
    std::printf ("Play/Stop για όλα: λούπες, plugins, Rec Audio-In loop\n");
    Rig r; auto& e = r.e;
    e.tapMs = 300;
    auto* inst = new HeadFake(); e.swapPlugin (0, std::unique_ptr<juce::AudioPluginInstance> (inst), false); e.lo[0] = 36; e.hi[0] = 60;
    auto* arp = new HeadFake ("Other"); e.setMidiFx (0, std::unique_ptr<juce::AudioPluginInstance> (arp));
    r.add (1, 61, 80);
    auto* own = new HeadFake ("Prisma Audio"); e.setMidiFx (1, std::unique_ptr<juce::AudioPluginInstance> (own));
    auto tape = [&] { ++e.tapeCmd; r.step (2); juce::Thread::sleep (320); r.step (3); };
    r.step (3);
    CHECK (inst->playing && arp->playing && own->playing);
    std::vector<std::vector<float>> lay (1, std::vector<float> (96000 * 2, 0.1f));
    CHECK (e.audioLoop.restore (96000, lay)); e.audioLoop.togglePlay(); r.step (500);
    CHECK (e.audioLoop.getState() == AudioLoop::Play);
    const double before = inst->ppq;
    tape();                                                                     // Stop
    CHECK (e.loopsStopped.load() == 1 && ! inst->playing && ! own->playing);
    CHECK (arp->playing);                                                       // τα arpeggiators συνεχίζουν
    CHECK (e.audioLoop.getState() == AudioLoop::Stopped);
    r.step (10); CHECK (inst->ppq > before);                                    // το μέτρο δεν χάνεται: το Play μπαίνει στη φάση του
    tape();                                                                     // Play
    CHECK (e.loopsStopped.load() == 0 && inst->playing && own->playing);
    r.step (500); CHECK (e.audioLoop.getState() == AudioLoop::Play);
    e.audioLoop.press(); while (e.audioLoop.getState() != AudioLoop::Over) r.step (1);
    tape();                                                                     // Stop μέσα σε overdub: η στρώση δεν χάνεται
    CHECK (! inst->playing && e.audioLoop.getState() == AudioLoop::Over);
    r.step (500);
    CHECK (e.audioLoop.getLayers() == 2 && e.audioLoop.getState() == AudioLoop::Stopped);
    tape(); r.step (500); CHECK (e.audioLoop.getState() == AudioLoop::Play);
    e.audioLoop.togglePlay(); r.step (2); CHECK (e.audioLoop.getState() == AudioLoop::Stopped);
    tape(); tape(); r.step (500);
    CHECK (e.audioLoop.getState() == AudioLoop::Stopped);                       // το είχες σταματήσει εσύ: το Play όλων δεν το ξεκινά
}


// ---- Follow: οι νότες που βγαίνουν. Το Master (block 3) παίζεται μετά το μπάσο (block 0) μέσα στον ίδιο buffer
struct FollowRig : Rig
{
    static constexpr int M = 3;
    FollowRig (bool master = true)
    {
        add (0, 21, 47); add (M, 48, 84);
        if (master) e.mfBlock = M;
    }
    using Notes = std::vector<std::array<double, 3>>;   // αρχή, διάρκεια, νότα
    static std::vector<LoopEvent> events (const Notes& ns, double L, int src = -1)
    {
        std::vector<LoopEvent> v;
        for (auto& n : ns) { v.push_back ({ n[0], true, (int) n[2], 100, false, 0, src }); v.push_back ({ std::fmod (n[0] + n[1], L), false, (int) n[2], 0 }); }
        return v;
    }
    void loop (int b, double L, const Notes& ns, int src = -1)
    {
        auto& B = e.blocks[(size_t) b];
        B.layerEv[0] = events (ns, L, src); B.nLayers = 1; B.loopBeats = B.layerBeats[0] = L; B.layerMode[0] = 0; B.loopAnchor = 0.0; B.loopState = loopPlay;
    }
    void slot (int b, int row, double L, const Notes& ns) { LoopSlot x; x.nLayers = 1; x.beats = x.lbeats[0] = L; x.layers[0] = events (ns, L); e.setSlot (b, row, x); }
    void upTo (double beat) { while (e.beatPos < beat) step (1); }
    std::vector<int> played (int b, double beat)        // οι νότες που ξεκίνησαν ως το beat
    {
        fk[b]->ev.clear(); upTo (beat);
        std::vector<int> v; for (auto& x : fk[b]->ev) if (x.on) v.push_back (x.note);
        return v;
    }
};
using V = std::vector<int>;
static FollowRig::Notes chord (double at, double dur, std::initializer_list<int> ns, double strum = 0.0)
{
    FollowRig::Notes v; int i = 0;
    for (int n : ns) v.push_back ({ at + strum * i++, dur, (double) n });
    return v;
}
static FollowRig::Notes operator+ (FollowRig::Notes a, const FollowRig::Notes& b) { a.insert (a.end(), b.begin(), b.end()); return a; }
static std::string txt (const V& v) { std::string s; for (int n : v) s += std::to_string (n) + " "; return s; }
#define PLAYS(v, ...) do { const V got = (v), want = V __VA_ARGS__; CHECK (got == want); if (got != want) std::printf ("     βγήκαν: %s\n", txt (got).c_str()); } while (0)

static void t_follow_chords()
{
    std::printf ("Follow: οι συγχορδίες της λούπας του Master\n");
    auto track = [] (double L, const FollowRig::Notes& n) { ChordTrack t; t.len = L; for (auto& x : n) { t.ev.push_back ({ x[0], true, (int) x[2], false }); t.ev.push_back ({ std::fmod (x[0] + x[1], L), false, (int) x[2], false }); } t.build(); return t; };
    auto is = [] (const FollowChord* c, int r, int t) { return c != nullptr && c->root == r && c->type == t; };
    { auto t = track (8, chord (0, 3.9, { 57, 60, 64 }) + chord (4, 3.9, { 53, 57, 60 })); CHECK (t.list.size() == 2 && is (t.at (0), 9, 1) && is (t.at (3.99), 9, 1) && is (t.at (4), 5, 0) && is (t.at (7.9), 5, 0)); }
    { auto t = track (8, chord (0, 3.5, { 57, 60, 64 }, 0.15) + chord (4, 3.5, { 53, 57, 60 }, 0.15)); CHECK (t.list.size() == 2 && is (t.at (0), 9, 1) && is (t.at (4), 5, 0)); }          // απλωμένες
    { auto t = track (8, chord (0, 4.1, { 57, 60, 64 }) + chord (4, 4.1, { 55, 59, 62 })); CHECK (is (t.at (0), 9, 1) && is (t.at (4), 7, 0)); }                                           // legato: οι παλιές κρατούν λίγο πάνω στη νέα
    { auto t = track (8, FollowRig::Notes { { 0, 7.9, 60 }, { 0, 3.9, 57 }, { 0, 3.9, 64 }, { 4, 3.9, 53 }, { 4, 3.9, 57 } }); CHECK (is (t.at (1), 9, 1) && is (t.at (5), 5, 0)); }          // κοινή νότα που μένει πατημένη
    { auto t = track (4, chord (3.9, 3.8, { 57, 60, 64 }, 0.1)); CHECK (t.list.size() == 1 && is (t.at (0), 9, 1) && is (t.at (2), 9, 1)); }                                                  // πάνω στην αρχή του κύκλου
    { auto t = track (8, FollowRig::Notes { { 0, .2, 57 }, { .5, .2, 60 }, { 1, .2, 64 }, { 4, .2, 53 }, { 4.5, .2, 57 }, { 5, .2, 60 } }); CHECK (is (t.at (0), 9, 1) && is (t.at (4), 5, 0)); } // αρπισμός με το χέρι
    { auto t = track (4, chord (0, 3, { 52, 55, 60 })); CHECK (is (t.at (0), 0, 0)); }      // C/E
    { auto t = track (4, chord (0, 3, { 55, 60, 64 })); CHECK (is (t.at (0), 0, 0)); }      // C/G
    { auto t = track (4, chord (0, 3, { 48, 52, 57 })); CHECK (is (t.at (0), 9, 1)); }      // Am/C
    { auto t = track (4, chord (0, 3, { 53, 60, 64, 67 })); CHECK (is (t.at (0), 5, -1)); } // F με C από πάνω: μένει F
    { auto t = track (4, chord (0, 3, { 57, 60, 64, 67 })); CHECK (is (t.at (0), 9, 1)); }  // Am7
    { auto t = track (4, chord (0, 3, { 50, 57 })); CHECK (t.list.empty()); }
}

static void t_follow_loop_leads()
{
    std::printf ("Follow: η λούπα του Master οδηγεί το μπάσο\n");
    const FollowRig::Notes bassA { { 0, .5, 33 }, { 1, .5, 36 }, { 2, .5, 40 }, { 3, .5, 33 } };   // A C E A
    const auto twoChords = chord (0, 3.9, { 57, 60, 64 }) + chord (4, 3.9, { 55, 59, 62 });        // Am, G
    {   FollowRig r; r.loop (3, 8, twoChords); r.loop (0, 4, bassA);
        PLAYS (r.played (0, 3.9), { 33, 36, 40, 33 });
        PLAYS (r.played (0, 7.9), { 31, 35, 38, 31 });      // η πρώτη νότα του μέτρου είναι ήδη στη νέα συγχορδία
        PLAYS (r.played (0, 11.9), { 33, 36, 40, 33 });
        PLAYS (r.played (3, 15.9), { 55, 59, 62 }); }       // το ίδιο το Master δεν αλλάζει
    {   FollowRig r; r.loop (3, 4, chord (0, 3.9, { 50, 53, 57 })); r.loop (0, 4, bassA);          // μία μόνο συγχορδία, Dm: το μπάσο πάει σε αυτήν
        PLAYS (r.played (0, 3.9), { 38, 41, 45, 38 }); }
    {   FollowRig r; r.loop (3, 4, chord (0, 3.7, { 50, 53, 57 }, 0.08)); r.loop (0, 4, bassA);    // στρωτή, όχι ακριβώς μαζί
        PLAYS (r.played (0, 3.9), { 38, 41, 45, 38 }); }
    {   FollowRig r (false); r.loop (3, 8, twoChords); r.loop (0, 4, bassA);                        // χωρίς Master
        PLAYS (r.played (0, 7.9), { 33, 36, 40, 33, 33, 36, 40, 33 }); }
    {   FollowRig r; r.e.followBlock[0] = 0; r.loop (3, 8, twoChords); r.loop (0, 4, bassA);
        PLAYS (r.played (0, 7.9), { 33, 36, 40, 33, 33, 36, 40, 33 }); }
    {   FollowRig r; r.loop (3, 8, twoChords); r.loop (0, 4, bassA); r.e.activeSet = 1;             // ανοιχτό το άλλο set
        PLAYS (r.played (0, 3.9), { 33, 36, 40, 33 }); PLAYS (r.played (0, 7.9), { 31, 35, 38, 31 }); }
    {   FollowRig r; r.loop (3, 8, twoChords); r.loop (0, 4, { { 3.75, 0.5, 33 } });                // νότα 1/16 πριν από την αλλαγή: ακόμη η παλιά, και δεν κολλάει
        r.upTo (8.5); CHECK (r.fk[0]->ons (33) == 1 && r.fk[0]->offs (33) == 1 && r.fk[0]->ons (31) == 1 && r.fk[0]->offs (31) == 1); }
}

static void t_follow_live_wins()
{
    std::printf ("Follow: ό,τι κρατάς στο Master υπερισχύει της λούπας του\n");
    FollowRig r;
    r.loop (3, 4, chord (0, 3.9, { 57, 60, 64 })); r.loop (0, 1, { { 0, .5, 33 } });
    PLAYS (r.played (0, 1.6), { 33, 33 });
    r.on (53); r.on (57); r.on (60);                        // F
    PLAYS (r.played (0, 5.6), { 29, 29, 29, 29 });
    r.off (57); r.off (53);                                 // όσο μένει έστω ένα πλήκτρο, μένει και η συγχορδία
    PLAYS (r.played (0, 7.6), { 29, 29 });
    r.off (60);
    PLAYS (r.played (0, 9.6), { 33, 33 });                  // πίσω στη λούπα
    r.e.blocks[3].userStopped = true;
    PLAYS (r.played (0, 11.6), { 33, 33 });                 // το Master σταμάτησε: μένει η τελευταία
    r.on (55); r.on (59); r.on (62); r.off (55); r.off (59); r.off (62);
    PLAYS (r.played (0, 13.6), { 31, 31 });                 // όπως πριν: χωρίς λούπα μένει ό,τι έπαιξες τελευταίο
}

static void t_follow_switch()
{
    std::printf ("Follow: άλλη λούπα στο Master, η πρώτη νότα του μέτρου αλλάζει μαζί της\n");
    FollowRig r;
    r.loop (3, 4, chord (0, 3.9, { 57, 60, 64 })); r.slot (3, 1, 4, chord (0, 3.9, { 53, 57, 60 })); r.loop (0, 4, { { 0, 1, 33 }, { 2, 1, 33 } });
    PLAYS (r.played (0, 1.0), { 33 });
    r.e.pressTile (3, 1);
    PLAYS (r.played (0, 3.9), { 33 });
    PLAYS (r.played (0, 7.9), { 29, 29 });
}

static void t_follow_poly()
{
    std::printf ("Follow Poly: μία φωνή για κάθε νότα της συγχορδίας της λούπας\n");
    FollowRig r; r.e.followPolyBlock[0] = 1;
    r.loop (3, 8, chord (0, 3.9, { 57, 60, 64 }) + chord (4, 3.9, { 55, 59, 62 })); r.loop (0, 4, { { 0, 1, 33 } });
    PLAYS (r.played (0, 3.9), { 33, 36, 40 - 12 });
    PLAYS (r.played (0, 7.9), { 31, 35, 38 });
    for (int n = 20; n < 60; ++n) CHECK (r.fk[0]->ons (n) == r.fk[0]->offs (n));
}

static void t_follow_recorded()
{
    std::printf ("Follow: μπάσο γραμμένο πάνω στις συγχορδίες δεν μετακινείται δεύτερη φορά\n");
    const auto twoChords = chord (0, 3.9, { 57, 60, 64 }) + chord (4, 3.9, { 55, 59, 62 });
    FollowRig r; r.e.snapQ = 2; r.e.clickOn = 0;
    r.loop (3, 8, twoChords);
    r.e.metroOn = false;
    r.upTo (5); r.e.pressRec (0); r.upTo (8.0);             // Rec MIDI loop, από το επόμενο μέτρο
    r.upTo (8.02); r.on (33); r.upTo (9); r.off (33); r.upTo (12.02); r.on (31); r.upTo (13); r.off (31);
    r.upTo (15); r.e.pressRec (0); r.upTo (16.5);
    auto& B = r.e.blocks[0];
    CHECK (B.loopState == loopPlay && B.loopBeats == 8.0);
    int a = -2, g = -2; for (auto& e : B.layerEv[0]) if (e.on) { if (e.note == 33) a = e.src; if (e.note == 31) g = e.src; }
    CHECK (a == (9 | 16) && g == 7);
    r.upTo (23.9);
    PLAYS (r.played (0, 31.9), { 33, 31 });                 // ίδιες συγχορδίες: ίδιο μπάσο
    r.loop (3, 8, chord (0, 7.9, { 53, 57, 60 }));
    PLAYS (r.played (0, 39.9), { 29, 29 });                 // όλο F: όλα πάνε στη F
    const auto back = loopFromText (loopToText (B.layerEv[0]));   // το set τα θυμάται
    CHECK (back.size() == B.layerEv[0].size());
    for (size_t i = 0; i < back.size() && i < B.layerEv[0].size(); ++i) CHECK (back[i].src == B.layerEv[0][i].src && back[i].on == B.layerEv[0][i].on && back[i].note == B.layerEv[0][i].note);
    const auto old = loopFromText ("0.000000:1:33:100 0.500000:0:33:0 0.600000:2:176:64:127");
    CHECK (old.size() == 3 && old[0].src == -1 && old[2].isRaw && old[2].d2 == 127);
}

static void t_follow_live_play()
{
    std::printf ("Follow: ό,τι παίζεις ακούγεται όπως το παίζεις, και γράφεται το ίδιο\n");
    const auto twoChords = chord (0, 3.9, { 57, 60, 64 }) + chord (4, 3.9, { 55, 59, 62 });        // Am, G
    {   FollowRig r; r.e.snapQ = 2; r.e.clickOn = 0;
        r.loop (3, 8, twoChords); r.upTo (1); r.fk[0]->ev.clear();
        r.upTo (2); r.e.pressRec (0); r.upTo (4.02); r.on (31); r.upTo (5); r.off (31); r.upTo (7); r.e.pressRec (0); r.upTo (8.0 - 0.02);
        CHECK (r.fk[0]->ons (31) == 1 && r.fk[0]->offs (31) == 1 && r.fk[0]->ev.size() == 2);      // πάνω στη G πατάς G και ακούς G
        PLAYS (r.played (0, 11.9), { 33 });
        PLAYS (r.played (0, 15.9), { 31 }); }
    {   FollowRig r; r.loop (3, 8, twoChords); r.e.holdMode[0] = 1;                                 // Hold: η νότα που μένει αλλάζει με τη συγχορδία
        r.upTo (1); r.on (33); r.off (33); r.upTo (3.9); CHECK (r.fk[0]->ons (33) == 1 && r.fk[0]->offs (33) == 0);
        PLAYS (r.played (0, 4.1), { 31 }); PLAYS (r.played (0, 7.9), {}); PLAYS (r.played (0, 8.1), { 33 }); }
    {   FollowRig r; r.e.holdMode[0] = 1; r.on (48); r.on (52); r.on (55); r.off (48); r.off (52); r.off (55);   // C, και μετά Am: μπάσο και συγχορδία μαζί
        r.fk[0]->ev.clear(); r.on (33); r.on (57); r.on (60); r.on (64); r.step (40);
        CHECK (r.fk[0]->ons (33) == 1 && r.fk[0]->ev.size() == 1);                                   // η νότα δεν μετακινείται
        r.off (33); r.off (57); r.off (60); r.off (64); r.on (53); r.on (57); r.on (60);
        CHECK (r.fk[0]->ons (29) == 1 && r.fk[0]->offs (33) == 1); }
    {   FollowRig r; r.e.holdMode[0] = 1; r.on (33); r.off (33); r.step (60);                        // κρατιέται πριν παίξει το Master: πάει στην πρώτη συγχορδία
        r.on (53); r.on (57); r.on (60); CHECK (r.fk[0]->ons (29) == 1);
        r.e.mfBlock = -1; r.step (3); CHECK (r.fk[0]->ons (33) == 2 && r.fk[0]->offs (29) == 1); }   // έφυγε το Master: όπως πατήθηκε
}

static void t_follow_no_master()
{
    std::printf ("Follow χωρίς Master: δεν ακολουθεί κανένα block\n");
    FollowRig r (false); r.loop (0, 1, { { 0, .5, 33 } });
    PLAYS (r.played (0, 1.6), { 33, 33 });
    r.on (53); r.on (57); r.on (60);
    PLAYS (r.played (0, 3.6), { 33, 33 });
    r.e.mfBlock = 3; r.on (55); r.off (55); r.off (57); r.off (53); r.off (60);
    r.on (55); r.on (59); r.on (62);                        // μόλις υπάρξει Master, δουλεύει χωρίς άλλο κουμπί
    PLAYS (r.played (0, 5.6), { 31, 31 });
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_sets_routing(); t_sustain_toggle(); t_held_notes_no_stuck(); t_pedals(); t_zone_priority();
    t_transpose(); t_all_keys(); t_empty_set(); t_many_switches();
   
    t_loop_edit(); t_live_note(); t_play_stop_all();
    t_follow_chords(); t_follow_loop_leads(); t_follow_live_wins(); t_follow_switch(); t_follow_poly(); t_follow_recorded(); t_follow_live_play(); t_follow_no_master();
    std::printf("\n%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    return fails ? 1 : 0;
}
