#pragma once
// Σελίδες S88 που φέρνει μαζί του ένα plugin: <plugin>.vst3/Contents/Resources/S88/s88.json + εικόνες (π.χ. JN-106).
// Οι παράμετροι των σελίδων είναι οι πρώτες του plugin, με τη σειρά των σελίδων.
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <vector>

namespace flow
{
struct S88Art
{
    struct Page { juce::String name, left, right; juce::StringArray params; int first = 0; };
    juce::File folder;
    std::vector<Page> pages;
    juce::StringArray noText;   // κλειδιά χωρίς τιμή κάτω από την εικόνα ("noText" στο s88.json)
    std::map<juce::String, juce::Image> images;

    bool load (const juce::File& bundle)
    {
        pages.clear(); images.clear(); noText.clear();
        juce::File root = bundle;   // η περιγραφή του plugin μπορεί να δείχνει και σε αρχείο μέσα στο .vst3
        while (! root.hasFileExtension ("vst3") && root != root.getParentDirectory()) root = root.getParentDirectory();
        folder = root.getChildFile ("Contents/Resources/S88");
        const auto json = juce::JSON::parse (folder.getChildFile ("s88.json"));
        if ((int) json.getProperty ("format", 0) != 1) return false;
        if (auto* skip = json.getProperty ("noText", {}).getArray())
            for (const auto& k : *skip) noText.add (k.toString());
        int first = 0;
        if (auto* list = json.getProperty ("pages", {}).getArray())
            for (const auto& p : *list)
            {
                Page pg { p["name"].toString(), p["left"].toString(), p["right"].toString(), {}, first };
                if (auto* keys = p["params"].getArray())
                    for (const auto& k : *keys) pg.params.add (k.toString());
                if (pg.params.isEmpty() || pg.params.size() > 8) { pages.clear(); return false; }
                first += pg.params.size();
                pages.push_back (std::move (pg));
            }
        return ! pages.empty();
    }
    juce::Image image (const juce::String& file)
    {
        auto it = images.find (file);
        if (it == images.end())
            it = images.emplace (file, juce::ImageFileFormat::loadFrom (folder.getChildFile (juce::File::createLegalFileName (file)))).first;
        return it->second;
    }
    // Μία οθόνη 480 x 272: το φόντο της σελίδας (237 px) κάτω από τη λωρίδα των κουμπιών και τα 4 controls της.
    void draw (juce::Graphics& g, int screen, int page, const juce::Array<juce::AudioProcessorParameter*>& params, const juce::Font& font)
    {
        if (page < 0 || page >= (int) pages.size()) return;
        const auto& pg = pages[(size_t) page];
        constexpr int top = 35;
        g.drawImageAt (image (screen == 0 ? pg.left : pg.right), 0, top);
        g.setFont (font);
        for (int i = 0; i < 4; ++i)
        {
            const int k = screen * 4 + i;
            if (k >= pg.params.size() || pg.first + k >= params.size()) continue;
            auto* prm = params[pg.first + k];
            const float v = juce::jlimit (0.0f, 1.0f, prm->getValue());
            const int x = 60 + i * 120, frame = juce::roundToInt (v * 63.0f);
            g.drawImage (image (pg.params[k] + ".png"), x - 55, top + 66, 110, 124, 0, frame * 124, 110, 124);
            if (noText.contains (pg.params[k])) continue;
            g.setColour (juce::Colour (0xfff4efdc));
            auto text = prm->getText (v, 12);
            if (text.containsChar ('.') && text.containsOnly ("-0123456789.")) text = juce::String (text.getDoubleValue(), 2);
            g.drawFittedText (text, juce::Rectangle<int> (x - 58, top + 208, 116, 20), juce::Justification::centred, 1, 0.7f);
        }
    }
};
}
