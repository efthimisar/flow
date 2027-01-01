#pragma once
// Οθόνη ρυθμίσεων μέσα στο Flow: αριστερά οι ομάδες, δίπλα το περιεχόμενό τους (χωρίς παράθυρα και χωρίς πράσινο).
// Το Main δίνει τις λειτουργίες μέσω του Host· εδώ υπάρχει μόνο η εμφάνιση και τα κλικ.
#include <juce_gui_basics/juce_gui_basics.h>
#include "HobbyStyle.h"
#include <functional>
#include <vector>

class SettingsScreen : public juce::Component, private juce::Timer
{
public:
    struct SmartBlock
    {
        bool active = false;
        juce::String name;
        int type = 0;                                   // 0 Smart (αυτόματος), 1 Bass, 2 Keys, 3 Pad, 4 Lead, 5 Strings, 6 Drums, 7 FX, 8 Arp
        int autoType = 0;                               // τι βρήκε το Smart μόνο του όταν type == 0 (0 = δεν είναι σίγουρο)
        float band[6] = {}, need[6] = {}, app[6] = {};  // ανά ζώνη: μέτρηση 0..1, αναγκαία και εφαρμοσμένη μείωση (dB)
        float lim[7] = { 1, 1, 1, 1, 1, 1, 1 };        // όρια του τύπου {6 ζώνες, πλάτος}
        float width = 0, needW = 1, appW = 1;
        juce::Colour colour { juce::Colour (0xffe6c85f) };   // χρώμα του block
    };
    struct SetInfo { juce::String name, date; juce::Image thumb; bool current = false; juce::File file; };

    struct OrbKnob { bool bound = false; juce::String name; float value = 0.0f; };

    struct PluginRow { juce::String name, format, key; int type = -1; bool on = true; };   // type: 0 = VST, 1 = FX, 2 = MIDI FX, -1 = άγνωστο

    struct FxChain { juce::String title; int target = 0; juce::Colour colour; juce::StringArray names; bool canAdd = true; };   // target: block, -1 Master, -2 Audio In, -3 MIDI FX, -4 VST (το instrument του block)

    struct Host
    {
        std::function<std::vector<FxChain>()> fxChains;        // Effects: το επιλεγμένο block, το Audio In, το Master
        std::function<void (int)> fxAdd;
        std::function<void (int, int)> fxOpen, fxSwap, fxDelete;
        std::function<void (int, int, int)> fxMove;            // από, σε
        std::function<bool()> darkGet;                         // Light / Dark
        std::function<void (bool)> darkSet;
        std::function<juce::String()> version;                 // View: στην πλήρη οθόνη δεν υπάρχει μπάρα τίτλου να το γράφει
        std::function<std::vector<OrbKnob>()> orbKnobs;        // 16 αναθέσεις του orb
        std::function<void (int)> orbAssign, orbClear;
        std::function<int()> orbLearnSlot;   // θέση που περιμένει παράμετρο, αλλιώς -1         // θέση 0..15
        std::function<void()> openAudio;
        std::function<juce::String()> audioSummary;
        std::function<juce::String()> currentSetName;
        std::function<std::vector<SetInfo>()> listSets;
        std::function<void (const juce::String&)> saveSetNamed;
        std::function<void()> saveElsewhere, loadElsewhere;
        std::function<void (const juce::File&)> loadSet;
        std::function<void (const juce::File&)> deleteSet;   // στον κάδο
        std::function<juce::Image()> orbImage;
        std::function<juce::String()> sessionInfo;   // κενό = δεν υπάρχει
        std::function<void()> restoreSession;
        std::function<void()> newSet;   // καθαρίζει τα πάντα και ξεκινά άδειο set
        std::function<juce::File()> recFolder;
        std::function<void (const juce::File&)> setRecFolder;
        std::function<void()> chooseRecFolder;
        std::function<int()> audioInGet, audioInPairGet, audioInLevelGet;   // Master: είσοδος ήχου (Off/On, ζεύγος 0..3, επίπεδο 0..3)
        std::function<void (int)> audioInSet, audioInPairSet, audioInLevelSet;
        std::function<String()> audioInInfo;
        std::function<int()> phonesPairs, phonesGet, phonesMusicGet, clickOnGet, clickLevelGet;   // ακουστικά και μετρονόμος
        std::function<void (int)> phonesSet, phonesMusicSet, clickOnSet, clickLevelSet;
        struct Export { double seconds = 0.0, progress = -1.0; juce::String done; };   // κομμάτι του Linear (0 = δεν υπάρχει) · < 0 = δεν γράφεται τώρα · το τελευταίο αρχείο
        std::function<Export()> exportInfo;
        std::function<void (bool)> exportStart;   // true = MP3
        std::function<void()> exportCancel, exportShow;   // exportShow: το αρχείο στο Finder
        std::function<float()> masterGet;
        std::function<void (float)> masterSet;
        std::function<std::vector<PluginRow>()> plugins;   // «My plugins»: όλα τα plugins (τα AU μόνο όταν είναι ανοιχτά)
        std::function<bool()> auGet;
        std::function<void (bool)> auSet;
        std::function<void (const juce::String&, bool)> pluginOnSet;
        std::function<void (bool)> pluginAllSet;           // όλα / κανένα (μόνο όσα φαίνονται)
        std::function<int (int)> pedalCcGet;          // CC του πεταλιού i (0..5), -1 = δεν έχει οριστεί
        std::function<int()> pedalLearning;           // πεντάλ που περιμένει κίνηση, αλλιώς -1
        std::function<void (int)> pedalLearn, pedalClear;
        std::function<juce::String()> masterCcText;   // κενό = δεν έχει ανατεθεί
        std::function<void()> masterAssign, masterRemove;
        std::function<bool()> linkAvailable, linkGet;
        std::function<void()> linkToggle;
        std::function<void()> panicNow, panicAssign, panicRemove;
        std::function<void()> scanPlugins;   // νέα σάρωση plugins
        std::function<bool()> scanBusy;
        std::function<juce::String()> panicCodeText;   // κενό = δεν έχει ανατεθεί
        std::function<int()> tapMsGet, snapQGet;
        std::function<void (int)> tapMsSet, snapQSet;
        std::function<std::vector<SmartBlock>()> smartBlocks;
        std::function<int()> smartOnGet;
        std::function<float()> smartAcceptGet;
        std::function<void (int)> smartOnSet;
        std::function<void (float)> smartAcceptSet;
        std::function<void (int, int)> smartTypeSet;    // block, τύπος
        std::function<int()> windowSizeGet;      // 0 Compact, 1 Default, 2 Large, 3 Free
        std::function<void (int)> windowSizeSet;
        std::function<bool (int)> windowSizeFits;
        std::function<bool()> helpGet;           // μπαλονάκια βοήθειας on/off
        std::function<void()> helpToggle;
        std::function<void (int)> learnStart;   // 1 = ανάθεση, 2 = αφαίρεση· η οθόνη ρυθμίσεων κλείνει
    };

