// Οι σελίδες S88 ενός plugin (S88Art.h), χωρίς πληκτρολόγιο: s88art_test <φάκελος S88 του Wave Drum> <φάκελος για εικόνες>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/S88Art.h"
#include <cstdio>
using namespace juce;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Prm : public AudioProcessorParameter
{
    Prm (String n, float v, String t = {}) : name (n), value (v), text (t) {}
    float getValue() const override { return value; }
    void setValue (float v) override { value = v; ++sets; }
    float getDefaultValue() const override { return 0; }
    String getName (int) const override { return name; }
    String getLabel() const override { return {}; }
    String getText (float v, int) const override { return text.isNotEmpty() ? text : String (roundToInt (v * 100.0f)) + "%"; }
    float getValueForText (const String&) const override { return 0; }
    String name; float value; String text; int sets = 0;
};

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 3) return 2;
    const File dir { String::fromUTF8 (argv[1]) }, out { String::fromUTF8 (argv[2]) };
    const Font font (FontOptions ("Carlito", 17.0f, Font::bold));
    OwnedArray<Prm> own; Array<AudioProcessorParameter*> ps;
    auto add = [&] (const char* n, float v, const char* t = "") { ps.add (own.add (new Prm (n, v, t))); return own.getLast(); };
    auto* snd = add ("Sound", 0.0f);
    add ("Position", .3f, "0.60"); add ("Pitch", .5f, "0"); add ("Bend", .5f, "1.0"); add ("Decay", .6f, "1.2"); add ("Attack", 0, "0"); add ("FM", .35f); add ("RM", 0); add ("Noise", .2f);
    add ("Wave", .5f, "Digital"); add ("Volume", .72f, "8.0"); add ("Dist", .45f, "1.4"); add ("Tone", .7f, "7.5 k"); add ("Punch", .4f); add ("Crush", 0); add ("Chorus", .25f); add ("Pan", .5f, "C");
    add ("Material", .25f, "Wood"); add ("Reso", .55f); add ("String", 0); add ("Mallet", .5f); add ("Type", .05f, "Low pass"); add ("Cutoff", .72f, "4.2 k"); add ("Env", .6f, "+20%"); add ("Q", .4f, "2.0");
    auto* rec = add ("Rec", 0);
    auto* rs = add ("Random Source", 0); auto* rf = add ("Random Filter", 0); add ("Random Character", 0); add ("Random Matter", 0);

    flow::S88Art a;
    CHECK (a.load (dir)); CHECK (a.resolve (ps).isEmpty());
    CHECK (a.live.on() && a.numSounds() == 8 && a.live.keys == 36 && a.pagesPerBank() == 4);
    CHECK (a.buttonAt (3) == nullptr && a.buttonAt (4) != nullptr && a.buttonAt (7) != nullptr && a.buttonAt (8) == nullptr);
    auto shot = [&] (int page, const String& name)
    {
        Image im (Image::RGB, 976, 272, true);
        for (int s = 0; s < 2; ++s)
        {
            Image one (Image::RGB, 480, 272, true);
            { Graphics g (one); a.draw (g, s, page, ps, font); if (a.live.on()) a.drawTabs (g, s, page, ps, font); }
            Graphics g (im); g.drawImageAt (one, s * 496, 0);
        }
        const auto f = out.getChildFile (name + ".png"); f.deleteFile();
        FileOutputStream o (f); PNGImageFormat().writeImageToStream (im, o);
    };
    for (int p = 0; p < 4; ++p) shot (p, "page" + String (p + 1));
    a.press (*a.buttonAt (4), 0, ps); CHECK (a.sound (ps) == 7);     // από τον 1 πίσω = 8
    a.press (*a.buttonAt (5), 0, ps); CHECK (a.sound (ps) == 0);     // και μπροστά = 1
    for (int i = 0; i < 8; ++i) { CHECK (a.sound (ps) == i); a.stepSound (ps, 1); }
    CHECK (a.sound (ps) == 0);
    a.press (*a.buttonAt (6), 0, ps); CHECK (rs->value == 1.0f && rf->value == 0.0f);
    a.press (*a.buttonAt (6), 3, ps); CHECK (rf->value == 1.0f);     // ζαράκι: μόνο το module που φαίνεται
    const auto sig = a.liveSig (0, ps);
    a.press (*a.buttonAt (7), 0, ps); CHECK (rec->value == 1.0f && a.liveSig (0, ps) != sig);
    a.setSound (ps, 3); CHECK (a.sound (ps) == 3);
    shot (3, "sound4_rec");
    a.press (*a.buttonAt (7), 0, ps); CHECK (rec->value == 0.0f);
    const int n = snd->sets;
    a.setSound (ps, 3); a.setSound (ps, -1); a.setSound (ps, 8); CHECK (snd->sets == n && a.sound (ps) == 3);

    // plugin χωρίς "live": όλα όπως πριν
    const auto old = out.getChildFile ("old"); old.createDirectory();
    auto json = JSON::parse (dir.getChildFile ("s88.json")); json.getDynamicObject()->removeProperty ("live");
    old.getChildFile ("s88.json").replaceWithText (JSON::toString (json));
    for (const auto& f : dir.findChildFiles (File::findFiles, false, "*.png")) f.copyFileTo (old.getChildFile (f.getFileName()));
    CHECK (a.load (old)); CHECK (! a.live.on() && a.pagesPerBank() == 8 && a.buttonAt (7) == nullptr && a.liveSig (0, ps).isEmpty()); a.resolve (ps);
    shot (0, "without_live");
    std::printf ("%d αποτυχίες\n", fails);
    return fails ? 1 : 0;
}
