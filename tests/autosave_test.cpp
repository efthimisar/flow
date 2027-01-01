// Αυτόματη αποθήκευση με λούπες, σε ολόκληρη την εφαρμογή (Linux, ψεύτικα plugins). Τρέχει σε δύο βήματα με το ίδιο HOME:
//   autosave_test play   γράφει λούπες, πλακίδια και Rec Audio-In loop, περιμένει την αυτόματη αποθήκευση και «κολλάει» (_exit χωρίς κλείσιμο)
//   autosave_test quit   ανοίγει ξανά, επαναφέρει, αλλάζει μία λούπα και κλείνει κανονικά αμέσως μετά
//   autosave_test check  ανοίγει ξανά και ελέγχει ότι σώθηκαν όλα
//   autosave_test block  η οθόνη Block του S88: τα 8 knobs, το βελάκι, ο encoder
//   autosave_test list   η λίστα plugins του S88: ο τοίχος
//   autosave_test fx     οι οθόνες FX και MIDI FX του S88
//   autosave_test rings  η οθόνη Orb Rings του S88
//   autosave_test settings   οι ρυθμίσεις, το Light / Dark και οι αλυσίδες των εφέ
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

struct OwnFormat : public juce::AudioPluginFormat   // «φορτώνει» OwnPlug, για τα εφέ που διαλέγεις από τη λίστα
{
    juce::String getName() const override { return "Own"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String& f) override { return f.startsWith ("own:"); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& f) override { return f; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback cb) override { cb (std::make_unique<OwnPlug> (d.name, std::initializer_list<int> { 1, 2 }), {}); }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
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
    if (mode == "block")
    {
        auto put = [&] (int i, const char* n) { e.swapPlugin (i, std::unique_ptr<AudioPluginInstance> (new OwnPlug (n, { 1, 2 })), false); e.setZone (i, 36 + (i % 6) * 12, 47 + (i % 6) * 12); };
        put (0, "Plug 1"); put (1, "Plug 2"); put (2, "Plug 3"); put (6, "Plug 7");
        pump (60);
        auto go = [&] (int c, int v = 1) { m.handleS88Control (c, v); };
        auto knob = [&] (int k, int d) { for (int i = 0; i < 16; ++i) go (200 + k, d * 16); };                // 16 * 16 = ένα τέταρτο της στροφής
        auto tap5 = [&] { go (304); go (304, 0); };
        auto sig = [&] { const auto a = m.s88BlockSig(); Image l (Image::RGB, 480, 272, true), r (Image::RGB, 480, 272, true); Graphics gl (l), g2 (r); m.drawS88Block (gl, g2); return a; };
        m.selectBlock (0); e.followBlock[0] = 1;
        OK (m.s88BlockOpen() && m.s88Row == 0);
        knob (5, 1); OK (e.holdMode[0].load() == 2 && m.s88BlockValue (bkHold, 0) == "Chord"); knob (5, 1); OK (e.holdMode[0].load() == 2); knob (5, -1); OK (e.holdMode[0].load() == 0);
        knob (6, 1); OK (trOctaves (e.transpose[0].load()) == 3); knob (6, -1); OK (e.transpose[0].load() == 0);
        knob (7, 1); OK (e.transpose[0].load() == 3 && m.s88BlockValue (bkKey, 0).startsWith ("D")); knob (7, -1); OK (e.transpose[0].load() == 0);
        const auto before = sig(); for (int k = 0; k < 5; ++k) knob (k, 1); OK (sig() == before);               // τα 5 πρώτα δεν αλλάζουν τίποτα
        go (304); go (204, 30); go (304, 0); OK (m.s88Row == 0);                                                // γύρισε: δεν είναι άγγιγμα
        tap5(); OK (m.s88Row == 1 && sig() != before);
        go (205, 20); OK (e.followPolyBlock[0].load() == 0);                                                    // ένα μικρό σκούντημα δεν αλλάζει τίποτα
        knob (5, 1); OK (e.followBlock[0].load() == 1 && e.followPolyBlock[0].load() == 1 && e.mfBlock.load() == -1 && m.s88BlockValue (bkFollow, 0) == "Poly");   // το FOLLOW δεν φτάνει στο Master
        knob (5, -1); knob (5, -1); OK (e.followBlock[0].load() == 0 && e.followPolyBlock[0].load() == 0); knob (5, 1); OK (e.followBlock[0].load() == 1);
        knob (6, 1); OK (e.mfBlock.load() == 0 && m.s88BlockValue (bkMaster, 0) == "On" && m.s88BlockValue (bkFollow, 0).toUTF8()[0] != 'O');
        { const int p0 = e.followPolyBlock[0].load(), f0 = e.followBlock[0].load(); knob (5, -1); OK (e.followPolyBlock[0].load() == p0 && e.followBlock[0].load() == f0); }   // στο Master το FOLLOW δεν αλλάζει
        knob (6, -1); OK (e.mfBlock.load() == -1 && m.s88BlockValue (bkMaster, 0) == "Off"); e.mfBlock = 1; knob (6, -1); OK (e.mfBlock.load() == 1); e.mfBlock = -1;   // το Off εδώ δεν σβήνει το Master άλλου block
        knob (7, 1); OK (e.liveSilent[0].load() == 0); knob (7, -1); OK (e.liveSilent[0].load() == 1); knob (7, 1);
        tap5(); OK (m.s88Row == 2);
        knob (5, 1); OK (e.curveMode[0].load() == 3); knob (5, -1); OK (e.curveMode[0].load() == 0);
        knob (6, 1); OK (e.repeatMode[0].load() == 2); knob (6, -1); OK (e.repeatMode[0].load() == 0);
        knob (7, 1); OK (e.isSp (0) && m.s88BlockValue (bkSpecial, 0) == "On"); sig(); knob (7, 1); OK (e.isSp (0)); knob (7, -1); OK (! e.isSp (0)); knob (7, -1); OK (! e.isSp (0));
        tap5(); OK (m.s88Row == 3 && m.s88BlockWhat (7) == -1);
        knob (5, 1); OK (e.followAuto.load() == 0 && e.followType.load() == 1); knob (5, -1); OK (e.followAuto.load() == 1);
        knob (6, 1); OK (e.isAs (0) && e.asPct[0].load() > 5); knob (6, -1); knob (6, -1); OK (! e.isAs (0) && e.lo[0].load() == 36 && e.hi[0].load() == 47);
        { const auto a = sig(); knob (7, 1); OK (sig() == a); }                                                // η άδεια θέση
        tap5(); OK (m.s88Row == 0);
        // επιλογή block, set και +
        go (100, -1); OK (m.selected == 0); go (100, 1); OK (m.selected == 1); go (100, 1); go (100, 1); OK (m.selected == -1 && m.s88Cursor() == 3); sig();
        knob (5, 1); OK (e.holdMode[0].load() == 0 && e.holdMode[1].load() == 0 && e.holdMode[2].load() == 0);  // στο + τα knobs δεν κάνουν τίποτα
        go (100, 1); go (100, 1); go (100, 1); OK (m.selected == 6 && e.activeSet.load() == 1); pump (100); OK (m.selected == 6);
        go (100, 1); pump (100); OK (m.selected == -1 && m.s88Cursor() == 7 && e.activeSet.load() == 1);        // ο timer δεν τραβάει αλλού
        go (2); OK (m.selected == 1 && e.activeSet.load() == 0); go (3); OK (m.s88Cursor() == 7); go (2); go (4); OK (m.selected == 0);
        // νέο block σε συγκεκριμένο +, ακύρωση, ζώνη
        for (int i = 0; i < 4; ++i) go (100, 1); OK (m.s88Cursor() == 4); go (1); OK (e.pendingBlock() == 4 && ! m.s88BlockOpen()); sig();
        go (100, 1); OK (e.pendingBlock() == 4); go (1, 0); OK (e.pendingBlock() == 4); go (1); OK (e.pendingBlock() < 0 && ! m.isEmptyZone (4) && m.s88Cursor() == 4);
        go (1); OK (e.pendingBlock() == 4); e.zoneFirst[4] = 84; e.zoneState[4] = 2; sig(); e.setZone (4, 84, 95); OK (m.isEmptyZone (4) && m.s88Cursor() == 4 && m.s88SlotName (4).contains ("C6")); sig();
        go (4); go (4); go (4); OK (m.selected == 1);
        // ενέργειες
        go (1); OK (m.s88Act == MainComponent::actZone && m.isActive (1)); sig(); go (100, -1); OK (m.s88Act == -1 && m.selected == 1);
        go (1); go (1); OK (e.pendingBlock() == 1 && m.s88Act == -1); go (1); OK (e.pendingBlock() < 0 && e.lo[1].load() == 48 && e.hi[1].load() == 59 && m.isActive (1));   // ακύρωση: μένει η παλιά ζώνη
        go (1); for (int i = 0; i < 6; ++i) go (100, 1); OK (m.s88Act == MainComponent::actDelete); knob (5, 1); OK (e.holdMode[1].load() == 0);
        go (1); OK (m.isActive (1) && m.s88RemoveArmUntil != 0); m.selectBlock (0); go (1); OK (m.isActive (0) && m.isActive (1) && m.s88Act == MainComponent::actZone);   // οπλισμένο DELETE δεν περνάει σε άλλο block
        tap5(); OK (m.s88Act == -1 && m.s88Row == 0);
        go (1); go (100, 1); go (100, 1); OK (m.s88Act == MainComponent::actMove);
        go (2); OK (m.s88ShownNumber (0) == 2); sig(); go (5); OK (m.selected == 1 && m.s88Act == MainComponent::actMove);
        go (2); go (2); OK (m.s88Pend[0] == 1); pump (800); OK (m.s88Pend[1] == 2 && m.s88PendCount() == 3); go (100, 1); OK (m.s88Act == MainComponent::actDelete && m.s88PendCount() == 0);   // έφυγε από το MOVE χωρίς πάτημα
        m.selectBlock (2); go (1); for (int i = 0; i < 3; ++i) go (100, 1); go (1); go (1); pump (60); OK (! m.isActive (2) && m.isActive (0) && m.isActive (1) && m.s88Act == -1); sig();
        // ---- το ίδιο μενού στον Mac: ο αριθμός πάνω από τα πλήκτρα ----
        {
            auto& k = m.keyboardView;
            m.setVisible (true); m.setSize (1400, 860); put (2, "Plug 3"); m.selectBlock (0); pump (60);
            auto paint = [&] { Image im (Image::RGB, k.getWidth(), k.getHeight(), true); Graphics g (im); k.paint (g); };
            auto ev = [&] (Point<float> p, Point<float> from, int clicks) { return MouseEvent (Desktop::getInstance().getMainMouseSource(), p, ModifierKeys::leftButtonModifier, MouseInputSource::defaultPressure, 0, 0, 0, 0, &k, &k, Time::getCurrentTime(), from, Time::getCurrentTime(), clicks, p != from); };
            auto press = [&] (Point<float> p, int clicks = 1) { k.mouseDown (ev (p, p, clicks)); k.mouseUp (ev (p, p, clicks)); paint(); };
            auto tile = [&] (int i, int clicks = 1) { press (k.menuRect[(size_t) i].getCentre(), clicks); };
            auto drag = [&] (int i, float dy) { const auto p = k.menuRect[(size_t) i].getCentre(); k.mouseDown (ev (p, p, 1)); k.mouseDrag (ev (p.translated (0, dy * 0.5f), p, 1)); k.mouseDrag (ev (p.translated (0, dy), p, 1)); k.mouseUp (ev (p.translated (0, dy), p, 1)); paint(); };
            auto val = [&] (int w) { return m.s88BlockValue (w, 0); };
            e.followBlock[0] = e.followPolyBlock[0] = 0; e.mfBlock = -1;
            paint(); press (k.numRect[0].getCentre()); OK (k.expanded == 0 && ! k.menuBg.isEmpty() && k.menuRect[14].getRight() < (float) k.getWidth());
            tile (bkHold); OK (val (bkHold) == "Note"); tile (bkHold); OK (val (bkHold) == "Chord"); tile (bkHold); OK (val (bkHold) == "Off");
            drag (bkHold, -30); OK (val (bkHold) == "Chord"); drag (bkHold, 60); OK (val (bkHold) == "Off");
            tile (bkOct); OK (val (bkOct) == "+1"); tile (bkOct, 2); OK (val (bkOct) == "0"); drag (bkOct, 30); OK (val (bkOct) == "-2"); tile (bkOct, 2); OK (val (bkOct) == "0");
            tile (bkKey); OK (e.transpose[0].load() == 1); tile (bkKey, 2); OK (e.transpose[0].load() == 0); drag (bkKey, -30); OK (e.transpose[0].load() == 2); tile (bkKey, 2);
            tile (bkFollow); OK (val (bkFollow) == "On"); tile (bkFollow); OK (val (bkFollow) == "Poly"); tile (bkFollow); OK (val (bkFollow) == "Off");
            tile (bkMaster); OK (e.mfBlock.load() == 0 && m.s88BlockPlain (bkFollow, 0)); tile (bkFollow); OK (e.followBlock[0].load() == 0); tile (bkMaster); OK (e.mfBlock.load() == -1);
            tile (bkLive); OK (val (bkLive) == "Silent"); tile (bkLive); OK (val (bkLive) == "On");
            tile (bkCurve); OK (val (bkCurve) == "2"); for (int i = 1; i < flow::numCurves; ++i) tile (bkCurve); OK (val (bkCurve) == "1");
            tile (bkRepeat); OK (val (bkRepeat) == "Once"); tile (bkRepeat); OK (val (bkRepeat) == "Hold"); tile (bkRepeat); OK (val (bkRepeat) == "Loop");
            tile (bkSpecial); OK (e.isSp (0) && val (bkSpecial) == "On" && k.expanded == 0); tile (bkLive); OK (e.liveSilent[0].load() == 0); tile (bkSpecial); OK (! e.isSp (0));
            tile (bkScale); OK (e.followAuto.load() == 0 && e.followType.load() == 0); tile (bkScale); OK (e.followType.load() == 1); tile (bkScale); OK (e.followAuto.load() == 1);
            tile (bkAssist); OK (e.isAs (0)); { const int p0 = e.asPct[0].load(); drag (bkAssist, 13); OK (e.asPct[0].load() == p0 - 10); } tile (bkCount); OK (e.pendingBlock() < 0); tile (bkAssist); OK (! e.isAs (0) && e.lo[0].load() == 36);
            tile (bkCount); OK (e.pendingBlock() == 0); m.s88ZoneCancel(); paint(); if (k.expanded != 0) press (k.numRect[0].getCentre());
            tile (bkCount + 3); OK (m.isActive (0) && k.armedBlock == 0); k.armedUntil = 0; tile (bkCount + 3); OK (m.isActive (0)); k.armedBlock = -1;   // πέρασαν τα 3 δλ: θέλει πάλι δύο
            { int from = -1, to = -1; auto keep = k.onMoveBlock; k.onMoveBlock = [&] (int a, int b) { from = a; to = b; };
              const auto other = [&] { return Point<float> ((k.spans[1].l + k.spans[1].r) * 0.5f, k.keysY + 50.0f); };
              tile (bkCount + 2); OK (k.moveFrom == 0); tile (bkCount + 2); OK (k.moveFrom == -1); press (other()); OK (from == -1 && m.selected == 1);   // ακύρωση: το πλήκτρο απλώς διαλέγει block
              m.selectBlock (0); paint(); press (k.numRect[0].getCentre()); tile (bkCount + 2); press (other()); OK (from == 0 && to == 1 && k.expanded == -1 && m.selected == 0); k.onMoveBlock = keep; }
            m.swapBlockNumbers (0, 6); OK (m.isActive (0) && m.isActive (6) && m.s88PendCount() == 0);   // άλλο set: δεν γίνεται
            { const int l0 = e.lo[0].load(), l1 = e.lo[1].load(); OK (l0 != l1); m.swapBlockNumbers (0, 1); OK (m.s88PendCount() == 0 && m.pendingSelect == 1 && m.loadingSlots.contains (0) && m.loadingSlots.contains (1)); pump (200); }   // τα ψεύτικα plugins δεν ξαναφορτώνουν
            put (2, "Plug 3"); m.selectBlock (2); paint(); press (k.numRect[2].getCentre()); OK (k.expanded == 2); tile (bkCount + 3); tile (bkCount + 3); pump (60); OK (! m.isActive (2) && k.expanded == -1);
            for (int w : { 900, 1100, 2000 }) { m.setSize (w, 860); pump (60); put (1, "Plug 2"); m.selectBlock (1); k.expanded = 1; paint(); OK (k.menuRect[0].getX() > 0 && k.menuRect[14].getRight() <= (float) k.getWidth()); }
        }
        std::printf ("block: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
    if (mode == "list")   // η λίστα plugins του S88: τοίχος, τα αγαπημένα πρώτα
    {
        auto& l = m.loopsView.getList();
        auto go = [&] (int c) { m.handleS88Control (c, 1); m.handleS88Control (c, 0); pump (25); };   // τα πλακίδια πατιούνται ασύγχρονα
        auto turn = [&] (int d) { m.handleS88Control (100, d); };
        auto draw = [&] { Image a (Image::RGB, 480, 272, true), b (Image::RGB, 480, 272, true); Graphics gl (a), g2 (b); m.drawS88Wall (gl, g2); m.drawS88Strip (gl, 0, m.s88ListTab, m.s88ListBlock); m.drawS88Strip (g2, 1, m.s88ListTab, m.s88ListBlock); };
        m.knownPlugins.clear();
        for (int i = 0; i < 40; ++i)
        {
            PluginDescription d; d.name = "Plug " + String (i + 10); d.pluginFormatName = "VST3"; d.fileOrIdentifier = "/x/" + d.name + ".vst3"; d.uniqueId = i + 1;
            d.isInstrument = i < 30; d.numInputChannels = i < 30 ? 0 : 2; d.numOutputChannels = 2; m.knownPlugins.addType (d);
        }
        StringArray favs; int nf = 0;
        for (const auto& d : m.knownPlugins.getTypes()) if (d.isInstrument && (d.uniqueId & 1) != 0) { favs.add (d.createIdentifierString()); ++nf; }
        OK (nf == 15); m.favPlugins = favs;
        m.selectBlock (-1); go (100); go (1); OK (e.pendingBlock() >= 0); const int b = e.pendingBlock(); e.setZone (b, 60, 71); OK (m.isEmptyZone (b));
        go (1); OK (l.isVisible() && m.s88ListTab == 1 && m.s88ListBlock == b); draw();
        OK (l.wall().size() >= 30 && l.isFav (l.wall()[14]) && ! l.isFav (l.wall()[15]) && l.getItems()[l.wall()[15]] == "Plug 11" && l.getItems()[l.wallItem()] == "Plug 10");                                  // τα αγαπημένα πρώτα, μετά τα άλλα
        turn (-1); OK (l.getItems()[l.wallItem()] == "Plug 10"); turn (1); OK (l.getItems()[l.wallItem()] == "Plug 12"); go (5); OK (l.getItems()[l.wallItem()] == "Plug 14"); go (4); OK (l.getItems()[l.wallItem()] == "Plug 12");
        go (2); OK (l.getItems()[l.wallItem()] == "Plug 12"); go (3); OK (l.wallPos (l.wall()) == 9); draw(); go (3); OK (l.wallPos (l.wall()) == 17); go (2); go (2); OK (l.wallPos (l.wall()) == 1);
        for (int i = 0; i < 7; ++i) turn (1); go (4); OK (l.wallPos (l.wall()) == 7); go (41); OK (l.wall().size() >= 30 && ! l.isFav (l.wallItem()) && m.favPlugins.size() == 14 && l.getItems()[l.wallItem()] == "Plug 24" && l.wallPos (l.wall()) >= 14); go (41); OK (m.favPlugins.size() == 15 && l.wallPos (l.wall()) == 7); go (3); OK (l.wallPos (l.wall()) == 15); const int all = (int) l.wall().size(); for (int i = 0; i < 60; ++i) turn (1); OK (l.wallPos (l.wall()) == all - 1); go (3); OK (l.wallPos (l.wall()) == all - 1); draw();
        go (36); OK (! l.isVisible() && m.isEmptyZone (b) && e.pendingBlock() < 0);                              // VST ξανά = κλείσιμο, η ζώνη μένει
        go (36); OK (l.isVisible() && l.wallPos (l.wall()) == 0); go (35); OK (! l.isVisible() && e.pendingBlock() < 0);   // Block: πίσω στα blocks, χωρίς νέο block
        go (36); go (39); OK (! l.isVisible() && m.s88RingsOpen); go (35); OK (! m.s88RingsOpen && e.pendingBlock() < 0);
        m.favPlugins.clear(); m.s88WallTop = 0; go (36); OK (l.wall().size() >= 30); for (int i = 0; i < 3; ++i) go (3); OK (l.wallPos (l.wall()) == 24 && m.s88WallTop >= 0); draw(); OK (m.s88WallTop == 2); go (36);   // χωρίς αγαπημένα: όλα
        e.swapPlugin (1, std::unique_ptr<AudioPluginInstance> (new OwnPlug ("Synth", { 1, 2 })), false); e.setZone (1, 36, 47); pump (60); m.selectBlock (1);
        go (38); OK (! l.isVisible() && m.s88Chain == 3); go (1); OK (l.isVisible() && m.s88ListTab == 3 && m.s88ListBlock == 1); draw(); go (38); OK (! l.isVisible() && m.s88Chain == 3);
        go (1); go (37); OK (! l.isVisible() && m.s88Chain == 2); go (1); OK (l.isVisible() && m.s88ListTab == 2); draw(); go (35); OK (! l.isVisible() && m.s88Chain == 0 && e.pendingBlock() < 0);
        go (1); turn (1); go (1); OK (l.isVisible() && m.s88ListTab == 1 && m.s88ListBlock == 1);               // SWAP
        int picked = -1; StringArray n; for (int i = 0; i < 20; ++i) n.add ("P" + String (i)); l.open ("VST", "instruments", Colours::white, n, n, [&] (int i) { picked = i; }, [] {}, [] {});
        go (3); turn (1); go (1); OK (picked == 9 && ! l.isVisible());
        l.open ("VST", "instruments", Colours::white, {}, {}, [&] (int) { picked = -2; }, [] {}, [] {}); turn (1); go (3); draw(); go (1); OK (picked == 9); l.close();
        std::printf ("list: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
    if (mode == "fx")   // οι οθόνες FX και MIDI FX του S88
    {
        auto& l = m.loopsView.getList();
        auto go = [&] (int c) { m.handleS88Control (c, 1); m.handleS88Control (c, 0); pump (25); };
        auto turn = [&] (int d) { m.handleS88Control (100, d); };
        auto sig = [&] { const auto a = m.s88ChainSig(); Image x (Image::RGB, 480, 272, true), y (Image::RGB, 480, 272, true); Graphics gl (x), g2 (y); m.drawS88Chain (gl, g2); m.drawS88Strip (gl, 0, m.s88Chain, m.selected); m.drawS88Strip (g2, 1, m.s88Chain, m.selected); return a; };
        auto chain = [&] (int b = 0) { String s; for (int i = 0; i < e.numFx (b); ++i) s += e.getFx (b, i)->getName(); return s; };
        {   // xvfb χωρίς window manager: τα παράθυρα των plugins βγάζουν BadAtom, που αλλιώς κλείνει το πρόγραμμα
            static DynamicLibrary x11 ("libX11.so.6"); using Fn = int (*) (void*, void*);
            if (auto* set = reinterpret_cast<Fn (*) (Fn)> (x11.getFunction ("XSetErrorHandler"))) set ([] (void*, void*) { return 0; });
        }
        m.formatManager.addFormat (std::make_unique<OwnFormat>());
        m.knownPlugins.clear();
        for (int i = 0; i < 9; ++i) { PluginDescription d; d.name = String::charToString ((juce_wchar) ('A' + i)); d.pluginFormatName = "Own"; d.fileOrIdentifier = "own:" + d.name; d.uniqueId = i + 1; d.numInputChannels = d.numOutputChannels = 2; if (i == 8) d.category = "midi"; m.knownPlugins.addType (d); }
        auto pick = [&] (const char* n) { for (int i = 0; i < 20 && l.getItems()[l.wallItem()] != n; ++i) turn (1); OK (l.getItems()[l.wallItem()] == n); go (1); pump (80); };
        m.selectBlock (-1); go (38); OK (m.s88Chain == 0);                                                      // χωρίς block δεν ανοίγει
        for (int i = 0; i < 2; ++i) { e.swapPlugin (i, std::unique_ptr<AudioPluginInstance> (new OwnPlug ("Synth", { 1, 2 })), false); e.setZone (i, 36 + i * 12, 47 + i * 12); }
        pump (60); m.selectBlock (0);
        go (38); OK (m.s88ChainOpen() && ! m.s88BlockOpen() && m.s88FxCur == 0); sig();
        go (1); OK (l.isVisible()); pick ("A"); OK (chain() == "A" && ! l.isVisible() && m.s88ChainOpen());
        for (const char* n : { "B", "C", "D", "E" }) { for (int i = 0; i < 9; ++i) turn (1); go (1); OK (l.isVisible()); pick (n); }
        OK (chain() == "ABCDE"); sig();
        for (int i = 0; i < 9; ++i) turn (-1); OK (m.s88FxCur == 0); go (3); OK (m.s88FxCur == 4); go (2); OK (m.s88FxCur == 0); turn (1); go (3); OK (m.s88FxCur == 5); go (2); OK (m.s88FxCur == 1); go (4); go (5); OK (m.s88FxCur == 1);
        const int held = e.holdMode[0].load(); for (int i = 0; i < 16; ++i) m.handleS88Control (205, 16); OK (e.holdMode[0].load() == held);   // τα knobs δεν πειράζουν το block
        go (1); OK (m.s88FxAct == MainComponent::fxOpen); auto a = sig(); turn (-1); OK (m.s88FxAct == -1 && m.s88FxCur == 1 && sig() != a);
        m.pluginWindows.clear(); go (1); go (1); OK (m.pluginWindows.count (e.getFx (0, 1)) == 1 && m.panelIndex == 1); go (1); OK (m.pluginWindows.count (e.getFx (0, 1)) == 0);   // OPEN ανοίγει και κλείνει
        turn (1); turn (1); OK (m.s88FxAct == MainComponent::fxMove); go (2); go (2); OK (m.s88FxTo == 3 && chain() == "ABCDE" && m.s88ChainAt (1) == 2 && m.s88ChainAt (3) == 1); a = sig(); go (1); OK (chain() == "ACDBE" && m.s88FxCur == 3 && m.s88FxTo < 0 && sig() != a);
        for (int i = 0; i < 9; ++i) go (3); OK (m.s88FxTo == 0 && m.s88ChainAt (0) == 3 && m.s88ChainAt (3) == 2 && m.s88ChainAt (4) == 4); turn (1); OK (m.s88FxTo < 0 && chain() == "ACDBE");   // έφυγε χωρίς πάτημα
        turn (-1); for (int i = 0; i < 9; ++i) go (3); go (1); OK (chain() == "BACDE" && m.s88FxCur == 0);
        turn (-1); OK (m.s88FxAct == MainComponent::fxSwap); go (1); OK (l.isVisible()); pick ("F"); OK (chain() == "FACDE" && m.s88FxCur == 0);
        turn (1); turn (1); OK (m.s88FxAct == MainComponent::fxDelete); go (1); OK (chain() == "FACDE"); sig(); m.selectBlock (1); sig(); OK (m.s88FxAct == -1 && m.s88FxCur == 0 && m.s88ChainOpen()); m.selectBlock (0); sig();
        go (1); turn (1); turn (1); turn (1); go (1); turn (-1); turn (1); go (1); OK (chain() == "FACDE"); go (1); pump (40); OK (chain() == "ACDE" && m.s88FxAct == -1);
        for (const char* n : { "F", "G", "H", "B" }) { for (int i = 0; i < 9; ++i) turn (1); go (1); pick (n); }
        OK (e.numFx (0) == 8); for (int i = 0; i < 9; ++i) turn (1); OK (m.s88FxCur == 7); go (1); OK (m.s88FxAct == MainComponent::fxOpen && ! l.isVisible()); sig();   // γεμάτη: χωρίς +
        go (37); OK (m.s88Chain == 2 && m.s88FxCur == 0 && m.s88FxAct == -1); sig(); go (1); OK (l.isVisible() && m.s88ListTab == 2); pick ("I"); OK (e.getMidiFx (0) != nullptr); turn (1); OK (m.s88FxCur == 0);
        go (1); turn (1); turn (1); OK (m.s88FxAct == MainComponent::fxDelete); sig(); turn (-1); OK (m.s88FxAct == MainComponent::fxSwap); go (1); OK (l.isVisible()); pick ("A"); OK (e.getMidiFx (0)->getName() == "A");
        turn (1); go (1); go (1); OK (e.getMidiFx (0) == nullptr && e.numFx (0) == 8);
        go (37); OK (m.s88Chain == 0 && m.s88BlockOpen()); go (38); go (35); OK (m.s88Chain == 0 && e.pendingBlock() < 0); go (35); OK (e.pendingBlock() >= 0);   // Block: πίσω, και μετά νέο block
        std::printf ("fx: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
    if (mode == "settings")   // οι ρυθμίσεις, το Light / Dark και οι αλυσίδες των εφέ, με πατήματα ποντικιού
    {
        { static DynamicLibrary x11 ("libX11.so.6"); using Fn = int (*) (void*, void*); if (auto* set = reinterpret_cast<Fn (*) (Fn)> (x11.getFunction ("XSetErrorHandler"))) set ([] (void*, void*) { return 0; }); }
        auto put = [&] (int i, const char* n) { e.swapPlugin (i, std::unique_ptr<AudioPluginInstance> (new OwnPlug (n, { 1, 2 })), false); e.setZone (i, 36 + (i % 6) * 12, 47 + (i % 6) * 12); };
        put (0, "Prisma Synth");
        const File sets = m.setsDir(); sets.createDirectory(); m.currentSetName = "Sunday";
        for (auto* q : { "Bells", "Slow four", "Improv 3", "Night drive", "Kalimba", "Sunday" }) { m.settingsScreen.host.saveSetNamed (q); }
        put (1, "Wave Drum"); put (2, "Serum 2"); m.selectBlock (0);
        auto fx = [&] (int t, const char* n) { e.addFx (t, std::unique_ptr<AudioPluginInstance> (new OwnPlug (n, { 1, 2 }))); };
        for (auto* q : { "Echo Tape", "Hall", "Comp" }) fx (0, q);
        fx (-2, "Comp"); fx (-1, "EQ"); fx (-1, "Limiter");
        auto& s = m.settingsScreen; using S = SettingsScreen;
        for (auto* n : { "Diva", "Spire", "Serum 2 FX", "Cthulhu" }) { PluginDescription d; d.name = n; d.pluginFormatName = "VST3"; d.fileOrIdentifier = n; m.knownPlugins.addType (d); }
        m.setSize (1097, 782); pump (50);
        m.setDark (true);
        auto shot = [&] { pump (30); m.createComponentSnapshot (m.getLocalBounds()); };   // ζωγραφίζει τα πάντα
        // πάτημα σε κουμπί: το κέντρο του, στην ίδια διαδρομή με το ποντίκι
        auto click = [&] (int x, int y) { const Point<float> p ((float) x, (float) y); const MouseEvent ev (Desktop::getInstance().getMainMouseSource(), p, ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, &s, &s, Time::getCurrentTime(), p, Time::getCurrentTime(), 1, false); s.mouseDown (ev); s.mouseUp (ev); };
        auto find = [&] (std::function<bool (juce::Rectangle<int>)> f) { juce::Image im (juce::Image::RGB, s.getWidth(), s.getHeight(), true); { Graphics g (im); s.paint (g); } std::vector<juce::Rectangle<int>> v; for (auto& h : s.hits) if (f (h.r)) v.push_back (h.r); return v; };
        m.folderTile.onClick(); OK (s.isVisible() && s.page == S::Sets);
        for (int pass = 0; pass < 2; ++pass)
        {
            m.setSize (pass ? 880 : 1097, pass ? 662 : 782); pump (40);
            for (int i = 0; i < 7; ++i) { auto nav = find ([] (auto r) { return r.getX() == 18; }); OK (nav.size() == 8); click (nav[(size_t) i].getCentreX(), nav[(size_t) i].getCentreY()); OK ((int) s.page == i); shot(); }
        }
        m.setSize (1097, 782); pump (30);
        // Light / Dark από τη σελίδα View
        OK (hobby::dark); auto th = find ([] (auto r) { return r.getWidth() == 212; }); OK (th.size() == 2); click (th[0].getCentreX(), th[0].getCentreY()); OK (! hobby::dark); OK (! m.properties.getUserSettings()->getBoolValue ("dark", true));
        click (th[1].getCentreX(), th[1].getCentreY()); OK (m.properties.getUserSettings()->getBoolValue ("dark", false)); m.setDark (false);
        // Effects: διάλεξε, μετακίνησε, σβήσε, και στις τρεις αλυσίδες
        s.showPage (S::Effects); auto names = [&] (int t) { String r; for (int i = 0; i < e.numFx (t); ++i) r << e.getFx (t, i)->getName() << ","; return r; };
        auto chips = [&] { return find ([] (auto r) { return r.getX() >= 226 && r.getHeight() == 42; }); }; auto acts = [&] { return find ([] (auto r) { return r.getX() >= 226 && r.getHeight() == 32; }); };
        auto c = chips(); OK (c.size() == 11); auto hit = [&] (juce::Rectangle<int> r) { click (r.getCentreX(), r.getCentreY()); };
        hit (c[2]); OK (s.fxSel == 0); shot(); auto a = acts(); OK (a.size() == 4); hit (a[2]); OK (s.fxMoving); c = chips(); hit (c[4]); OK (names (0) == "Hall,Comp,Echo Tape,"); OK (s.fxSel == 2);
        a = acts(); hit (a[3]); OK (e.numFx (0) == 3); a = acts(); hit (a[3]); OK (names (0) == "Hall,Comp,"); OK (s.fxSel == -1);
        c = chips(); hit (c[8]); OK (s.fxTarget == -1 && s.fxSel == 1); a = acts(); hit (a[2]); c = chips(); hit (c[7]); OK (names (-1) == "Limiter,EQ,");
        c = chips(); hit (c[5]); a = acts(); OK (a.size() == 3); hit (a[2]); a = acts(); hit (a[2]); OK (e.numFx (-2) == 0);
        c = chips(); hit (c[6]); hit (c[6]); pump (30); OK (m.panelMode == panelInstrument); OK (m.pluginWindows.size() == 1 || e.getFx (-1, 0)->hasEditor() == false);
        for (int i = 0; i < 6; ++i) fx (0, "A rather long effect name"); shot(); OK (e.numFx (0) == 8);
        c = chips(); hit (c[11]); OK (true); s.close(); m.folderTile.onClick(); s.showPage (S::Effects);
        // το + ανοίγει τη λίστα των plugins πάνω στην οθόνη
        c = chips(); hit (c.back()); pump (30); OK (! s.isVisible()); OK (m.loopsView.getList().isVisible()); m.loopsView.getList().close();
        // χωρίς S88: VST, MIDI FX και FX από τα κουμπιά αριστερά και από το Effects (block 0: το instrument, κενή θέση MIDI FX)
        s.close(); while (e.numFx (0) > 1) m.removeFxAt (0, e.numFx (0) - 1);
        m.refreshAll(); OK (m.mfxTile.getRight() < m.fxTile.getX() && m.motionTile.getRight() < m.recTile.getX());
        m.mfxTile.onClick(); pump (30); OK (m.loopsView.getList().isVisible()); m.loopsView.getList().close();
        e.setMidiFx (0, std::unique_ptr<AudioPluginInstance> (new OwnPlug ("Stepic", { 1, 2 })));
        m.mfxTile.onClick(); pump (30); OK (m.panelMode == panelMidiFx); m.fxTile.onClick(); pump (30); OK (m.panelMode == panelFx && ! s.isVisible());
        m.vstTile.onClick(); pump (30); OK (m.panelMode == panelInstrument);
        fx (0, "Hall"); m.fxTile.onClick(); OK (s.isVisible() && s.page == S::Effects);
        c = chips(); hit (c[1]); OK (s.fxTarget == -3); a = acts(); OK (a.size() == 3); hit (a[2]); OK (e.getMidiFx (0) != nullptr); a = acts(); hit (a[2]); OK (e.getMidiFx (0) == nullptr);
        c = chips(); hit (c[1]); pump (30); OK (! s.isVisible() && m.loopsView.getList().isVisible()); m.loopsView.getList().close();
        m.fxTile.onClick(); c = chips(); hit (c[0]); OK (s.fxTarget == -4); a = acts(); hit (a[1]); pump (30); OK (m.loopsView.getList().isVisible()); m.loopsView.getList().close();
        m.fxTile.onClick(); c = chips(); hit (c[0]); a = acts(); hit (a[2]); OK (e.getPlugin (0) != nullptr); a = acts(); hit (a[2]); pump (30); OK (e.getPlugin (0) == nullptr);
        // Sets: όνομα, διπλό πάτημα στο New, BROWSE από το Jam
        m.folderTile.onClick(); OK (s.page == S::Effects); s.showPage (S::Sets); s.setNaming (true); s.nameEditor.setText ("Fresh"); shot(); s.doSave(); OK (m.currentSetName == "Fresh" && ! s.naming); OK (s.sets().size() == 7);
        s.twice ("new", s.host.newSet); OK (e.getPlugin (1) != nullptr);
        s.close(); s.openLoad(); OK (s.isPicking()); const int p0 = s.pick; s.movePick (1); OK (s.pick == p0 + 1); for (int i = 0; i < 9; ++i) s.movePick (1); OK (s.pick == 6); m.setSize (880, 662); shot(); OK (s.scroll > 0); s.goBack(); OK (! s.isVisible() && ! s.isPicking());
        s.open(); OK (! s.isPicking() && s.page == S::Sets);
        // Control: διάλεξε πεντάλ· Panic· μικρότερο παράθυρο
        s.host.pedalLearn (2); s.showPage (S::Control); shot(); OK (e.pedalLearn.load() == 2); e.cancelLearns();
        s.showPage (S::OrbKnobs); shot(); s.goBack(); OK (s.page == S::Control && s.isVisible()); s.showPage (S::Smart); shot(); s.goBack(); OK (s.page == S::Sound);
        m.setSize (MainComponent::minWinW(), MainComponent::minWinH()); s.showPage (S::Sound); shot(); OK (s.maxScroll > 0);
        e.linear.clear(); std::printf ("settings: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }

    if (mode == "rings")   // η οθόνη Orb Rings του S88
    {
        {   // xvfb χωρίς window manager, όπως στο fx
            static DynamicLibrary x11 ("libX11.so.6"); using Fn = int (*) (void*, void*);
            if (auto* set = reinterpret_cast<Fn (*) (Fn)> (x11.getFunction ("XSetErrorHandler"))) set ([] (void*, void*) { return 0; });
        }
        auto go = [&] (int c) { m.handleS88Control (c, 1); m.handleS88Control (c, 0); };
        auto turn = [&] (int d) { m.handleS88Control (100, d); };
        auto knob = [&] (int k, int d) { for (int i = 0; i < 16; ++i) m.handleS88Control (200 + k, d * 16); };   // ένα τέταρτο της στροφής
        auto sig = [&] { Image x (Image::RGB, 480, 272, true), y (Image::RGB, 480, 272, true); Graphics gl (x), g2 (y); m.drawS88OrbRings (gl, g2); return m.s88RingsSig(); };
        go (39); OK (m.s88RingsOpen && m.s88Ring == 0); sig(); go (1); OK (m.knobStage == 0);                     // χωρίς block δεν γίνεται ανάθεση
        for (int b = 0; b < 2; ++b) { e.swapPlugin (b, std::unique_ptr<AudioPluginInstance> (new OwnPlug ("Synth", { 1, 2, 3, 4, 5 })), false); e.setZone (b, 36 + b * 12, 47 + b * 12); }
        pump (60); m.selectBlock (0); auto* pl = e.getPlugin (0);
        knob (0, -1); OK (m.orbAutoDep[0][0] == 0);                                                              // χωρίς ανάθεση τα knobs δεν κάνουν τίποτα
        turn (-1); OK (m.s88Ring == 0); turn (1); OK (m.s88Ring == 1); for (int i = 0; i < 5; ++i) go (5); OK (m.s88Ring == 3); go (4); go (4); OK (m.s88Ring == 1);
        go (1); OK (m.s88RingLearning (1) && m.pluginWindows.count (pl) == 1); auto a = sig(); go (1); OK (m.knobStage == 0 && sig() != a && m.orbTarget (0, 4) == nullptr);   // δεύτερο πάτημα: ακύρωση
        go (1); turn (1); OK (m.knobStage == 0 && m.s88Ring == 2); turn (-1);                                    // άλλο ring: ακύρωση
        go (1); pump (450); pl->getParameters()[2]->beginChangeGesture(); pl->getParameters()[2]->setValueNotifyingHost (0.4f); pl->getParameters()[2]->endChangeGesture(); pump (150);
        OK (m.orbTarget (0, 4) == pl->getParameters()[2] && m.knobStage == 0); sig();
        OK (orbshapes::depthPercent (m.orbAutoDep[0][1]) == 100); knob (2, 1); OK (orbshapes::depthPercent (m.orbAutoDep[0][1]) == 100); knob (2, -1); OK (orbshapes::depthPercent (m.orbAutoDep[0][1]) == 50);
        for (int i = 0; i < 4; ++i) knob (2, -1); OK (orbshapes::depthPercent (m.orbAutoDep[0][1]) == 0); knob (2, 1); OK (orbshapes::depthPercent (m.orbAutoDep[0][1]) == 50);
        const int sh = m.orbAutoPat[0][1]; go (2); OK (m.orbAutoPat[0][1] != sh); go (3); OK (m.orbAutoPat[0][1] == sh); if (sh < 0) go (2); sig();
        OK (m.orbAutoSpd[0][1] == orbshapes::defaultSpeed); knob (3, 1); OK (m.orbAutoSpd[0][1] == 3); knob (3, 1); OK (m.orbAutoSpd[0][1] == 4); for (int i = 0; i < 4; ++i) knob (3, -1); OK (m.orbAutoSpd[0][1] == 0); sig();
        const int hold = e.holdMode[0].load(); knob (5, 1); OK (e.holdMode[0].load() == hold && m.orbAutoSpd[0][2] == orbshapes::defaultSpeed);
        OK (! m.orbRecArmed); go (39); pump (30); OK (m.orbRecArmed && m.s88RingsOpen); sig(); go (39); pump (30); OK (! m.orbRecArmed);   // ξανά το κουμπί = Rec motion
        m.selectBlock (1); sig(); OK (m.orbTarget (1, 4) == nullptr); m.selectBlock (0);
        go (1); OK (m.s88RingLearning (1)); go (35); OK (! m.s88RingsOpen && m.knobStage == 0 && m.orbTarget (0, 4) != nullptr && e.pendingBlock() < 0);
        std::printf ("rings: %d έλεγχοι, %d αποτυχίες\n", cnt, bad); std::fflush (stdout); _exit (bad ? 1 : 0);
    }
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
    {   // QUANTIZE του S88: δεν κάνει τίποτα· τα παλιά sets απλώνουν τη ζώνη τους στα πλήκτρα που ήταν δεσμευμένα
{ const int v = m.loopsView.view, mf = e.mfBlock.load(); const auto before = e.changeCount.load(); m.handleS88Control (16, 1); m.handleS88Control (16, 0); OK (m.loopsView.view == v && e.mfBlock.load() == mf && e.changeCount.load() == before); }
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