    explicit SettingsScreen (juce::Typeface::Ptr face) : typeface (face)
    {
        addChildComponent (nameEditor);
        nameEditor.setMultiLine (false);
        nameEditor.setReturnKeyStartsNewLine (false);
        nameEditor.setFont (hobby::makeFont (typeface, 16.0f));
        nameEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff36322f));
        nameEditor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe6e0d8));
        nameEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3e3a37));
        nameEditor.setColour (juce::TextEditor::focusedOutlineColourId, white());
        nameEditor.setColour (juce::CaretComponent::caretColourId, white());
        nameEditor.setIndents (14, 8);
        nameEditor.onReturnKey = [this] { doSave(); };
        nameEditor.onEscapeKey = [this] { setNaming (false); };
    }
    ~SettingsScreen() override { stopTimer(); }

    Host host;
    std::function<void()> onChanged, onClose;

    // οι ομάδες της αριστερής στήλης· Smart και OrbKnobs ανοίγουν μέσα από το Sound και το Control
    enum Page { Sets = 0, Export, Effects, Sound, Control, Plugins, View, numGroups, Smart = numGroups, OrbKnobs };
    Page page = Sets;   // το άνοιγμα ξαναδείχνει την τελευταία ομάδα

    // η οθόνη Smart master ανοίγει απευθείας από το δικό της κουμπί
    void openSmart() { open(); direct = true; page = Smart; repaint(); }
    // η λίστα των sets από το Maschine Jam: BROWSE ανοίγει / κλείνει, ο encoder διαλέγει, πάτημα φορτώνει
    int pick = -1;
    bool pickInView = false;
    void openEffects() { showPage (Effects); }   // το κουμπί FX, όταν το block έχει πολλά εφέ
    void openLoad()
    {
        open(); direct = true; page = Sets; pick = 0;
        const auto& s = sets (true);
        for (int i = 0; i < (int) s.size(); ++i) if (s[(size_t) i].current) pick = i;
        pickInView = true; repaint();
    }
    bool isPicking() const { return isVisible() && page == Sets && pick >= 0; }
    void movePick (int d)
    {
        const int n = (int) sets().size();
        if (n > 0) { pick = juce::jlimit (0, n - 1, pick + d); pickInView = true; repaint(); }
    }
    void loadPick()
    {
        const auto& s = sets (true);
        if (! juce::isPositiveAndBelow (pick, (int) s.size())) return;
        const auto f = s[(size_t) pick].file;
        close();
        if (host.loadSet) host.loadSet (f);
    }
    bool isSmartDirect() const { return isVisible() && direct && page == Smart; }
    void open()
    {
        if (direct || page >= numGroups) page = page == Smart ? Sound : page == OrbKnobs ? Control : page;
        direct = false; pick = -1;
        showPage (page);
        sets (true);
        setVisible (true); toFront (false);
        startTimerHz (12);
    }
    void close()
    {
        hideForPanel();
        if (onClose) onClose();
    }
    void hideForPanel() { stopTimer(); setNaming (false); setVisible (false); }   // χωρίς onClose: επιστρέφει με open()
    // Esc: από το Smart και τα Orb knobs πίσω στην ομάδα τους, αλλιώς κλείνει
    bool goBack()
    {
        if (naming) setNaming (false);
        else if (direct || page < numGroups) close();
        else showPage (page == Smart ? Sound : Control);
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        hits.clear();
        g.setColour (hobby::kScreen);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 14.0f);
        clip = getLocalBounds();

        {   // ✕: κλείνει (στο Smart και στα Orb knobs: πίσω)
            const Rectangle<int> r (getWidth() - 22 - 32, 20, 32, 32);
            g.setColour (hov (r) ? Colour (0xff4a4440) : Colour (0xff3b3633)); g.fillEllipse (r.toFloat());
            g.setColour (txt()); cross (g, r.toFloat().getCentre(), 5.5f);
            add (r.expanded (4), [this] { goBack(); });
        }
        if (page == Smart)
        {
            g.setColour (dim()); g.setFont (font (16.0f));
            g.drawText ("Smart master", 40, 24, 300, 22, Justification::centredLeft, false);
            paintSmart (g);
            return;
        }
        paintNav (g);

        // το περιεχόμενο: κυλάει με τη ροδέλα όταν δεν χωράει
        cx = 226; cw = getWidth() - 76 - cx;
        const int top = 14, bottom = getHeight() - 12;
        rowH = getHeight() < 420 ? 52 : 60;
        clip = { cx - 6, top, cw + 12, bottom - top };
        scroll = jlimit (0, jmax (0, maxScroll), scroll);
        y = top - scroll; first = true;
        g.saveState();
        g.reduceClipRegion (clip);
        switch (page)
        {
            case Sets:     paintSets (g); break;
            case Export:   paintExport (g); break;
            case Effects:  paintEffects (g); break;
            case Sound:    paintSound (g); break;
            case Control:  paintControl (g); break;
            case Plugins:  paintPlugins (g); break;
            case View:     paintView (g); break;
            case OrbKnobs: paintOrbKnobs (g); break;
            default: break;
        }
        g.restoreState();
        const int newMax = jmax (0, y + scroll - bottom);
        if (newMax != maxScroll) { maxScroll = newMax; if (scroll > maxScroll) repaint(); }
        if (maxScroll > 0)   // λεπτή μπάρα: υπάρχει κι άλλο
        {
            const float H = (float) (bottom - top), h = H * H / (H + (float) maxScroll);
            g.setColour (lineC()); g.fillRoundedRectangle ((float) (cx + cw + 12), (float) top + (H - h) * (float) scroll / (float) maxScroll, 4.0f, h, 2.0f);
        }
        clip = getLocalBounds();
    }

    void mouseMove (const juce::MouseEvent& e) override { mouse = e.getPosition(); repaint(); }
    void mouseExit (const juce::MouseEvent&) override { mouse = { -1, -1 }; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        mouse = e.getPosition();
        mouseHeld = true; repaint();
        dialDrag = page == Smart && dialRect.contains (mouse) && host.smartAcceptSet != nullptr;
        dialY0 = e.getPosition().y; dialV0 = host.smartAcceptGet ? host.smartAcceptGet() : 0.0f; dialMoved = false;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dialDrag) return;
        const int dy = dialY0 - e.getPosition().y;
        if (std::abs (dy) > 2) dialMoved = true;
        setAccept (dialV0 + (float) dy / 150.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        mouseHeld = false; repaint();
        if (dialDrag) { dialDrag = false; if (dialMoved) return; }
        for (int i = (int) hits.size(); --i >= 0;)
            if (hits[(size_t) i].r.contains (e.getPosition()))
            {
                auto fn = hits[(size_t) i].fn;
                if (fn) fn();
                return;
            }
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (page == Smart || naming) return;
        scroll = juce::jlimit (0, juce::jmax (0, maxScroll), scroll - (int) (w.deltaY * 220.0f));
        repaint();
    }

