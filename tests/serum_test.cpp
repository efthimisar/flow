// Οι σελίδες του Serum 2 (S88Serum.h) με ψεύτικο Serum: serum_test <tests/data/serum_default_state.bin> <φάκελος για εικόνες>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/S88Serum.h"
#include <cstdio>
using namespace juce;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Prm : public HostedAudioProcessorParameter
{
    Prm (int i, String n, float v, std::function<String (float)> t) : id (i), name (n), value (v), text (std::move (t)) {}
    String getParameterID() const override { return String (id); }
    float getValue() const override { return value; }
    void setValue (float v) override { value = v; }
    float getDefaultValue() const override { return 0; }
    String getName (int) const override { return name; }
    String getLabel() const override { return {}; }
    String getText (float v, int) const override { return text ? text (v) : String (roundToInt (v * 100.0f)); }
    float getValueForText (const String&) const override { return 0; }
    int getNumSteps() const override { return steps > 0 ? steps : HostedAudioProcessorParameter::getNumSteps(); }
    int steps = 0;
    int id; String name; float value; std::function<String (float)> text;
};
struct Fake : public AudioPluginInstance
{
    MemoryBlock st; bool reject = false; int sets = 0;
    Prm* add (int id, String n, float v, std::function<String (float)> t = {}) { auto* p = new Prm (id, n, v, std::move (t)); addHostedParameter (std::unique_ptr<HostedAudioProcessorParameter> (p)); return p; }
    void fillInPluginDescription (PluginDescription&) const override {}
    const String getName() const override { return "Serum 2"; }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
    AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; } void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& b) override { b = st; }
    void setStateInformation (const void* d, int n) override { ++sets; if (! reject) st.replaceAll (d, (size_t) n); }
};
static void wave (const File& f, int frames, int kind)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    AudioBuffer<float> b (1, frames * 2048);
    for (int k = 0; k < frames; ++k) for (int i = 0; i < 2048; ++i)
    {
        const double u = i / 2048.0, m = frames > 1 ? k / (double) (frames - 1) : 0.0, s = std::sin (u * MathConstants<double>::twoPi);
        b.setSample (0, k * 2048 + i, (float) (0.9 * (kind == 0 ? (1 - m) * s + m * (1 - 2 * u) : kind == 1 ? std::sin (u * MathConstants<double>::twoPi + m * 5 * s) : s * std::exp (-m * 4 * u))));
    }
    WavAudioFormat w; std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (f), 44100, 1, 32, {}, 0));
    o->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
