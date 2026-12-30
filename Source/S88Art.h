#pragma once
// Δικές του σελίδες S88 για ένα plugin: s88.json + (προαιρετικά) εικόνες, από
//   α) ~/Music/Flow/S88/<όνομα plugin>/   (για έτοιμα plugins, έχει προτεραιότητα)
//   β) <plugin>.vst3/Contents/Resources/S88/   (για δικά μας, π.χ. JN-106)
// "match": "name" -> τα "params" είναι ονόματα παραμέτρων· αλλιώς είναι οι πρώτες παράμετροι του plugin με τη σειρά των σελίδων.
// "live" (προαιρετικό): χρώμα, αριθμοί και κουμπιά που ακολουθούν τον επιλεγμένο ήχο του plugin (π.χ. Wave Drum). Χωρίς αυτό όλα μένουν όπως πριν.
// Εικόνα ανά control: <όνομα στο params>.png, 110 x 7936 (64 καρέ των 124)· φόντα "left"/"right": 480 x 237.
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <vector>

namespace flow
{
struct S88Art
{
    struct Page { juce::String name, left, right; juce::StringArray params; int first = 0; std::vector<int> idx; };
    struct Button { juce::String icon, press, toggle; int step = 0; };   // press / toggle = όνομα παραμέτρου ("{page}" = όνομα της σελίδας που φαίνεται)
    struct Live
    {
        juce::String select;                  // παράμετρος που διαλέγει τον ήχο
        std::vector<juce::Colour> colours;    // ένα χρώμα ανά ήχο: το πλήθος τους είναι και το πλήθος των ήχων
        std::vector<Button> buttons;          // τα τελευταία από τα 8 πάνω κουμπιά· τα υπόλοιπα είναι σελίδες
        int keys = -1;                        // χαμηλότερη νότα: ο ήχος που παίζεις ζωντανά γίνεται ο επιλεγμένος (-1 = όχι)
        int stripY = 101, valueY = 253, valueSize = 17, numbersY = -1;   // σε συντεταγμένες οθόνης (272 ύψος)
        bool on() const { return select.isNotEmpty() && ! colours.empty(); }
    };
    using Params = juce::Array<juce::AudioProcessorParameter*>;
    juce::File folder;
    Live live;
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
        pages.clear(); images.clear(); noText.clear(); live = {};
        folder = dir;
        const auto json = juce::JSON::parse (folder.getChildFile ("s88.json"));
        if ((int) json.getProperty ("format", 0) != 1) return false;
        byName = json.getProperty ("match", {}).toString() == "name";
        valueY = (int) json.getProperty ("valueY", 218);
        if (auto* skip = json.getProperty ("noText", {}).getArray())
            for (const auto& k : *skip) noText.add (k.toString());
        if (const auto l = json.getProperty ("live", {}); l.isObject())
        {
            live.select = l["select"].toString();
            if (auto* a = l["colours"].getArray())
                for (const auto& c : *a) live.colours.push_back (juce::Colour (0xff000000u | (juce::uint32) c.toString().trimCharactersAtStart ("#").getHexValue32()));
            if (auto* a = l["buttons"].getArray())
                for (const auto& b : *a)
                    if (live.buttons.size() < 7) live.buttons.push_back ({ b["icon"].toString(), b["press"].toString(), b["toggle"].toString(), (int) b["step"] });
            live.keys = (int) l.getProperty ("keys", live.keys);
            live.stripY = (int) l.getProperty ("stripY", live.stripY);
            live.valueY = (int) l.getProperty ("valueY", live.valueY);
            live.valueSize = (int) l.getProperty ("valueSize", live.valueSize);
            live.numbersY = (int) l.getProperty ("numbersY", live.numbersY);
        }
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
    static juce::AudioProcessorParameter* find (const Params& params, const juce::String& name)
    {
        if (name.isNotEmpty())
            for (auto* p : params) if (p->getName (64) == name) return p;
        return nullptr;
    }
    // ---- "live" ----
    int numSounds() const { return live.on() ? (int) live.colours.size() : 0; }
    int sound (const Params& params) const   // ο επιλεγμένος ήχος (0 = πρώτος)
    {
        auto* p = numSounds() > 1 ? find (params, live.select) : nullptr;
        return p != nullptr ? juce::jlimit (0, numSounds() - 1, juce::roundToInt (p->getValue() * (float) (numSounds() - 1))) : 0;
    }
    juce::Colour colour (const Params& params) const { return live.on() ? live.colours[(size_t) sound (params)] : juce::Colours::white; }
    void setSound (const Params& params, int s) const
    {
        if (numSounds() < 2 || s < 0 || s >= numSounds() || s == sound (params)) return;
        if (auto* p = find (params, live.select)) p->setValueNotifyingHost ((float) s / (float) (numSounds() - 1));
    }
    void stepSound (const Params& params, int d) const { if (const int n = numSounds(); n > 1) setSound (params, ((sound (params) + d) % n + n) % n); }
    int pagesPerBank() const { return live.on() ? 8 - (int) live.buttons.size() : 8; }   // πόσα από τα 8 πάνω κουμπιά είναι σελίδες
    const Button* buttonAt (int key) const   // key 0..7
    {
        const int i = key - pagesPerBank();
        return live.on() && i >= 0 && i < (int) live.buttons.size() ? &live.buttons[(size_t) i] : nullptr;
    }
    juce::String target (const juce::String& name, int page) const { return name.replace ("{page}", page >= 0 && page < (int) pages.size() ? pages[(size_t) page].name : juce::String()); }
    bool lit (const Button& b, int page, const Params& params) const { auto* p = find (params, target (b.toggle, page)); return p != nullptr && p->getValue() >= 0.5f; }
    void press (const Button& b, int page, const Params& params) const
    {
        if (b.step != 0) stepSound (params, b.step);
        if (auto* p = find (params, target (b.press, page))) p->setValueNotifyingHost (1.0f);   // το plugin το γυρίζει μόνο του στο 0
        if (auto* p = find (params, target (b.toggle, page))) p->setValueNotifyingHost (p->getValue() >= 0.5f ? 0.0f : 1.0f);
    }
    juce::String liveSig (int page, const Params& params) const   // αλλάζει όταν πρέπει να ξαναζωγραφιστούν οι οθόνες
    {
        if (! live.on()) return {};
        juce::String s = "|" + juce::String (sound (params));
        for (const auto& b : live.buttons) s << (lit (b, page, params) ? "1" : "0");
        return s;
    }
    static juce::Font sized (const juce::Font& f, float px) { return f.withPointHeight (px); }   // px όπως στα σκίτσα (μέγεθος em)
    // Η λωρίδα των 8 πάνω κουμπιών για plugin με "live": σελίδες και μετά οι ενέργειές του, στο χρώμα του ήχου
    void drawTabs (juce::Graphics& g, int screen, int page, const Params& params, const juce::Font& font) const
    {
        const auto col = colour (params), dark = juce::Colour (0xff0d0f14), pill = juce::Colour (0xff1c1f27), red = juce::Colour (0xffe5483d);
        g.setColour (dark); g.fillRect (0, 0, 480, 40);
        g.setFont (sized (font, 17.0f));
        const int per = pagesPerBank(), first = page / per * per;
        for (int i = 0; i < 4; ++i)
        {
            const int key = screen * 4 + i;
            const auto cell = juce::Rectangle<float> ((float) (i * 120 + 4), 5.0f, 112.0f, 28.0f);
            const auto c = cell.getCentre();
            if (const auto* b = buttonAt (key))
            {
                const bool on = lit (*b, page, params);
                g.setColour (on ? red : pill); g.fillRoundedRectangle (cell, 14.0f);
                if (b->icon == "prev" || b->icon == "next")
                {
                    const float s = b->icon == "next" ? 1.0f : -1.0f;
                    juce::Path p; p.startNewSubPath (c.x - 4.0f * s, c.y - 7.5f); p.lineTo (c.x + 4.0f * s, c.y); p.lineTo (c.x - 4.0f * s, c.y + 7.5f);
                    g.setColour (col); g.strokePath (p, juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                else if (b->icon == "die")
                {
                    g.setColour (juce::Colours::white); g.fillRoundedRectangle (c.x - 9.0f, c.y - 9.0f, 18.0f, 18.0f, 4.0f);
                    g.setColour (pill);
                    for (auto d : { juce::Point<float> (-4.5f, -4.5f), { 4.5f, -4.5f }, { 0.0f, 0.0f }, { -4.5f, 4.5f }, { 4.5f, 4.5f } })
                        g.fillEllipse (c.x + d.x - 1.8f, c.y + d.y - 1.8f, 3.6f, 3.6f);
                }
                else if (b->icon == "rec")
                {
                    g.setColour (on ? juce::Colours::white : red); g.fillEllipse (c.x - 7.5f, c.y - 7.5f, 15.0f, 15.0f);
                }
                else { g.setColour (on ? juce::Colours::white : col); g.drawFittedText (b->icon, cell.toNearestInt().reduced (6, 0), juce::Justification::centred, 1, 0.7f); }
                continue;
            }
            if (first + key >= (int) pages.size()) continue;
            const bool on = first + key == page;
            g.setColour (on ? col : pill); g.fillRoundedRectangle (cell, 14.0f);
            g.setColour (on ? dark : col); g.drawFittedText (pages[(size_t) (first + key)].name.toUpperCase(), cell.toNearestInt().reduced (6, 0), juce::Justification::centred, 1, 0.7f);
        }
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
        const bool lv = live.on();
        const auto tint = colour (params);
        const int stripY = lv ? live.stripY : top + 66;
        if (lv && live.numbersY >= 0)
        {
            const int cur = sound (params);
            const auto y = (float) live.numbersY;
            g.setFont (sized (font, 18.0f));
            for (int i = 0; i < 4 && screen * 4 + i < numSounds(); ++i)
            {
                const int n = screen * 4 + i;
                const auto x = (float) (60 + i * 120);
                g.setColour (live.colours[(size_t) n]);
                if (n == cur) { g.fillEllipse (x - 13.0f, y - 13.0f, 26.0f, 26.0f); g.setColour (juce::Colour (0xff0d0f14)); }
                g.drawText (juce::String (n + 1), juce::Rectangle<float> (x - 20.0f, y - 13.0f, 40.0f, 26.0f), juce::Justification::centred, false);
            }
        }
        g.setFont (lv ? sized (font, (float) live.valueSize) : font);
        for (int i = 0; i < 4; ++i)
        {
            const int k = screen * 4 + i;
            if (k >= (int) pg.idx.size() || pg.idx[(size_t) k] < 0 || pg.idx[(size_t) k] >= params.size()) continue;
            auto* prm = params[pg.idx[(size_t) k]];
            const float v = juce::jlimit (0.0f, 1.0f, prm->getValue());
            const int x = 60 + i * 120, frame = juce::roundToInt (v * 63.0f);
            if (const auto strip = image (pg.params[k] + ".png"); strip.isValid())
            {
                g.drawImage (strip, x - 55, stripY, 110, 124, 0, frame * 124, 110, 124);
                if (lv)   // το δαχτυλίδι στο χρώμα του ήχου, πάνω από το λευκό
                    if (const auto ring = image (pg.params[k] + ".tint.png"); ring.isValid())
                    {
                        g.setColour (tint);
                        g.drawImage (ring, x - 55, stripY, 110, 124, 0, frame * 124, 110, 124, true);
                    }
            }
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
            if (lv)
            {
                g.setColour (juce::Colours::white);
                g.drawFittedText (text, juce::Rectangle<int> (x - 58, live.valueY - live.valueSize / 2 - 4, 116, live.valueSize + 8), juce::Justification::centred, 1, 0.7f);
                continue;
            }
            if (text.containsChar ('.') && text.containsOnly ("-0123456789.")) text = juce::String (text.getDoubleValue(), 2);
            g.drawFittedText (text, juce::Rectangle<int> (x - 58, top + valueY - 10, 116, 20), juce::Justification::centred, 1, 0.7f);
        }
    }
};
}
