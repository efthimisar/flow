// Αυτόματη αποθήκευση με λούπες, σε ολόκληρη την εφαρμογή (Linux, ψεύτικα plugins). Τρέχει σε δύο βήματα με το ίδιο HOME:
//   autosave_test play   γράφει λούπες, πλακίδια και Rec Audio-In loop, περιμένει την αυτόματη αποθήκευση και «κολλάει» (_exit χωρίς κλείσιμο)
//   autosave_test quit   ανοίγει ξανά, επαναφέρει, αλλάζει μία λούπα και κλείνει κανονικά αμέσως μετά
//   autosave_test check  ανοίγει ξανά και ελέγχει ότι σώθηκαν όλα
//   autosave_test s88 <serum_default_state.bin>   οι οθόνες των plugins στο S88, από τα κουμπιά του (Serum 2, s88.json, plugin χωρίς οθόνες)
// Θέλει JUCE_MODAL_LOOPS_PERMITTED=1. MainT.cpp = το Main.cpp χωρίς το START_JUCE_APPLICATION.
#include <sstream>
#include <map>
#include <set>
#include <deque>
#include <list>
#include <thread>
#include <future>
#include <regex>
#include <algorithm>
#include <functional>
#include <condition_variable>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#define private public
#define protected public
#include "MainT.cpp"
#undef private
#undef protected
#define main engine_tests_main
#define checks et_checks
#define fails et_fails
#define trOctaves et_trOctaves
#define trSemis et_trSemis
#include "../tests/engine_tests.cpp"
#undef main
#undef checks
#undef fails
#undef trOctaves
#undef trSemis

static int bad = 0, cnt = 0;
#define OK(c) do { ++cnt; if (!(c)) { ++bad; std::printf ("  FAIL %d: %s\n", __LINE__, #c); } } while (0)
static juce::String xmlAttrLayers (juce::XmlElement& root, int slot)   // οι νότες της ζωντανής λούπας ενός block μέσα στο set
{
    for (auto* e : root.getChildWithTagNameIterator ("Block"))
        if (e->getIntAttribute ("slot") == slot) if (auto* l = e->getChildByName ("Loop")) return l->getChildByName ("Layer")->getAllSubText();
    return {};
}

struct OwnPrm : public juce::HostedAudioProcessorParameter
{
    OwnPrm (int i, juce::String n, float v) : id (i), name (n), value (v) {}
    juce::String getParameterID() const override { return juce::String (id); }
    float getValue() const override { return value; } void setValue (float v) override { value = v; } float getDefaultValue() const override { return 0; }
    juce::String getName (int) const override { return name; } juce::String getLabel() const override { return {}; }
    juce::String getText (float v, int) const override { return juce::String (v, 2); } float getValueForText (const juce::String&) const override { return 0; }
    int id; juce::String name; float value;
};
struct OwnPlug : public Fake
{
    juce::String nm; juce::MemoryBlock st; std::vector<OwnPrm*> ps;
    OwnPlug (juce::String n, std::initializer_list<int> ids) : nm (n) { for (int i : ids) { ps.push_back (new OwnPrm (i, "P" + juce::String (i), 0.5f)); addHostedParameter (std::unique_ptr<juce::HostedAudioProcessorParameter> (ps.back())); } }
    const juce::String getName() const override { return nm; }
    void getStateInformation (juce::MemoryBlock& b) override { b = st; }
    void setStateInformation (const void* d, int n) override { st.replaceAll (d, (size_t) n); }
};