private:
    struct Hit { juce::Rectangle<int> r; std::function<void()> fn; };
    struct Chip { juce::String text; bool on = false; std::function<void()> fn; bool enabled = true, red = false; juce::String sub; };

    static juce::Colour dim()  { return juce::Colour (0xff968e86); }
    static juce::Colour txt()  { return juce::Colour (0xffe6e0d8); }
    static juce::Colour card() { return juce::Colour (0xff2e2a28); }
    static juce::Colour lineC(){ return juce::Colour (0xff47423e); }
    static juce::Colour white(){ return juce::Colour (0xfff3f4f6); }
    juce::Font font (float h, bool bold = false) const { auto f = hobby::makeFont (typeface, h); return bold ? f.boldened() : f; }
    bool hov (const juce::Rectangle<int>& r) const { return r.contains (mouse) && clip.contains (mouse); }
    void add (juce::Rectangle<int> r, std::function<void()> fn) { r = r.getIntersection (clip); if (! r.isEmpty()) hits.push_back ({ r, std::move (fn) }); }
    static void cross (juce::Graphics& g, juce::Point<float> c, float a)
    {
        g.drawLine (c.x - a, c.y - a, c.x + a, c.y + a, 2.0f);
        g.drawLine (c.x - a, c.y + a, c.x + a, c.y - a, 2.0f);
    }
    // πάτημα δύο φορές: το πρώτο «οπλίζει» για 3 δευτερόλεπτα
    bool armed (const juce::String& id) const { return armId == id && juce::Time::getMillisecondCounter() < armUntil; }
    void twice (const juce::String& id, const std::function<void()>& doIt)
    {
        if (armed (id)) { armId = {}; if (doIt) doIt(); }
        else { armId = id; armUntil = juce::Time::getMillisecondCounter() + 3000; }
        repaint();
    }

    void showPage (Page p)
    {
        page = p; scroll = 0; maxScroll = 0; armId = {}; fxSel = -1; fxMoving = false;
        setNaming (false);
        repaint();
    }

    // ---------- αριστερή στήλη ----------
    void navIcon (juce::Graphics& g, int i, juce::Point<float> c, juce::Colour col)
    {
        using namespace juce;
        Path p; const PathStrokeType st (1.7f, PathStrokeType::curved, PathStrokeType::rounded);
        g.setColour (col);
        switch (i)
        {
            case Sets:
                p.startNewSubPath (c.x - 6.0f, c.y - 7.5f); p.lineTo (c.x + 2.0f, c.y - 7.5f); p.lineTo (c.x + 6.0f, c.y - 3.5f); p.lineTo (c.x + 6.0f, c.y + 7.5f); p.lineTo (c.x - 6.0f, c.y + 7.5f); p.closeSubPath();
                p.startNewSubPath (c.x - 2.5f, c.y + 1.5f); p.lineTo (c.x + 2.5f, c.y + 1.5f); p.startNewSubPath (c.x, c.y - 1.0f); p.lineTo (c.x, c.y + 4.0f);
                break;
            case Export:
                p.startNewSubPath (c.x, c.y + 2.5f); p.lineTo (c.x, c.y - 7.5f); p.startNewSubPath (c.x - 3.5f, c.y - 4.5f); p.lineTo (c.x, c.y - 8.0f); p.lineTo (c.x + 3.5f, c.y - 4.5f);
                p.startNewSubPath (c.x - 4.5f, c.y - 1.0f); p.lineTo (c.x - 7.0f, c.y - 1.0f); p.lineTo (c.x - 7.0f, c.y + 7.5f); p.lineTo (c.x + 7.0f, c.y + 7.5f); p.lineTo (c.x + 7.0f, c.y - 1.0f); p.lineTo (c.x + 4.5f, c.y - 1.0f);
                break;
            case Effects:
                p.startNewSubPath (c.x - 7.5f, c.y - 4.0f); p.lineTo (c.x + 1.2f, c.y - 4.0f); p.startNewSubPath (c.x + 5.5f, c.y - 4.0f); p.lineTo (c.x + 7.5f, c.y - 4.0f); p.addEllipse (c.x + 1.2f, c.y - 6.1f, 4.2f, 4.2f);
                p.startNewSubPath (c.x - 7.5f, c.y + 4.0f); p.lineTo (c.x - 5.5f, c.y + 4.0f); p.startNewSubPath (c.x - 1.2f, c.y + 4.0f); p.lineTo (c.x + 7.5f, c.y + 4.0f); p.addEllipse (c.x - 5.4f, c.y + 1.9f, 4.2f, 4.2f);
                break;
            case Sound: drawSymbol (g, Symbol::Speaker, c, 20.0f, col); return;
            case Control: p.addEllipse (c.x - 7.2f, c.y - 7.2f, 14.4f, 14.4f); p.startNewSubPath (c); p.lineTo (c.x + 3.4f, c.y - 3.8f); break;
            case Plugins: for (int k = 0; k < 4; ++k) p.addRoundedRectangle (c.x - 7.3f + (float) (k % 2) * 8.2f, c.y - 7.3f + (float) (k / 2) * 8.2f, 6.4f, 6.4f, 1.6f); break;
            case View:
                p.addEllipse (c.x - 7.2f, c.y - 7.2f, 14.4f, 14.4f);
                { Path h; h.addPieSegment (c.x - 7.2f, c.y - 7.2f, 14.4f, 14.4f, 0.0f, MathConstants<float>::pi, 0.0f); g.fillPath (h); }
                break;
            default: g.setFont (font (20.0f, true)); g.drawText ("!", Rectangle<float> (c.x - 10.0f, c.y - 12.0f, 20.0f, 24.0f), Justification::centred, false); return;   // Panic
        }
        g.strokePath (p, st);
    }
    void paintNav (juce::Graphics& g)
    {
        using namespace juce;
        static const char* names[numGroups] { "Sets", "Export", "Effects", "Sound", "Control", "Plugins", "View" };
        const int H = getHeight(), pitch = jlimit (22, 47, (H - 34) / (numGroups + 1)), h = jmin (42, pitch - 2);
        const int shown = page == OrbKnobs ? (int) Control : (int) page;
        for (int i = 0; i <= numGroups; ++i)
        {
            const bool panic = i == numGroups, sel = i == shown;
            const Rectangle<int> r (18, panic ? H - 16 - h : 18 + i * pitch, 168, h);
            const bool hv = hov (r), red = panic && hv && mouseHeld;
            if (sel || panic || hv) { g.setColour (sel || hv ? Colour (0xff4a4642) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), (float) h * 0.5f); }
            if (sel) { g.setColour (white()); g.drawRoundedRectangle (r.toFloat().reduced (1.0f), (float) h * 0.5f - 1.0f, 1.8f); }
            const Colour ink = red ? hobby::kRed : sel ? white() : Colour (0xffaaa198);
            navIcon (g, i, { (float) r.getX() + 25.0f, (float) r.getCentreY() }, ink);
            g.setColour (ink); g.setFont (font (jmin (16.0f, (float) h * 0.62f)));
            g.drawText (panic ? "Panic" : names[i], r.withTrimmedLeft (48), Justification::centredLeft, false);
            add (r, [this, i, panic]
            {
                if (panic) { if (host.panicNow) host.panicNow(); return; }
                direct = false; pick = -1; showPage ((Page) i);
            });
        }
    }

    // ---------- γραμμές και κουμπιά ----------
    int chipW (const Chip& c) const
    {
        if (c.sub.isNotEmpty()) return 56;
        return juce::jmax (78, juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (14.5f), c.text)) + 30);
    }
    void chip (juce::Graphics& g, juce::Rectangle<int> r, const Chip& c)
    {
        using namespace juce;
        const bool hv = c.enabled && hov (r);
        const float rad = (float) r.getHeight() * 0.5f;
        g.setColour (c.red ? Colour (0xff6a2f2f) : c.on ? Colour (0xff4a4642) : hv ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), rad);
        g.setColour (c.red ? hobby::kRed : c.on ? white() : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (c.on ? 0.9f : 0.5f), rad - 0.5f, c.on || c.red ? 1.8f : 1.0f);
        g.setColour (! c.enabled ? dim().withAlpha (0.45f) : c.red ? hobby::kRed : c.on ? white() : Colour (0xffb9b0a7)); g.setFont (font (14.5f));
        if (c.sub.isNotEmpty())
        {
            g.drawText (c.text, r.withTrimmedBottom (r.getHeight() / 2 - 2), Justification::centredBottom, false);
            g.setFont (font (11.0f)); g.setColour (c.on ? white() : dim());
            g.drawText (c.sub, r.withTrimmedTop (r.getHeight() / 2 + 1), Justification::centredTop, false);
        }
        else g.drawText (c.text, r, Justification::centred, true);
        if (c.enabled) add (r, [this, fn = c.fn] { if (fn) fn(); repaint(); });
    }
    // μία γραμμή: τίτλος και μικρή εξήγηση αριστερά, κουμπιά δεξιά. Όταν δεν χωράνε δίπλα, τα κουμπιά πάνε από κάτω.
    juce::Rectangle<int> row (juce::Graphics& g, const juce::String& title, const juce::String& desc, const std::vector<Chip>& chips, float titleSize = 16.0f)
    {
        using namespace juce;
        if (! first) { g.setColour (Colour (0xff3e3a37)); g.fillRect (cx, y, cw, 1); }
        first = false;
        const int gap = 8; int total = -gap, ch = 36;
        for (auto& c : chips) { total += chipW (c) + gap; if (c.sub.isNotEmpty()) ch = 44; }
        const int textW = jmax (150, roundToInt (GlyphArrangement::getStringWidth (font (13.0f), desc)) + 12);
        const bool below = total > cw - jmin (textW, 230);
        const Rectangle<int> t (cx, y, below || chips.empty() ? cw : cw - total - 14, rowH);
        g.setColour (txt()); g.setFont (font (titleSize));
        if (desc.isEmpty()) g.drawText (title, t, Justification::centredLeft, true);
        else
        {
            g.drawText (title, t.withHeight (20).withY (t.getCentreY() - 20), Justification::centredLeft, true);
            g.setColour (dim()); g.setFont (font (13.0f));
            g.drawText (desc, t.withHeight (17).withY (t.getCentreY() + 2), Justification::centredLeft, true);
        }
        int x = below ? cx : cx + cw - total;
        const int yy = below ? y + rowH - 4 : y + (rowH - ch) / 2;
        for (auto& c : chips) { const int w = chipW (c); chip (g, { x, yy, w, ch }, c); x += w + gap; }
        y += below ? rowH + ch + 8 : rowH;
        return t;
    }
    std::vector<Chip> choice (const std::vector<juce::String>& names, int sel, std::function<void (int)> set)
    {
        std::vector<Chip> v;
        for (int i = 0; i < (int) names.size(); ++i) v.push_back ({ names[(size_t) i], i == sel, [this, set, i] { if (set) set (i); if (onChanged) onChanged(); } });
        return v;
    }
    std::vector<Chip> offOn (bool on, std::function<void (int)> set) { return choice ({ "Off", "On" }, on ? 1 : 0, std::move (set)); }

    // ---------- Sets ----------
    const std::vector<SetInfo>& sets (bool now = false)   // η λίστα διαβάζεται από τον δίσκο το πολύ μία φορά το δευτερόλεπτο
    {
        const auto t = juce::Time::getMillisecondCounter();
        if (now || t - setsAt > 1000) { setsAt = t; setList = host.listSets ? host.listSets() : std::vector<SetInfo>(); }
        return setList;
    }
    void setNaming (bool on)
    {
        naming = on; nameEditor.setVisible (on);
        if (! on) return;
        scroll = 0;
        const auto n = currentSet();
        nameEditor.setText (n.isEmpty() ? juce::String ("Set") : n, false);
        nameEditor.setBounds (226, 14 + ((getHeight() < 420 ? 52 : 60) - 36) / 2, juce::jlimit (120, 300, getWidth() - 302 - 290), 36);
        nameEditor.grabKeyboardFocus(); nameEditor.selectAll();
    }
    juce::String currentSet() const
    {
        const auto n = host.currentSetName ? host.currentSetName() : juce::String();
        return n == juce::String::fromUTF8 ("\xe2\x80\x93") ? juce::String() : n;
    }
    void doSave()
    {
        const auto name = nameEditor.getText().trim();
        if (name.isEmpty()) return;
        if (host.saveSetNamed) host.saveSetNamed (name);
        savedAt = juce::Time::getMillisecondCounter() + 3000;
        setNaming (false); sets (true); repaint();
    }
    void resized() override { if (naming) setNaming (true); }

    void paintSets (juce::Graphics& g)
    {
        using namespace juce;
        const auto cur = currentSet();
        const auto& all = sets();
        if (naming)
            row (g, {}, {}, { { "Save", true, [this] { doSave(); } }, { "Elsewhere", false, [this] { if (host.saveElsewhere) host.saveElsewhere(); close(); } }, { "Cancel", false, [this] { setNaming (false); } } });
        else
        {
            const bool just = Time::getMillisecondCounter() < savedAt, newA = armed ("new");
            row (g, cur.isEmpty() ? String ("New set") : cur, newA ? "Press again to clear everything" : just ? "Saved" : cur.isEmpty() ? "Not saved yet" : "Current set",
                 { { "Save", just, [this, cur] { if (cur.isEmpty()) { setNaming (true); return; } if (host.saveSetNamed) host.saveSetNamed (cur); savedAt = Time::getMillisecondCounter() + 3000; sets (true); } },
                   { "Save as", false, [this] { setNaming (true); } },
                   { "New", false, [this] { twice ("new", [this] { if (host.newSet) host.newSet(); close(); }); }, true, newA } }, 19.0f);
        }

        const int cols = cw >= 640 ? 3 : 2, gap = 12, w = (cw - (cols - 1) * gap) / cols, h = 76;
        g.setColour (Colour (0xff3e3a37)); g.fillRect (cx, y, cw, 1);
        y += 14;
        if (pickInView && pick >= 0)
        {
            const int py = y + scroll + pick / cols * (h + gap), hi = getHeight() - 26;
            scroll = jmax (0, py - scroll < 14 + rowH ? py - 14 - rowH : py + h - scroll > hi ? py + h - hi : scroll);
            pickInView = false; repaint();
        }
        if (all.empty()) { g.setColour (dim()); g.setFont (font (14.0f)); g.drawText ("No saved sets yet", cx, y, cw, 30, Justification::centredLeft, false); y += 42; }
        for (int i = 0; i < (int) all.size(); ++i)
        {
            const auto& s = all[(size_t) i];
            const Rectangle<int> r (cx + (i % cols) * (w + gap), y + (i / cols) * (h + gap), w, h);
            if (! r.intersects (clip)) continue;
            const bool hv = hov (r), on = pick >= 0 ? i == pick : s.current;
            g.setColour (hv || i == pick ? Colour (0xff423d39) : card()); g.fillRoundedRectangle (r.toFloat(), 14.0f);
            g.setColour (on ? white() : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 13.0f, on ? 1.8f : 1.0f);
            const Rectangle<float> th ((float) r.getX() + 11.0f, (float) r.getY() + 11.0f, 54.0f, 54.0f);
            {
                const Graphics::ScopedSaveState ss (g);
                Path c; c.addEllipse (th); g.reduceClipRegion (c);
                if (s.thumb.isValid()) g.drawImage (s.thumb, th, RectanglePlacement::centred | RectanglePlacement::fillDestination);
                else { g.setColour (Colour (0xff1e1b19)); g.fillEllipse (th); }
            }
            const String id = "del" + s.file.getFullPathName(); const bool del = armed (id);
            g.setColour (txt()); g.setFont (font (15.5f));
            g.drawText (s.name, r.getX() + 78, r.getCentreY() - 19, w - 78 - (hv ? 40 : 10), 20, Justification::centredLeft, true);
            g.setColour (del ? hobby::kRed : dim()); g.setFont (font (13.0f));
            g.drawText (del ? String ("Press again to delete") : s.current ? String ("Now") : s.date, r.getX() + 78, r.getCentreY() + 2, w - 84, 17, Justification::centredLeft, true);
            add (r, [this, f = s.file] { close(); if (host.loadSet) host.loadSet (f); });
            if (hv || del)   // ✕ όταν πας το ποντίκι στην κάρτα: το δεύτερο πάτημα το στέλνει στον κάδο
            {
                const Rectangle<int> xr (r.getRight() - 34, r.getY() + 8, 26, 26);
                g.setColour (del ? Colour (0xff6a2f2f) : hov (xr) ? Colour (0xff5a534e) : Colour (0xff3a3632)); g.fillEllipse (xr.toFloat());
                g.setColour (del ? hobby::kRed : txt()); cross (g, xr.toFloat().getCentre(), 4.5f);
                add (xr.expanded (3), [this, id, f = s.file] { twice (id, [this, f] { if (host.deleteSet) host.deleteSet (f); sets (true); }); });
            }
        }
        y += ((int) all.size() + cols - 1) / cols * (h + gap) + 4;
        const auto info = host.sessionInfo ? host.sessionInfo() : String();
        const bool res = armed ("restore");
        row (g, "Last session", res ? String ("Press again: it replaces what is open now") : info.isEmpty() ? String ("There is none") : info.replace ("  ", ", "),
             { { "Restore", false, [this] { twice ("restore", [this] { if (host.restoreSession) host.restoreSession(); close(); }); }, info.isNotEmpty(), res } });
        row (g, "Set from another folder", {}, { { "Open", false, [this] { if (host.loadElsewhere) host.loadElsewhere(); close(); } } });
    }

    // ---------- Export: το κομμάτι του Linear, μόνο όταν το ζητήσεις ----------
    void paintExport (juce::Graphics& g)
    {
        using namespace juce;
        const auto ex = host.exportInfo ? host.exportInfo() : Host::Export();
        auto clock = [] (double s) { const int n = (int) s; return String (n / 60) + ":" + String (n % 60).paddedLeft ('0', 2); };
        const bool have = ex.seconds > 0.0, busy = ex.progress >= 0.0;
        if (busy)
        {
            const auto t = row (g, clock (ex.seconds * ex.progress) + " / " + clock (ex.seconds), "Plays once. Keys and pedals are silent until it ends", { { "Cancel", false, host.exportCancel } });
            const Rectangle<float> bar ((float) cx, (float) t.getBottom() - 5.0f, (float) cw, 4.0f);
            g.setColour (Colour (0xff3e3a37)); g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (white()); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) jlimit (0.0, 1.0, ex.progress)), 2.0f);
        }
        else row (g, "Piece in Linear", have ? clock (ex.seconds) + ", with your edits, curves and Audio In" : String ("Nothing recorded yet"),
                  { { "WAV", false, [this] { if (host.exportStart) host.exportStart (false); }, have }, { "MP3", false, [this] { if (host.exportStart) host.exportStart (true); }, have } });
        if (! busy && ex.done.isNotEmpty()) row (g, "Last file", ex.done, { { "Show", false, host.exportShow } });

        const File cur = host.recFolder ? host.recFolder() : File();
        const auto home = File::getSpecialLocation (File::userHomeDirectory).getFullPathName();
        String path = cur.getFullPathName();
        if (home.isNotEmpty() && path.startsWith (home)) path = "~" + path.substring (home.length());
        const std::pair<const char*, File> q[] { { "Music/Flow", File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Flow") },
                                                 { "Desktop", File::getSpecialLocation (File::userDesktopDirectory) },
                                                 { "Documents", File::getSpecialLocation (File::userDocumentsDirectory) },
                                                 { "Downloads", File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads") } };
        std::vector<Chip> c; bool known = false;
        for (auto& e : q) { const bool on = e.second == cur; known |= on; c.push_back ({ e.first, on, [this, f = e.second] { if (host.setRecFolder) host.setRecFolder (f); if (onChanged) onChanged(); } }); }
        c.push_back ({ "Other", ! known, host.chooseRecFolder });
        row (g, "Folder", path, c);
    }

    // ---------- Effects: οι αλυσίδες του επιλεγμένου block, του Audio In και του Master ----------
    int fxTarget = 0, fxSel = -1;
    bool fxMoving = false;
    void paintEffects (juce::Graphics& g)
    {
        using namespace juce;
        const auto chains = host.fxChains ? host.fxChains() : std::vector<FxChain>();
        for (auto& c : chains)
        {
            const int n = c.names.size(), x0 = cx + 138, right = cx + cw, h = 42;
            const bool mine = c.target == fxTarget;
            if (mine && fxSel >= n) { fxSel = -1; fxMoving = false; }
            if (! first) { g.setColour (Colour (0xff3e3a37)); g.fillRect (cx, y, cw, 1); }
            first = false;
            y += rowH > 55 ? 16 : 9;
            g.setColour (c.colour); g.fillEllipse ((float) cx, (float) y + 15.5f, 11.0f, 11.0f);
            g.setColour (c.canAdd || n > 0 ? txt() : dim()); g.setFont (font (16.0f)); g.drawText (c.title, cx + 22, y, 112, h, Justification::centredLeft, true);
            int x = x0;
            auto place = [&] (int w) { if (x > x0 && x + w > right) { x = x0; y += h + 8; } const Rectangle<int> r (x, y, w, h); x += w + 8; return r; };
            for (int i = 0; i < n; ++i)
            {
                const bool sel = mine && fxSel == i, goal = mine && fxMoving && ! sel;
                const int w = jmin (right - x0, 46 + 18 + roundToInt (GlyphArrangement::getStringWidth (font (14.5f), c.names[i])));
                const auto r = place (w); const bool hv = hov (r);
                g.setColour (sel ? Colour (0xff4a4642) : hv ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), 21.0f);
                g.setColour (sel || (goal && hv) ? white() : goal ? dim() : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.9f), 20.0f, sel || goal ? 1.8f : 1.0f);
                const Rectangle<float> d ((float) r.getX() + 8.0f, (float) r.getY() + 8.0f, 26.0f, 26.0f);
                g.setColour (Colour (0xff55504b)); g.fillEllipse (d);
                g.setColour (white()); g.setFont (font (13.0f)); g.drawText (String (i + 1), d, Justification::centred, false);
                g.setColour (sel ? white() : txt()); g.setFont (font (14.5f)); g.drawText (c.names[i], r.withTrimmedLeft (42).withTrimmedRight (12), Justification::centredLeft, true);
                add (r, [this, t = c.target, i, sel, goal]   // πάτημα: διαλέγει· δεύτερο πάτημα: ανοίγει το παράθυρό του· στο Move: η νέα θέση
                {
                    armId = {};
                    if (goal) { if (host.fxMove) host.fxMove (t, fxSel, i); fxSel = i; fxMoving = false; }
                    else if (sel && ! fxMoving) { if (host.fxOpen) host.fxOpen (t, i); }
                    else { fxTarget = t; fxSel = i; fxMoving = false; }
                    repaint();
                });
            }
            if (c.canAdd)
            {
                const auto r = place (h); const bool hv = hov (r);
                g.setColour (hv ? Colour (0xff423d39) : Colour (0xff2c2826)); g.fillEllipse (r.toFloat());
                g.setColour (lineC()); g.drawEllipse (r.toFloat().reduced (0.5f), 1.0f);
                const auto m = r.toFloat().getCentre();
                g.setColour (Colour (0xffb9b0a7)); g.fillRect (m.x - 6.0f, m.y - 1.0f, 12.0f, 2.0f); g.fillRect (m.x - 1.0f, m.y - 6.0f, 2.0f, 12.0f);
                add (r, [this, t = c.target] { close(); if (host.fxAdd) host.fxAdd (t); });   // η λίστα των plugins ανοίγει στην ίδια οθόνη
            }
            else if (n == 0) { g.setColour (dim()); g.setFont (font (13.0f)); g.drawText ("No plugin here yet", x0, y, right - x0, h, Justification::centredLeft, false); }
            y += h + 10;
            if (mine && fxSel >= 0)
            {
                const String id = "fx" + String (c.target) + "/" + String (fxSel);
                x = x0;
                const int i = fxSel, t = c.target;
                const Chip a[] { { "Open", false, [this, t, i] { if (host.fxOpen) host.fxOpen (t, i); } },
                                 { "Swap", false, [this, t, i] { close(); if (host.fxSwap) host.fxSwap (t, i); } },
                                 { "Move", fxMoving, [this] { fxMoving = ! fxMoving; }, n > 1 },
                                 { armed (id) ? "Press again" : t == -4 ? "Delete block" : "Delete", false, [this, id, t, i] { twice (id, [this, t, i] { fxSel = -1; if (host.fxDelete) host.fxDelete (t, i); }); }, true, armed (id) } };
                for (auto& q : a) { const int w = chipW (q); chip (g, { x, y, w, 32 }, q); x += w + 8; }
                if (fxMoving) { g.setColour (dim()); g.setFont (font (13.0f)); g.drawText ("Press its new place", x + 4, y, right - x, 32, Justification::centredLeft, true); }
                y += 32 + 12;
            }
            y += rowH > 55 ? 6 : 0;
        }
    }

    // ---------- Sound ----------
    void setAccept (float v) { if (host.smartAcceptSet) host.smartAcceptSet (juce::jlimit (0.0f, 1.0f, std::round (v * 20.0f) / 20.0f)); repaint(); }
    void paintSound (juce::Graphics& g)
    {
        using namespace juce;
        row (g, "Audio and MIDI", host.audioSummary && host.audioSummary().isNotEmpty() ? host.audioSummary() : String ("Output, buffer, keyboards"), { { "Open", false, host.openAudio } });
        const bool in = host.audioInGet && host.audioInGet() != 0;
        if (host.phonesGet && host.phonesPairs)
        {
            const int pairs = host.phonesPairs();   // πόσα ζεύγη εξόδων έχει η κάρτα
            auto ph = choice ({ "Off", "3-4", "5-6", "7-8" }, host.phonesGet(), host.phonesSet);
            for (int i = 1; i < 4; ++i) ph[(size_t) i].enabled = i < pairs;
            row (g, "Metronome", "While a loop waits and records", offOn (host.clickOnGet() != 0, host.clickOnSet));
            row (g, "Headphones", pairs < 2 ? String ("This device has only outputs 1-2") : String ("The metronome plays only here"), ph);
            row (g, "In the headphones", {}, choice ({ "Click", "Music + click" }, host.phonesMusicGet(), host.phonesMusicSet));
            row (g, "Click level", "Press to hear it", choice ({ "Low", "Medium", "High" }, host.clickLevelGet(), host.clickLevelSet));
        }
        row (g, "Audio In", host.audioInInfo ? host.audioInInfo() : String ("Sound from the device, e.g. iPad"), offOn (in, host.audioInSet));
        row (g, "Input pair", {}, choice ({ "1-2", "3-4", "5-6", "7-8" }, host.audioInPairGet ? host.audioInPairGet() : 0, host.audioInPairSet));
        row (g, "Input level", {}, choice ({ "25%", "50%", "75%", "100%" }, host.audioInLevelGet ? host.audioInLevelGet() : 2, host.audioInLevelSet));
        const bool on = host.smartOnGet && host.smartOnGet() != 0;
        const float acc = host.smartAcceptGet ? host.smartAcceptGet() : 0.6f;
        auto c = offOn (on, host.smartOnSet);
        c.insert (c.begin(), { "Open", false, [this] { showPage (Smart); } });
        row (g, "Smart master", "Strength " + String (roundToInt (acc * 100.0f)) + "%", c);
        const bool av = host.linkAvailable && host.linkAvailable(), link = host.linkGet && host.linkGet();
        auto l = offOn (link, [this, link] (int v) { if ((v != 0) != link && host.linkToggle) host.linkToggle(); });
        for (auto& q : l) q.enabled = av;
        row (g, "Ableton Link", av ? String() : String ("Not in this version"), l);
    }

    // ---------- Control ----------
    void paintControl (juce::Graphics& g)
    {
        using namespace juce;
        row (g, "Pedals and keys", "Press a button of Flow, then the pedal. Esc cancels", { { "Assign", false, [this] { if (host.learnStart) host.learnStart (1); close(); } }, { "Remove", false, [this] { if (host.learnStart) host.learnStart (2); close(); } } });

        const int waiting = host.pedalLearning ? host.pedalLearning() : -1;
        std::vector<Chip> p; int learnt = -1;
        for (int i = 0; i < 6; ++i)
        {
            const int cc = host.pedalCcGet ? host.pedalCcGet (i) : -1;
            if (waiting == i) learnt = cc;
            p.push_back ({ String (i + 1), waiting == i, [this, i] { if (host.pedalLearn) host.pedalLearn (i); }, true, false, cc < 0 ? String ("none") : "CC " + String (cc) });
        }
        row (g, "Volume pedals", waiting >= 0 ? "Move pedal " + String (waiting + 1) + ", or press it again to leave it" : "Press a number, then move the pedal", p);
        if (waiting >= 0 && learnt >= 0) row (g, "Pedal " + String (waiting + 1), "Block " + String (waiting + 1) + ", CC " + String (learnt), { { "Clear", false, [this, waiting] { if (host.pedalClear) host.pedalClear (waiting); } } });

        const auto cc = host.masterCcText ? host.masterCcText() : String();
        row (g, "Master volume knob", cc.isEmpty() ? String ("Press Assign, then move the knob") : cc,
             { { "Assign", false, host.masterAssign }, { "Remove", false, host.masterRemove, cc.isNotEmpty() } });
        const auto pc = host.panicCodeText ? host.panicCodeText() : String();
        row (g, "Panic pedal", pc.isEmpty() ? String ("Press Assign, then the pedal or key") : pc,
             { { "Assign", false, host.panicAssign }, { "Remove", false, [this] { if (host.panicRemove) host.panicRemove(); if (onChanged) onChanged(); }, pc.isNotEmpty() } });
        const int ms = host.tapMsGet ? host.tapMsGet() : 500;
        row (g, "Pedal press wait", "For double presses", choice ({ "0.5 s", "0.7 s", "1.0 s" }, ms < 600 ? 0 : ms < 900 ? 1 : 2, [this] (int v) { if (host.tapMsSet) host.tapMsSet (v == 0 ? 500 : v == 1 ? 700 : 1000); }));
        row (g, "Note quantize", {}, choice ({ "Off", "1/8", "1/16" }, host.snapQGet ? host.snapQGet() : 0, host.snapQSet));
        const auto ks = host.orbKnobs ? host.orbKnobs() : std::vector<OrbKnob>();
        int n = 0; for (int r = 0; r < 4; ++r) if ((size_t) r * 4 < ks.size() && ks[(size_t) r * 4].bound) ++n;
        row (g, "Orb knobs", String (n) + " of 4 assigned", { { "Open", false, [this] { showPage (OrbKnobs); } } });
    }
    void paintOrbKnobs (juce::Graphics& g)   // ο πρώτος knob κάθε δαχτυλιδιού του orb
    {
        using namespace juce;
        const auto ks = host.orbKnobs ? host.orbKnobs() : std::vector<OrbKnob>();
        for (int r = 0; r < 4; ++r)
        {
            const int slot = r * 4;
            if (slot >= (int) ks.size()) break;
            const auto& k = ks[(size_t) slot];
            const bool lrn = host.orbLearnSlot && host.orbLearnSlot() == slot;
            row (g, "Ring " + String (r + 1), lrn ? String ("Move a parameter in a plugin window") : k.bound ? k.name + ", " + String (roundToInt (jlimit (0.0f, 1.0f, k.value) * 100.0f)) + "%" : String ("Free"),
                 { { "Assign", lrn, [this, slot] { if (host.orbAssign) host.orbAssign (slot); } }, { "Remove", false, [this, slot] { if (host.orbClear) host.orbClear (slot); }, k.bound } });
        }
    }

    // ---------- Plugins: ποια φαίνονται στις λίστες ----------
    void paintPlugins (juce::Graphics& g)
    {
        using namespace juce;
        const bool busy = host.scanBusy && host.scanBusy();
        row (g, "Show in the lists", {}, { { "All", false, [this] { if (host.pluginAllSet) host.pluginAllSet (true); } }, { "None", false, [this] { if (host.pluginAllSet) host.pluginAllSet (false); } },
                                           { busy ? "Scanning" : "Scan", busy, host.scanPlugins, ! busy } });
        row (g, "Audio Units", "The built-in Apple plugins", offOn (host.auGet && host.auGet(), [this] (int v) { if (host.auSet) host.auSet (v != 0); }));
        g.setColour (Colour (0xff3e3a37)); g.fillRect (cx, y, cw, 1);
        y += 10;
        const auto rows = host.plugins ? host.plugins() : std::vector<PluginRow>();
        static const char* types[3] { "VST", "FX", "MIDI FX" };
        for (auto& r : rows)
        {
            const Rectangle<int> rr (cx, y, cw, 36);
            y += 41;
            if (! rr.intersects (clip)) continue;
            g.setColour (hov (rr) ? Colour (0xff36322f) : card()); g.fillRoundedRectangle (rr.toFloat(), 10.0f);
            g.setColour (r.on ? txt() : dim().withAlpha (0.6f)); g.setFont (font (15.0f));
            g.drawText (r.name, rr.withTrimmedLeft (15).withTrimmedRight (190), Justification::centredLeft, true);
            g.setColour (dim()); g.setFont (font (13.0f));
            g.drawText (String (r.type >= 0 && r.type < 3 ? types[r.type] : "") + (r.format == "AudioUnit" ? "  AU" : ""), rr.getRight() - 175, rr.getY(), 110, 36, Justification::centredLeft, false);
            const Rectangle<float> d ((float) rr.getRight() - 36.0f, (float) rr.getY() + 8.0f, 20.0f, 20.0f);
            g.setColour (Colour (0xff111111)); g.fillEllipse (d);
            if (r.on) { g.setColour (white()); g.fillEllipse (d.reduced (6.0f)); }
            add (rr, [this, key = r.key, on = r.on] { if (host.pluginOnSet) host.pluginOnSet (key, ! on); repaint(); });
        }
        if (rows.empty()) { g.setColour (dim()); g.setFont (font (14.0f)); g.drawText ("No plugins yet. Press Scan", cx, y, cw, 30, Justification::centredLeft, false); y += 40; }
    }

    // ---------- View ----------
    void paintView (juce::Graphics& g)
    {
        using namespace juce;
        const bool dark = host.darkGet && host.darkGet(), tight = getHeight() < 420;
        const int tw = tight ? 150 : 212, th = tight ? 86 : 132;
        g.setColour (txt()); g.setFont (font (16.0f)); g.drawText ("Colour", cx, y + 6, 200, 24, Justification::centredLeft, false);
        for (int i = 0; i < 2; ++i)   // μικρογραφία του παραθύρου
        {
            const Rectangle<int> r (cx + cw - 3 - (2 - i) * tw - (1 - i) * 18, y + 8, tw, th);
            const bool on = dark == (i == 1);
            const auto f = r.toFloat();
            g.setGradientFill (ColourGradient (hobby::bodyTop (i == 1), 0.0f, f.getY(), hobby::bodyBottom (i == 1), 0.0f, f.getBottom(), false)); g.fillRoundedRectangle (f, 13.0f);
            if (on || hov (r)) { g.setColour (on ? white() : dim()); g.drawRoundedRectangle (f.expanded (4.0f), 16.0f, 2.0f); }
            g.setColour (hobby::kScreen);
            g.fillRoundedRectangle (f.getX() + 9.0f, f.getY() + (float) th * 0.15f, (float) tw - 18.0f, (float) th * 0.41f, 5.0f);
            for (int k = 0; k < 3; ++k) g.fillRoundedRectangle (f.getX() + 12.0f + (float) k * (float) th * 0.145f, f.getY() + (float) th * 0.62f, (float) th * 0.106f, (float) th * 0.106f, 3.0f);
            g.fillRoundedRectangle (f.getX() + 9.0f, f.getY() + (float) th * 0.79f, (float) tw - 18.0f, (float) th * 0.13f, 4.0f);
            g.setColour (on ? white() : Colour (0xffb9b0a7)); g.setFont (font (15.0f));
            g.drawText (i == 1 ? "Dark" : "Light", r.getX(), r.getBottom() + 8, tw, 20, Justification::centred, false);
            add (r.withHeight (th + 30), [this, i] { if (host.darkSet) host.darkSet (i == 1); repaint(); });
        }
        y += th + 46; first = false;
        auto w = choice ({ "Compact", "Default", "Large", "Free" }, host.windowSizeGet ? host.windowSizeGet() : 1, host.windowSizeSet);
        for (int i = 0; i < 4; ++i) w[(size_t) i].enabled = ! host.windowSizeFits || host.windowSizeFits (i);
        row (g, "Window size", "Free: drag the edges", w);
        const bool help = host.helpGet && host.helpGet();
        row (g, "Help", "Tips at the bottom of the window", offOn (help, [this, help] (int v) { if ((v != 0) != help && host.helpToggle) host.helpToggle(); }));
        if (const String v = host.version ? host.version() : String(); v.isNotEmpty()) row (g, "Version", "Flow " + v, {});
    }

    // ---------- Smart master ----------
    void paintSmart (juce::Graphics& g)
    {
        using namespace juce;
        const Colour amber (0xffebb45a), ok (0xfff3f4f6);
        const int W = getWidth(), H = getHeight();
        const bool on = host.smartOnGet && host.smartOnGet() != 0;
        const float acc = host.smartAcceptGet ? host.smartAcceptGet() : 0.6f;
        // πάνω λωρίδα: δείκτης ποσοστού, On / Off
        const int sh = H < 420 ? 54 : 70;
        const Rectangle<int> strip (40, 56, W - 80, sh);
        g.setColour (card()); g.fillRoundedRectangle (strip.toFloat(), 16.0f);
        g.setColour (lineC()); g.drawRoundedRectangle (strip.toFloat().reduced (0.5f), 16.0f, 1.0f);
        dialRect = { strip.getX() + 10, strip.getY() + 6, sh - 12, sh - 12 };
        {
            Path tr, vp; const float cx = (float) dialRect.getCentreX(), cy = (float) dialRect.getCentreY(), r = (float) dialRect.getWidth() * 0.5f - 5.0f;
            const float st0 = degreesToRadians (-135.0f), full = degreesToRadians (270.0f);
            tr.addCentredArc (cx, cy, r, r, 0.0f, st0, st0 + full, true);
            vp.addCentredArc (cx, cy, r, r, 0.0f, st0, st0 + full * jmax (0.003f, acc), true);
            g.setColour (Colour (0xff3c3835)); g.strokePath (tr, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (ok); g.strokePath (vp, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (txt()); g.setFont (font (14.0f, true));
        g.drawText ("Accept corrections", strip.getX() + sh + 14, strip.getY() + 8, 260, 20, Justification::centredLeft, false);
        g.setColour (dim()); g.setFont (font (11.0f));
        g.drawText ("Drag the dial. 0 % = measure only", strip.getX() + sh + 14, strip.getY() + 28, 300, 16, Justification::centredLeft, false);
        g.setColour (ok); g.setFont (font (22.0f, true));
        g.drawText (String ((int) std::round (acc * 100.0f)) + " %", strip.getX() + sh + 330, strip.getY(), 100, sh, Justification::centredLeft, false);
        {
            const Rectangle<int> o (strip.getRight() - 160, strip.getY() + (sh - 40) / 2, 150, 40);
            g.setColour (on ? Colour (0xff4a4642) : Colour (0xff2a2725)); g.fillRoundedRectangle (o.toFloat(), 20.0f);
            g.setColour (on ? ok : lineC()); g.drawRoundedRectangle (o.toFloat().reduced (1.0f), 20.0f, on ? 2.0f : 1.0f);
            g.setColour (on ? txt() : dim()); g.setFont (font (14.0f, true));
            g.drawText (on ? "On" : "Off", o, Justification::centred, false);
            hits.push_back ({ o, [this, on] { if (host.smartOnSet) host.smartOnSet (on ? 0 : 1); repaint(); } });
        }

        // κάρτες block (μόνο όσα έχουν plugin)
        const auto blocks = host.smartBlocks ? host.smartBlocks() : std::vector<SmartBlock>();
        std::vector<int> idx;
        for (int b = 0; b < (int) blocks.size(); ++b) if (blocks[(size_t) b].active) idx.push_back (b);
        const int top = strip.getBottom() + 10, bottom = H - 26;
        if (idx.empty())
        {
            g.setColour (dim()); g.setFont (font (14.0f));
            g.drawText ("No block has an instrument yet.", 40, top + 20, W - 80, 24, Justification::centredLeft, false);
            return;
        }
        const int n = (int) idx.size(), gap = 12;
        const int cw = jmin (260, (W - 80 - (n - 1) * gap) / n), ch = bottom - top;
        static const char* typeNames[] = { "Smart", "Bass", "Keys", "Pad", "Lead", "Strings", "Drums", "FX", "Arp" };
        const bool compact = ch < 300;
        for (int q = 0; q < n; ++q)
        {
            const int b = idx[(size_t) q];
            const auto& B = blocks[(size_t) b];
            const Rectangle<int> c (40 + q * (cw + gap), top, cw, ch);
            g.setColour (card()); g.fillRoundedRectangle (c.toFloat(), 16.0f);
            g.setColour (lineC()); g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 16.0f, 1.0f);
            int y = c.getY() + 8;
            if (! compact)
            {
                g.setColour (dim()); g.setFont (font (11.0f, true));
                g.drawText ("Block " + String (b + 1), c.getX() + 12, y, cw - 24, 14, Justification::centredLeft, false);
                g.setColour (txt()); g.setFont (font (15.0f, true));
                g.drawText (B.name, c.getX() + 12, y + 14, cw - 24, 20, Justification::centredLeft, true);
                y += 38;
            }
            // τύπος ήχου: ένα κουμπί που αλλάζει με κάθε πάτημα
            const Rectangle<int> tp (c.getX() + 10, y, cw - 20, 26);
            const bool typed = B.type != 0;
            g.setColour (typed ? Colour (0xff4a4642) : Colour (0xff242220)); g.fillRoundedRectangle (tp.toFloat(), 13.0f);
            g.setColour (typed ? ok : lineC()); g.drawRoundedRectangle (tp.toFloat().reduced (0.5f), 13.0f, typed ? 1.6f : 1.0f);
            g.setColour (typed ? txt() : dim()); g.setFont (font (12.5f, true));
            g.drawText (String (b + 1) + "  " + String (typeNames[jlimit (0, 8, B.type)]), tp, Justification::centred, false);
            hits.push_back ({ tp, [this, b, B] { if (host.smartTypeSet) host.smartTypeSet (b, (B.type + 1) % 8); repaint(); } });
            y += 34;

            // κάτω μέρος: πλάτος stereo + πρόταση
            const int sugH = compact ? 40 : 52, stH = compact ? 34 : 40;
            const int ringTop = y, ringBottom = c.getBottom() - sugH - stH - 14;
            const int D = jlimit (48, cw - 20, ringBottom - ringTop);
            const float rcx = (float) c.getCentreX(), rcy = (float) ringTop + (float) (ringBottom - ringTop) * 0.5f;
            const float R0 = (float) D * 0.5f, th = jmax (3.5f, R0 * 0.16f);
            const bool dim0 = ! on || B.type == 0;
            auto over = [&] (float v, float lm) { return on && B.type != 0 && v > lm; };
            {
                float lm6[6]; for (int k = 0; k < 6; ++k) lm6[k] = B.lim[k];
                hobby::drawSmartLanes (g, rcx, rcy, R0, th * 3.4f, B.band, lm6, ! dim0, Colour (0xff343130), txt().withAlpha (0.85f), B.colour);
            }

            // πλάτος: κύκλος με γεμάτο σχήμα
            const float sr = (float) (stH - 12) * 0.5f + 2.0f;
            const float scx = (float) c.getX() + 12.0f + sr, scy = (float) (ringBottom + 6 + stH / 2);
            const bool wOver = over (B.width, B.lim[6]);
            hobby::drawSmartWidth (g, scx, scy, sr, 0.0f, 3.0f, B.width, B.lim[6], on && B.type != 0, on);
            g.setColour (wOver ? amber : txt()); g.setFont (font (compact ? 14.0f : 17.0f, true));
            g.drawText (String ((int) std::round (B.width * 100.0f)) + " %", (int) (scx + sr + 22.0f), (int) (scy - 12.0f), cw - (int) (sr * 2.0f) - 48, 24, Justification::centredLeft, false);

            // πρόταση / κατάσταση
            const Rectangle<int> sg (c.getX() + 8, c.getBottom() - sugH - 8, cw - 16, sugH);
            float na[6]; for (int k = 0; k < 6; ++k) na[k] = on && B.type != 0 ? B.need[k] : 0.0f;
            const String corr = on && B.type != 0 ? hobby::smartCorrectionText (na, B.needW, acc) : String();
            bool applied = B.appW < 0.98f; for (int k = 0; k < 6; ++k) if (B.app[k] > 0.2f) applied = true;
            const bool need = corr.isNotEmpty();
            g.setColour (Colour (0xff242220)); g.fillRoundedRectangle (sg.toFloat(), 12.0f);
            g.setColour (need ? amber : lineC()); g.drawRoundedRectangle (sg.toFloat().reduced (0.5f), 12.0f, need ? 1.5f : 1.0f);
            g.setFont (font (11.5f, true));
            String l1;
            if (! on || B.type == 0) l1 = B.type == 0 ? "Pick a sound type" : "Smart master is off";
            else if (need) l1 = String (typeNames[B.type]) + ": over the limit";
            else l1 = applied ? "Correcting" : "In range";
            g.setColour (need ? amber : dim());
            g.drawText (l1, sg.getX() + 10, sg.getY() + 5, sg.getWidth() - 20, 16, Justification::centredLeft, true);
            if (need) { g.setColour (txt()); g.setFont (font (11.0f)); g.drawFittedText (corr, sg.getX() + 10, sg.getY() + 22, sg.getWidth() - 20, 26, Justification::centredLeft, 2); }
        }
        // υπόμνημα
        {
            int x = 40; const int y = H - 20;
            g.setFont (font (11.0f));
            g.setColour (dim());
            g.drawText ("Lanes from outside to inside: Sub, Low, Low-Mid, Mid, High-Mid, High. White tick = limit of the sound type. Cream = over the limit. Circle = stereo width.", x + 10, y, W - x - 50, 15, Justification::centredLeft, true);
        }
    }

    void timerCallback() override { repaint(); }

    juce::Typeface::Ptr typeface;
    juce::TextEditor nameEditor;
    std::vector<Hit> hits;
    std::vector<SetInfo> setList;
    juce::Rectangle<int> clip, dialRect;
    juce::Point<int> mouse { -1, -1 };
    juce::String armId;
    juce::uint32 armUntil = 0, setsAt = 0, savedAt = 0;
    int cx = 226, cw = 600, y = 0, rowH = 60, scroll = 0, maxScroll = 0;
    bool first = true, naming = false, direct = false, mouseHeld = false;
    bool dialDrag = false, dialMoved = false;
    int dialY0 = 0;
    float dialV0 = 0.0f;
};
