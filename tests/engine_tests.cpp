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
    const double tempo = r.e.tempo.load(); const int follow = r.e.followOn.load();
    for (int n : { 21, 22, 23, 108 })
    {
        r.on (n); r.step (2);
        CHECK (((r.e.pressBits[(size_t) (n >> 6)].load() >> (n & 63)) & 1) != 0);
        r.off (n); r.step (2);
        CHECK (r.fk[0]->ons (n) == 1);
        CHECK (((r.e.pressBits[(size_t) (n >> 6)].load() >> (n & 63)) & 1) == 0);
    }
    for (int k = 0; k < 4; ++k) { r.on (21); r.step (40); r.off (21); r.step (40); }   // επαναλήψεις στο A0: δεν είναι tap
    CHECK (r.e.tempo.load() == tempo && r.e.followOn.load() == follow);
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


// Προσομοίωση: Phrase (autoLoop=2) με tempo που ΔΕΝ το όρισε ο χρήστης. Παρακολουθεί το ppq που βλέπουν τα plugins.
static void t_clock_phrase (bool userTempo)
{
    std::printf("ρολόι: Phrase με tempo %s — άλματα στο ppq των plugins\n", userTempo ? "ορισμένο από τον χρήστη" : "ΜΗ ορισμένο (adopt)");
    Rig r;
    r.add (0, 36, 72); r.add (6, 36, 72);
    if (userTempo) r.e.setTempo (100.0);
    r.e.autoLoop = 2;
    double prev = -1; int jumps = 0; double maxJump = 0; double jumpAt = 0;
    const double sr = 48000.0; int64_t t = 0;
    const int notes[4] = { 40, 44, 47, 44 };
    // 6 επαναλήψεις μιας φράσης 4 νοτών, 0.5 s η μία (1 μέτρο = 2 s στα 120 bpm)
    int64_t nextNote = (int64_t) (0.7 * sr); int ni = 0; int64_t offAt = -1; int cur = -1;
    const int64_t total = (int64_t) (sr * 30);
    while (t < total)
    {
        if (offAt >= 0 && t >= offAt) { r.e.incoming.addMessageToQueue (juce::MidiMessage::noteOff (1, cur)); offAt = -1; }
        if (t >= nextNote) { cur = notes[ni++ % 4]; r.e.incoming.addMessageToQueue (juce::MidiMessage::noteOn (1, cur, (juce::uint8) 100)); offAt = t + 6000; nextNote += (int64_t) (0.43 * sr); }
        r.step (1); t += 256;
        const double ppq = r.e.head.ppq;
        if (prev >= 0)
        {
            const double expect = r.e.head.bpm * 256.0 / (60.0 * sr);
            const double d = ppq - prev - expect;
            if (std::abs (d) > 0.02) { ++jumps; if (std::abs (d) > std::abs (maxJump)) { maxJump = d; jumpAt = (double) t / sr; } }
        }
        prev = ppq;
    }
    std::printf("  άλματα ρολογιού: %d, μεγαλύτερο: %.3f beats στο %.1f s, loops: %d, tempo=%.1f adopted=%d\n", jumps, maxJump, jumpAt, (int) (r.e.loopStateOut[0].load() != loopOff), r.e.tempo.load(), (int) r.e.tempoAdopted);
    if (userTempo) CHECK (jumps == 0);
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

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    t_sets_routing(); t_sustain_toggle(); t_held_notes_no_stuck(); t_pedals(); t_zone_priority();
    t_transpose(); t_all_keys(); t_empty_set(); t_many_switches();
    t_clock_phrase (false); t_clock_phrase (true);
    t_loop_edit(); t_live_note(); t_play_stop_all();
    std::printf("\n%d έλεγχοι, %d αποτυχίες\n", checks, fails);
    return fails ? 1 : 0;
}