static void waitFor (flow::S88Serum& s, int ms) { for (int t = 0; t < ms; t += 25) { Thread::sleep (25); s.tick(); } }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 3) return 2;
    const File out = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[2]));
    out.createDirectory();
    const Font font (FontOptions ("Carlito", 17.0f, Font::bold));
    Fake f; CHECK (File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1])).loadFileAsData (f.st));

    // η κατάσταση: διάβασμα, ίδια επανεγγραφή, αλλαγή wave και τύπου
    flow::SerumState a; CHECK (a.read (f.st)); CHECK (a.lossless());
    CHECK (a.wave (0) == "S2 Tables/Default Shapes.wav" && a.wave (3) == "Organics/AC hum1.wav" && a.type (1) == 0);
    const auto before = a.payload();
    CHECK (a.setWave (1, "S2 Tables/Digital/FM.wav", 20480, 1, 44100)); CHECK (a.setType (2, 3));
    MemoryBlock nb; CHECK (a.write (nb));
    flow::SerumState b; CHECK (b.read (nb)); CHECK (b.lossless());
    CHECK (b.wave (1) == "S2 Tables/Digital/FM.wav" && b.wave (0) == a.wave (0) && b.type (2) == 3 && b.type (0) == 0);
    CHECK (b.setWave (1, "S2 Tables/Default Shapes.wav", 18432, 1, 44100)); CHECK (b.setType (2, 0)); CHECK (b.payload() == before);   // γυρίζοντας πίσω, ίδια bytes
    CHECK (! b.setWave (4, "x", 1, 1, 1)); CHECK (! b.setType (0, 9));
    { MemoryBlock bad (f.st); bad.setSize (bad.getSize() / 2); flow::SerumState c; CHECK (! c.read (bad)); CHECK (! c.write (nb)); MemoryBlock none; CHECK (! c.read (none)); }
    { a.setWave (0, String::repeatedString ("x", 300000), 1, 1, 1); MemoryBlock big; CHECK (a.write (big)); flow::SerumState c; CHECK (c.read (big) && c.wave (0).length() == 300000); }   // πολλά blocks zstd

    const auto presets = out.getChildFile ("presets");
    wave (presets.getChildFile ("Tables/S2 Tables/Default Shapes.wav"), 9, 0);
    for (auto* n : { "Acid", "Basic Mini", "Basic Shapes", "Jno", "Saw Rounder", "Tri Fold" }) wave (presets.getChildFile ("Tables/S2 Tables/Analog/" + String (n) + ".wav"), 40, 2);
    for (auto* n : { "FM", "FM Piano" }) wave (presets.getChildFile ("Tables/S2 Tables/Digital/" + String (n) + ".wav"), 10, 1);
    wave (presets.getChildFile ("Noises/Organics/AC hum1.wav"), 20, 1); wave (presets.getChildFile ("Noises/Organics/Rain.wav"), 20, 2);

    auto semis = [] (int r) { return [r] (float v) { return " " + String (roundToInt ((v - 0.5f) * (float) (2 * r))); }; };
    const char* names[] = { "A", "B", "C", "Noise", "Sub" };
    for (int o = 0; o < 5; ++o)
    {
        const int id = 1000000 + o * 1000; const String n = String (names[o]) + " ";
        f.add (id, n + "Enable", o == 0 ? 1.0f : 0.0f); f.add (id + 1, n + "Level", o == 3 ? .25f : .75f, [] (float v) { return String (roundToInt (v * 100)) + "% [-5.0 dB]"; });
        f.add (id + 2, n + "Pan", .5f, semis (50)); f.add (id + 3, n + "Octave", .5f, semis (4)); f.add (id + 4, n + "Semi", .5f, semis (12));
        if (o == 3) { f.add (id + 33, n + "Color", .2f); f.add (id + 34, n + "Stereo", 0); continue; }
        if (o == 4) { f.add (id + 33, n + "Shape", .4f, [] (float) { return String ("Tri"); }); continue; }
        f.add (id + 13, n + "Scan Rate", .75f); f.add (id + 24, n + "Unison", 0, [] (float v) { return " " + String (jmin (16, 1 + (int) (v * 16))); });
        f.add (id + 26, n + "Uni Detune", .5f, [] (float v) { return String (v * v, 2); }); f.add (id + 27, n + "Uni Blend", .75f); f.add (id + 31, n + "Uni Warp", .5f);
        f.add (id + 33, n + "Warp", 0); f.add (id + 34, n + "Warp 2", 0); f.add (id + 36, n + "Param37", 0);
        f.add (id + 39, n + "WT Pos", 0, [] (float v) { return String (1 + roundToInt (v * 255)); });
    }
    const StringArray types { "MG Low 6", "MG Low 12", "MG Low 18", "MG Low 24", "Low 12", "High 24", "Band 12", "Notch 12", "LH 12", "LBH 12", "Cmb L 12", "Flg HL 12", "Low EQ 12", "Ring Mod", "Combs", "French LP", "Wsp", "MG Ladder", "Comb 2", "Exp BPF" };
    for (int k = 0; k < 2; ++k)
    {
        const int id = 2000000 + 1000 * k; const String n = "Filter " + String (k + 1) + " ";
        const char* fn[] = { "On", "Wet", "Type", "Freq", "Res", "Drive", "Var", "Stereo", "Level" }; const float fv[] = { 0, 1, 1.0f / 19, .5f, .1f, 0, 0, .5f, .5f };
        for (int i = 0; i < 9; ++i) f.add (id + i, n + fn[i], fv[i], i == 2 ? std::function<String (float)> ([types] (float v) { return types[roundToInt (v * 19)]; }) : i == 3 ? [] (float v) { return "  " + String (roundToInt (8.18 * std::pow (2697.0, v))); } : i == 8 ? [] (float) { return String ("-0.0 dB"); } : std::function<String (float)>());
    }
    for (auto* p : f.getParameters()) if (const int id = static_cast<Prm*> (p)->id; id == 2000002 || id == 2001002) static_cast<Prm*> (p)->steps = 20;
    auto time = [] (float v) { const double t = 32 * std::pow (v, 5); return t < 1 ? String (roundToInt (t * 1000)) + " ms" : String (t, 2) + " s"; };
    for (int k = 0; k < 4; ++k)
    {
        const char* en[] = { "Attack", "Hold", "Decay", "Sustain", "Release", "Atk Curve", "Dec Curve", "Rel Curve" }; const float ev[] = { .11f, 0, .5f, 1, .215f, .4f, .6f, .6f };
        for (int i = 0; i < 8; ++i) f.add (3000000 + 1000 * k + i, "Env " + String (k + 1) + " " + en[i], ev[i], i < 3 || i == 4 ? std::function<String (float)> (time) : std::function<String (float)>());
    }
    for (int k = 0; k < 10; ++k)
    {
        const char* ln[] = { "Rate", "Smooth", "Rise", "Delay", "Phase" };
        for (int i = 0; i < 5; ++i) f.add (4000000 + 1000 * k + i, "LFO " + String (k + 1) + " " + ln[i], i == 0 ? .5f : 0, [i] (float v) { return i == 0 ? String ("1/4") : i == 4 ? String (roundToInt (v * 360)) + String::fromUTF8 ("\xc2\xb0") : v == 0 ? String ("Off") : String (roundToInt (v * 100)); });
    }
    for (int k = 0; k < 64; ++k) f.add (6000000 + 1000 * k, "Mod " + String (k + 1) + " Amount", .5f);
    for (int k = 0; k < 8; ++k) f.add (7000000 + 1000 * k, "Macro " + String (k + 1), 0);
    for (int k = 0; k < 5; ++k) f.add (9000000 + 1000 * k, String (names[k]) + ">Filter Balance", 0);
    auto prm = [&] (int id) { for (auto* p : f.getParameters()) if (static_cast<Prm*> (p)->id == id) return static_cast<Prm*> (p); return (Prm*) nullptr; };

    flow::S88Serum s; StringArray log; s.log = [&] (const String& l) { log.add (l); std::printf ("  log: %s\n", l.toRawUTF8()); };
    int changes = 0; s.changed = [&] { ++changes; };
    s.attach (&f); s.rescan (presets); CHECK (s.usable());
    auto shot = [&] (const String& name)
    {
        Image im (Image::RGB, 976, 272, true);
        for (int k = 0; k < 2; ++k) { Image one (Image::RGB, 480, 272, true); { Graphics g (one); s.draw (g, k, font); } Graphics g (im); g.drawImageAt (one, k * 496, 0); }
        const auto p = out.getChildFile (name + ".png"); p.deleteFile(); FileOutputStream o (p); PNGImageFormat().writeImageToStream (im, o);
    };
    CHECK (s.tables.list.size() == 9 && s.noises.list.size() == 2);
    shot ("1-init");
    CHECK (s.knob (0).prm == prm (1000039) && s.knob (1).prm == prm (1000033) && s.knob (4).arrow && s.knob (5).prm == prm (1000024) && s.knob (7).prm == prm (1000001));
    prm (1000024)->value = 4.2f / 16; prm (1000039)->value = .38f; prm (1000003)->value = .75f; prm (1000004)->value = .33f; prm (1000033)->value = .4f;
    shot ("2-unison");
    auto sig = s.sig(); s.touch (4, true); s.touch (4, false); CHECK (s.sig() != sig); CHECK (s.knob (5).label == "BLEND" && s.knob (6).prm == prm (1000034) && s.knob (7).label == "PAN");
    s.touch (4, true); s.turned (4); s.touch (4, false); CHECK (s.knob (5).label == "BLEND");   // γύρισμα, όχι άγγιγμα
    s.touch (4, true); Thread::sleep (350); s.touch (4, false); CHECK (s.knob (5).label == "BLEND"); s.touch (4, true); s.touch (4, false);

    // wave με το encoder: ο ήχος αλλάζει μία φορά, όταν σταματήσεις
    s.encoder (1); s.encoder (1); s.encoder (1); CHECK (f.sets == 0 && s.mode() == s.waves); shot ("3-wave");
    waitFor (s, 400); CHECK (f.sets == 1 && changes == 1 && s.getState().wave (0) == s.shownWave()); CHECK (log[log.size() - 1].contains ("OK") || log.joinIntoString (" ").contains (" OK"));
    const auto w1 = s.getState().wave (0); s.folder (1); CHECK (s.shownWave() != w1); shot ("4-folder"); waitFor (s, 400); CHECK (f.sets == 2);
    waitFor (s, 1600); CHECK (s.mode() == s.none);
    for (int i = 0; i < 30; ++i) { s.encoder (-1); s.folder (-1); s.folder (1); } waitFor (s, 400); CHECK (s.getState().wave (0) == s.shownWave());
    f.reject = true; s.encoder (1); waitFor (s, 400); CHECK (log.joinIntoString (" ").contains ("REJECTED")); f.reject = false; waitFor (s, 1600);

    // B, C, τύποι, κράτημα
    s.button (0, true); s.button (0, false); CHECK (s.getItem() == 1); CHECK (s.knob (0).prm == prm (1001039));
    shot ("5-B-off"); s.button (0, true); Thread::sleep (420); s.button (0, false); CHECK (s.getItem() == 1 && prm (1001000)->value == 1.0f);
    s.encoderPush(); CHECK (s.mode() == s.types); s.encoder (1); s.encoder (1); s.encoder (1); shot ("6-type"); waitFor (s, 400); CHECK (s.type() == 3); s.encoderPush(); CHECK (s.mode() == s.none);
    { const int n = f.sets; s.encoder (1); waitFor (s, 400); CHECK (f.sets == n); }   // granular: δεν ξέρουμε ακόμη πώς γράφεται το sample
    shot ("7-granular");
    for (int t : { 1, 2, 4 }) { s.encoderPush(); while (s.type() != t) { for (int k = 0; k < 5; ++k) s.encoder (-1); for (int k = 0; k < t; ++k) s.encoder (1); waitFor (s, 300); } s.encoderPush(); shot ("8-type" + String (t)); }
    s.button (0, true); s.button (0, false); s.button (0, true); s.button (0, false); CHECK (s.getItem() == 3);
    CHECK (s.knob (0).prm == prm (1004033) && s.knob (4).prm == prm (1003033) && s.knob (5).prm == prm (1003034));
    prm (1004001)->value = .5f; s.turned (3); CHECK (prm (1004000)->value == 1.0f); prm (1004001)->value = 0; s.turned (3); CHECK (prm (1004000)->value == 0.0f); prm (1004001)->value = .5f; s.turned (3); s.turned (7);
    shot ("9-sub-noise"); s.encoder (1); waitFor (s, 400); CHECK (s.getState().wave (3) == "Organics/Rain.wav" && s.getState().wave (0) != ""); shot ("9-noise-list");
    s.button (0, true); s.button (0, false); CHECK (s.getItem() == 0);
    { flow::SerumState c; CHECK (c.read (f.st) && c.type (1) == 4 && c.type (0) == 0); }

    // ---- FILTER ----
    auto tap = [&] (int i) { s.button (i, true); s.button (i, false); };
    auto turn = [&] (int k, int d) { if (! s.turnRaw (k, d)) { if (auto* p = s.knob (k).prm) { p->setValueNotifyingHost (jlimit (0.0f, 1.0f, p->getValue() + (float) d / 512.0f)); s.turned (k); } } };
    auto touch = [&] (int k) { s.touch (k, true); s.touch (k, false); };
    auto quiet = [&] { waitFor (s, 1600); };
    tap (1); CHECK (s.getPage() == 1 && s.sub() == 0 && s.knob (0).prm == prm (2000003) && s.knob (3).label == "FAT" && s.knob (4).arrow && s.knob (5).label == "PAN");
    shot ("10-filter-off"); s.button (1, true); Thread::sleep (420); s.button (1, false); CHECK (prm (2000000)->value == 1.0f && s.sub() == 0);
    turn (0, -60); CHECK (std::abs (prm (2000003)->value - (.5f - 60.0f / 512)) < .001f); prm (2000004)->value = .45f; prm (2000007)->value = .3f; quiet(); shot ("11-filter-pan"); prm (2000007)->value = .5f;
    touch (4); CHECK (s.knob (5).label == "GROUP" && s.knob (6).txt == "2/8"); shot ("12-filter-types");
    for (int i = 0; i < 2; ++i) turn (6, 30); CHECK (s.filterName (0) == "MG Low 18"); turn (5, 120); CHECK (s.filterName (0) == "LH 12" && s.knob (3).label == "FREQ"); turn (5, 120); CHECK (s.filterName (0) == "Cmb L 12" && s.knob (3).label == "LP FRQ"); turn (5, 120); turn (5, 120); turn (5, 120); CHECK (s.filterName (0) == "Wsp" && s.knob (3).label == "MORPH");
    { const int n = f.sets; for (int i = 0; i < 3; ++i) turn (7, 20); waitFor (s, 400); CHECK (f.sets == n + 1); flow::SerumState c; CHECK (c.read (f.st) && c.lossless() && c.mods().size() == 1 && c.mods()[0].source == 3 && c.mods()[0].name == "kParamFreq" && c.mods()[0].param == 3); CHECK (s.env2Mod() != nullptr); const int n2 = f.sets; turn (7, 64); CHECK (std::abs (prm (6000000)->value - (.5f + 104.0f / 512)) < .01f && s.knob (7).txt == "+41"); waitFor (s, 400); CHECK (f.sets == n2); }
    CHECK (flow::S88Serum::varName ("Ring Modx2") == "SPREAD" && flow::S88Serum::varName ("LBH 12") == "MORPH" && flow::S88Serum::varName ("Flg HL 12") == "HL WID" && flow::S88Serum::varName ("Combs") == "DAMP" && flow::S88Serum::filterGroup ("Comb 2") == 4 && flow::S88Serum::filterGroup ("Low EQ 12") == 3 && flow::S88Serum::filterGroup ("BPN 12") == 1);
    touch (4); for (int t : { 5, 6, 7, 8, 9, 11, 12, 14 }) { prm (2000002)->value = (float) t / 19; prm (2000006)->value = .7f; quiet(); shot ("13-filter-" + types[t].replaceCharacter (' ', '_')); } prm (2000002)->value = 1.0f / 19;
    s.encoder (1); CHECK (s.sub() == 1 && s.knob (0).prm == prm (2001003)); tap (1); CHECK (s.sub() == 2 && s.routed (1) == 1 && s.routed (2) == 0 && s.knob (4).label == "NOISE");
    turn (2, 120); CHECK (s.routed (2) == 1); turn (2, 120); turn (2, 120); CHECK (s.routed (2) == 3 && prm (9001000)->value == 1.0f); turn (3, 120); turn (3, 120); CHECK (s.routed (3) == 2); waitFor (s, 400);
    { flow::SerumState c; CHECK (c.read (f.st) && c.str ("RoutingSlot1", "kParamRoutingDest") == "kRoutingDestFilter" && c.str ("RoutingSlot2", "kParamRoutingDest") == "kRoutingDestFilter"); } quiet(); shot ("14-filter-route");
    // ---- ENV ----
    tap (2); CHECK (s.getPage() == 2 && s.knob (0).prm == prm (3000000) && s.knob (7).prm == prm (3000007)); shot ("20-env1");
    prm (3001000)->value = .32f; prm (3001001)->value = .25f; prm (3001002)->value = .42f; prm (3001003)->value = .4f; prm (3001004)->value = .45f; tap (2); CHECK (s.sub() == 1 && s.knob (3).prm == prm (3001003)); turn (2, 4); shot ("21-env2"); s.encoder (-1); CHECK (s.sub() == 0);
    // ---- LFO ----
    tap (3); CHECK (s.getPage() == 3 && s.knob (0).prm == prm (4000000) && s.knob (1).prm == prm (4000002) && s.knob (3).prm == prm (4000001) && s.knob (4).arrow); shot ("30-lfo1");
    turn (6, 120); waitFor (s, 400); CHECK (s.getState().str ("LFO0", "kParamMode") == "Envelope" && s.knob (6).txt == "ENV"); shot ("31-lfo-env"); turn (6, -120); waitFor (s, 400); { flow::SerumState c; CHECK (c.read (f.st) && c.field ("LFO0", "kParamMode") == nullptr); }
    turn (7, 120); CHECK (s.knob (7).txt == "Path"); waitFor (s, 400); prm (4000003)->value = .2f; prm (4000002)->value = .5f; quiet(); shot ("32-lfo-path"); for (int i = 0; i < 3; ++i) turn (7, 120); waitFor (s, 400); CHECK (s.getState().str ("LFO0", "kParamType") == "RandomSH"); quiet(); shot ("33-lfo-sh"); for (int i = 0; i < 4; ++i) turn (7, -120); waitFor (s, 400);
    touch (4); CHECK (s.knob (5).label == "SYNC" && s.knob (5).txt == "BPM"); for (int i = 0; i < 3; ++i) turn (5, 120); waitFor (s, 400); CHECK (s.knob (5).txt == "T+D"); shot ("34-lfo-sync"); for (int i = 0; i < 4; ++i) turn (5, -120); waitFor (s, 400); CHECK (s.getState().num ("LFO0", "kParamBeatSync", 1) == 0 && s.getState().field ("LFO0", "kParamTriplets") == nullptr); turn (5, 120); waitFor (s, 400);
    touch (4); CHECK (s.knob (5).label == "+"); s.touch (5, true); s.encoderPush(); s.touch (5, false); CHECK (s.arming() == 6); shot ("35-lfo-arm");
    tap (0); while (s.getItem() != 0) tap (0); turn (0, 30); s.tick(); CHECK (s.arming() == 0); waitFor (s, 400); tap (3); CHECK (s.knob (5).label == "A WT POS" && s.knob (5).prm == prm (6001000) && s.knob (6).label == "+"); prm (6001000)->value = .7f; shot ("36-lfo-dest");
    { const auto m = s.modsFrom (6); CHECK (m.size() == 1 && m[0].type == "WTOsc" && m[0].param == 6 && m[0].name == "kParamTablePos"); }
    for (int i = 0; i < 9; ++i) tap (3); CHECK (s.sub() == 9); s.encoder (1); CHECK (s.sub() == 0);
    // ---- FX ----
    tap (4); CHECK (s.getPage() == 4 && s.views() == 1 && s.knob (0).act == flow::S88Serum::fxPick); shot ("40-fx-init"); { const int n = f.sets; s.encoderPush(); CHECK (f.sets == n); }
    turn (0, 4); CHECK (s.knob (0).txt == "6/13"); shot ("41-fx-list"); s.encoderPush(); CHECK (s.getState().fxCount() == 1 && s.getState().fxType (0) == 0 && s.knob (0).label == "DRIVE" && s.views() == 1); shot ("42-fx-dist-new");
    for (int i = 0; i < 8; ++i) turn (0, 32); CHECK (s.knob (0).txt == "50"); waitFor (s, 400); CHECK (s.getState().fxNum (0, "kParamDrive") == 50.0); for (int i = 0; i < 6; ++i) turn (3, 50); waitFor (s, 400);
    turn (4, 4); CHECK (s.knob (4).txt == "6/13"); for (int i = 0; i < 4; ++i) turn (4, -50); s.encoderPush(); CHECK (s.getState().fxType (1) == 3 && s.sub() == 0 && s.views() == 2); for (int k : { 4, 5, 7 }) turn (k, 250); waitFor (s, 400); quiet(); shot ("43-fx-pair");
    tap (4); CHECK (s.sub() == 1); turn (0, 4); turn (0, -50); s.encoderPush(); CHECK (s.getState().fxType (2) == 4); for (int k : { 0, 1, 3 }) turn (k, 300); turn (4, 4); for (int i = 0; i < 6; ++i) turn (4, 50); s.encoderPush(); CHECK (s.getState().fxType (3) == 6 && s.sub() == 1 && s.views() == 3); for (int k : { 4, 7 }) turn (k, 220); waitFor (s, 400); quiet(); shot ("44-fx-delay-reverb");
    { flow::SerumState c; CHECK (c.read (f.st) && c.lossless() && c.viewOk && c.fxCount() == 4); CHECK (c.view.get ("FXRack0")->get ("FX")->items.size() == 4); CHECK (c.fxNum (2, "kParamTimeL") == c.fxNum (2, "kParamTimeR")); CHECK (! c.fxPut (1, 6, "kParamWet", 1)); CHECK (! c.fxAdd (13)); }
    for (int t : { 1, 7, 5, 8 }) { flow::SerumState c; c.read (f.st); CHECK (c.fxAdd (t)); MemoryBlock m; c.write (m); f.st = m; } tap (4); CHECK (s.views() == 5); while (s.sub() != 2) tap (4); shot ("45-fx-more"); s.encoder (1); shot ("46-fx-more");
    // ---- MACRO ----
    tap (5); CHECK (s.getPage() == 5 && s.knob (0).label == "M1" && s.knob (0).prm == prm (7000000)); s.touch (0, true); s.encoderPush(); CHECK (s.arming() == 25); shot ("50-macro-arm"); s.touch (0, false);
    turn (0, 100); s.tick(); CHECK (s.arming() == 25); tap (1); while (s.sub() != 0) tap (1); turn (0, 30); s.tick(); CHECK (s.arming() == 0); waitFor (s, 400); tap (5); CHECK (s.modsFrom (25).size() == 1 && flow::S88Serum::modName (s.modsFrom (25)[0]) == "CUTOFF");
    for (int id : { 2000004, 3001000, 1001002 }) { s.touch (0, true); s.encoderPush(); s.touch (0, false); prm (id)->value += .1f; s.tick(); waitFor (s, 400); } CHECK (s.modsFrom (25).size() == 4); prm (7000000)->value = .45f; quiet(); shot ("51-macro");
    s.touch (3, true); s.encoderPush(); s.encoderPush(); CHECK (s.arming() == 0); s.touch (3, false);
    { flow::SerumState c; CHECK (c.read (f.st) && c.lossless()); int n = 0; while (c.link ({ -1, 5, 0, 3, "VoiceFilter", "kParamFreq" }, 1)) ++n; CHECK (n == 64 - (int) s.mods().size()); }   // γεμάτες θέσεις: λέει όχι, δεν γράφει πάνω σε άλλη
    for (double v : { 0.0, -1.5, 0.3, 1.0e9 }) CHECK (flow::Cbor::number (v).num (7) == v); { flow::Cbor h; h.raw = std::string ("\xf9\x3c\x00", 3); CHECK (h.num (0) == 1.0); h.raw = std::string ("\xfa\x3f\x00\x00\x00", 5); CHECK (h.num (0) == 0.5); }

    // διάρκεια: σκίτσο και υπογραφή στα 30 Hz
    { const auto t = Time::getMillisecondCounterHiRes(); Image one (Image::RGB, 480, 272, true); for (int i = 0; i < 50; ++i) { Graphics g (one); s.draw (g, i & 1, font); s.sig(); } std::printf ("  %.1f ms ανά οθόνη (χωρίς βελτιστοποίηση)\n", (Time::getMillisecondCounterHiRes() - t) / 50); }
    s.attach (nullptr); CHECK (! s.usable()); s.tick(); s.encoder (1); s.flush(); for (int p = 0; p < 6; ++p) { s.button (p, true); s.button (p, false); s.turnRaw (0, 50); s.encoderPush(); s.sig(); shot ("empty"); }
    std::printf ("%d αποτυχίες\n", fails);
    return fails ? 1 : 0;
}
