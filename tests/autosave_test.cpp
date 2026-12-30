// Αυτόματη αποθήκευση με λούπες, σε ολόκληρη την εφαρμογή (Linux, ψεύτικα plugins). Τρέχει σε δύο βήματα με το ίδιο HOME:
//   autosave_test play   γράφει λούπες, πλακίδια και Rec Audio-In loop, περιμένει την αυτόματη αποθήκευση και «κολλάει» (_exit χωρίς κλείσιμο)
//   autosave_test quit   ανοίγει ξανά, επαναφέρει, αλλάζει μία λούπα και κλείνει κανονικά αμέσως μετά
//   autosave_test check  ανοίγει ξανά και ελέγχει ότι σώθηκαν όλα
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
    auto files = [&] { return m.sessionFile().getParentDirectory().findChildFiles (File::findFiles, false, flow::SessionAudio::pattern).size(); };
    const int len = 96000;
    auto audio = [&] (int seed) { std::vector<std::vector<float>> v (2, std::vector<float> ((size_t) len * 2)); Random r (seed); for (auto& a : v) for (auto& x : a) x = r.nextFloat() * 1.6f - 0.8f; return v; };
    auto sameAudio = [&] (int seed) { int n = 0; std::vector<std::vector<float>> got; if (! e.audioLoop.snapshot (n, got) || n != len || got.size() != 2) return false; const auto want = audio (seed); for (size_t l = 0; l < 2; ++l) for (size_t i = 0; i < want[l].size(); ++i) if (std::abs (want[l][i] - got[l][i]) > 1.0f / 30000.0f) return false; return true; };
    auto loop = [] (int note) { flow::LoopSnapshot q; q.beats = 8.0; q.layers = { { { 0.0, true, note, 100 }, { 1.0, false, note, 0 }, { 4.5, true, note + 3, 90 }, { 5.0, false, note + 3, 0 } } }; return q; };
    // τα ψεύτικα plugins δεν ξαναφορτώνονται από περιγραφή: στην επαναφορά ελέγχεται το αρχείο για τις ζωντανές λούπες, και η εφαρμογή για πλακίδια και ήχο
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
        OK (rec (false)); OK (e.linear.length() > 0.0 && ! e.linear.lane (1).midi.empty());
        pump (7500);                                   // κανένα «save»: το βρίσκει μόνο του
        OK (! m.loopsUnsaved()); OK (files() == 1);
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
    {   // και μέσα σε αρχείο set: ο ήχος και το μήκος του σε beats
        int n = 0; std::vector<std::vector<float>> v; flow::AudioLoop::Timing before, after;
        e.audioLoop.snapshot (n, v, &before);
        auto x = m.createSetXml (false, true); m.applySet (*x, {}); pump (800);
        OK (sameAudio (2)); e.audioLoop.snapshot (n, v, &after);
        OK (before.beats > 0.0 && std::abs (before.beats - after.beats) < 1e-6 && after.rates.size() == 2 && after.rates == before.rates);
    }
    pump (400); OK (files() == 2);                     // του αντιγράφου και του τωρινού· τα παλιά σβήστηκαν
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
