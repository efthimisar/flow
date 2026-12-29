#pragma once
// Δικές του σελίδες S88 για ένα plugin: s88.json + (προαιρετικά) εικόνες, από
//   α) ~/Music/Flow/S88/<όνομα plugin>/   (για έτοιμα plugins, έχει προτεραιότητα)
//   β) <plugin>.vst3/Contents/Resources/S88/   (για δικά μας, π.χ. JN-106)
// "match": "name" -> τα "params" είναι ονόματα παραμέτρων· αλλιώς είναι οι πρώτες παράμετροι του plugin με τη σειρά των σελίδων.
// Εικόνα ανά control: <όνομα στο params>.png, 110 x 7936 (64 καρέ των 124)· φόντα "left"/"right": 480 x 237.
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <vector>

namespace flow
{
struct S88Art
{
    struct Page { juce::String name, left, right; juce::StringArray params; int first = 0; std::vector<int> idx; };
    juce::File folder;
    std::vector<Page> pages;
    juce::StringArray noText;   // κλειδιά χωρίς τιμή κάτω από την εικόνα ("noText" στο s88.json)
    std::map<juce::String, juce::Image> images;
    bool byName = false;
    int valueY = 218;           // κέντρο της τιμής, σε συντεταγμένες φόντου ("valueY" στο s88.json)

    static juce::File bundleFolder (const juce::File& plugin)
    {
        juce::File root = plugin;   // η περιγραφή του plugin μπορεί να δείχνει και σε αρχείο μέσα στο .vst3
        while (! root.hasFileExtension ("vst3") && root != root.getParentDirectory()) root = root.getParentDirectory();
        return root.getChildFile ("Contents/Resources/S88");
    }
    static juce::File userFolder (const juce::String& pluginName)
    {
        return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Flow/S88").getChildFile (juce::File::createLegalFileName (pluginName));
    }
    bool load (const juce::File& dir)
    {
        pages.clear(); images.clear(); noText.clear();
        folder = dir;
        const auto json = juce::JSON::parse (folder.getChildFile ("s88.json"));
        if ((int) json.getProperty ("format", 0) != 1) return false;
        byName = json.getProperty ("match", {}).toString() == "name";
        valueY = (int) json.getProperty ("valueY", 218);
        if (auto* skip = json.getProperty ("noText", {}).getArray())
            for (const auto& k : *skip) noText.add (k.toString());
        int first = 0;
        if (auto* list = json.getProperty ("pages", {}).getArray())
            for (const auto& p : *list)
            {
                Page pg { p["name"].toString(), p["left"].toString(), p["right"].toString(), {}, first, {} };
                if (auto* keys = p["params"].getArray())
                    for (const auto& k : *keys) pg.params.add (k.toString());
                if (pg.params.isEmpty() || pg.params.size() > 8) { pages.clear(); return false; }
                first += pg.params.size();
                pages.push_back (std::move (pg));
            }
        return ! pages.empty();
    }
    // Βρίσκει ποια παράμετρος του plugin αντιστοιχεί σε κάθε θέση (-1 = δεν υπάρχει). Επιστρέφει όσα ονόματα δεν βρέθηκαν.
    juce::StringArray resolve (const juce::Array<juce::AudioProcessorParameter*>& params)
    {
        juce::StringArray missing;
        for (auto& pg : pages)
        {
            pg.idx.clear();
            for (int i = 0; i < pg.params.size(); ++i)
            {
                int found = byName ? -1 : (pg.first + i < params.size() ? pg.first + i : -1);
                for (int n = 0; byName && found < 0 && n < params.size(); ++n)
                    if (params[n]->getName (64) == pg.params[i]) found = n;
                if (found < 0) missing.add (pg.params[i]);
                pg.idx.push_back (found);
            }
        }
        return missing;
    }
    juce::Image image (const juce::String& file)
    {
        auto it = images.find (file);
        if (it == images.end())
        {
            const auto f = folder.getChildFile (juce::File::createLegalFileName (file));
            it = images.emplace (file, f.existsAsFile() ? juce::ImageFileFormat::loadFrom (f) : juce::Image()).first;
        }
        return it->second;
    }
    // Μία οθόνη 480 x 272: το φόντο της σελίδας (237 px) κάτω από τη λωρίδα των κουμπιών και τα 4 controls της.
    void draw (juce::Graphics& g, int screen, int page, const juce::Array<juce::AudioProcessorParameter*>& params, const juce::Font& font)
    {
        if (page < 0 || page >= (int) pages.size()) return;
        const auto& pg = pages[(size_t) page];
        constexpr int top = 35;
        if (const auto back = image (screen == 0 ? pg.left : pg.right); back.isValid()) g.drawImageAt (back, 0, top);
        g.setFont (font);
        for (int i = 0; i < 4; ++i)
        {
            const int k = screen * 4 + i;
            if (k >= (int) pg.idx.size() || pg.idx[(size_t) k] < 0 || pg.idx[(size_t) k] >= params.size()) continue;
            auto* prm = params[pg.idx[(size_t) k]];
            const float v = juce::jlimit (0.0f, 1.0f, prm->getValue());
            const int x = 60 + i * 120, frame = juce::roundToInt (v * 63.0f);
            if (const auto strip = image (pg.params[k] + ".png"); strip.isValid())
                g.drawImage (strip, x - 55, top + 66, 110, 124, 0, frame * 124, 110, 124);
            else   // χωρίς εικόνα: όνομα και μπάρα τιμής
            {
                g.setColour (juce::Colour (0xfff3f4f6));
                g.drawFittedText (prm->getName (32), juce::Rectangle<int> (x - 56, top + 20, 112, 44), juce::Justification::centred, 2, 0.8f);
                g.setColour (juce::Colour (0xff3b3e47)); g.fillRoundedRectangle ((float) x - 9.0f, (float) top + 76.0f, 18.0f, 118.0f, 6.0f);
                g.setColour (juce::Colour (0xfff4efdc)); g.fillRoundedRectangle ((float) x - 9.0f, (float) top + 76.0f + 118.0f * (1.0f - v), 18.0f, 118.0f * v, 6.0f);
            }
            if (noText.contains (pg.params[k])) continue;
            g.setColour (juce::Colour (0xfff4efdc));
            auto text = prm->getText (v, 12);
            if (text.containsChar ('.') && text.containsOnly ("-0123456789.")) text = juce::String (text.getDoubleValue(), 2);
            g.drawFittedText (text, juce::Rectangle<int> (x - 58, top + valueY - 10, 116, 20), juce::Justification::centred, 1, 0.7f);
        }
    }
};
}
