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

    // διάρκεια: σκίτσο και υπογραφή στα 30 Hz
    { const auto t = Time::getMillisecondCounterHiRes(); Image one (Image::RGB, 480, 272, true); for (int i = 0; i < 50; ++i) { Graphics g (one); s.draw (g, i & 1, font); s.sig(); } std::printf ("  %.1f ms ανά οθόνη (χωρίς βελτιστοποίηση)\n", (Time::getMillisecondCounterHiRes() - t) / 50); }
    s.attach (nullptr); CHECK (! s.usable()); s.tick(); s.encoder (1); s.flush(); s.button (0, true); s.button (0, false); shot ("empty");
    std::printf ("%d αποτυχίες\n", fails);
    return fails ? 1 : 0;
}