int main (int argc, char** argv)
{
    using namespace juce;
    ScopedJuceInitialiser_GUI gui;
    const String mode (argc > 1 ? argv[1] : "play");
    auto app = std::make_unique<MainComponent>();
    auto& m = *app; auto& e = m.engine;
    FakeDev dev; e.audioDeviceAboutToStart (&dev);
    float L[256], R[256]; float* op[2] { L, R };
    auto step = [&] (int n) { for (int i = 0; i < n; ++i) e.audioDeviceIOCallbackWithContext (nullptr, 0, op, 2, 256, {}); };
    auto pump = [&] (int ms) { const auto end = Time::getMillisecondCounter() + (uint32) ms; while (Time::getMillisecondCounter() < end) { MessageManager::getInstance()->runDispatchLoopUntil (20); step (2); } };
    auto sounds = [&] { return m.sessionFile().getParentDirectory().findChildFiles (File::findFiles, false, flow::LinearSound::pattern).size(); };
    auto files = [&] { return m.sessionFile().getParentDirectory().findChildFiles (File::findFiles, false, flow::SessionAudio::pattern).size(); };
    const int len = 96000;
    auto audio = [&] (int seed) { std::vector<std::vector<float>> v (2, std::vector<float> ((size_t) len * 2)); Random r (seed); for (auto& a : v) for (auto& x : a) x = r.nextFloat() * 1.6f - 0.8f; return v; };
    auto sameAudio = [&] (int seed) { int n = 0; std::vector<std::vector<float>> got; if (! e.audioLoop.snapshot (n, got) || n != len || got.size() != 2) return false; const auto want = audio (seed); for (size_t l = 0; l < 2; ++l) for (size_t i = 0; i < want[l].size(); ++i) if (std::abs (want[l][i] - got[l][i]) > 1.0f / 30000.0f) return false; return true; };
    auto loop = [] (int note) { flow::LoopSnapshot q; q.beats = 8.0; q.layers = { { { 0.0, true, note, 100 }, { 1.0, false, note, 0 }, { 4.5, true, note + 3, 90 }, { 5.0, false, note + 3, 0 } } }; return q; };
    // τα ψεύτικα plugins δεν ξαναφορτώνονται από περιγραφή: στην επαναφορά ελέγχεται το αρχείο για τις ζωντανές λούπες, και η εφαρμογή για πλακίδια και ήχο
    if (mode == "s88")
    {
        const auto folder = flow::S88Art::userFolder ("Own"); folder.createDirectory();
        folder.getChildFile ("s88.json").replaceWithText (R"({"format":1,"match":"name","pages":[{"name":"ONE","params":["P1","P2"]},{"name":"TWO","params":["P3"]}]})");
        auto* serum = new OwnPlug ("Serum 2", { 1000000, 1000001, 1000039, 2000000, 2000003, 3000000, 4000000, 7000000 });
        OK (argc > 2 && File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[2])).loadFileAsData (serum->st));
        auto* own = new OwnPlug ("Own", { 1, 2, 3 }); auto* plain = new OwnPlug ("Plain", { 1, 2 });
        int b = 0; for (auto* p : { plain, serum, own }) { e.swapPlugin (b, std::unique_ptr<AudioPluginInstance> (p), false); e.lo[(size_t) b] = 36 + b * 12; e.hi[(size_t) b] = 47 + b * 12; e.zoneSeq[(size_t) b] = b + 1; ++b; }
        pump (100);
        auto tap = [&] (int c) { m.handleS88Control (c, 1); m.handleS88Control (c, 0); };
        auto draw = [&] { Image l (Image::RGB, 480, 272, true), r (Image::RGB, 480, 272, true); Graphics gl (l), gr2 (r); m.drawS88Plug (gl, gr2); m.drawS88PlugTabs (gl, 0); m.drawS88PlugTabs (gr2, 1); m.drawS88Strip (gl, 0); m.s88LiveLamps(); m.s88PlugSig(); };
        m.selected = 0; tap (40); tap (41); OK (! m.s88PlugLayer());                        // το παλιό κουμπί Params δεν κάνει τίποτα
        m.handleS88Control (200, 50); OK (plain->ps[0]->value == 0.5f);
        tap (7); OK (! m.s88PlugLayer() && ! m.s88PlugLock);                                // χωρίς δικές του οθόνες: τίποτα
        m.selected = 1; tap (7); OK (m.s88PlugLayer() && m.s88SerumOn()); draw();
        m.handleS88Control (203, 5); m.handleS88Control (200, 51); OK (serum->ps[2]->value > 0.55f);
        for (int c : { 36, 37, 38, 39, 40 }) { tap (c); OK (m.s88Serum.getPage() == c - 35 && m.s88PlugLayer()); draw(); } tap (41); OK (m.s88Serum.getPage() == 5);
        OK (m.s88TopLamps[5].load() > 0 && m.s88TopLamps[6].load() == 0);
        tap (36); m.handleS88Control (200, 51); OK (serum->ps[4]->value > 0.55f); m.handleS88Control (100, 1); OK (m.s88Serum.sub() == 1); pump (300);
        m.selected = 0; OK (! m.s88PlugLayer()); m.selected = 1; OK (m.s88PlugLayer());      // άλλο block χωρίς οθόνες: φαίνεται το Flow
        tap (7); OK (! m.s88PlugLayer());
        m.handleS88Control (7, 1); OK (m.s88PlugLayer()); tap (37); m.handleS88Control (7, 0); OK (! m.s88PlugLayer());   // κρατημένο: όσο το κρατάς
        m.selected = 2; tap (7); OK (m.s88PlugLayer() && ! m.s88SerumOn()); draw(); OK (m.s88PageParam (1) == own->ps[1] && m.s88PageParam (2) == nullptr);
        m.handleS88Control (100, 1); OK (m.s88PageParam (0) == own->ps[2]); tap (35); OK (m.s88PageParam (0) == own->ps[0]); tap (29); OK (m.s88Page == 1); tap (37); OK (m.s88Page == 1);
        m.handleS88Control (200, 51); OK (own->ps[2]->value > 0.55f);
        e.swapPlugin (2, std::make_unique<OwnPlug> ("Plain", std::initializer_list<int> { 1 }), false); OK (! m.s88PlugLayer() && m.s88PageParam (0) == nullptr);   // άλλαξε το plugin
        folder.deleteRecursively();
        std::printf ("s88: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
    if (mode == "play")
    {
        OK (! m.hasSessionBackup());
        e.swapPlugin (0, std::make_unique<Fake>(), false); e.lo[0] = 36; e.hi[0] = 59; e.zoneSeq[0] = 1;
        e.swapPlugin (1, std::make_unique<Fake>(), false); e.lo[1] = 60; e.hi[1] = 83; e.zoneSeq[1] = 2;   // χωρίς λούπα: ακούγεται ζωντανά
        m.saveNow(); pump (100);
        OK (! m.loopsUnsaved());
        e.setLoop (0, loop (40));
        flow::LoopSlot x; x.nLayers = 1; x.beats = 4.0; x.lbeats[0] = 4.0; x.layers[0] = { { 0.0, true, 50, 100 }, { 0.5, false, 50, 0 } }; e.setSlot (0, 3, x);
        OK (e.audioLoop.restore (len, audio (1)));
        OK (m.loopsUnsaved());
        // μια λήψη στο Linear με το πραγματικό Rec Audio
        auto rec = [&] (bool on) { e.recorder.pressButton(); for (int i = 0; i < 100 && (e.recorder.getState() == RecorderEngine::State::Recording) != on; ++i) pump (20); pump (100); return e.linear.isOn() == on; };
        OK (rec (true));
        e.incoming.addMessageToQueue (MidiMessage::noteOn (1, 72, (uint8) 100)); pump (200); e.incoming.addMessageToQueue (MidiMessage::noteOff (1, 72)); pump (100);
        { std::vector<float> s (48000); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.4f * std::sin ((float) i * 0.03f); e.linearCapture.write (s.data(), s.data(), (int) s.size()); pump (50); }   // και ήχος από το Audio In
        OK (rec (false)); OK (e.linear.getSound() != nullptr && ! e.linear.lane (flow::LinearTake::audio).clips.empty()); OK (e.linear.length() > 0.0 && ! e.linear.lane (1).midi.empty());
        pump (7500);                                   // κανένα «save»: το βρίσκει μόνο του
        OK (! m.loopsUnsaved()); OK (files() == 1); OK (sounds() == 1);
        const auto t1 = m.sessionFile().getLastModificationTime();
        pump (6000);
        OK (m.sessionFile().getLastModificationTime() == t1);      // τίποτα δεν άλλαξε: δεν ξαναγράφει
        std::printf ("play: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);   // κόλλημα
    }
    OK (m.hasSessionBackup());
    auto bx = parseXML (m.sessionBackupFile());
    OK (bx != nullptr && bx->getChildByName ("AudioLoop") == nullptr);   // ο ήχος δεν μπαίνει στο xml
    auto* lx = bx != nullptr ? bx->getChildByName ("Linear") : nullptr;
    auto* ln = lx != nullptr ? lx->getChildByAttribute ("b", "1") : nullptr;   // το block με το ελεύθερο παίξιμο
    OK (ln != nullptr && ln->getChildByName ("Midi") != nullptr);   // το κομμάτι του Linear
    const double beats = lx != nullptr ? lx->getDoubleAttribute ("beats") : -1.0;
    if (mode == "quit")
    {
        OK (xmlAttrLayers (*bx, 0) == flow::loopToText (loop (40).layers[0]));
        m.restoreLastSession(); pump (800);
        flow::LoopSlot z; OK (e.getSlot (0, 3, z) && z.layers[0].size() == 2 && z.layers[0][0].note == 50);
        OK (e.linear.getSound() != nullptr && e.linear.getSound()->length > 48000 && ! e.linear.lane (flow::LinearTake::audio).clips.empty() && sounds() == 1);
        OK (sameAudio (1)); OK (std::abs (e.linear.length() - beats) < 1e-6 && ! e.linear.lane (1).midi.empty());
        e.swapPlugin (0, std::make_unique<Fake>(), false); e.lo[0] = 36; e.hi[0] = 59; e.zoneSeq[0] = 1;
        e.setLoop (0, loop (45));
        e.audioLoop.clear(); step (3); OK (e.audioLoop.restore (len, audio (2)));
        app.reset();                                   // κλείσιμο αμέσως, χωρίς να έχει προλάβει η αυτόματη αποθήκευση
        std::printf ("quit: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
    OK (xmlAttrLayers (*bx, 0) == flow::loopToText (loop (45).layers[0]));
    m.restoreLastSession(); pump (800);
    OK (std::abs (e.linear.length() - beats) < 1e-6 && ! e.linear.lane (1).midi.empty());
    OK (sameAudio (2)); OK (e.slotFull[0][3] != 0);
    {   // QUANTIZE του S88 = Follow· τα παλιά sets απλώνουν τη ζώνη τους στα πλήκτρα που ήταν δεσμευμένα
        const int f = e.followOn.load(); m.handleS88Control (16, 1); m.handleS88Control (16, 0); OK (e.followOn.load() != f); m.handleS88Control (16, 1); OK (e.followOn.load() == f);
        XmlElement z ("Zone"); z.setAttribute ("lo", 24); z.setAttribute ("hi", 107);
        OK (MainComponent::zoneLow (z, false) == 21 && MainComponent::zoneHigh (z, false) == 108);
        OK (MainComponent::zoneLow (z, true) == 24 && MainComponent::zoneHigh (z, true) == 107);
        z.setAttribute ("lo", 36); z.setAttribute ("hi", 59); OK (MainComponent::zoneLow (z, false) == 36 && MainComponent::zoneHigh (z, false) == 59);
    }
    {   // και μέσα σε αρχείο set: ο ήχος και το μήκος του σε beats
        int n = 0; std::vector<std::vector<float>> v; flow::AudioLoop::Timing before, after;
        e.audioLoop.snapshot (n, v, &before);
        auto x = m.createSetXml (false, true); m.applySet (*x, {}); pump (800);
        OK (sameAudio (2)); e.audioLoop.snapshot (n, v, &after);
        OK (before.beats > 0.0 && std::abs (before.beats - after.beats) < 1e-6 && after.rates.size() == 2 && after.rates == before.rates);
    }
    {   // σε αρχείο set: ο ήχος του Linear πάει στον φάκελο Audio δίπλα του, και γυρίζει από εκεί
        const auto sd = m.sessionFile().getSiblingFile ("sets test"); sd.createDirectory(); const auto f = sd.getChildFile ("A.flowset");
        auto x = m.createSetXml (false, true); x->writeTo (f); m.saveLinearSound (f); for (int i = 0; i < 50 && m.sessionWriter.getNumJobs() > 0; ++i) pump (100); OK (sd.getChildFile ("Audio").getNumberOfChildFiles (File::findFiles) == 1);
        m.newEmptySet(); pump (300); m.loadSetFile (f); OK (e.linear.getSound() == nullptr); pump (900); OK (e.linear.getSound() != nullptr);
        sd.deleteRecursively();
    }
    pump (400); OK (sounds() == 1); OK (files() == 2);                     // του αντιγράφου και του τωρινού· τα παλιά σβήστηκαν
    m.newEmptySet(); OK (e.linear.length() <= 0.0); pump (7000);
    OK (files() == 1 && m.hasSessionBackup());          // άδειο set: μένει μόνο ο ήχος του αντιγράφου
    {   // κόστος στο κύριο νήμα με γεμάτο πλέγμα και 4 στρώσεις των 60 δλ
        flow::LoopSlot x; x.nLayers = 1; x.beats = 32.0; x.lbeats[0] = 32.0; for (int i = 0; i < 400; ++i) { x.layers[0].push_back ({ i * 0.08, true, 40 + i % 20, 100 }); x.layers[0].push_back ({ i * 0.08 + 0.05, false, 40 + i % 20, 0 }); }
        for (int b = 0; b < 12; ++b) for (int r = 0; r < 8; ++r) e.setSlot (b, r, x);
        std::vector<std::vector<float>> big (4, std::vector<float> (48000 * 60 * 2, 0.25f));
        OK (e.audioLoop.restore (48000 * 60, big));
        auto t = Time::getMillisecondCounterHiRes(); m.saveSession (false); const double a = Time::getMillisecondCounterHiRes() - t; m.flushSession();
        t = Time::getMillisecondCounterHiRes(); m.saveSession (false); const double b = Time::getMillisecondCounterHiRes() - t; m.flushSession();
        t = Time::getMillisecondCounterHiRes(); (void) e.loopsFingerprint(); const double c = Time::getMillisecondCounterHiRes() - t;
        std::printf ("κόστος: πρώτη αποθήκευση με νέο ήχο %.0f ms, επόμενες %.0f ms, αποτύπωμα %.2f ms, session %d KB\n", a, b, c, (int) (m.sessionFile().getSize() / 1024));
    }
    std::printf ("check: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
}
