#pragma once
// Maschine Jam: ο controller του Loop view και του Linear. Εδώ είναι μόνο η λογική: διαβάζει τα reports των πλήκτρων και γράφει τα χρώματα σε τρεις πίνακες.
// Η σύνδεση USB είναι στο JamDevice, άρα όλα εδώ δοκιμάζονται χωρίς συσκευή. Μόνο message thread.
// Διάταξη των reports: github.com/tijnisfijn/maschine-jam-midi (PROTOCOL.md, MIT) και cabl (MIT). Εδώ είναι μόνο τα στοιχεία του πρωτοκόλλου, όχι κώδικας.
//
//   Λούπες   στήλες 1-6 = blocks, 7 = ▶ σκηνής, 8 = ■ σκηνής · κουμπιά 1-6 = ■ του block
//   STEP     τα 64 pads = 4 μέτρα σε 1/16 της λούπας του επιλεγμένου block · encoder = ποια νότα, πατημένος = ύψος, με SHIFT = 1/16 νωρίτερα / αργότερα
//   Linear   σειρές 1-6 = blocks, 7 = Audio In, 8 στήλες = όλο το κομμάτι, 8 μέτρα ή 8 χτύποι (πάτημα encoder) · όσο γράφει το Rec Audio τα pads μένουν λούπες
//            pad = πήγαινε εκεί (στο άφημα) · pad + encoder = σύρσιμο · PAD MODE = μαχαιράκι · CLEAR = γόμα · DUPLICATE = αντιγραφή · κουμπιά 1-8 = όλα τα blocks
//            AUTO = τα 8 strips είναι η καμπύλη του επιλεγμένου block, ένα ανά στήλη: σύρσιμο πάνω ή κάτω από όπου κι αν πιάσεις, SHIFT = πιο λεπτά
//            CLEAR + strip = όπως παίχτηκε, SHIFT + CLEAR = ολόκληρη όπως παίχτηκε, σταυρός ◄ ► = ποια καμπύλη (Volume, Cutoff...)
//            SELECT + πρώτο και τελευταίο pad = διαλέγεις μέρος (κουμπιά 1-8: σε όλα τα blocks), μένει διαλεγμένο· CLEAR, DUPLICATE και σύρσιμο σε pad του πιάνουν όλο το μέρος
//            NOTE REPEAT = το μέρος παίζει σε κύκλο · SELECT σκέτο = τίποτα διαλεγμένο
//            δύο pads μαζί = από το ένα ως το άλλο · SHIFT + τα δύο πρώτα pads = UNDO, REDO
#include "Engine.h"

namespace flow
{
class JamControl
{
public:
    explicit JamControl (Engine& e) : engine (e) { held.fill (false); }

    enum Mode { modeLoops, modeStep, modeLinear };

    // ό,τι ανήκει στο παράθυρο (Main)
    std::function<void (int)> onSelect, onRow, onSet, onView;   // block · ▶ σκηνής · set 0/1 · οθόνη 0 Performance, 1 Loop view, 2 Linear
    std::function<void()> onSave, onAudioIn, onLink, onMetronome;    // G · IN1 · ακουστικά · SWING
    std::function<void (int, bool)> onBrowse;                        // BROWSE: (0, false) ανοίγει / κλείνει τη λίστα των sets, (βήμα, false) διαλέγει, (0, true) φορτώνει
    std::function<bool()> browsing;                                  // η λίστα είναι ανοιχτή: ο encoder ανήκει σε αυτή
    std::function<int()> viewNow;
    std::function<void()> onNextView, onRecAudio, onEdited;         // επόμενη προβολή · Rec Audio · άλλαξε λούπα (να σωθεί)
    std::function<void (bool)> onQuantize;                          // πάτημα / άφημα, κουμπί GRID
    std::function<void (const juce::String&)> onMessage;
    std::function<int()> pendingRow;                                // σκηνή που περιμένει το μέτρο, -1 καμία
    std::function<bool()> linearShown;                              // η οθόνη δείχνει Linear
    std::function<int (int)> hue;                                   // απόχρωση του block, 0..15

    // φωτάκια, έτοιμα για τα reports 0x80, 0x81, 0x82
    std::array<uint8_t, 53> keys {};
    std::array<uint8_t, 80> pads {};       // 0-7 κουμπιά 1-8 · 8-71 pads · 72-79 A-H
    std::array<uint8_t, 88> strips {};     // 8 λωρίδες x 11, από κάτω

    // παλέτα της συσκευής
    static constexpr uint8_t off = 0, whiteDim = 68, white = 70, redDim = 4, red = 6, green = 30;
    static uint8_t colour (int h, int level) { return (uint8_t) (4 + 4 * juce::jlimit (0, 15, h) + juce::jlimit (0, 3, level)); }

    enum Key { kSong = 0, kScene1 = 1, kStep = 9, kPadMode, kClear, kDuplicate, kUp, kLeft, kRight, kDown, kNoteRepeat, kPad1 = 18, kGroupA = 82,
               kIn1 = 92, kCue, kBrowse, kPerform = 100, kNotes, kLock, kSwing = 104, kMarker = 89, kMacro = 95, kLevel = 96, kAuto = 99, kShift = 105, kPlay, kRec, kPrev, kNext, kTempo, kGrid, kSolo, kMute, kSelect, kEncTouch, kEncPush, numKeys = 120 };

    Mode mode() const
    {
        if (linearShown && linearShown() && ! recAudio() && ! engine.linear.isOn() && engine.linear.length() > 0.0) return modeLinear;
        return stepOn ? modeStep : modeLoops;
    }

    void disconnected()      // κανένα πλήκτρο δεν μένει πατημένο
    {
        held.fill (false); lastBits.fill (0); encLast = -1; dupBlock = -1; letGo(); strip.fill (Strip()); dropCurve(); zoom = 0; engine.linearWindow = {};
    }

    // ένα report από τη συσκευή, μαζί με το id στο byte 0
    void report (const uint8_t* d, int len, juce::uint32 ms)
    {
        if (d != nullptr && len >= 49 && d[0] == 0x02) { now = ms; touchStrips (d + 1); return; }
        if (d == nullptr || len < 17 || d[0] != 0x01) return;
        now = ms;
        std::array<uint8_t, 15> bits; std::copy (d + 2, d + 17, bits.begin());
        // πρώτα τα αφήματα και μετά τα πατήματα, με το CLEAR / DUPLICATE / MUTE πριν από τα pads όταν έρχονται στο ίδιο report
        auto each = [&] (bool down)
        {
            for (int pass = 0; pass < 2; ++pass)
                for (int n = 0; n < numKeys; ++n)
                {
                    const auto i = (size_t) (n / 8); const int m = 1 << (n % 8);
                    if (((bits[i] ^ lastBits[i]) & m) == 0 || ((bits[i] & m) != 0) != down) continue;
                    const bool mod = n == kClear || n == kDuplicate || n == kEncPush || n == kTempo || n == kPadMode || n == kShift || n == kSelect;
                    if (mod != ((pass == 0) == down)) continue;
                    held[(size_t) n] = down;
                    key (n, down);
                }
        };
        each (false); each (true);
        lastBits = bits;
        const int enc = d[1] & 15;
        if (encLast >= 0 && enc != encLast) { int t = enc - encLast; if (t > 8) t -= 16; else if (t < -8) t += 16; turn (t); }
        encLast = enc;
    }

