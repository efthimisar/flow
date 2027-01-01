#pragma once
// Οθόνη ρυθμίσεων μέσα στο Flow: πλέγμα από πλακάκια και μία καρτέλα για το καθένα (χωρίς λίστες και χωρίς παράθυρα).
// Το Main δίνει τις λειτουργίες μέσω του Host· εδώ υπάρχει μόνο η εμφάνιση και τα κλικ.
#include <juce_gui_basics/juce_gui_basics.h>
#include "HobbyStyle.h"
#include <functional>
#include <vector>

class SettingsScreen : public juce::Component, private juce::Timer
{
public:
    struct PaintBlock   // Rec Audio info: ομάδα και sequencer ανά block (για το flow_paint.json)
    {
        bool active = false;
        juce::String name;
        juce::Colour col;
        int group = -1;    // -1 καμία, 0 percussion, 1 bass/arp, 2 pads/strings, 3 keys, 4 solo, 5 fx
        int seq = 0;       // 0 auto, 1 Flow, 2 plugin
    };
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

    struct ToolItem { juce::String glyph, label, tip; juce::Colour colour; bool enabled = true, armed = false; std::function<void()> fn; };
    struct OrbKnob { bool bound = false; juce::String name; float value = 0.0f; };

    struct PluginRow { juce::String name, format, key; int type = -1; bool on = true; };   // type: 0 = VST, 1 = FX, 2 = MIDI FX, -1 = άγνωστο

    struct Host
    {
        std::function<std::vector<ToolItem>()> tools;          // εργαλεία του επιλεγμένου block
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
        struct Export { double seconds = 0.0, progress = -1.0; juce::String done; };   // κομμάτι του Linear (0 = δεν υπάρχει) · < 0 = δεν γράφεται τώρα · το τελευταίο αρχείο
        std::function<Export()> exportInfo;
        std::function<void()> exportStart, exportCancel, exportShow;   // exportShow: το αρχείο στο Finder
        std::function<int()> recAutoGet;
        std::function<void (int)> recAutoSet;
        std::function<std::vector<PaintBlock>()> paintBlocks;
        std::function<void (int, int)> paintGroupSet, paintSeqSet;   // block, τιμή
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
        std::function<int()> autoLoopGet;
        std::function<void (int)> autoLoopSet;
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
        nameEditor.setColour (juce::TextEditor::focusedOutlineColourId, hobby::kOn);
        nameEditor.setColour (juce::CaretComponent::caretColourId, hobby::kOn);
        nameEditor.setIndents (14, 10);
        nameEditor.onReturnKey = [this] { doSave(); };
    }
    ~SettingsScreen() override { stopTimer(); }

    Host host;
    std::function<void()> onChanged, onClose;

    // η οθόνη Smart master ανοίγει απευθείας από το δικό της κουμπί (όχι από το πλέγμα των ρυθμίσεων)
    void openSmart()
    {
        open();
        direct = true; page = Smart;
        repaint();
    }
    // η λίστα των sets από το Maschine Jam: BROWSE ανοίγει / κλείνει, ο encoder διαλέγει, πάτημα φορτώνει
    int pick = -1;
    bool pickInView = false;
    void openLoad()
    {
        open(); direct = true; page = Load; pick = 0;
        const auto sets = host.listSets ? host.listSets() : std::vector<SetInfo>();
        for (int i = 0; i < (int) sets.size(); ++i) if (sets[(size_t) i].current) pick = i;
        pickInView = true; repaint();
    }
    bool isPicking() const { return isVisible() && page == Load && pick >= 0; }
    void movePick (int d)
    {
        const int n = host.listSets ? (int) host.listSets().size() : 0;
        if (n > 0) { pick = juce::jlimit (0, n - 1, pick + d); pickInView = true; repaint(); }
    }
    void loadPick()
    {
        const auto sets = host.listSets ? host.listSets() : std::vector<SetInfo>();
        if (! juce::isPositiveAndBelow (pick, (int) sets.size())) return;
        const auto f = sets[(size_t) pick].file;
        close();
        if (host.loadSet) host.loadSet (f);
    }
    bool isSmartDirect() const { return isVisible() && direct && page == Smart; }
    void open()
    {
        direct = false;
        page = Home; pick = -1; selTile = -1; loadScroll = 0; saved = false; waitPanic = false;
        nameEditor.setVisible (false);
        setVisible (true); toFront (false);
        startTimerHz (12);
        repaint();
    }
    void close()
    {
        stopTimer();
        nameEditor.setVisible (false);
        setVisible (false);
        if (onClose) onClose();
    }
    void hideForPanel() { stopTimer(); nameEditor.setVisible (false); setVisible (false); }   // χωρίς onClose: επιστρέφει με open()
    // Esc: πίσω στο πλέγμα, και από το πλέγμα κλείνει
    bool goBack() { if (page == Home || direct) { close(); return true; } showPage (backPage()); return true; }