    // ζωγραφίζει τα φωτάκια. true = κάτι άλλαξε
    bool render (juce::uint32 ms)
    {
        now = ms;
        const auto k0 = keys; const auto p0 = pads; const auto s0 = strips;
        keys.fill (0); pads.fill (off); strips.fill (off);
        const int set = curSet(), sel = engine.selectedBlock.load();
        const Mode m = mode();
        if (m == modeLinear) stepOn = false; else if (autoOn) { autoOn = false; dropCurve(); }

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const bool act = active (b);
            pads[(size_t) (72 + c)] = ! act ? off : b == sel ? white : colour (hueOf (b), engine.blockOff[(size_t) b].load() != 0 ? 0 : 1);
            if (! act) continue;
            const float v = curveGain (engine.curveMode[(size_t) b].load(), engine.volPos[(size_t) b].load());
            const int lit = juce::jlimit (0, 11, juce::roundToInt (v * 11.0f));
            for (int j = 0; j < lit; ++j) strips[(size_t) (11 * c + j)] = colour (hueOf (b), 2);
        }
        key (ledSong) = held[kSong] ? full : on;
        key (ledPrev) = set == 0 ? full : on;
        key (ledNext) = set == 1 ? full : on;

        if (m == modeLinear) renderLinear (set);
        else engine.linearWindow = {};
        if (m == modeStep) renderStep();
        else if (m == modeLoops) renderLoops (set);

        key (ledLevel) = held[kLevel] || engine.captureReady() ? full : on;
        key (ledRec) = recAudio() && blink() ? full : on;
        const int v = viewNow ? viewNow() : -1;
        key (ledPerform) = v == 0 ? full : on; key (ledNotes) = v == 1 ? full : on; key (ledLock) = v == 2 ? full : on;
        key (ledUp) = held[kUp] ? full : on; key (ledDown) = held[kDown] ? full : on;
        if (m == modeLinear) { key (ledLeft) = held[kLeft] ? full : on; key (ledRight) = held[kRight] ? full : on; }
        key (ledIn1) = engine.audioInOn.load() != 0 ? full : on;
        key (ledCue) = engine.isLinkEnabled() ? full : on;
        key (ledSwing) = engine.clickOn.load() != 0 ? full : on;
        key (ledBrowse) = browsing && browsing() ? full : on;
        pads[72 + 6] = held[kGroupA + 6] ? white : whiteDim;
        for (int i = 0; i < 8; ++i)   // ένταση όλου του Flow, αριστερά και δεξιά, από κάτω: -42 dB ως -3 dB
        {
            const float t = juce::Decibels::decibelsToGain (i == 7 ? -3.0f : -42.0f + 6.0f * (float) i);
            if (engine.meterL.load() >= t) keys[(size_t) (ledMeterL + i)] = full;
            if (engine.meterR.load() >= t) keys[(size_t) (ledMeterR + i)] = full;
        }
        return k0 != keys || p0 != pads || s0 != strips;
    }

    // τελείωσε το φέρσιμο του LEVEL
    void captured (bool ok)
    {
        if (! ok) { say (engine.takes.size() == 0 ? "Nothing played yet" : "Nothing new"); return; }
        showLinear(); say ("Captured");
    }
    int stepPage() const { return page; }
    bool stepCursor (LoopNoteRef& r) const { if (cursor < 0 || cursor >= (int) notes.size()) return false; r = notes[(size_t) cursor]; return true; }

private:
    Engine& engine;
    std::array<bool, numKeys> held;
    std::array<uint8_t, 15> lastBits {};
    int encLast = -1;
    juce::uint32 now = 0;

    enum Led { ledSong = 0, ledStep = 1, ledAuto = 21, ledMacro = 17, ledLevel = 18, ledSolo = 34, ledMute = 35, ledRepeat = 9, ledSelect = 36, ledCut = 2, ledClear = 3, ledDup = 4, ledShift = 27, ledPlay = 28, ledRec = 29, ledPrev = 30, ledNext = 31, ledTempo = 32, ledGrid = 33,
               ledUp = 5, ledLeft, ledRight, ledDown, ledIn1 = 12, ledCue = 14, ledBrowse = 16, ledPerform = 22, ledNotes = 23, ledLock = 24, ledSwing = 26, ledMeterL = 37, ledMeterR = 45 };
    static constexpr uint8_t on = 14, full = 127;   // φωτάκια: έχει λειτουργία αλλά δεν χρησιμοποιείται τώρα = χαμηλά, χρησιμοποιείται = τέρμα
    uint8_t& key (Led l) { return keys[(size_t) l]; }
    uint8_t& pad (int r, int c) { return pads[(size_t) (8 + r * 8 + c)]; }

    bool blink() const { return ((now / 250) & 1) == 0; }
    bool active (int b) const { return b >= 0 && b < numBlocks && engine.active[(size_t) b].load() != 0; }
    int curSet() const { return juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load()); }
    int hueOf (int b) const { return hue ? hue (b) : 1; }
    bool recAudio() const { return engine.recorder.getState() == RecorderEngine::State::Recording; }
    void say (const char* t) { if (onMessage) onMessage (juce::String::fromUTF8 (t)); }
    void edited() { if (onEdited) onEdited(); }

    //==================== πλήκτρα ====================
    void key (int n, bool down)
    {
        const Mode m = mode();
        if (n == kGrid) { if (m == modeLoops || ! down) { if (onQuantize) onQuantize (down); } return; }
        if (n == kSelect)
        {
            if (down) { markOpen = markUsed = false; }
            else if (m == modeLinear && ! markUsed) engine.linearMark = {};
            return;
        }
        if (n == kLevel) { levelKey (down); return; }
        if (n == kMarker) { markerKey (down, m); return; }
        if (n == kDuplicate) { dupBlock = -1; src = Src(); return; }
        if (! down) { if (n == kPad1 + srcKey) src.open = false; if (grab.row != none) linearUp (n, m == modeLinear); return; }   // και αν άλλαξε οθόνη όσο κρατιόταν

        if (n >= kPad1 && n < kPad1 + 64) { padDown (m, (n - kPad1) / 8, (n - kPad1) % 8); return; }
        if (n >= kScene1 && n < kScene1 + 8) { topDown (m, n - kScene1); return; }
        if (n >= kGroupA && n < kGroupA + setSize)
        {
            const int b = curSet() * setSize + n - kGroupA;
            if (! active (b)) return;
            if (onSelect) { onSelect (b); page = 0; cursor = -1; seenChange = -1; }
            return;
        }
        switch (n)
        {
            case kSong: stepOn = false; if (onNextView) onNextView(); break;
            case kStep:
                if (m == modeLinear) break;
                if (! stepOn && ! hasLoop (engine.selectedBlock.load())) { say ("This block has no loop"); break; }
                stepOn = ! stepOn; page = 0; cursor = -1; seenChange = -1;
                break;
            case kPlay: engine.pressPlayStop(); break;
            case kRec: if (onRecAudio) onRecAudio(); break;   // Rec Audio = όλα τα blocks, σε κάθε οθόνη. Η λούπα γράφεται από το pad ή το πετάλι
            case kPerform: case kNotes: case kLock: stepOn = false; if (onView) onView (n - kPerform); break;
            case kGroupA + 6: if (onSave) onSave(); break;
            case kIn1: if (onAudioIn) onAudioIn(); break;
            case kCue: if (onLink) onLink(); break;
            case kSwing: if (onMetronome) onMetronome(); break;   // μετρονόμος στα ακουστικά, όσο μια λούπα περιμένει ή γράφει
            case kBrowse: if (onBrowse) onBrowse (0, false); break;
            case kPrev: if (onSet) onSet (0); break;
            case kNext: if (onSet) onSet (1); break;
            case kEncPush:
                if (browsing && browsing()) { if (onBrowse) onBrowse (0, true); break; }
                if (m == modeLinear && grab.row == none) { zoom = (zoom + 1) % 3; linRev = -1; } break;
            case kNoteRepeat:
                if (m != modeLinear) break;
                if (engine.cycleOn()) { engine.setPieceCycle (-1.0, -1.0); say ("Cycle off"); }
                else if (const auto& k = engine.linearMark; k.on()) { engine.setPieceCycle (k.s, k.e); say ("Cycle on"); }
                else say ("Hold SELECT, press the first and the last pad");
                break;
            case kMacro: if (m == modeLinear) punchKey(); break;
            case kSolo: case kMute: if (m == modeLinear) timeKey (n == kMute); break;
            case kAuto: if (m == modeLinear) { autoOn = ! autoOn; dropCurve(); if (autoOn) sayCurve(); } break;
            case kLeft: case kRight:   // σταυρός: με AUTO η προηγούμενη / επόμενη καμπύλη, αλλιώς μέτρο μέτρο στο Linear
                if (held[kLevel]) takeStep (n == kRight ? -1 : 1);
                else if (m == modeLinear && held[kMarker]) markerStep (n == kRight ? 1 : -1);
                else if (stripUse() == stripCurve) pickCurve (n == kRight ? 1 : -1);
                else if (m == modeLinear && grab.row == none) seekBars (n == kRight ? 1 : -1);
                break;
            case kUp: case kDown: nextBlock (n == kDown ? 1 : -1); break;
            case kClear:
                if (m == modeLinear && held[kShift])            // CLR AUTO
                {
                    const int b = curveBlock();
                    say (b >= 0 && engine.linear.healCurve (b, engine.curveOf (b), 0.0, engine.linear.length(), true) ? "As played" : "Nothing changed here");
                }
                break;
            case kTempo: if (m == modeLoops) engine.tapFromUi(); break;
            default: break;
        }
    }

    //---- Capture (LEVEL), σε κάθε οθόνη: φέρνει στο Linear ό,τι μόλις έπαιξες. LEVEL + ◄ ► = προηγούμενο, επόμενο κομμάτι
    bool levelUsed = false;
    void levelKey (bool down)
    {
        if (down) { levelUsed = false; return; }
        if (levelUsed) return;
        letGo(); dropCurve();
        switch (engine.capture())
        {
            case Engine::Capture::Opened: captured (true); break;
            case Engine::Capture::Nothing: captured (false); break;
            case Engine::Capture::Busy: say ("Not while recording or exporting"); break;
            case Engine::Capture::Opening: break;             // κλείνει το κομμάτι: το captured έρχεται σε λίγα ms
        }
    }
    void showLinear() { stepOn = false; if (onView && ! (linearShown && linearShown())) onView (2); }
    void takeStep (int d)
    {
        levelUsed = true; letGo(); dropCurve();
        const int n = engine.takes.size(), now = engine.takes.current(), to = now < 0 ? 0 : now + d;
        if (n == 0) { say ("Nothing played yet"); return; }
        if (to < 0 || to >= n) { showLinear(); say (d > 0 ? "Oldest piece" : "Newest piece"); return; }
        if (! engine.openTake (to)) { say ("Not while recording or exporting"); return; }
        showLinear(); if (onMessage) onMessage ("Piece " + juce::String (to + 1) + " / " + juce::String (n));
    }

    //---- Linear: ξαναγράψιμο (MACRO), χρόνος (SOLO βγάζει, MUTE βάζει), σημάδια (H)
    static constexpr const char* pickFirst = "Hold SELECT, press the first and the last pad";
    void punchKey()
    {
        if (engine.punch.on()) { engine.stopPunch(); if (engine.piecePlaying.load() != 0) engine.pressPlayStop(); return; }
        const auto& k = engine.linearMark;
        if (! k.on()) { say (pickFirst); return; }
        const int b = k.lane == LinearTake::all ? engine.selectedBlock.load() : k.lane;
        if (! active (b)) { say (k.lane == LinearTake::audio ? "Audio In cannot be replayed" : "This block is empty"); return; }
        if (onSelect && b != engine.selectedBlock.load()) onSelect (b);
        letGo(); dropCurve();
        if (engine.startPunch (b, k.s, k.e)) say ("Play it again");
    }
    void timeKey (bool insert)
    {
        auto& k = engine.linearMark;
        if (! k.on()) { say (pickFirst); return; }
        engine.stopPunch(); letGo(); dropCurve();
        const double len = k.e - k.s;
        if (insert) { say (engine.linear.insertTime (k.s, len) ? "Time added" : "No room here"); return; }   // διαλεγμένα μένουν τα άδεια μέτρα
        if (! engine.linear.removeTime (k.s, k.e)) { say ("Nothing would be left"); return; }
        k = {}; engine.setPieceCycle (-1.0, -1.0); say ("Time removed");
    }
    bool markerUsed = false; double markerPos = 0.0;
    void markerKey (bool down, Mode m)
    {
        if (down) { markerUsed = m != modeLinear; markerPos = seekPos(); return; }   // όσο παίζει μετρά πού το πάτησες, όχι πού το άφησες
        if (markerUsed || m != modeLinear) return;
        scan (curSet());
        const double len = engine.linear.length(), bar = zoom == 2 ? 1.0 : (double) beatsPerBar, off = std::fmod (linOff, bar);
        double at = markerPos < 0.5 * off ? 0.0 : off + std::round ((markerPos - off) / bar) * bar;      // στην πιο κοντινή αρχή μέτρου, με zoom στους χτύπους στον χτύπο
        while (at > len - 0.05) at -= bar;
        const int did = engine.linear.toggleMarker (juce::jmax (0.0, at));
        say (did > 0 ? "Marker" : did < 0 ? "Marker removed" : "No more markers");
    }
    void markerStep (int d)
    {
        markerUsed = true;
        const auto& v = engine.linear.markers(); const double pos = seekPos(); int to = -1;
        for (int i = 0; i < (int) v.size(); ++i) { if (d > 0 && v[(size_t) i] > pos + 0.05) { to = i; break; } if (d < 0 && v[(size_t) i] < pos - (engine.piecePlaying.load() != 0 ? 1.0 : 0.05)) to = i; }   // όσο παίζει, ◄ ξανά πάει στο πιο πριν
        if (to < 0) { say (v.empty() ? "No markers" : d > 0 ? "Last marker" : "First marker"); return; }
        engine.pieceSeek = v[(size_t) to];
        if (onMessage) onMessage ("Marker " + juce::String::charToString ((juce::juce_wchar) ('A' + to)));
    }

    // ▲ ▼: το προηγούμενο / επόμενο block του set, σε κάθε οθόνη
    void nextBlock (int d)
    {
        const int first = curSet() * setSize, sel = engine.selectedBlock.load();
        int b = sel >= first && sel < first + setSize ? sel + d : d > 0 ? first : first + setSize - 1;
        while (b >= first && b < first + setSize && ! active (b)) b += d;
        if (b < first || b >= first + setSize || ! onSelect) return;
        onSelect (b); page = 0; cursor = -1; seenChange = -1;
    }

    void topDown (Mode m, int c)
    {
        if (m == modeLinear) { linearDown (everyBlock, c); return; }
        if (m == modeStep) { if (c < numPages()) { page = c; } return; }
        if (c < setSize) engine.stopBlock (curSet() * setSize + c);
    }

    void padDown (Mode m, int r, int c)
    {
        if (m == modeLinear)
        {
            if (held[kShift] && r == 0 && c < 2) { if (c == 0) say (engine.linear.undo() ? "Undo" : "Nothing to undo"); else say (engine.linear.redo() ? "Redo" : "Nothing to redo"); return; }
            if (r <= setSize) linearDown (r, c);
            return;
        }
        if (held[kShift] && r == 0) { if (c < 2) loopUndo (c == 1); return; }
        if (m == modeStep) { stepDown (r * 8 + c); return; }
        if (c == setSize)     { if (rowHasLoop (r)) { flash (r, 0); if (onRow) onRow (r); } return; }
        if (c == setSize + 1) { if (rowHasLoop (r)) { flash (r, 1); engine.stopRow (r); } return; }
        const int b = curSet() * setSize + c;
        if (! active (b)) return;
        if (held[kClear]) { if (engine.clearTile (b, r)) { for (int i = 0; i < numBlocks; ++i) editsAtClear[(size_t) i] = engine.loopEdits (i); edited(); } return; }
        if (held[kDuplicate])
        {
            if (dupBlock < 0) { if (engine.tileHasLoop (b, r)) { dupBlock = b; dupRow = r; } return; }
            if (engine.copyTile (dupBlock, dupRow, b, r)) edited(); else say ("This tile is not empty");
            return;
        }
        engine.pressTile (b, r);
        if (onSelect && b != engine.selectedBlock.load()) onSelect (b);
    }

    // SHIFT + τα δύο πρώτα pads στις λούπες και στο STEP. Πρώτα ό,τι έγινε τελευταίο: νότες του επιλεγμένου block ή σβησμένη λούπα
    std::array<int, numBlocks> editsAtClear {};
    void loopUndo (bool redo)
    {
        const int b = engine.selectedBlock.load();
        bool ok;
        if (redo) ok = engine.redoLoopEdit (b);
        else if (engine.canRestoreTile() && b >= 0 && b < numBlocks && engine.loopEdits (b) <= editsAtClear[(size_t) b]) ok = engine.restoreTile();
        else ok = engine.undoLoopEdit (b);
        if (ok) { seenChange = -1; edited(); }
        say (redo ? (ok ? "Redo" : "Nothing to redo") : (ok ? "Undo" : "Nothing to undo"));
    }
    void undoLamps()
    {
        key (ledShift) = held[kShift] ? full : on;
        if (! held[kShift]) return;
        const int b = engine.selectedBlock.load();
        for (int c = 0; c < 8; ++c) pad (0, c) = off;
        if (engine.canRestoreTile() || engine.canUndoLoopEdit (b)) pad (0, 0) = white;
        if (engine.canRedoLoopEdit (b)) pad (0, 1) = white;
    }

    void turn (int d)
    {
        if (browsing && browsing()) { if (onBrowse) onBrowse (d, false); return; }
        const Mode m = mode();
        if (m == modeLinear) { linearTurn (d); return; }
        if (m == modeStep) { if (held[kEncPush]) pitch (d); else if (held[kShift]) nudge (d); else moveCursor (d); return; }
        if (held[kTempo]) engine.setTempo (std::round (engine.tempo.load()) + d);
    }

    //==================== strips ====================
    // Μία ανάγνωση για όλες τις χρήσεις: σχετικό σύρσιμο, άρα τίποτα δεν πηδά εκεί που ακουμπάς. stripUse() λέει τι κουνούν τώρα
    enum StripUse { stripNone, stripCurve };
    struct Strip { bool on = false; int pos = 0; float moved = 0.0f; bool free = false; };   // moved: από το πιάσιμο, 1 = όλη η λωρίδα
    std::array<Strip, 8> strip {};
    static constexpr float stripRange = 1023.0f;
    bool autoOn = false;
    StripUse stripUse() const { return autoOn && mode() == modeLinear ? stripCurve : stripNone; }

    void touchStrips (const uint8_t* d)          // 8 x 6 bytes, η θέση στα bytes 2-3, 0 = δεν ακουμπά
    {
        bool any = false, changed = false;
        for (size_t i = 0; i < 8; ++i)
        {
            const int pos = d[6 * i + 2] | (d[6 * i + 3] << 8);
            auto& s = strip[i];
            if (pos == 0) { if (s.on) { s.on = false; stripUp ((int) i); } continue; }
            any = true;
            if (! s.on) { s.on = true; s.pos = pos; s.moved = 0.0f; s.free = false; stripDown ((int) i); continue; }
            if (! s.free) { if (std::abs (pos - s.pos) < 6) continue; s.free = true; s.pos += pos > s.pos ? 5 : -5; }   // ένα ακίνητο δάχτυλο δεν τρέμει
            if (pos == s.pos) continue;
            const float by = (float) (pos - s.pos) / stripRange * (held[kShift] ? 0.25f : 1.0f);
            s.pos = pos; s.moved += by; stripMove ((int) i, by); changed = true;
        }
        if (changed) stripsMoved();
        if (! any) stripsFree();
    }
    void stripDown (int c) { if (stripUse() == stripCurve) curveDown (c); }
    void stripMove (int c, float by) { if (stripUse() == stripCurve) curveMove (c, by); }
    void stripUp (int) {}
    void stripsMoved() { if (stripUse() == stripCurve && engine.linear.isShaping()) engine.linear.shapeCurve (bumps); }
    void stripsFree() { dropCurve(); }

    // η καμπύλη: κάθε δάχτυλο είναι ένας λόφος στη στήλη του, όλα μαζί ως το τελευταίο άφημα = ένα βήμα αναίρεσης
    std::vector<LinearCurve::Bump> bumps;
    std::array<int, 8> bumpOf {};
    std::array<float, 8> bumpFrom {};
    int curveBlock() const { const int b = engine.selectedBlock.load(); return active (b) && setOfBlock (b) == curSet() && engine.linear.hasContent (b, 0.0, engine.linear.length()) ? b : -1; }
    float curveLevel (int b) const { return engine.volPos[(size_t) b].load(); }
    float curveAt (int b, double beat) const { const auto& c = engine.linear.lane (b).curves; return c.empty() ? curveLevel (b) : c[(size_t) engine.curveOf (b)].at (beat); }
    double partMid (int c) const { return 0.5 * (partStart (c) + juce::jmin (engine.linear.length(), partEnd (c))); }
    void dropCurve() { if (! bumps.empty() || engine.linear.isShaping()) engine.linear.endCurve(); bumps.clear(); bumpOf.fill (-1); }
    void sayCurve()
    {
        const int b = curveBlock();
        if (b < 0) { say ("Nothing in this block"); return; }
        const auto& c = engine.linear.lane (b).curves;
        if (onMessage) onMessage (c.empty() ? juce::String ("Volume") : juce::String::fromUTF8 (c[(size_t) engine.curveOf (b)].name.c_str()));
    }
    void pickCurve (int d)
    {
        const int b = curveBlock();
        if (b < 0) { sayCurve(); return; }
        dropCurve();
        const int n = juce::jmax (1, engine.linear.numCurves (b));
        engine.linearCurve = (engine.curveOf (b) + d + n) % n; sayCurve();
    }
    void curveDown (int c)
    {
        scan (curSet());
        const int b = curveBlock();
        bumpOf[(size_t) c] = -1;
        if (b < 0 || ! inPiece (c)) { if (b < 0) sayCurve(); return; }
        auto& t = engine.linear;
        if (held[kClear]) { say (t.healCurve (b, engine.curveOf (b), partStart (c), partEnd (c), true) ? "As played" : "Nothing changed here"); return; }
        if (! t.isShaping()) { bumps.clear(); bumpOf.fill (-1); if (! t.beginCurve (b, engine.curveOf (b), curveLevel (b))) return; }
        const auto& cs = t.lane (b).curves; const bool flat = ! cs.empty() && cs[(size_t) engine.curveOf (b)].stepped;
        LinearCurve::Bump k; k.at = partMid (c); k.left = k.right = unit() * (flat ? 0.5 : 1.5);
        bumpOf[(size_t) c] = (int) bumps.size(); bumpFrom[(size_t) c] = curveAt (b, k.at); bumps.push_back (k);
    }
    void curveMove (int c, float by)
    {
        const int i = bumpOf[(size_t) c];
        if (i < 0 || i >= (int) bumps.size()) return;
        auto& k = bumps[(size_t) i]; const float from = bumpFrom[(size_t) c];
        k.up = juce::jlimit (-from, 1.0f - from, k.up + by);     // πέρα από την άκρη δεν μαζεύει διαδρομή
    }
    void renderCurve (int set)
    {
        for (int c = 0; c < 8; ++c) for (int j = 0; j < 11; ++j) strips[(size_t) (11 * c + j)] = off;
        const int b = curveBlock();
        if (b < 0) return;
        juce::ignoreUnused (set);
        for (int c = 0; c < 8; ++c)
        {
            if (! inPiece (c)) continue;
            const int lit = juce::jlimit (1, 11, juce::roundToInt (curveAt (b, partMid (c)) * 11.0f));
            for (int j = 0; j < lit; ++j) strips[(size_t) (11 * c + j)] = strip[(size_t) c].on ? white : colour (hueOf (b), 2);
        }
    }

    //==================== λούπες ====================
    int dupBlock = -1, dupRow = 0;
    std::array<std::array<juce::uint32, 2>, numRows> flashAt {};
    std::array<std::array<bool, 2>, numRows> flashing {};
    void flash (int r, int k) { flashAt[(size_t) r][(size_t) k] = now; flashing[(size_t) r][(size_t) k] = true; }

    bool rowHasLoop (int r) const
    {
        for (int b = 0; b < numBlocks; ++b) if (active (b) && engine.tileHasLoop (b, r)) return true;
        return false;
    }

    void renderLoops (int set)
    {
        bool anyPlaying = false;
        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            if (! active (b)) continue;
            for (int r = 0; r < numRows; ++r) pad (r, c) = tile (b, r);
            const int p = playing (b);
            if (p != 0) { pads[(size_t) c] = p == 2 && ! blink() ? off : white; }
        }
        for (int b = 0; b < numBlocks; ++b) anyPlaying |= active (b) && playing (b) != 0;
        const int wait = pendingRow ? pendingRow() : -1;
        for (int r = 0; r < numRows; ++r)
        {
            const bool any = rowHasLoop (r);
            for (int k = 0; k < 2; ++k)
            {
                auto& f = flashing[(size_t) r][(size_t) k];
                const juce::uint32 t = now - flashAt[(size_t) r][(size_t) k];
                if (f && t >= 450) f = false;
                uint8_t v = any ? whiteDim : off;
                if (k == 0 && r == wait) v = blink() ? white : off;
                if (f) v = (t / 150) % 2 == 0 ? (k == 0 ? green : red) : off;   // δύο σύντομες λάμψεις
                pad (r, setSize + k) = v;
            }
        }
        key (ledPlay) = anyPlaying ? full : on;
        key (ledClear) = held[kClear] ? full : on;
        key (ledDup) = held[kDuplicate] ? full : on;
        key (ledTempo) = held[kTempo] ? full : on;
        key (ledGrid) = held[kGrid] ? full : on;
        undoLamps();
        key (ledStep) = hasLoop (engine.selectedBlock.load()) ? on : 0;
    }

    // 0 δεν παίζει · 1 παίζει · 2 σταματά στο μέτρο
    int playing (int b) const
    {
        const auto ub = (size_t) b;
        const int st = engine.loopStateOut[ub].load();
        if (st != loopPlay || engine.loopLayersOut[ub].load() <= 0 || engine.loopsStopped.load() != 0 || engine.loopStoppedOut[ub].load() != 0) return 0;
        return engine.loopStopPendOut[ub].load() != 0 ? 2 : 1;
    }

    uint8_t tile (int b, int r) const
    {
        const auto ub = (size_t) b;
        const bool live = engine.liveRow[ub].load() == r, pend = engine.rowPend[ub].load() == r;
        const int st = engine.loopStateOut[ub].load();
        if (live && st == loopRec) return engine.recClosing[ub].load() == 0 || blink() ? red : redDim;   // σταθερό όσο γράφει, αναβοσβήνει όσο κλείνει
        if (pend && engine.rowPendRec[ub].load() != 0) return engine.countLeft (b) > beatsPerBar ? redDim : engine.countBlink (b) ? red : off;   // σιωπηλή αναμονή: χαμηλό κόκκινο, σταθερό · μέτρημα: αναβοσβήνει σε κάθε beat
        if (! engine.tileHasLoop (b, r)) return off;
        const uint8_t col = colour (hueOf (b), 0);   // σταματημένη: το χρώμα του block χαμηλά
        if (dupBlock == b && dupRow == r) return blink() ? white : col;
        if (pend) return blink() ? colour (hueOf (b), 2) : off;
        const int p = live ? playing (b) : 0;
        if (p == 2) return blink() ? white : col;
        return p == 1 ? white : col;
    }

    //==================== STEP ====================
    static constexpr double stepBeats = 0.25;
    static constexpr int pageSteps = 64;
    bool stepOn = false;
    int page = 0, cursor = -1, seenChange = -1, seenBlock = -1, lastNote = -1;
    double loopBeats = 0.0;
    std::vector<LoopNoteRef> notes;
    struct Hit { int step, idx, len; };      // πού ακούγεται κάθε νότα: μια πιο κοντή στρώση επαναλαμβάνεται ως το τέλος της λούπας
    std::vector<Hit> hits;
    int seenRow = -1;

    bool hasLoop (int b) const { return active (b) && engine.loopLayersOut[(size_t) b].load() > 0; }
    int stepBlock() const { return engine.selectedBlock.load(); }
    int totalSteps() const { return (int) std::ceil (loopBeats / stepBeats - 1.0e-6); }
    int numPages() { refresh(); return (totalSteps() + pageSteps - 1) / pageSteps; }
    int stepOf (const LoopNoteRef& n) const { const int t = totalSteps(); return t > 0 ? (int) std::lround (n.start / stepBeats) % t : 0; }

    void refresh()
    {
        const int b = stepBlock(), ch = engine.changeCount.load();
        const int row = b >= 0 ? engine.liveRow[(size_t) b].load() : -1;
        const double beats = hasLoop (b) ? engine.loopBeatsOut[(size_t) b].load() : 0.0;
        if (b == seenBlock && ch == seenChange && row == seenRow && beats == loopBeats) return;
        if (b != seenBlock || row != seenRow) { cursor = -1; page = 0; }
        LoopNoteRef keep; const bool had = stepCursor (keep);
        seenBlock = b; seenChange = ch; seenRow = row; notes.clear(); hits.clear(); loopBeats = beats;
        if (beats > 0.0)
        {
            engine.getLoopNotes (b, notes);
            const auto cyc = engine.loopLayerCycles (b);
            const int total = totalSteps();
            for (int i = 0; i < (int) notes.size(); ++i)
            {
                const auto& n = notes[(size_t) i];
                const double L = (size_t) n.layer < cyc.size() ? cyc[(size_t) n.layer] : 0.0;
                const int len = juce::jmax (1, (int) std::ceil (n.dur / stepBeats - 0.3));
                for (int k = 0; k == 0 || (L > 0.0 && n.start + k * L < beats - 1.0e-6); ++k)
                    hits.push_back ({ (int) std::lround ((n.start + k * L) / stepBeats) % total, i, juce::jmin (len, total) });
            }
        }
        cursor = notes.empty() ? -1 : 0;
        if (had) { const int f = find (keep); if (f >= 0) cursor = f; }
        page = juce::jlimit (0, juce::jmax (0, (totalSteps() + pageSteps - 1) / pageSteps - 1), page);
    }
    int find (const LoopNoteRef& n) const
    {
        for (int i = 0; i < (int) notes.size(); ++i)
            if (notes[(size_t) i].layer == n.layer && notes[(size_t) i].note == n.note && std::abs (notes[(size_t) i].start - n.start) < 1.0e-6) return i;
        return -1;
    }
    void setCursor (const LoopNoteRef& n) { seenChange = -1; refresh(); const int f = find (n); if (f >= 0) cursor = f; }

    void stepDown (int pos)
    {
        refresh();
        const int b = stepBlock(), step = page * pageSteps + pos;
        if (step >= totalSteps()) return;
        std::vector<LoopNoteRef> here; int lastIdx = -1;
        for (const auto& q : hits) if (q.step == step && q.idx != lastIdx) { here.push_back (notes[(size_t) q.idx]); lastIdx = q.idx; }
        if (! here.empty())
        {
            lastNote = here.front().note;
            bool ok = false;
            for (const auto& n : here) ok |= engine.editLoopNote (b, n, 0, 0.0, true);
            seenChange = -1; refresh();
            if (! notes.empty())   // ο κέρσορας πάει στην πιο κοντινή νότα πριν
            {
                cursor = 0;
                for (int i = 0; i < (int) notes.size(); ++i) if (stepOf (notes[(size_t) i]) < step) cursor = i;
            }
            if (ok) edited();
            return;
        }
        LoopNoteRef cur, made;
        const int lo = engine.lo[(size_t) b].load(), hi = engine.hi[(size_t) b].load();
        const int note = stepCursor (cur) ? cur.note : lastNote >= 0 ? lastNote : lo >= 0 && hi >= lo ? (lo + hi) / 2 : 60;
        if (! engine.addLoopNote (b, step * stepBeats, stepBeats * 0.95, note, 100, &made)) return;
        setCursor (made);
        edited();
    }

    void moveCursor (int d)
    {
        refresh();
        const int n = (int) notes.size();
        if (n == 0) return;
        cursor = ((cursor + d) % n + n) % n;
        page = stepOf (notes[(size_t) cursor]) / pageSteps;
    }

    void pitch (int d)
    {
        refresh();
        LoopNoteRef n;
        if (! stepCursor (n)) return;
        int target = n.note + d;
        if (engine.scaleAssistActive())   // με ανοιχτό το SCALE πηγαίνει μόνο σε νότες της κλίμακας
        {
            target = n.note;
            for (int i = 0; i < std::abs (d); ++i) { const int s = d > 0 ? 1 : -1; do target += s; while (target > 0 && target < 127 && ! engine.noteInScale (target)); }
        }
        LoopNoteRef moved;
        if (target < 0 || target > 127 || ! engine.editLoopNote (stepBlock(), n, target - n.note, 0.0, false, &moved)) return;
        lastNote = moved.note;
        setCursor (moved);
        edited();
    }

    // SHIFT + encoder: κάθε κλικ πάει τη νότα ένα 1/16 νωρίτερα ή αργότερα (γύρω γύρω στη λούπα), και η σελίδα την ακολουθεί
    void nudge (int clicks) { for (int i = 0; i < std::abs (clicks); ++i) nudgeOne (clicks > 0 ? 1 : -1); }
    void nudgeOne (int d)
    {
        refresh();
        LoopNoteRef n, moved;
        if (! stepCursor (n)) return;
        // δεν σταματά πάνω σε άλλη νότα ίδιου ύψους: την προσπερνά, αλλιώς ο κέρσορας θα έπιανε μετά την άλλη
        const int total = totalSteps(), at = stepOf (n);
        auto taken = [&] (int step)
        {
            for (int i = 0; i < (int) notes.size(); ++i)
                if (i != cursor && notes[(size_t) i].layer == n.layer && notes[(size_t) i].note == n.note && stepOf (notes[(size_t) i]) == step) return true;
            return false;
        };
        int k = d;
        while (std::abs (k) < total && taken (((at + k) % total + total) % total)) k += d;
        if (std::abs (k) >= total || ! engine.editLoopNote (stepBlock(), n, 0, k * stepBeats, false, &moved)) return;
        setCursor (moved);
        if (stepCursor (moved)) page = stepOf (moved) / pageSteps;
        edited();
    }

    void renderStep()
    {
        refresh();
        const int b = stepBlock();
        key (ledStep) = full; key (ledPlay) = playing (b) != 0 ? full : on;
        const int total = totalSteps(), first = page * pageSteps;
        for (int p = 0; p < juce::jmin (8, (total + pageSteps - 1) / pageSteps); ++p) pads[(size_t) p] = p == page ? white : whiteDim;
        if (total <= 0) return;
        const int h = hueOf (b);
        auto put = [&] (int step, uint8_t v) { const int i = step - first; if (i >= 0 && i < pageSteps && step < total) pads[(size_t) (8 + i)] = v; };
        for (const auto& q : hits) for (int i = 1; i < q.len; ++i) put ((q.step + i) % total, colour (h, 0));   // πόσο κρατάει κάθε νότα
        int head = -1;
        if (playing (b) != 0 && loopBeats > 0.0)
        {
            const double x = std::fmod (engine.beatPosOut.load() - engine.loopAnchorOut[(size_t) b].load(), loopBeats);
            head = (int) ((x < 0.0 ? x + loopBeats : x) / stepBeats);
            put (head, whiteDim);
        }
        for (const auto& q : hits) put (q.step, colour (h, q.step == head ? 3 : 2));
        LoopNoteRef c;
        if (stepCursor (c)) { put (stepOf (c), white); }
        undoLamps();
    }

    //==================== Linear ====================
    static constexpr int none = -2, everyBlock = -1;             // σειρά: 0-5 block, everyBlock = τα κουμπιά 1-8
    int linRev = -1, linSet = -1, linZoom = -1, linPage = -1;
    int zoom = 0, page8 = 0, partBars = 2;                       // 0 όλο το κομμάτι · 1 ένα μέτρο ανά στήλη · 2 ένας χτύπος
    double linOff = 0.0;
    std::array<std::array<bool, 8>, setSize + 1> filled {};      // η τελευταία σειρά: Audio In, ίδια στα δύο sets
    int laneOf (int row, int set) const { return row == setSize ? LinearTake::audio : set * setSize + row; }
    uint8_t rowColour (int row, int set, int level) const { return row == setSize ? (uint8_t) (whiteDim + level / 2) : colour (hueOf (set * setSize + row), level); }
    struct Grab { int row = none, col = 0, last = 0; bool used = false; } grab;    // το pad που κρατιέται, και ως πού
    struct Src { int row = none, col = 0; double from = 0.0, to = 0.0, next = 0.0; bool open = false, marked = false; } src;   // τι αντιγράφει το DUPLICATE

    //---- διαλεγμένο μέρος
    bool markOpen = false, markUsed = false; double markA = 0.0, markB = 0.0;
    bool inMark (int b, double from, double to) const { const auto& k = engine.linearMark; return k.on() && (k.lane == b || k.lane == LinearTake::all) && from < k.e - 0.01 && to > k.s + 0.01; }
    void markDown (int b, double from, double to)
    {
        auto& k = engine.linearMark; markUsed = true;
        if (! markOpen) { markOpen = true; markA = from; markB = to; k.lane = b; }
        k.s = juce::jmin (markA, from); k.e = juce::jmax (markB, to);
        if (engine.cycleOn()) engine.setPieceCycle (k.s, k.e);
        say ("Selected");
    }

    double unit() const { return zoom == 0 ? partBars * (double) beatsPerBar : zoom == 1 ? (double) beatsPerBar : 1.0; }
    double base() const { return linOff > 0.0 ? linOff - beatsPerBar : 0.0; }        // πριν από την πρώτη γραμμή μέτρου: μια στήλη πιο κοντή
    double partStart (int c) const { return juce::jmax (0.0, base() + (page8 * 8 + c) * unit()); }
    double partEnd (int c) const { return base() + (page8 * 8 + c + 1) * unit(); }
    bool inPiece (int c) const { return partEnd (c) > 0.02 && partStart (c) < engine.linear.length() - 0.05; }
    int blockOf (int row) const { return row == everyBlock ? LinearTake::all : laneOf (row, curSet()); }
    void letGo() { if (engine.linear.isMoving()) engine.linear.endMove(); grab = Grab(); src = Src(); }

    void scan (int set)
    {
        const auto& t = engine.linear;
        const double len = t.length();
        linOff = t.barOffset();
        partBars = (juce::jmax (1, (int) std::ceil ((len - base() - 0.05) / beatsPerBar)) + 7) / 8;
        if (zoom == 0) page8 = 0;
        else if (grab.row == none && src.row == none && ! (held[kSelect] && markUsed)) page8 = juce::jmax (0, (int) std::floor ((seekPos() - base() + 1.0e-3) / (8.0 * unit())));   // η σελίδα ακολουθεί τη θέση, όχι όσο κρατάς κάτι
        if (t.revision() == linRev && set == linSet && zoom == linZoom && page8 == linPage) return;
        linRev = t.revision(); linSet = set; linZoom = zoom; linPage = page8;
        const double org = t.originBeat();
        for (int c = 0; c <= setSize; ++c)
        {
            auto& f = filled[(size_t) c]; f.fill (false);
            const auto& l = t.lane (laneOf (c, set));
            auto mark = [&] (double a, double e) { for (int p = 0; p < 8; ++p) if (inPiece (p) && a < juce::jmin (len, partEnd (p)) - 0.02 && e > partStart (p) + 0.02) f[(size_t) p] = true; };
            for (const auto& n : l.notes) mark (n.t - org, n.open ? len : n.e - org);
            for (const auto& k : l.clips) mark (k.s, k.e);
            for (const auto& s : l.segs) mark (s.s - org, s.open ? len : s.e - org);
        }
    }
    void renderLinear (int set)
    {
        scan (set);
        engine.linearWindow = zoom == 0 ? std::pair<double, double> (0.0, 0.0) : std::pair<double, double> (partStart (0), juce::jmin (engine.linear.length(), partEnd (7)));
        const double pos = seekPos();
        int cur = -1; for (int p = 0; p < 8; ++p) if (inPiece (p) && pos >= partStart (p) - 1.0e-3) cur = p;
        if (cur == 7 && pos > partEnd (7) + 1.0e-3) cur = -1;
        for (int p = 0; p < 8; ++p)
        {
            if (! inPiece (p)) continue;
            pads[(size_t) p] = p == cur ? white : whiteDim;
            for (int c = 0; c <= setSize; ++c)
                if (filled[(size_t) c][(size_t) p]) pad (c, p) = p == cur ? white : rowColour (c, set, 0);
        }
        auto show = [&] (int row, double from, double to)       // ό,τι κρατάς: τέρμα φωτεινό, στο χρώμα του block
        {
            for (int p = 0; p < 8; ++p)
                if (from < partEnd (p) - 0.02 && to > partStart (p) + 0.02)
                    for (int c = 0; c <= setSize; ++c) if (row == c || (row == everyBlock && filled[(size_t) c][(size_t) p])) pad (c, p) = blink() ? white : rowColour (c, set, 2);
        };
        if (const auto& k = engine.linearMark; k.on())
            for (int p = 0; p < 8; ++p)
                if (inPiece (p) && k.s < partEnd (p) - 0.02 && k.e > partStart (p) + 0.02)
                    for (int c = 0; c <= setSize; ++c)
                        if (k.lane == laneOf (c, set) || (k.lane < 0 && filled[(size_t) c][(size_t) p])) pad (c, p) = rowColour (c, set, filled[(size_t) c][(size_t) p] ? 3 : 1);
        if (engine.cycleOn())
            for (int p = 0; p < 8; ++p)
                if (p != cur && engine.pieceCycle.first < partEnd (p) - 0.02 && engine.pieceCycle.second > partStart (p) + 0.02) pads[(size_t) p] = blink() ? white : whiteDim;
        key (ledSelect) = held[kSelect] || engine.linearMark.on() ? full : on;
        key (ledRepeat) = engine.cycleOn() ? full : on;
        if (src.row != none) show (src.row, src.from, src.to);
        else if (engine.linear.isMoving()) { const auto q = engine.linear.movingPart(); show (grab.row, q.s, q.e); }
        key (ledPlay) = engine.piecePlaying.load() != 0 ? full : on;
        key (ledCut) = held[kPadMode] ? full : on;
        key (ledClear) = held[kClear] ? full : on;
        key (ledDup) = held[kDuplicate] ? full : on;
        key (ledShift) = held[kShift] ? full : on;
        key (ledAuto) = autoOn ? full : on;
        const bool picked = engine.linearMark.on();
        key (ledMacro) = engine.punch.on() ? (blink() ? full : 0) : on;
        key (ledSolo) = held[kSolo] && picked ? full : on; key (ledMute) = held[kMute] && picked ? full : on;
        {   // H: πάνω σε σημάδι λευκό. Τα κουμπιά 1-8 δείχνουν πού υπάρχουν όσο το κρατάς
            bool here = false; for (const double q : engine.linear.markers()) here |= std::abs (q - pos) < 0.05;
            pads[72 + 7] = held[kMarker] || here ? white : whiteDim;
            if (held[kMarker]) for (int p = 0; p < 8; ++p) { bool any = false; for (const double q : engine.linear.markers()) any |= inPiece (p) && q >= partStart (p) - 0.02 && q < partEnd (p) - 0.02; pads[(size_t) p] = any ? white : off; }
        }
        if (engine.punch.on())                                   // κόκκινο: το μέρος που ξαναγράφεται
            for (int p = 0; p < 8; ++p)
                if (const int row = engine.punch.b - set * setSize; row >= 0 && row < setSize && inPiece (p) && engine.punch.s < partEnd (p) - 0.02 && engine.punch.e > partStart (p) + 0.02)
                    pad (row, p) = p == cur ? white : pos < engine.punch.s - 0.01 && ! blink() ? redDim : red;
        if (autoOn) renderCurve (set);
        if (held[kShift]) { pad (0, 0) = engine.linear.canUndo() ? white : off; pad (0, 1) = engine.linear.canRedo() ? white : off; }
    }

    void linearDown (int row, int c)
    {
        scan (curSet());
        auto& t = engine.linear;
        const int b = blockOf (row);
        const double from = partStart (c), to = juce::jmin (t.length(), partEnd (c));
        if (held[kDuplicate]) { duplicate (row, c, from, to); return; }
        if (! inPiece (c)) return;
        if (held[kSelect]) { markDown (b, from, to); return; }
        if (held[kPadMode]) { say (t.split (b, from) ? "Cut" : "Nothing to cut here"); return; }
        const bool second = grab.row == row && grab.col != c;   // το πρώτο κρατιέται ακόμη: από το ένα ως το άλλο
        if (held[kClear] && inMark (b, from, to))
        {
            const auto k = engine.linearMark;
            say (t.erase (k.lane, k.s, k.e) ? "Deleted" : "Nothing here"); clearing = true;
            return;
        }
        if (held[kClear])
        {
            if (second && grab.used) t.undo();                   // το πρώτο σβήστηκε με το πάτημα: όλα μαζί ένα βήμα
            const double a = second ? juce::jmin (from, partStart (grab.col)) : from, e = second ? juce::jmax (to, juce::jmin (t.length(), partEnd (grab.col))) : to;
            const bool ok = t.erase (b, a, e);
            if (second) grab.used = ok; else grab = { row, c, c, ok };
            clearing = true;
            say (ok ? "Deleted" : "Nothing here");
            return;
        }
        if (second && ! clearing) { grab.last = c; grab.used = true; return; }
        if (grab.row != none) return;
        clearing = false; grab = { row, c, c, false };
        if (row == everyBlock) seekPart (c);                     // τα κουμπιά πηγαίνουν αμέσως, τα pads στο άφημα
    }
    void linearUp (int n, bool here)
    {
        const int i = n >= kPad1 && n < kPad1 + 64 ? n - kPad1 : -1;
        const int row = i >= 0 ? i / 8 : n >= kScene1 && n < kScene1 + 8 ? everyBlock : none, c = i >= 0 ? i % 8 : n - kScene1;
        if (row == none) return;
                if (grab.row != row || grab.col != c) return;
        if (engine.linear.isMoving()) engine.linear.endMove();
        const bool go = here && ! grab.used && ! clearing && row != everyBlock;
        grab = Grab(); clearing = false;
        if (go) seekPart (c);
    }
    bool clearing = false;
    void duplicate (int row, int c, double from, double to)
    {
        auto& t = engine.linear;
        if (src.row == row && src.open && src.col != c) { src.from = juce::jmin (src.from, from); src.to = juce::jmax (src.to, to); src.next = src.to; return; }
        if (src.row == none && inMark (blockOf (row), from, to))
        {
            const auto& k = engine.linearMark;
            if (! t.hasContent (k.lane, k.s, k.e)) { say ("Nothing here"); return; }
            src = { k.lane == LinearTake::all ? (int) everyBlock : row, c, k.s, k.e, k.e, false, true };
            return;
        }
        if (src.row != row && ! (src.marked && src.row == everyBlock))
        {
            if (! inPiece (c) || ! t.hasContent (blockOf (row), from, to)) { say ("Nothing here"); return; }
            src = { row, c, from, to, to, true }; srcKey = row == everyBlock ? kScene1 - kPad1 + c : row * 8 + c;
            return;
        }
        const bool again = from >= src.from - 0.01 && from < src.to - 0.01;   // το ίδιο pad ξανά: αμέσως μετά, και πάλι μετά
        const double at = again ? src.next : from;
        if (t.copy (blockOf (src.row), src.from, src.to, at)) { src.next = at + src.to - src.from; say ("Pasted"); }
    }
    void linearTurn (int d)
    {
        auto& t = engine.linear;
        if (held[kDuplicate] || held[kSelect]) { if (zoom != 0) page8 = juce::jlimit (0, (int) ((t.length() - base()) / (8.0 * unit())) + 1, page8 + d); return; }   // άλλη σελίδα, για επικόλληση πιο μακριά
        const bool marked = grab.row != none && (t.isMoving() ? movesMark : inMark (blockOf (grab.row), partStart (grab.col), partEnd (grab.col)));
        if (grab.row == none || clearing || (grab.row == everyBlock && ! marked)) { seekBars (d); return; }
        if (! t.isMoving())
        {
            const auto& k = engine.linearMark; movesMark = marked;
            const int b = marked ? k.lane : blockOf (grab.row), lo = juce::jmin (grab.col, grab.last), hi = juce::jmax (grab.col, grab.last);
            LinearTake::Part q { partStart (lo), juce::jmin (t.length(), partEnd (hi)), false };
            if (marked) { q.s = k.s; q.e = k.e; }
            else if (lo == hi && ! t.partAt (b, q.s, q.e, q)) return;  // ένα pad: το κομμάτι που βρίσκεται εκεί · δύο pads: ακριβώς αυτά
            if (! t.beginMove (b, q.s, q.e)) return;
            grab.used = true; movedBy = 0.0;
        }
        const double step = (zoom == 0 ? 4.0 : zoom == 1 ? 1.0 : 0.25) * (held[kShift] ? 0.25 : 1.0);
        const auto q = t.movingPart();
        movedBy = juce::jmax (movedBy + d * step, movedBy - q.s);  // δεν μαζεύει γυρίσματα πέρα από την αρχή
        t.moveTo (movedBy);
        if (marked) { const auto now = t.movingPart(); engine.linearMark.s = now.s; engine.linearMark.e = now.e; }
    }
    bool movesMark = false;
    double movedBy = 0.0;
    int srcKey = -1000;
    double seekPos() const { const double s = engine.pieceSeek.load(); return s >= 0.0 ? s : engine.piecePos.load(); }
    void seekPart (int c) { if (inPiece (c)) engine.pieceSeek = partStart (c); }
    void seekBars (int d)
    {
        scan (curSet());
        const double len = engine.linear.length(), bar = zoom == 2 ? 1.0 : (double) beatsPerBar, linOff = std::fmod (this->linOff, bar);   // με zoom στους χτύπους, χτύπο χτύπο
        // γραμμές μέτρου: 0, και μετά linOff + k μέτρα (ή k μέτρα χωρίς μετατόπιση)
        double pos = seekPos();
        for (int i = 0; i < std::abs (d); ++i)
        {
            const double k = (pos - linOff) / bar;
            double next = linOff + (d > 0 ? std::floor (k + 1.0e-3) + 1.0 : std::ceil (k - 1.0e-3) - 1.0) * bar;
            if (next < 0.0) next = 0.0;
            if (next >= len - 0.05) break;
            pos = next;
        }
        engine.pieceSeek = pos;
    }
};
}