    void resized() override { layoutEditor(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        hits.clear();
        g.setColour (hobby::kScreen);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 14.0f);

        static const char* titles[] = { "SETTINGS", "SAVE SET", "LOAD SET", "RESTORE LAST SESSION", "EXPORT", "MASTER OUTPUT", "PANIC", "ORB IMAGES", "LOOP RECORDING", "MIDI LEARN", "WINDOW SIZE", "SMART MASTER", "BLOCK TOOLS", "ORB KNOBS", "SETS", "VOLUME PEDALS", "MY PLUGINS", "REC AUDIO INFO" };
        g.setColour (dim()); g.setFont (font (13.0f, true));
        g.drawText (titles[(int) page], 40, 26, 500, 20, Justification::centredLeft, false);
        {
            const Rectangle<int> r (getWidth() - 40 - 26, 22, 26, 26);
            g.setColour (hov (r) ? Colour (0xff4a4440) : Colour (0xff36322f));
            g.fillEllipse (r.toFloat());
            g.setColour (txt());
            g.drawLine ((float) r.getX() + 8.0f, (float) r.getY() + 8.0f, (float) r.getRight() - 8.0f, (float) r.getBottom() - 8.0f, 2.0f);
            g.drawLine ((float) r.getX() + 8.0f, (float) r.getBottom() - 8.0f, (float) r.getRight() - 8.0f, (float) r.getY() + 8.0f, 2.0f);
            hits.push_back ({ r, [this] { if (page == Home || direct) close(); else showPage (backPage()); } });
        }

        switch (page)
        {
            case Home:   paintHome (g); break;
            case Save:   paintSave (g); break;
            case Load:   paintLoad (g); break;
            case Restore: paintRestore (g); break;
            case RecFolder: paintRecFolder (g); break;
            case Master: paintMaster (g); break;
            case Panic:  paintPanic (g); break;
            case LoopRec: paintLoopRec (g); break;
            case Learn:  paintLearn (g); break;
            case WindowSize: paintWindowSize (g); break;
            case Smart: paintSmart (g); break;
            case Tools:  paintTools (g); break;
            case OrbKnobs: paintOrbKnobs (g); break;
            case Sets:   paintSets (g); break;
            case Pedals: paintPedals (g); break;
            case Plugins: paintPlugins (g); break;
            case PaintInfo: paintPaintInfo (g); break;
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { mouse = e.getPosition(); repaint(); }
    void mouseExit (const juce::MouseEvent&) override { mouse = { -1, -1 }; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        mouse = e.getPosition();
        mouseHeld = true; repaint();
        dialDrag = (page == Smart || (page == Home && selTile == 11)) && dialRect.contains (mouse) && host.smartAcceptSet != nullptr;
        dialY0 = e.getPosition().y; dialV0 = host.smartAcceptGet ? host.smartAcceptGet() : 0.0f; dialMoved = false;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dialDrag) return;
        const int dy = dialY0 - e.getPosition().y;
        if (std::abs (dy) > 2) dialMoved = true;
        host.smartAcceptSet (juce::jlimit (0.0f, 1.0f, std::round ((dialV0 + (float) dy / 150.0f) * 20.0f) / 20.0f));
        repaint();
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
        if (page != Load && page != Plugins) return;
        loadScroll = juce::jlimit (0, juce::jmax (0, loadMaxScroll), loadScroll - (int) (w.deltaY * 220.0f));
        repaint();
    }

private:
    enum Page { Home = 0, Save, Load, Restore, RecFolder, Master, Panic, OrbImages, LoopRec, Learn, WindowSize, Smart, Tools, OrbKnobs, Sets, Pedals, Plugins, PaintInfo };
    struct Hit { juce::Rectangle<int> r; std::function<void()> fn; };
    Page backPage() const { return (page == Save || page == Load || page == Restore) ? Sets : Home; }

    static juce::Colour dim()  { return juce::Colour (0xff968e86); }
    static juce::Colour txt()  { return juce::Colour (0xffe6e0d8); }
    static juce::Colour card() { return juce::Colour (0xff2e2a28); }
    static juce::Colour lineC(){ return juce::Colour (0xff3e3a37); }
    juce::Font font (float h, bool bold = false) const { auto f = hobby::makeFont (typeface, h); return bold ? f.boldened() : f; }
    bool hov (const juce::Rectangle<int>& r) const { return r.contains (mouse); }

    void showPage (Page p)
    {
        page = p; loadScroll = 0; saved = false; waitPanic = false;
        nameEditor.setVisible (p == Save);
        if (p == Save)
        {
            nameEditor.setText (host.currentSetName ? host.currentSetName() : juce::String(), false);
            if (nameEditor.getText().trim().isEmpty() || nameEditor.getText() == juce::String::fromUTF8 ("\xe2\x80\x93")) nameEditor.setText ("Set", false);
            layoutEditor();
            nameEditor.grabKeyboardFocus();
            nameEditor.selectAll();
        }
        repaint();
    }
    void layoutEditor() { nameEditor.setBounds (40, 98, juce::jmin (520, getWidth() - 80 - 200), 42); }

    // ---------- στοιχεία ----------
    void pill (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, bool main, bool enabled, std::function<void()> fn)
    {
        using namespace juce;
        const bool h = enabled && hov (r);
        g.setColour (main ? Colour (h ? 0xff315040 : 0xff284234) : Colour (h ? 0xff423d39 : 0xff36322f));
        g.fillRoundedRectangle (r.toFloat(), (float) r.getHeight() * 0.5f);
        g.setColour (main ? hobby::kOn : lineC());
        g.drawRoundedRectangle (r.toFloat().reduced (1.0f), (float) r.getHeight() * 0.5f, main ? 2.0f : 1.0f);
        g.setColour (! enabled ? dim().withAlpha (0.5f) : main ? hobby::kOn : txt());
        g.setFont (font (14.0f, true));
        g.drawText (t, r, Justification::centred, false);
        if (enabled) hits.push_back ({ r, std::move (fn) });
    }
    void note (juce::Graphics& g, const juce::String& t, int y)
    {
        g.setColour (juce::Colour (0xff786f67)); g.setFont (font (11.0f));
        g.drawText (t, 40, y, getWidth() - 80, 16, juce::Justification::centredLeft, false);
    }
    void toggleSwitch (juce::Graphics& g, juce::Rectangle<float> sw, bool on)
    {
        g.setColour (on ? juce::Colour (0xff284234) : juce::Colour (0xff3e3a37));
        g.fillRoundedRectangle (sw, sw.getHeight() * 0.5f);
        g.setColour (on ? hobby::kOn : dim());
        const float d = sw.getHeight() - 4.0f;
        g.fillEllipse (on ? sw.getRight() - d - 2.0f : sw.getX() + 2.0f, sw.getY() + 2.0f, d, d);
    }

    void drawIcon (juce::Graphics& g, int kind, juce::Point<float> c, juce::Colour col)
    {
        using namespace juce;
        g.setColour (col);
        Path p;
        const PathStrokeType st (2.2f, PathStrokeType::curved, PathStrokeType::rounded);
        switch (kind)
        {
            case 0: drawSymbol (g, Symbol::Sliders, c, 30.0f, col); break;
            case 1: // save: βέλος κάτω προς δίσκο
                p.startNewSubPath (c.x, c.y - 11.0f); p.lineTo (c.x, c.y + 3.0f);
                p.startNewSubPath (c.x - 7.0f, c.y - 3.0f); p.lineTo (c.x, c.y + 5.0f); p.lineTo (c.x + 7.0f, c.y - 3.0f);
                p.startNewSubPath (c.x - 11.0f, c.y + 11.0f); p.lineTo (c.x + 11.0f, c.y + 11.0f);
                g.strokePath (p, st); break;
            case 2: // load: βέλος πάνω
                p.startNewSubPath (c.x, c.y + 4.0f); p.lineTo (c.x, c.y - 9.0f);
                p.startNewSubPath (c.x - 7.0f, c.y - 3.0f); p.lineTo (c.x, c.y - 11.0f); p.lineTo (c.x + 7.0f, c.y - 3.0f);
                p.startNewSubPath (c.x - 11.0f, c.y + 11.0f); p.lineTo (c.x + 11.0f, c.y + 11.0f);
                g.strokePath (p, st); break;
            case 3: // restore: κυκλικό βέλος
                p.addCentredArc (c.x, c.y, 10.0f, 10.0f, 0.0f, degreesToRadians (40.0f), degreesToRadians (330.0f), true);
                g.strokePath (p, st);
                { Path a; a.startNewSubPath (c.x + 10.0f, c.y - 11.0f); a.lineTo (c.x + 10.0f, c.y - 2.0f); a.lineTo (c.x + 2.0f, c.y - 6.0f); a.closeSubPath(); g.fillPath (a); }
                break;
            case 4: drawSymbol (g, Symbol::Folder, c, 30.0f, col); break;
            case 5: drawSymbol (g, Symbol::Speaker, c, 30.0f, col); break;
            case 6: g.setFont (font (30.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x88\x9e"), Rectangle<float> (c.x - 20.0f, c.y - 18.0f, 40.0f, 36.0f), Justification::centred, false); break;
            case 7: g.setColour (col); g.setFont (font (30.0f, true)); g.drawText ("!", Rectangle<float> (c.x - 20.0f, c.y - 18.0f, 40.0f, 36.0f), Justification::centred, false); break;
            case 9: g.setFont (font (22.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x96\xb6|"), Rectangle<float> (c.x - 24.0f, c.y - 16.0f, 48.0f, 32.0f), Justification::centred, false); break;
            case 10: g.setFont (font (28.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8e"), Rectangle<float> (c.x - 20.0f, c.y - 18.0f, 40.0f, 36.0f), Justification::centred, false); break;
            case 8: drawSymbol (g, Symbol::Window, c, 30.0f, col); break;
            case 11: // smart master: τρεις ομόκεντροι δακτύλιοι
                for (int k = 0; k < 3; ++k)
                {
                    Path a; a.addCentredArc (c.x, c.y, 6.0f + 5.0f * (float) k, 6.0f + 5.0f * (float) k, 0.0f, degreesToRadians (-130.0f), degreesToRadians (130.0f - 30.0f * (float) k), true);
                    g.strokePath (a, st);
                }
                break;
            case 12: g.setFont (font (24.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x86\x92"), Rectangle<float> (c.x - 20.0f, c.y - 16.0f, 40.0f, 32.0f), Justification::centred, false); break;   // Follow
            case 13: g.setFont (font (22.0f, true)); g.drawText ("iPad", Rectangle<float> (c.x - 26.0f, c.y - 14.0f, 52.0f, 28.0f), Justification::centred, false); break;
            case 30: // new: κενή σελίδα με +
                p.addRoundedRectangle (c.x - 9.0f, c.y - 12.0f, 18.0f, 24.0f, 3.0f);
                p.startNewSubPath (c.x - 4.0f, c.y); p.lineTo (c.x + 4.0f, c.y);
                p.startNewSubPath (c.x, c.y - 4.0f); p.lineTo (c.x, c.y + 4.0f);
                g.strokePath (p, st); break;
            case 16: g.setFont (font (28.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x86\xbb"), Rectangle<float> (c.x - 20.0f, c.y - 18.0f, 40.0f, 36.0f), Justification::centred, false); break;
            case 14: g.setFont (font (24.0f, true)); g.drawText (juce::String::fromUTF8 ("\xe2\x87\x84"), Rectangle<float> (c.x - 22.0f, c.y - 16.0f, 44.0f, 32.0f), Justification::centred, false); break;
            case 17: g.setFont (font (26.0f, true)); g.drawText ("?", Rectangle<float> (c.x - 20.0f, c.y - 18.0f, 40.0f, 36.0f), Justification::centred, false); break;
            case 18:   // σάρωση: κυκλικό βέλος γύρω από μεγεθυντικό φακό
            {
                Path a; a.addCentredArc (c.x, c.y, 12.0f, 12.0f, 0.0f, MathConstants<float>::pi * 0.35f, MathConstants<float>::pi * 1.75f, true);
                g.strokePath (a, st);
                const float ax = c.x + 12.0f * std::cos (MathConstants<float>::pi * 0.35f - MathConstants<float>::halfPi), ay = c.y + 12.0f * std::sin (MathConstants<float>::pi * 0.35f - MathConstants<float>::halfPi);
                juce::ignoreUnused (ax, ay);
                Path h2; h2.startNewSubPath (c.x + 12.0f, c.y - 1.0f); h2.lineTo (c.x + 12.0f, c.y - 8.0f); h2.startNewSubPath (c.x + 12.0f, c.y - 1.0f); h2.lineTo (c.x + 5.0f, c.y - 1.0f);
                g.strokePath (h2, st);
                g.drawEllipse (c.x - 5.5f, c.y - 5.5f, 9.0f, 9.0f, 2.0f);
                Path m; m.startNewSubPath (c.x + 1.5f, c.y + 1.5f); m.lineTo (c.x + 6.0f, c.y + 6.0f);
                g.strokePath (m, st);
                break;
            }
            case 20:   // expression pedal: βάση, κεκλιμένη πλάκα, μεντεσές, καλώδιο
            {
                Path b1; b1.addRectangle (c.x - 13.0f, c.y + 5.0f, 26.0f, 4.0f); g.fillPath (b1);
                Path t; t.startNewSubPath (c.x - 13.0f, c.y + 3.0f); t.lineTo (c.x + 13.0f, c.y - 9.0f); t.lineTo (c.x + 13.0f, c.y - 5.0f); t.lineTo (c.x - 13.0f, c.y + 7.0f); t.closeSubPath(); g.fillPath (t);
                g.fillEllipse (c.x - 15.0f, c.y + 2.0f, 6.0f, 6.0f);
                Path cb; cb.startNewSubPath (c.x + 13.0f, c.y + 7.0f); cb.lineTo (c.x + 17.0f, c.y + 7.0f); cb.lineTo (c.x + 17.0f, c.y - 1.0f);
                g.strokePath (cb, PathStrokeType (2.0f));
                break;
            }
            case 22: // export: βέλος που βγαίνει από το κουτί
                p.startNewSubPath (c.x, c.y + 4.0f); p.lineTo (c.x, c.y - 12.0f);
                p.startNewSubPath (c.x - 6.0f, c.y - 6.5f); p.lineTo (c.x, c.y - 12.5f); p.lineTo (c.x + 6.0f, c.y - 6.5f);
                p.startNewSubPath (c.x - 6.0f, c.y - 1.0f); p.lineTo (c.x - 11.0f, c.y - 1.0f); p.lineTo (c.x - 11.0f, c.y + 11.0f); p.lineTo (c.x + 11.0f, c.y + 11.0f); p.lineTo (c.x + 11.0f, c.y - 1.0f); p.lineTo (c.x + 6.0f, c.y - 1.0f);
                g.strokePath (p, st); break;
            case 21: for (int i = 0; i < 3; ++i) g.fillEllipse (c.x - 16.0f + (float) i * 12.0f, c.y - 4.0f, 8.0f, 8.0f); break;   // τρεις τελείες: τα plugins που διαλέγω
            case 15: g.drawEllipse (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f, 2.2f); g.fillEllipse (c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f); break;
            default: break;
        }
    }

    // ---------- αρχική: πλέγμα ----------
    void paintHome (juce::Graphics& g)
    {
        using namespace juce;
        struct Tile { int icon; String title; bool hot, dimmed; std::function<void()> fn; bool card = false; int cardId = -1; };
        const bool linkAv = host.linkAvailable && host.linkAvailable();
        const bool linkOn = host.linkGet && host.linkGet();
        const bool hasSet = host.currentSetName && host.currentSetName().isNotEmpty() && host.currentSetName() != juce::String::fromUTF8 ("\xe2\x80\x93");
        std::vector<Tile> tiles {
            { 1, "Sets", false, false, [this] { showPage (Sets); } },
            { 9, "Loop recording", false, false, [this] { showPage (LoopRec); } },
            { 15, "Orb knobs", false, false, {}, true, 13 },
            { 11, "Smart master", false, false, {}, true, 11 },
            { 22, "Export", false, false, [this] { showPage (RecFolder); } },
            { 4, "Rec Audio info", false, false, [this] { showPage (PaintInfo); } },
            { 8, "Window size", false, false, [this] { showPage (WindowSize); } },
            { 10, "MIDI learn", false, false, [this] { showPage (Learn); } },
            { 0, "Audio & MIDI", false, false, [this] { if (host.openAudio) host.openAudio(); } },
            { 5, "Audio in", false, false, [this] { showPage (Master); } },
            { 6, "Ableton Link", linkOn, ! linkAv, [this, linkAv] { if (linkAv && host.linkToggle) host.linkToggle(); } },
            { 17, "Help", host.helpGet && host.helpGet(), false, [this] { if (host.helpToggle) host.helpToggle(); repaint(); } },
            { 7, "Panic", false, false, [this] { showPage (Panic); } },
            { 20, "Volume pedals", false, false, [this] { showPage (Pedals); } },
            { 21, "My plugins", false, false, [this] { showPage (Plugins); } },
            { 18, "Scan plugins", host.scanBusy && host.scanBusy(), false, [this] { if (host.scanPlugins) host.scanPlugins(); repaint(); } },
        };
        (void) hasSet;
        // κύκλοι στη μέση· το περιεχόμενο του επιλεγμένου ανοίγει αριστερά και δεξιά
        const int W = getWidth(), H = getHeight();
        dialRect = {};
        const int cols = W >= 1000 ? 5 : 4;
        const int pitch = 68;
        const int rows = ((int) tiles.size() + cols - 1) / cols;
        const int rp = jlimit (62, 96, (H - 90) / rows);
        const int d = jmin (56, rp - 24);
        const int cardW = jlimit (210, 340, (W - 80 - cols * pitch - 28) / 2);
        const int gx0 = W / 2 - (cols * pitch) / 2;
        for (int i = 0; i < (int) tiles.size(); ++i)
        {
            auto& t = tiles[(size_t) i];
            const int ccx = gx0 + (i % cols) * pitch + pitch / 2, ccy = 74 + (i / cols) * rp;
            const Rectangle<int> r (ccx - d / 2, ccy - d / 2, d, d);
            const bool isSel = t.card && t.cardId == selTile;
            const bool h = hov (r);
            g.setColour (isSel ? Colour (0xff4a4642) : h ? Colour (0xff36322f) : card());
            g.fillEllipse (r.toFloat());
            g.setColour (isSel || t.hot ? Colour (0xfff3f4f6) : lineC());
            g.drawEllipse (r.toFloat().reduced (1.0f), isSel ? 2.4f : t.hot ? 2.0f : 1.2f);
            Colour ink = t.dimmed ? dim().withAlpha (0.5f) : (t.hot || isSel || h) ? Colour (0xfff3f4f6) : dim();
            if (t.icon == 7 && mouseHeld && h) ink = Colour (0xfff26b6b);   // Panic: στιγμιαία κόκκινο όταν πατιέται
            drawIcon (g, t.icon, { (float) ccx, (float) ccy }, ink);
            g.setColour (isSel ? txt() : t.dimmed ? dim().withAlpha (0.6f) : dim()); g.setFont (font (11.0f, true));
            g.drawText (t.title, ccx - pitch / 2, r.getBottom() + 3, pitch, 16, Justification::centred, true);
            hits.push_back ({ r.expanded (4), t.card ? std::function<void()> ([this, id = t.cardId] { selTile = id; repaint(); }) : t.fn });
        }
        const Rectangle<int> L (40, 44, cardW, H - 44 - 24), R (W - 40 - cardW, 44, cardW, H - 44 - 24);
        std::vector<Rectangle<int>> shown;
        if (selTile == 11) shown = { R };
        for (auto c : shown)
        {
            g.setColour (card()); g.fillRoundedRectangle (c.toFloat(), 18.0f);
            g.setColour (lineC()); g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 18.0f, 1.0f);
        }
        if (selTile == 11) cardsSmart (g, L, R);
        else if (selTile == 13) cardsOrb (g, L, R);
    }

    juce::Rectangle<int> cardHeader (juce::Graphics& g, juce::Rectangle<int> c, const juce::String& t)
    {
        g.setColour (txt()); g.setFont (font (16.0f, true));
        g.drawText (t, c.getX() + 20, c.getY() + 14, c.getWidth() - 40, 22, juce::Justification::centredLeft, false);
        return c.reduced (20, 0).withTrimmedTop (46).withTrimmedBottom (14);
    }
    void smallPill (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, bool sel, std::function<void()> fn)
    {
        using namespace juce;
        const bool hv = hov (r);
        g.setColour (sel ? Colour (0xff4a4642) : hv ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), (float) r.getHeight() * 0.5f);
        g.setColour (sel ? Colour (0xfff3f4f6) : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), (float) r.getHeight() * 0.5f, sel ? 1.8f : 1.0f);
        g.setColour (sel ? txt() : dim()); g.setFont (font (13.0f, true));
        g.drawText (t, r, Justification::centred, true);
        hits.push_back ({ r, std::move (fn) });
    }

    void cardsSmart (juce::Graphics& g, juce::Rectangle<int> L, juce::Rectangle<int> R)
    {
        using namespace juce;
        const bool on = host.smartOnGet && host.smartOnGet() != 0;
        const float acc = host.smartAcceptGet ? host.smartAcceptGet() : 0.6f;
        (void) L;
        // δεξιά: ανά block
        auto rc = cardHeader (g, R, "Per block");
        {   // ένταση του Smart: λίγο στα χαμηλά ποσοστά, πολύ στο 100%
            const int pct = (int) std::lround (acc * 100.0f);
            const int bx = R.getRight() - 20 - 150, by = R.getY() + 10;
            smallPill (g, { bx, by, 40, 28 }, juce::String::fromUTF8 ("\xe2\x88\x92"), false, [this, acc] { if (host.smartAcceptSet) host.smartAcceptSet (juce::jlimit (0.0f, 1.0f, std::round ((acc - 0.05f) * 20.0f) / 20.0f)); repaint(); });
            g.setColour (txt()); g.setFont (font (14.0f, true));
            g.drawText (juce::String (pct) + "%", bx + 40, by, 70, 28, Justification::centred, false);
            smallPill (g, { bx + 110, by, 40, 28 }, "+", false, [this, acc] { if (host.smartAcceptSet) host.smartAcceptSet (juce::jlimit (0.0f, 1.0f, std::round ((acc + 0.05f) * 20.0f) / 20.0f)); repaint(); });
        }
        const auto blocks = host.smartBlocks ? host.smartBlocks() : std::vector<SmartBlock>();
        static const char* typeNames[] = { "Smart", "Bass", "Keys", "Pad", "Lead", "Strings", "Drums", "FX", "Arp" };
        int y = rc.getY();
        const int rowH = 40;
        bool any = false;
        for (int b = 0; b < (int) blocks.size(); ++b)
        {
            const auto& B = blocks[(size_t) b];
            if (! B.active || y + rowH > rc.getBottom() + 6) continue;
            const int eff = B.type != 0 ? B.type : B.autoType;   // ο τύπος που ισχύει: δικός σου ή αυτός που βρήκε το Smart
            any = true;
            g.setColour (Colour (0xff3a3632)); g.fillEllipse ((float) rc.getX(), (float) y + 5.0f, 28.0f, 28.0f);
            g.setColour (txt()); g.setFont (font (13.0f, true)); g.drawText (String (b + 1), rc.getX(), y + 5, 28, 28, Justification::centred, false);
            smallPill (g, { rc.getX() + 36, y + 5, 86, 28 }, typeNames[jlimit (0, 8, B.type)], B.type != 0, [this, b, t = B.type] { if (host.smartTypeSet) host.smartTypeSet (b, (t + 1) % 9); repaint(); });
            float na[6]; for (int k = 0; k < 6; ++k) na[k] = on && eff != 0 ? B.need[k] : 0.0f;
            const String corr = on && eff != 0 ? hobby::smartCorrectionText (na, B.needW, acc) : String();
            bool applied = B.appW < 0.98f; for (int k = 0; k < 6; ++k) if (B.app[k] > 0.2f) applied = true;
            String msg = ! on ? "off" : eff == 0 ? "listening\xe2\x80\xa6" : corr.isNotEmpty() ? corr : applied ? "correcting" : "in range";
            if (on && B.type == 0 && eff != 0) msg = String ("auto: ") + typeNames[jlimit (0, 8, eff)] + (corr.isNotEmpty() ? String (" \xc2\xb7 ") + corr : String());
            g.setColour (corr.isNotEmpty() ? Colour (0xffebb45a) : dim()); g.setFont (font (11.5f));
            g.drawText (msg, rc.getX() + 130, y + 5, rc.getWidth() - 130, 28, Justification::centredLeft, true);
            y += rowH;
        }
        if (! any) { g.setColour (dim()); g.setFont (font (13.0f)); g.drawText ("No block has an instrument yet.", rc.getX(), rc.getY(), rc.getWidth(), 20, Justification::centredLeft, false); }
    }

    void toolCircles (juce::Graphics& g, juce::Rectangle<int> c, const std::vector<ToolItem>& items, int from, int to)
    {
        using namespace juce;
        const int d = 58, cols = jmax (1, c.getWidth() / (d + 14));
        const int gx = c.getX() + (c.getWidth() - (jmin (cols, to - from) * (d + 14) - 14)) / 2;
        for (int i = from; i < to; ++i)
        {
            const auto& it = items[(size_t) i];
            const int k = i - from;
            const Rectangle<int> r (gx + (k % cols) * (d + 14), c.getY() + (k / cols) * (d + 40), d, d);
            const bool hv = it.enabled && hov (r);
            g.setColour (hv ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillEllipse (r.toFloat());
            g.setColour (it.armed ? hobby::kRed : it.enabled ? it.colour : lineC()); g.drawEllipse (r.toFloat().reduced (1.0f), it.armed ? 3.0f : 1.6f);
            g.setColour (it.enabled ? (it.armed ? hobby::kRed : it.colour) : dim().withAlpha (0.4f)); g.setFont (font (22.0f, true));
            g.drawText (it.glyph, r, Justification::centred, false);
            g.setColour (dim()); g.setFont (font (11.0f));
            g.drawFittedText (it.armed ? String ("press again") : it.label, r.getX() - 10, r.getBottom() + 3, d + 20, 30, Justification::centredTop, 2);
            if (it.enabled) hits.push_back ({ r, [this, fn = it.fn] { if (fn) fn(); repaint(); } });
        }
    }
    void cardsTools (juce::Graphics& g, juce::Rectangle<int> L, juce::Rectangle<int> R)
    {
        const auto items = host.tools ? host.tools() : std::vector<ToolItem>();
        auto c = cardHeader (g, L, "Block tools");
        auto rc = cardHeader (g, R, "Remove");
        if (items.empty()) { g.setColour (dim()); g.setFont (font (13.0f)); g.drawText ("Select a block first.", c.getX(), c.getY(), c.getWidth(), 20, juce::Justification::centredLeft, false); return; }
        const int n = (int) items.size();
        toolCircles (g, c, items, 0, jmin (n, 4));        // ⇄ VST, ⇄ MIDI FX, ✕ MIDI FX, + FX
        toolCircles (g, rc, items, jmin (n, 4), n);       // ✕ FX, SP, ✕ block
        g.setColour (dim()); g.setFont (font (11.0f));
        g.drawFittedText ("Removing needs two presses.", rc.getX(), rc.getBottom() - 20, rc.getWidth(), 18, juce::Justification::centredLeft, 1);
    }

    void cardsOrb (juce::Graphics& g, juce::Rectangle<int> L, juce::Rectangle<int> R)
    {
        using namespace juce;
        const auto ks = host.orbKnobs ? host.orbKnobs() : std::vector<OrbKnob>();
        if (ks.size() < 16) return;
        const int gap = 12;
        const int ch = (L.getHeight() - gap) / 2;
        for (int cc = 0; cc < 4; ++cc)
        {
            const auto& side = cc < 2 ? L : R;
            const Rectangle<int> cr (side.getX(), side.getY() + (cc % 2) * (ch + gap), side.getWidth(), ch);
            g.setColour (card()); g.fillRoundedRectangle (cr.toFloat(), 16.0f);
            g.setColour (lineC()); g.drawRoundedRectangle (cr.toFloat().reduced (0.5f), 16.0f, 1.0f);
            g.setColour (Colour (0xff9a948b)); g.drawEllipse ((float) cr.getX() + 16.0f, (float) cr.getY() + 15.0f, 13.0f, 13.0f, 2.2f);
            g.setColour (txt()); g.setFont (font (14.0f, true)); g.drawText ("Ring " + String (cc + 1), cr.getX() + 38, cr.getY() + 11, 120, 20, Justification::centredLeft, false);
            const int rowH = jlimit (22, 30, (ch - 46 - 8) / 4);
            int y = cr.getY() + 40;
            for (int r = 0; r < 1; ++r)
            {
                const int slot = cc * 4 + r;
                const Rectangle<int> row (cr.getX() + 14, y, cr.getWidth() - 28, rowH - 4);
                const auto& k = ks[(size_t) slot];
                g.setColour (hov (row) ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (row.toFloat(), 8.0f);
                g.setFont (font (12.0f));
                if (k.bound)
                {
                    g.setColour (txt()); g.drawText (k.name, row.withTrimmedLeft (8).withTrimmedRight (74), Justification::centredLeft, true);
                    g.setColour (dim()); g.drawText (String (roundToInt (jlimit (0.0f, 1.0f, k.value) * 100.0f)) + "%", row.withTrimmedRight (30), Justification::centredRight, false);
                    g.setColour (hov (row) ? hobby::kRed : dim()); g.drawText (String::fromUTF8 ("\xe2\x9c\x95"), row.withTrimmedRight (8), Justification::centredRight, false);
                    hits.push_back ({ row, [this, slot] { if (host.orbClear) host.orbClear (slot); repaint(); } });
                }
                else
                {
                    const bool lrn = host.orbLearnSlot && host.orbLearnSlot() == slot;
                    g.setColour (lrn ? Colour (0xffe8e2d8) : dim().withAlpha (0.7f)); g.drawText (lrn ? String ("Move a parameter in a plugin window") : String::fromUTF8 ("+  learn"), row.withTrimmedLeft (10), Justification::centredLeft, true);
                    hits.push_back ({ row, [this, slot] { if (host.orbAssign) host.orbAssign (slot); repaint(); } });
                }
                y += rowH;
            }
        }
    }

    // ---------- εργαλεία του block ----------
    void paintTools (juce::Graphics& g)
    {
        using namespace juce;
        const auto items = host.tools ? host.tools() : std::vector<ToolItem>();
        if (items.empty()) { note (g, "Select a block first.", 80); return; }
        const int d = 78, gap = 34, x0 = 40, y0 = 90;
        int x = x0, y = y0;
        for (auto& it : items)
        {
            if (x + d > getWidth() - 40) { x = x0; y += d + 46; }
            const Rectangle<int> r (x, y, d, d);
            const bool hv = it.enabled && hov (r);
            g.setColour (hv ? Colour (0xff36322f) : card()); g.fillEllipse (r.toFloat());
            g.setColour (it.armed ? hobby::kRed : it.enabled ? it.colour : lineC()); g.drawEllipse (r.toFloat().reduced (1.0f), it.armed ? 3.0f : 1.6f);
            g.setColour (it.enabled ? (it.armed ? hobby::kRed : it.colour) : dim().withAlpha (0.4f)); g.setFont (font (28.0f, true));
            g.drawText (it.glyph, r, Justification::centred, false);
            g.setColour (dim()); g.setFont (font (12.0f));
            g.drawFittedText (it.armed ? String ("press again") : it.label, x - 14, r.getBottom() + 6, d + 28, 32, Justification::centredTop, 2);
            if (it.enabled) hits.push_back ({ r, [this, fn = it.fn] { if (fn) fn(); repaint(); } });
            x += d + gap;
        }
        note (g, "Instrument, MIDI FX and FX of the selected block. Removing needs two presses.", getHeight() - 28);
    }

    // ---------- αναθέσεις orb ----------
    void paintOrbKnobs (juce::Graphics& g)
    {
        using namespace juce;
        const auto ks = host.orbKnobs ? host.orbKnobs() : std::vector<OrbKnob>();
        if (ks.size() < 16) return;
        static const Colour ringC[4] { Colour (0xff9a948b), Colour (0xff9a948b), Colour (0xff9a948b), Colour (0xff9a948b) };
        const int colW = (getWidth() - 80) / 2, rowH = 24;
        for (int c = 0; c < 4; ++c)
        {
            const int bx = 40 + (c % 2) * colW, by = 76 + (c / 2) * (rowH + 60);
            g.setColour (ringC[c]); g.drawEllipse ((float) bx, (float) by + 4.0f, 14.0f, 14.0f, 2.4f);
            g.setColour (dim()); g.setFont (font (12.0f, true));
            g.drawText ("Ring " + String (c + 1), bx + 22, by, 120, 22, Justification::centredLeft, false);
            for (int r = 0; r < 1; ++r)
            {
                const int slot = c * 4 + r;
                const Rectangle<int> row (bx, by + 26 + r * rowH, colW - 24, rowH - 2);
                const auto& k = ks[(size_t) slot];
                g.setColour (hov (row) ? Colour (0xff36322f) : card()); g.fillRoundedRectangle (row.toFloat(), 8.0f);
                g.setFont (font (13.0f));
                if (k.bound)
                {
                    g.setColour (txt()); g.drawText (k.name, row.withTrimmedLeft (10).withTrimmedRight (110), Justification::centredLeft, true);
                    g.setColour (dim()); g.drawText (String (roundToInt (jlimit (0.0f, 1.0f, k.value) * 100.0f)) + "%", row.withTrimmedRight (44), Justification::centredRight, false);
                    g.setColour (hov (row) ? hobby::kRed : dim()); g.drawText (String::fromUTF8 ("\xe2\x9c\x95"), row.withTrimmedRight (12), Justification::centredRight, false);
                    hits.push_back ({ row, [this, slot] { if (host.orbClear) host.orbClear (slot); repaint(); } });
                }
                else
                {
                    const bool lrn = host.orbLearnSlot && host.orbLearnSlot() == slot;
                        g.setColour (lrn ? Colour (0xffe8e2d8) : dim().withAlpha (0.7f)); g.drawText (lrn ? String ("Move a parameter in a plugin window") : String::fromUTF8 ("+  learn"), row.withTrimmedLeft (10), Justification::centredLeft, true);
                    hits.push_back ({ row, [this, slot] { if (host.orbAssign) host.orbAssign (slot); repaint(); } });
                }
            }
        }
        note (g, "Press + learn, then touch a parameter of the plugin. The ring around the orb does the same.", getHeight() - 28);
    }

    // ---------- Sets: Update, Save, Load, Restore ----------
    void paintSets (juce::Graphics& g)
    {
        using namespace juce;
        const int W = getWidth(), H = getHeight();
        const String cur = host.currentSetName ? host.currentSetName() : String();
        const bool hasSet = cur.isNotEmpty() && cur != String::fromUTF8 ("\xe2\x80\x93");
        const int cw = jmin (400, (W - 80 - 14) / 2);
        const int x0 = W / 2 - cw - 7;
        const Rectangle<int> strip (x0, 66, cw * 2 + 14, 40);
        g.setColour (card()); g.fillRoundedRectangle (strip.toFloat(), 12.0f);
        g.setColour (dim()); g.setFont (font (12.0f));
        g.drawText ("Current set", strip.getX() + 16, strip.getY(), 140, strip.getHeight(), Justification::centredLeft, false);
        g.setColour (txt()); g.setFont (font (14.0f, true));
        g.drawText (hasSet ? cur : String ("(not saved yet)"), strip.getX() + 120, strip.getY(), strip.getWidth() - 136, strip.getHeight(), Justification::centredRight, true);
        struct Item { int icon; const char* title; const char* line; bool enabled; std::function<void()> fn; };
        const String info = host.sessionInfo ? host.sessionInfo() : String();
        const Item items[] = {
            { 16, "Update", "Overwrite the current set", hasSet,
              [this, cur] { if (host.saveSetNamed) { host.saveSetNamed (cur); close(); } } },
            { 1, "Save", "Save as a new set", true, [this] { showPage (Save); } },
            { 2, "Load", "Open a saved set", true, [this] { showPage (Load); } },
            { 3, "Restore", "Back to the last session", info.isNotEmpty(), [this] { showPage (Restore); } },
            { 30, "New", "Start an empty set", true, [this] {
                  if (newArmed && Time::getMillisecondCounter() < newArmedAt) { newArmed = false; if (host.newSet) host.newSet(); close(); }
                  else { newArmed = true; newArmedAt = Time::getMillisecondCounter() + 3000; repaint(); } } },
        };
        const int ch = jlimit (70, 120, (H - 66 - 40 - 14 - 50) / 3);
        for (int i = 0; i < 5; ++i)
        {
            const auto& it = items[i];
            const Rectangle<int> c (x0 + (i % 2) * (cw + 14), 120 + (i / 2) * (ch + 14), cw, ch);
            const bool h = it.enabled && hov (c);
            const bool armedNew = i == 4 && newArmed && Time::getMillisecondCounter() < newArmedAt;
            g.setColour (armedNew ? Colour (0xff6a2f2f) : h ? Colour (0xff36322f) : card()); g.fillRoundedRectangle (c.toFloat(), 16.0f);
            g.setColour (armedNew ? hobby::kRed : lineC()); g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 16.0f, 1.0f);
            const Colour ink = armedNew ? hobby::kRed : it.enabled ? txt() : dim().withAlpha (0.5f);
            g.setColour (Colour (0xff3a3633)); g.fillEllipse ((float) c.getX() + 18.0f, (float) c.getCentreY() - 26.0f, 52.0f, 52.0f);
            drawIcon (g, it.icon, { (float) c.getX() + 44.0f, (float) c.getCentreY() }, ink);
            g.setColour (ink); g.setFont (font (16.0f, true));
            g.drawText (it.title, c.getX() + 84, c.getCentreY() - 22, c.getWidth() - 96, 20, Justification::centredLeft, false);
            g.setColour (dim()); g.setFont (font (12.0f));
            g.drawText (armedNew ? "press again to clear everything" : it.line, c.getX() + 84, c.getCentreY() + 2, c.getWidth() - 96, 18, Justification::centredLeft, true);
            if (it.enabled) hits.push_back ({ c, it.fn });
        }
    }

    // ---------- save ----------
    void doSave()
    {
        const auto name = nameEditor.getText().trim();
        if (name.isEmpty()) return;
        if (host.saveSetNamed) host.saveSetNamed (name);
        saved = true;
        repaint();
    }
    void paintSave (juce::Graphics& g)
    {
        using namespace juce;
        g.setColour (dim()); g.setFont (font (12.0f, true));
        g.drawText ("Name", 40, 78, 300, 16, Justification::centredLeft, false);
        g.drawText ("Replace an existing set", 40, 166, 400, 16, Justification::centredLeft, false);
        const auto sets = host.listSets ? host.listSets() : std::vector<SetInfo>();
        int x = 40, y = 188;
        for (int i = 0; i < (int) sets.size() && i < 12; ++i)
        {
            const Rectangle<int> r (x, y, 150, 40);
            if (x + 150 > 40 + juce::jmin (520, getWidth() - 280)) { x = 40; y += 48; }
            const Rectangle<int> rr (x, y, 150, 40);
            g.setColour (hov (rr) ? Colour (0xff36322f) : card());
            g.fillRoundedRectangle (rr.toFloat(), 10.0f);
            g.setColour (lineC()); g.drawRoundedRectangle (rr.toFloat().reduced (0.5f), 10.0f, 1.0f);
            g.setColour (txt()); g.setFont (font (13.0f));
            g.drawText (sets[(size_t) i].name, rr.reduced (12, 0), Justification::centredLeft, true);
            const String n = sets[(size_t) i].name;
            hits.push_back ({ rr, [this, n] { nameEditor.setText (n, false); repaint(); } });
            x += 158; (void) r;
        }
        const int by = juce::jmax (y + 70, 300);
        if (saved)
        {
            g.setColour (hobby::kOn); g.setFont (font (14.0f, true));
            g.drawText (juce::String::fromUTF8 ("Saved \xe2\x9c\x93"), 580, by, 140, 46, Justification::centredLeft, false);
        }
        pill (g, { 40, by, 170, 46 }, "Save", true, nameEditor.getText().trim().isNotEmpty(), [this] { doSave(); });
        pill (g, { 226, by, 130, 46 }, "Cancel", false, true, [this] { showPage (Sets); });
        pill (g, { 372, by, 190, 46 }, "Save elsewhere...", false, true, [this] { if (host.saveElsewhere) host.saveElsewhere(); close(); });
        // μικρογραφία
        const int s = 190, ox = getWidth() - 40 - s - 20, oy = 100;
        const auto img = host.orbImage ? host.orbImage() : Image();
        g.saveState();
        Path c; c.addEllipse ((float) ox, (float) oy, (float) s, (float) s);
        g.reduceClipRegion (c);
        if (img.isValid()) g.drawImage (img, Rectangle<float> ((float) ox, (float) oy, (float) s, (float) s), RectanglePlacement::centred | RectanglePlacement::fillDestination);
        else { g.setColour (Colour (0xff1e1b19)); g.fillEllipse ((float) ox, (float) oy, (float) s, (float) s); }
        g.restoreState();
        g.setColour (Colour (0xff4a423b)); g.drawEllipse ((float) ox, (float) oy, (float) s, (float) s, 2.0f);
        g.setColour (dim()); g.setFont (font (11.0f));
        g.drawText ("The orb image is the thumbnail", ox - 20, oy + s + 8, s + 40, 16, Justification::centred, false);
        note (g, "Saves into the Flow sets folder. \"Save elsewhere...\" opens the system file window.", getHeight() - 28);
    }

    // ---------- load ----------
    void paintLoad (juce::Graphics& g)
    {
        using namespace juce;
        const auto sets = host.listSets ? host.listSets() : std::vector<SetInfo>();
        const int cols = 5, gap = 16, x0 = 40, top = 70, bottom = getHeight() - 74;
        const int cw = (getWidth() - 2 * x0 - (cols - 1) * gap) / cols, ch = 150;
        const int rows = ((int) sets.size() + cols - 1) / cols;
        loadMaxScroll = jmax (0, rows * (ch + gap) - (bottom - top));
        if (pickInView && pick >= 0) { const int y = pick / cols * (ch + gap), view = bottom - top; loadScroll = y < loadScroll ? y : y + ch > loadScroll + view ? y + ch - view : loadScroll; pickInView = false; }
        loadScroll = jlimit (0, loadMaxScroll, loadScroll);
        g.saveState();
        g.reduceClipRegion (Rectangle<int> (0, top, getWidth(), bottom - top));
        if (sets.empty())
        {
            g.setColour (dim()); g.setFont (font (14.0f));
            g.drawText ("No saved sets yet.", x0, top + 10, 400, 24, Justification::centredLeft, false);
        }
        for (int i = 0; i < (int) sets.size(); ++i)
        {
            const auto& s = sets[(size_t) i];
            const Rectangle<int> r (x0 + (i % cols) * (cw + gap), top + (i / cols) * (ch + gap) - loadScroll, cw, ch);
            if (r.getBottom() < top || r.getY() > bottom) continue;
            const bool h = hov (r) && mouse.y >= top && mouse.y <= bottom;
            g.setColour (h || i == pick ? Colour (0xff36322f) : card());
            g.fillRoundedRectangle (r.toFloat(), 14.0f);
            g.setColour (i == pick ? Colours::white : s.current ? hobby::kOn : lineC());
            g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 14.0f, i == pick || s.current ? 2.0f : 1.0f);
            const float d = 76.0f;
            const Rectangle<float> th ((float) r.getCentreX() - d * 0.5f, (float) r.getY() + 14.0f, d, d);
            g.saveState();
            Path c; c.addEllipse (th); g.reduceClipRegion (c);
            if (s.thumb.isValid()) g.drawImage (s.thumb, th, RectanglePlacement::centred | RectanglePlacement::fillDestination);
            else { g.setColour (Colour (0xff1e1b19)); g.fillEllipse (th); }
            g.restoreState();
            g.setColour (Colour (0xffe8e0d6)); g.drawEllipse (th, 2.0f);
            g.setColour (txt()); g.setFont (font (13.0f, true));
            g.drawText (s.name, r.getX() + 8, r.getY() + 98, cw - 16, 18, Justification::centred, true);
            g.setColour (dim()); g.setFont (font (11.0f));
            g.drawText (s.current ? String ("now") : s.date, r.getX() + 8, r.getY() + 120, cw - 16, 16, Justification::centred, false);
            if (mouse.y >= top && mouse.y <= bottom) {}
            const auto f = s.file;
            hits.push_back ({ r.getIntersection (Rectangle<int> (0, top, getWidth(), bottom - top)), [this, f] { if (host.loadSet) host.loadSet (f); close(); } });
            if (h)   // ✕ πάνω δεξιά όταν πας το ποντίκι στην κάρτα: 1ο πάτημα οπλίζει (κόκκινο), 2ο το στέλνει στον κάδο
            {
                const Rectangle<int> xr (r.getRight() - 34, r.getY() + 8, 26, 26);
                const bool armed = delArmed == f.getFullPathName() && Time::getMillisecondCounter() < delArmedAt;
                g.setColour (armed ? Colour (0xff6a2f2f) : hov (xr) ? Colour (0xff4a4440) : Colour (0xff3a3632)); g.fillEllipse (xr.toFloat());
                g.setColour (armed ? hobby::kRed : txt());
                g.drawLine ((float) xr.getX() + 8.0f, (float) xr.getY() + 8.0f, (float) xr.getRight() - 8.0f, (float) xr.getBottom() - 8.0f, 2.0f);
                g.drawLine ((float) xr.getX() + 8.0f, (float) xr.getBottom() - 8.0f, (float) xr.getRight() - 8.0f, (float) xr.getY() + 8.0f, 2.0f);
                if (armed) { g.setFont (font (11.0f, true)); g.setColour (hobby::kRed); g.drawText ("press again to delete", r.getX() + 8, r.getY() + 136, cw - 16, 14, Justification::centred, false); }
                hits.push_back ({ xr.expanded (3), [this, f, armed]
                {
                    if (armed) { delArmed = {}; if (host.deleteSet) host.deleteSet (f); }
                    else { delArmed = f.getFullPathName(); delArmedAt = juce::Time::getMillisecondCounter() + 3000; }
                    repaint();
                } });
            }
        }
        g.restoreState();
        pill (g, { getWidth() - 40 - 190, getHeight() - 64, 190, 40 }, "Other file...", false, true, [this] { if (host.loadElsewhere) host.loadElsewhere(); close(); });
        note (g, pick >= 0 ? "Turn the encoder to choose, press it to load. BROWSE closes." : "Press a set to load it. Scroll for more.", getHeight() - 52);
    }

    // ---------- restore ----------
    void paintRestore (juce::Graphics& g)
    {
        using namespace juce;
        const String info = host.sessionInfo ? host.sessionInfo() : String();
        const Rectangle<int> r (40, 78, juce::jmin (560, getWidth() - 80), 150);
        g.setColour (card()); g.fillRoundedRectangle (r.toFloat(), 16.0f);
        g.setColour (lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 16.0f, 1.0f);
        drawIcon (g, 3, { (float) r.getX() + 62.0f, (float) r.getCentreY() }, info.isEmpty() ? dim() : txt());
        g.setColour (dim()); g.setFont (font (13.0f, true));
        g.drawText ("Last session", r.getX() + 120, r.getY() + 34, 380, 20, Justification::centredLeft, false);
        g.setColour (txt()); g.setFont (font (info.isEmpty() ? 16.0f : 17.0f, true));
        g.drawText (info.isEmpty() ? String ("There is no previous session") : info.upToFirstOccurrenceOf ("  ", false, false), r.getX() + 120, r.getY() + 62, 400, 26, Justification::centredLeft, true);
        g.setColour (dim()); g.setFont (font (12.0f));
        g.drawText (info.contains ("  ") ? info.fromFirstOccurrenceOf ("  ", false, false).trim() : String(), r.getX() + 120, r.getY() + 94, 400, 20, Justification::centredLeft, true);
        pill (g, { 40, 250, 200, 48 }, "Restore", true, info.isNotEmpty(), [this] { if (host.restoreSession) host.restoreSession(); close(); });
        pill (g, { 256, 250, 130, 48 }, "Cancel", false, true, [this] { showPage (Sets); });
        note (g, "Restores the state Flow had the last time it was running.", getHeight() - 28);
    }

    // ---------- rec folder ----------
    void paintRecFolder (juce::Graphics& g)   // το κομμάτι του Linear σε WAV, μόνο όταν το ζητήσεις, και σε ποιον φάκελο
    {
        using namespace juce;
        const auto ex = host.exportInfo ? host.exportInfo() : Host::Export();
        const int W = getWidth(), H = getHeight(), w = jmin (820, W - 80);
        const bool tight = H < 420;
        auto head = [&] (const String& t, int y) { g.setColour (dim()); g.setFont (font (12.0f, true)); g.drawText (t, 40, y, 300, 16, Justification::centredLeft, false); };
        auto box = [&] (Rectangle<int> r) { g.setColour (Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), 10.0f); g.setColour (lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f); };
        auto clock = [] (double s) { const int n = (int) s; return String (n / 60) + ":" + String (n % 60).paddedLeft ('0', 2); };

        // το κομμάτι
        int y = tight ? 58 : 66;
        head ("Linear", y); y += 20;
        const Rectangle<int> row (40, y, w - 150, 46), btn (40 + w - 138, y, 138, 46);
        const bool have = ex.seconds > 0.0, busy = ex.progress >= 0.0;
        box (row);
        if (busy)
        {
            g.saveState(); Path clip; clip.addRoundedRectangle (row.toFloat(), 10.0f); g.reduceClipRegion (clip);
            g.setColour (Colour (0xff5a5550)); g.fillRect (row.toFloat().withWidth ((float) row.getWidth() * (float) ex.progress)); g.restoreState();
        }
        g.setColour (have ? txt() : dim()); g.setFont (font (15.0f, true));
        const auto in = row.reduced (16, 0);
        g.drawText (! have ? String ("Nothing recorded yet") : busy ? clock (ex.seconds * ex.progress) + " / " + clock (ex.seconds) : clock (ex.seconds), in, Justification::centredLeft, false);
        if (! busy && ex.done.isNotEmpty())
        {
            const bool h = host.exportShow && hov (row);
            g.setColour (h ? txt() : dim()); g.setFont (font (13.0f));
            g.drawText (String::fromUTF8 ("\xe2\x9c\x93  ") + ex.done, in.withTrimmedLeft (70), Justification::centredRight, true);
            if (host.exportShow) hits.push_back ({ row, [this] { host.exportShow(); } });
        }
        if (busy) smallPill (g, btn, "Cancel", false, [this] { if (host.exportCancel) host.exportCancel(); repaint(); });
        else if (have) smallPill (g, btn, "Export WAV", true, [this] { if (host.exportStart) host.exportStart(); repaint(); });
        else pill (g, btn, "Export WAV", false, false, {});
        y += 52;
        note (g, busy ? "Plays once from the start and writes what you hear. Keys and pedals are silent until it ends." : "Stereo WAV, 24 bit, with your edits, curves and Audio In. Takes as long as the piece lasts.", y);

        // ο φάκελος
        const File cur = host.recFolder ? host.recFolder() : File();
        y += tight ? 24 : 36;
        head ("Folder", y); y += 20;
        const Rectangle<int> r (40, y, w, 40);
        box (r);
        drawSymbol (g, Symbol::Folder, { (float) r.getX() + 26.0f, (float) r.getCentreY() }, 20.0f, txt());
        String path = cur.getFullPathName();
        const auto home = File::getSpecialLocation (File::userHomeDirectory).getFullPathName();
        if (home.isNotEmpty() && path.startsWith (home)) path = "~" + path.substring (home.length());
        g.setColour (txt()); g.setFont (font (14.0f));
        g.drawText (path, r.withTrimmedLeft (48).withTrimmedRight (12), Justification::centredLeft, true);
        y += 48;
        struct Q { String name; File f; };
        const std::vector<Q> q {
            { "Music/Flow", File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Flow") },
            { "Desktop", File::getSpecialLocation (File::userDesktopDirectory) },
            { "Documents", File::getSpecialLocation (File::userDocumentsDirectory) },
            { "Downloads", File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads") },
            { "Other...", File() },
        };
        const int pw = (w - 40) / 5;
        for (int i = 0; i < 5; ++i)
        {
            const auto& e = q[(size_t) i];
            smallPill (g, { 40 + i * (pw + 10), y, pw, 38 }, e.name, i < 4 && e.f == cur, [this, i, f = e.f]
            {
                if (i == 4) { if (host.chooseRecFolder) host.chooseRecFolder(); return; }
                if (host.setRecFolder) host.setRecFolder (f);
                if (onChanged) onChanged();
                repaint();
            });
        }
        y += tight ? 48 : 62;
        g.setColour (txt()); g.setFont (font (14.0f, true));
        g.drawText ("Auto record", 40, y, 300, 18, Justification::centredLeft, false);
        g.setColour (dim()); g.setFont (font (11.0f));
        g.drawFittedText ("Rec Audio starts by itself when you play. Each new piece replaces the one in Linear", 40, y + 18, w - 2 * (pw + 10) - 10, 16, Justification::centredLeft, 1);
        const int ar = host.recAutoGet ? host.recAutoGet() : 0;
        for (int i = 0; i < 2; ++i)
            smallPill (g, { 40 + (3 + i) * (pw + 10), y, pw, 38 }, i == 0 ? "Off" : "On", i == ar, [this, i] { if (host.recAutoSet) host.recAutoSet (i); if (onChanged) onChanged(); repaint(); });
    }

    // ---------- Rec Audio info: ομάδα και sequencer ανά block ----------
    void paintPaintInfo (juce::Graphics& g)
    {
        using namespace juce;
        const auto blocks = host.paintBlocks ? host.paintBlocks() : std::vector<PaintBlock>();
        static const char* const grp[6] = { "\xe2\x99\xaa", "\xe2\x89\x8b", "\xe2\x98\x81", "\xe2\x96\xa5", "\xe2\x97\x89", "\xe2\x9c\xa6" };   // ♪ ≋ ☁ ▥ ◉ ✦
        static const char* const grpName[6] = { "percussion", "bass / arp", "pads / strings", "keys", "solo", "fx" };
        static const char* const seq[3] = { "\xe2\x9f\xb3", "\xe2\x99\xab", "\xe2\x96\xa3" };   // ⟳ ♫ ▣
        static const char* const seqName[3] = { "auto", "Flow", "plugin" };
        const int top = 78, rowH = 44, left = 40;
        const int gx = left + 230, gw = 44, gap = 6;
        const int sx = gx + 6 * (gw + gap) + 24;
        g.setColour (dim()); g.setFont (font (11.0f, true));
        g.drawText ("GROUP", gx, top - 20, 6 * (gw + gap), 16, Justification::centredLeft, false);
        g.drawText ("SEQUENCER", sx, top - 20, 3 * (gw + gap), 16, Justification::centredLeft, false);
        int hoverG = -1, hoverS = -1;
        for (int b = 0; b < (int) blocks.size(); ++b)
        {
            const auto& B = blocks[(size_t) b];
            const int y = top + b * rowH;
            g.setColour (B.active ? B.col : Colour (0xff3a3632)); g.fillEllipse ((float) left, (float) y + 6.0f, 30.0f, 30.0f);
            g.setColour (B.active ? Colour (0xff23201d) : dim()); g.setFont (font (13.0f, true));
            g.drawText (String (b + 1), left, y + 6, 30, 30, Justification::centred, false);
            g.setColour (B.active ? txt() : dim().withAlpha (0.5f)); g.setFont (font (13.0f));
            g.drawText (B.active ? B.name : String ("empty"), left + 40, y + 6, 180, 30, Justification::centredLeft, true);
            if (! B.active) continue;
            for (int k = 0; k < 6; ++k)
            {
                const Rectangle<int> r (gx + k * (gw + gap), y + 3, gw, 36);
                const bool sel = B.group == k;
                if (hov (r)) hoverG = k;
                g.setColour (sel ? Colour (0xff4a4642) : hov (r) ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), 18.0f);
                g.setColour (sel ? Colour (0xfff3f4f6) : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 18.0f, sel ? 1.8f : 1.0f);
                g.setColour (sel ? txt() : dim()); g.setFont (font (18.0f, true));
                g.drawText (String::fromUTF8 (grp[k]), r, Justification::centred, false);
                hits.push_back ({ r, [this, b, k, sel] { if (host.paintGroupSet) host.paintGroupSet (b, sel ? -1 : k); repaint(); } });   // ξανά πάτημα = καμία ομάδα
            }
            for (int k = 0; k < 3; ++k)
            {
                const Rectangle<int> r (sx + k * (gw + gap), y + 3, gw, 36);
                const bool sel = B.seq == k;
                if (hov (r)) hoverS = k;
                g.setColour (sel ? Colour (0xff4a4642) : hov (r) ? Colour (0xff423d39) : Colour (0xff36322f)); g.fillRoundedRectangle (r.toFloat(), 18.0f);
                g.setColour (sel ? Colour (0xfff3f4f6) : lineC()); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 18.0f, sel ? 1.8f : 1.0f);
                g.setColour (sel ? txt() : dim()); g.setFont (font (18.0f, true));
                g.drawText (String::fromUTF8 (seq[k]), r, Justification::centred, false);
                hits.push_back ({ r, [this, b, k] { if (host.paintSeqSet) host.paintSeqSet (b, k); repaint(); } });
            }
        }
        String legend = "Group: none selected = null in the file.   Sequencer: \xe2\x9f\xb3 auto (notes = Flow, only audio = plugin), \xe2\x99\xab Flow, \xe2\x96\xa3 plugin.";
        if (hoverG >= 0) legend = String ("Group: ") + grpName[hoverG];
        else if (hoverS >= 0) legend = String ("Sequencer: ") + seqName[hoverS];
        note (g, String::fromUTF8 (legend.toRawUTF8()), getHeight() - 28);
    }

    // ---------- master output ----------
    void paintMaster (juce::Graphics& g)
    {
        using namespace juce;
        const String cc = host.masterCcText ? host.masterCcText() : String();
        g.setColour (dim()); g.setFont (font (12.0f, true));
        g.drawText ("Master volume knob", 40, 74, 300, 16, Justification::centredLeft, false);
        pill (g, { 40, 96, 260, 46 }, cc.isEmpty() ? "Assign knob (MIDI learn)" : "Knob: " + cc, cc.isNotEmpty(), true, [this] { if (host.masterAssign) host.masterAssign(); });
        if (cc.isNotEmpty())
            pill (g, { 40, 152, 260, 40 }, "Remove assignment", false, true, [this] { if (host.masterRemove) host.masterRemove(); repaint(); });
        chipRow (g, 40, 206, "Audio in", "The sound arriving at the audio device (e.g. iPad) is added to the master", { "Off", "On" },
                 host.audioInGet ? host.audioInGet() : 0, [this] (int v) { if (host.audioInSet) host.audioInSet (v); });
        chipRow (g, 40, 298, "Input pair", "Which pair of device inputs", { "1-2", "3-4", "5-6", "7-8" },
                 host.audioInPairGet ? host.audioInPairGet() : 0, [this] (int v) { if (host.audioInPairSet) host.audioInPairSet (v); });
        chipRow (g, 40, 390, "Input level", "", { "25%", "50%", "75%", "100%" },
                 host.audioInLevelGet ? host.audioInLevelGet() : 2, [this] (int v) { if (host.audioInLevelSet) host.audioInLevelSet (v); });
        if (host.audioInInfo)
        {
            g.setColour (dim()); g.setFont (font (12.0f));
            g.drawText (host.audioInInfo(), 40, 500, getWidth() - 80, 18, Justification::centredLeft, false);
        }
        note (g, "Move the knob on your keyboard after pressing Assign.", getHeight() - 28);
    }

    // ---------- volume pedals ----------
    void paintPedals (juce::Graphics& g)
    {
        using namespace juce;
        const int W = getWidth();
        g.setColour (dim()); g.setFont (font (13.0f));
        g.drawText ("Pedal 1 controls block 1, pedal 2 block 2, and so on. Default: CC 20 to 25 on any channel.", 40, 52, W - 80, 20, Justification::centredLeft, false);
        const int waiting = host.pedalLearning ? host.pedalLearning() : -1;
        for (int i = 0; i < 6; ++i)
        {
            const int y = 84 + i * 52, cc = host.pedalCcGet ? host.pedalCcGet (i) : -1;
            const Rectangle<int> row (40, y, W - 80, 44);
            g.setColour (card()); g.fillRoundedRectangle (row.toFloat(), 12.0f);
            g.setColour (txt()); g.setFont (font (16.0f, true));
            g.drawText ("Pedal " + String (i + 1), row.getX() + 18, y, 110, 44, Justification::centredLeft, false);
            g.setColour (dim()); g.setFont (font (16.0f));
            g.drawText (String::fromUTF8 ("\xe2\x86\x92") + " Block " + String (i + 1), row.getX() + 130, y, 130, 44, Justification::centredLeft, false);
            const bool w = waiting == i;
            g.setColour (w ? Colour (0xfff0be3c) : cc < 0 ? dim().withAlpha (0.6f) : dim());
            g.drawText (w ? String ("move the pedal...") : cc < 0 ? String ("not set") : "CC " + String (cc), row.getX() + 290, y, 200, 44, Justification::centredLeft, false);
            const Rectangle<int> lr (row.getRight() - 100, y + 7, 30, 30), cr (row.getRight() - 50, y + 7, 30, 30);
            g.setColour (Colours::black); g.fillEllipse (lr.toFloat());
            if (w) { g.setColour (Colour (0xffe07050)); g.drawEllipse (lr.toFloat().reduced (1.0f), 2.0f); }
            g.setColour (Colours::white); g.fillEllipse (lr.toFloat().reduced (11.0f));
            hits.push_back ({ lr.expanded (4), [this, i] { if (host.pedalLearn) host.pedalLearn (i); repaint(); } });
            g.setColour (Colours::black); g.fillEllipse (cr.toFloat());
            if (cc >= 0)
            {
                const auto m = cr.toFloat().getCentre();
                g.setColour (Colours::white);
                g.drawLine (m.x - 5.0f, m.y - 5.0f, m.x + 5.0f, m.y + 5.0f, 2.0f);
                g.drawLine (m.x - 5.0f, m.y + 5.0f, m.x + 5.0f, m.y - 5.0f, 2.0f);
                hits.push_back ({ cr.expanded (4), [this, i] { if (host.pedalClear) host.pedalClear (i); repaint(); } });
            }
        }
        note (g, "Press the circle, then move the pedal. The cross clears it.", getHeight() - 28);
    }

    // ---------- My plugins: ποια plugins φαίνονται στις λίστες ----------
    void paintPlugins (juce::Graphics& g)
    {
        using namespace juce;
        const int W = getWidth(), H = getHeight();
        const bool au = host.auGet && host.auGet();
        const auto rows = host.plugins ? host.plugins() : std::vector<PluginRow>();
        g.setColour (dim()); g.setFont (font (13.0f));
        g.drawText ("Only the plugins marked here appear in the VST, MIDI FX and FX lists.", 40, 50, W - 80, 20, Justification::centredLeft, false);
        auto dot = [&] (Rectangle<int> r, bool on)
        {
            g.setColour (Colours::black); g.fillEllipse (r.toFloat());
            if (on) { g.setColour (Colours::white); g.fillEllipse (r.toFloat().reduced (r.getWidth() * 0.34f)); }
        };
        const Rectangle<int> auRow (40, 78, W - 80, 40);
        g.setColour (card()); g.fillRoundedRectangle (auRow.toFloat(), 12.0f);
        g.setColour (txt()); g.setFont (font (15.0f, true));
        g.drawText ("Audio Units (AU)", auRow.getX() + 18, auRow.getY(), 180, 40, Justification::centredLeft, false);
        g.setColour (dim()); g.setFont (font (13.0f));
        g.drawText ("the built-in Apple plugins (AUDelay, AUReverb2...)", auRow.getX() + 200, auRow.getY(), W - 420, 40, Justification::centredLeft, false);
        const Rectangle<int> auDot (auRow.getRight() - 46, auRow.getY() + 8, 24, 24);
        dot (auDot, au);
        hits.push_back ({ auRow, [this, au] { if (host.auSet) host.auSet (! au); repaint(); } });

        pill (g, { 40, 126, 90, 32 }, "All", false, true, [this] { if (host.pluginAllSet) host.pluginAllSet (true); repaint(); });
        pill (g, { 138, 126, 90, 32 }, "None", false, true, [this] { if (host.pluginAllSet) host.pluginAllSet (false); repaint(); });

        const int top = 168, bottom = H - 30, rowH = 38;
        loadMaxScroll = jmax (0, (int) rows.size() * rowH - (bottom - top));
        loadScroll = jlimit (0, loadMaxScroll, loadScroll);
        g.saveState();
        g.reduceClipRegion (Rectangle<int> (0, top, W, bottom - top));
        static const char* types[3] { "VST", "FX", "MIDI FX" };
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto& r = rows[(size_t) i];
            const int y = top + i * rowH - loadScroll;
            if (y + rowH < top || y > bottom) continue;
            const Rectangle<int> rr (40, y, W - 80, rowH - 6);
            g.setColour (card()); g.fillRoundedRectangle (rr.toFloat(), 10.0f);
            g.setColour (r.on ? txt() : dim().withAlpha (0.6f)); g.setFont (font (15.0f));
            g.drawText (r.name, rr.getX() + 16, rr.getY(), W / 2 - 80, rr.getHeight(), Justification::centredLeft, true);
            g.setColour (dim()); g.setFont (font (12.0f));
            g.drawText (r.type >= 0 && r.type < 3 ? String (types[r.type]) : String(), W / 2 + 20, rr.getY(), 90, rr.getHeight(), Justification::centredLeft, false);
            g.drawText (r.format, W / 2 + 120, rr.getY(), 90, rr.getHeight(), Justification::centredLeft, false);
            const Rectangle<int> dr (rr.getRight() - 40, rr.getCentreY() - 12, 24, 24);
            dot (dr, r.on);
            hits.push_back ({ rr.getIntersection (Rectangle<int> (0, top, W, bottom - top)), [this, key = r.key, on = r.on] { if (host.pluginOnSet) host.pluginOnSet (key, ! on); repaint(); } });
        }
        g.restoreState();
        if (rows.empty()) { g.setColour (dim()); g.setFont (font (14.0f)); g.drawText ("No plugins yet. Use Scan plugins first.", 40, top + 10, 400, 24, Justification::centredLeft, false); }
    }

    // ---------- panic ----------
    void paintPanic (juce::Graphics& g)
    {
        using namespace juce;
        const String cc = host.panicCodeText ? host.panicCodeText() : String();
        pill (g, { 40, 84, 320, 56 }, "Silence stuck notes (Esc)", true, true, [this] { if (host.panicNow) host.panicNow(); });
        g.setColour (dim()); g.setFont (font (12.0f, true));
        g.drawText ("Assigned pedal or key", 40, 172, 300, 16, Justification::centredLeft, false);
        g.setColour (txt()); g.setFont (font (16.0f, true));
        if (waitPanic && cc != ccAtAssign) waitPanic = false;
        g.drawText (waitPanic ? String ("Press the pedal or key now...") : cc.isEmpty() ? String ("none") : cc, 40, 192, 400, 26, Justification::centredLeft, false);
        pill (g, { 40, 234, 300, 46 }, "Assign (MIDI learn)", false, true, [this, cc] { if (host.panicAssign) host.panicAssign(); ccAtAssign = cc; waitPanic = true; repaint(); });
        pill (g, { 356, 234, 200, 46 }, "Remove assignment", false, cc.isNotEmpty(), [this] { if (host.panicRemove) host.panicRemove(); if (onChanged) onChanged(); repaint(); });
        note (g, "After Assign, press the pedal or key you want to use for Panic.", getHeight() - 28);
    }


    // ---------- loop recording ----------
    void chipRow (juce::Graphics& g, int x, int y, const juce::String& label, const juce::String& desc,
                  const std::vector<juce::String>& opts, int sel, std::function<void (int)> setFn)
    {
        using namespace juce;
        g.setColour (txt()); g.setFont (font (14.0f, true));
        g.drawText (label, x, y, 360, 20, Justification::centredLeft, false);
        g.setColour (dim()); g.setFont (font (11.0f));
        g.drawText (desc, x, y + 22, 400, 16, Justification::centredLeft, false);
        for (int i = 0; i < (int) opts.size(); ++i)
        {
            const Rectangle<int> r (x + i * 118, y + 46, 108, 40);
            const bool on = i == sel;
            g.setColour (on ? Colour (0xff284234) : (hov (r) ? Colour (0xff423d39) : Colour (0xff36322f)));
            g.fillRoundedRectangle (r.toFloat(), 20.0f);
            g.setColour (on ? hobby::kOn : lineC());
            g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 20.0f, on ? 2.0f : 1.0f);
            g.setColour (on ? hobby::kOn : txt()); g.setFont (font (14.0f, true));
            g.drawText (opts[(size_t) i], r, Justification::centred, false);
            hits.push_back ({ r, [this, setFn, i] { setFn (i); if (onChanged) onChanged(); repaint(); } });
        }
    }
    void paintLoopRec (juce::Graphics& g)
    {
        const int x1 = 40, x2 = juce::jmax (440, getWidth() / 2 + 10);
        const int tapMs = host.tapMsGet ? host.tapMsGet() : 500;
        chipRow (g, x1, 76, "Pedal press wait", "Time window for repeated pedal presses", { "0.5 s", "0.7 s", "1.0 s" },
                 tapMs < 600 ? 0 : tapMs < 900 ? 1 : 2, [this] (int v) { if (host.tapMsSet) host.tapMsSet (v == 0 ? 500 : v == 1 ? 700 : 1000); });
        chipRow (g, x1, 200, "Auto loop", "Auto: a rhythm that repeats every bar. Phrase: a pattern you repeat 3 times", { "Off", "Auto", "Phrase" },
                 host.autoLoopGet ? host.autoLoopGet() : 0, [this] (int v) { if (host.autoLoopSet) host.autoLoopSet (v); });
        chipRow (g, x2, 76, "Note quantize", "The notes you play snap to the grid", { "Off", "1/8", "1/16" },
                 host.snapQGet ? host.snapQGet() : 0, [this] (int v) { if (host.snapQSet) host.snapQSet (v); });
    }

    // ---------- window size ----------
    void paintWindowSize (juce::Graphics& g)
    {
        using namespace juce;
        struct Opt { const char* name; const char* dim; };
        const Opt opts[] = { { "Compact", "880 x 690" }, { "Default", "1097 x 810" }, { "Large", "1280 x 940" }, { "Free", "drag the edges" } };
        const int cur = host.windowSizeGet ? host.windowSizeGet() : 1;
        const int gap = 16, x0 = 40, y0 = 84;
        const int tw = juce::jmin (230, (getWidth() - 2 * x0 - 3 * gap) / 4);
        for (int i = 0; i < 4; ++i)
        {
            const bool fits = ! host.windowSizeFits || host.windowSizeFits (i);
            const bool on = i == cur;
            const Rectangle<int> r (x0 + i * (tw + gap), y0, tw, 110);
            g.setColour (hov (r) && fits ? Colour (0xff36322f) : card());
            g.fillRoundedRectangle (r.toFloat(), 16.0f);
            g.setColour (on ? hobby::kOn : lineC());
            g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 16.0f, on ? 2.0f : 1.0f);
            g.setColour (fits ? (on ? hobby::kOn : txt()) : dim().withAlpha (0.5f));
            g.setFont (font (16.0f, true));
            g.drawText (opts[i].name, r.getX(), r.getY() + 26, r.getWidth(), 24, Justification::centred, false);
            g.setColour (dim().withAlpha (fits ? 1.0f : 0.5f)); g.setFont (font (13.0f));
            g.drawText (fits ? String (opts[i].dim) : String ("does not fit this display"), r.getX() + 6, r.getY() + 58, r.getWidth() - 12, 20, Justification::centred, false);
            if (fits) hits.push_back ({ r, [this, i] { if (host.windowSizeSet) host.windowSizeSet (i); repaint(); } });
        }
        g.setColour (dim()); g.setFont (font (12.0f));
        g.drawFittedText ("Outer window size, including the title bar. Only Free lets you resize the window by dragging.",
                          40, y0 + 130, juce::jmin (720, getWidth() - 80), 40, Justification::topLeft, 2);
    }

    // ---------- midi learn ----------
    void paintLearn (juce::Graphics& g)
    {
        using namespace juce;
        pill (g, { 40, 84, 330, 56 }, "Assign a pedal or key", true, true, [this] { if (host.learnStart) host.learnStart (1); close(); });
        {
            const Rectangle<int> r (390, 84, 300, 56);
            const bool h = hov (r);
            g.setColour (h ? Colour (0xff5a3a3a) : Colour (0xff4a3232)); g.fillRoundedRectangle (r.toFloat(), 28.0f);
            g.setColour (Colour (0xfff26b6b)); g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 28.0f, 2.0f);
            g.setFont (font (14.0f, true));
            g.drawText ("Remove an assignment", r, Justification::centred, false);
            hits.push_back ({ r, [this] { if (host.learnStart) host.learnStart (2); close(); } });
        }
        g.setColour (dim()); g.setFont (font (12.0f));
        g.drawFittedText ("After you press one of them, this screen closes. Press the button on the screen you want to control, then the pedal or key. Esc cancels.",
                          40, 168, juce::jmin (640, getWidth() - 80), 40, Justification::topLeft, 3);
    }

    // ---------- smart master ----------
    static void ringArc (juce::Graphics& g, float cx, float cy, float r, float thick, float v, juce::Colour c, float lim, bool over)
    {
        using namespace juce;
        const float full = degreesToRadians (270.0f);
        // το addCentredArc μετράει τις γωνίες από την κορυφή (12:00), δεξιόστροφα· 135° από τη θέση «κάτω αριστερά»
        const float start = degreesToRadians (-135.0f);
        auto pth = [&] (float frac)
        {
            Path p; p.addCentredArc (cx, cy, r, r, 0.0f, start, start + full * frac, true); return p;
        };
        PathStrokeType st (thick, PathStrokeType::curved, PathStrokeType::rounded);
        g.setColour (Colour (0xff343130));
        g.strokePath (pth (1.0f), st);
        if (v > 0.003f) { g.setColour (over ? Colour (0xffebb45a) : c); g.strokePath (pth (juce::jlimit (0.0f, 1.0f, v)), st); }
        if (lim < 0.999f)
        {
            const float a = start + full * lim;
            const float dx = std::sin (a), dy = -std::cos (a);
            g.setColour (Colour (0xffe6e0d8));
            g.drawLine (cx + dx * (r - thick * 0.5f - 2.0f), cy + dy * (r - thick * 0.5f - 2.0f), cx + dx * (r + thick * 0.5f + 2.0f), cy + dy * (r + thick * 0.5f + 2.0f), 1.6f);
        }
    }

    void paintSmart (juce::Graphics& g)
    {
        using namespace juce;
        const Colour amber (0xffebb45a), ok = hobby::kOn;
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
            g.setColour (on ? Colour (0xff3c5a46) : Colour (0xff2a2725)); g.fillRoundedRectangle (o.toFloat(), 20.0f);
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
            g.setColour (typed ? Colour (0xff3c5a46) : Colour (0xff242220)); g.fillRoundedRectangle (tp.toFloat(), 13.0f);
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

    void timerCallback() override { if (isVisible()) repaint(); }

    juce::Typeface::Ptr typeface;
    juce::TextEditor nameEditor;
    std::vector<Hit> hits;
    juce::Point<int> mouse { -1, -1 };
    bool mouseHeld = false;   // κουμπί ποντικιού πατημένο (το Panic γίνεται κόκκινο όσο πατιέται)
    bool direct = false;
    juce::Rectangle<int> dialRect;
    bool dialDrag = false, dialMoved = false;
    int dialY0 = 0;
    float dialV0 = 0.0f;
    Page page = Home;
    int loadScroll = 0, loadMaxScroll = 0;
    int selTile = -1;   // -1: sto anoigma fainontai mono ta tiles
    bool newArmed = false; juce::uint32 newArmedAt = 0;   // «New»: οπλισμένο για 3 δλ
    juce::String delArmed; juce::uint32 delArmedAt = 0;   // ✕ διαγραφής set: οπλισμένο για 3 δλ
    bool saved = false, waitPanic = false;
    juce::String ccAtAssign;
};
