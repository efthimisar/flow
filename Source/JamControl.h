#pragma once
// Maschine Jam: ο controller του Loop view και του Linear. Εδώ είναι μόνο η λογική: διαβάζει τα reports των πλήκτρων και γράφει τα χρώματα σε τρεις πίνακες.
// Η σύνδεση USB είναι στο JamDevice, άρα όλα εδώ δοκιμάζονται χωρίς συσκευή. Μόνο message thread.
// Διάταξη των reports: github.com/tijnisfijn/maschine-jam-midi (PROTOCOL.md, MIT) και cabl (MIT). Εδώ είναι μόνο τα στοιχεία του πρωτοκόλλου, όχι κώδικας.
//
//   Λούπες   στήλες 1-6 = blocks, 7 = ▶ σκηνής, 8 = ■ σκηνής · κουμπιά 1-6 = ■ του block
//   STEP     τα 64 pads = 4 μέτρα σε 1/16 της λούπας του επιλεγμένου block · encoder = ποια νότα, σταυρός ▲▼ = ύψος, ◄► = 1/16 νωρίτερα / αργότερα
//   Linear   σειρές 1-6 = blocks, 8 στήλες = όλο το κομμάτι · όσο γράφει το Rec Audio τα pads μένουν λούπες
#include "Engine.h"

namespace flow
{
class JamControl
{
public:
    explicit JamControl (Engine& e) : engine (e) { held.fill (false); }

    enum Mode { modeLoops, modeStep, modeLinear };

    // ό,τι ανήκει στο παράθυρο (Main)
    std::function<void (int)> onSelect, onRow, onSet, onBlockOff;   // block · ▶ σκηνής · set 0/1 · σίγαση block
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
    static constexpr uint8_t off = 0, whiteDim = 68, whiteMid = 69, white = 70, redDim = 4, red = 6, green = 30;
    static uint8_t colour (int h, int level) { return (uint8_t) (4 + 4 * juce::jlimit (0, 15, h) + juce::jlimit (0, 3, level)); }

    enum Key { kSong = 0, kScene1 = 1, kStep = 9, kPadMode, kClear, kDuplicate, kUp, kLeft, kRight, kDown, kNoteRepeat, kPad1 = 18, kGroupA = 82,
               kMst = 90, kShift = 105, kPlay, kRec, kPrev, kNext, kTempo, kGrid, kSolo, kMute, kSelect, kEncTouch, kEncPush, numKeys = 120 };

    Mode mode() const
    {
        if (linearShown && linearShown() && ! recAudio() && ! engine.linear.isOn() && engine.linear.length() > 0.0) return modeLinear;
        return stepOn ? modeStep : modeLoops;
    }

    void disconnected()      // κανένα πλήκτρο δεν μένει πατημένο
    {
        held.fill (false); lastBits.fill (0); encLast = -1; dupBlock = -1;
    }

    // ένα report από τη συσκευή, μαζί με το id στο byte 0
    void report (const uint8_t* d, int len, juce::uint32 ms)
    {
        if (d == nullptr || len < 17 || d[0] != 0x01) return;   // 0x02 = λωρίδες αφής: δεν ελέγχουν τίποτα, η ένταση μένει στα πετάλια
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
                    const bool mod = n == kClear || n == kDuplicate || n == kMute || n == kEncPush || n == kTempo;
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
        if (m == modeLinear) stepOn = false;

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const bool act = active (b);
            pads[(size_t) (72 + c)] = ! act ? off : b == sel ? white : colour (hueOf (b), engine.blockOff[(size_t) b].load() != 0 ? 0 : 2);
            if (! act) continue;
            const float v = curveGain (engine.curveMode[(size_t) b].load(), engine.volPos[(size_t) b].load());
            const int lit = juce::jlimit (0, 11, juce::roundToInt (v * 11.0f));
            for (int j = 0; j < lit; ++j) strips[(size_t) (11 * c + j)] = colour (hueOf (b), 2);
        }
        key (ledSong) = on;
        key (ledPrev) = set == 0 ? full : on;
        key (ledNext) = set == 1 ? full : on;

        if (m == modeLinear) renderLinear (set);
        else if (m == modeStep) renderStep();
        else renderLoops (set);

        const bool ra = linearShown && linearShown();
        const bool rec = ra ? recAudio() : recLoop();
        key (ledRec) = rec ? (blink() ? full : on) : on;
        return k0 != keys || p0 != pads || s0 != strips;
    }

    int stepPage() const { return page; }
    bool stepCursor (LoopNoteRef& r) const { if (cursor < 0 || cursor >= (int) notes.size()) return false; r = notes[(size_t) cursor]; return true; }

private:
    Engine& engine;
    std::array<bool, numKeys> held;
    std::array<uint8_t, 15> lastBits {};
    int encLast = -1;
    juce::uint32 now = 0;

    enum Led { ledSong = 0, ledStep = 1, ledClear = 3, ledDup = 4, ledUp = 5, ledLeft = 6, ledRight = 7, ledDown = 8, ledPlay = 28, ledRec = 29, ledPrev = 30, ledNext = 31, ledTempo = 32, ledGrid = 33, ledMute = 35 };
    static constexpr uint8_t on = 36, full = 127;
    uint8_t& key (Led l) { return keys[(size_t) l]; }
    uint8_t& pad (int r, int c) { return pads[(size_t) (8 + r * 8 + c)]; }

    bool blink() const { return ((now / 250) & 1) == 0; }
    bool active (int b) const { return b >= 0 && b < numBlocks && engine.active[(size_t) b].load() != 0; }
    int curSet() const { return juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load()); }
    int hueOf (int b) const { return hue ? hue (b) : 1; }
    bool recAudio() const { return engine.recorder.getState() == RecorderEngine::State::Recording; }
    bool recLoop() const
    {
        for (int b = 0; b < numBlocks; ++b)
            if (active (b) && (engine.loopStateOut[(size_t) b].load() == loopRec || engine.loopStateOut[(size_t) b].load() == loopOver)) return true;
        return false;
    }
    void say (const char* t) { if (onMessage) onMessage (juce::String::fromUTF8 (t)); }
    void edited() { if (onEdited) onEdited(); }

    //==================== πλήκτρα ====================
    void key (int n, bool down)
    {
        const Mode m = mode();
        if (n == kGrid) { if (m == modeLoops || ! down) { if (onQuantize) onQuantize (down); } return; }
        if (n == kDuplicate) { dupBlock = -1; return; }
        if (! down) return;

        if (n >= kPad1 && n < kPad1 + 64) { padDown (m, (n - kPad1) / 8, (n - kPad1) % 8); return; }
        if (n >= kScene1 && n < kScene1 + 8) { topDown (m, n - kScene1); return; }
        if (n >= kGroupA && n < kGroupA + setSize)
        {
            const int b = curSet() * setSize + n - kGroupA;
            if (! active (b)) return;
            if (held[kMute] && m == modeLoops) { if (onBlockOff) onBlockOff (b); }
            else if (onSelect) { onSelect (b); page = 0; cursor = -1; seenChange = -1; }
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
            case kRec: if (linearShown && linearShown()) { if (onRecAudio) onRecAudio(); } else engine.pressRec (true); break;   // στο Linear Rec Audio, αλλιώς ό,τι το πετάλι Rec MIDI loop
            case kPrev: if (onSet) onSet (0); break;
            case kNext: if (onSet) onSet (1); break;
            case kUp:    if (m == modeStep) pitch (1); break;
            case kDown:  if (m == modeStep) pitch (-1); break;
            case kLeft:  if (m == modeStep) nudge (-1); break;
            case kRight: if (m == modeStep) nudge (1); break;
            case kTempo: if (m == modeLoops) engine.tapFromUi(); break;
            default: break;
        }
    }

    void topDown (Mode m, int c)
    {
        if (m == modeLinear) { seekPart (c); return; }
        if (m == modeStep) { if (c < numPages()) { page = c; } return; }
        if (c < setSize) engine.stopBlock (curSet() * setSize + c);
    }

    void padDown (Mode m, int r, int c)
    {
        if (m == modeLinear) { if (r < setSize) seekPart (c); return; }
        if (m == modeStep) { stepDown (r * 8 + c); return; }
        if (c == setSize)     { if (rowHasLoop (r)) { flash (r, 0); if (onRow) onRow (r); } return; }
        if (c == setSize + 1) { if (rowHasLoop (r)) { flash (r, 1); engine.stopRow (r); } return; }
        const int b = curSet() * setSize + c;
        if (! active (b)) return;
        if (held[kClear]) { if (engine.clearTile (b, r)) edited(); return; }
        if (held[kDuplicate])
        {
            if (dupBlock < 0) { if (engine.tileHasLoop (b, r)) { dupBlock = b; dupRow = r; } return; }
            if (engine.copyTile (dupBlock, dupRow, b, r)) edited(); else say ("This tile is not empty");
            return;
        }
        engine.pressTile (b, r);
        if (onSelect && b != engine.selectedBlock.load()) onSelect (b);
    }

    void turn (int d)
    {
        const Mode m = mode();
        if (m == modeLinear) { seekBars (d); return; }
        if (m == modeStep) { if (held[kEncPush]) pitch (d); else moveCursor (d); return; }
        if (held[kTempo]) engine.setTempo (std::round (engine.tempo.load()) + d);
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
            if (p != 0) { pads[(size_t) c] = p == 2 && ! blink() ? off : whiteMid; }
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
        key (ledMute) = held[kMute] ? full : on;
        key (ledStep) = hasLoop (engine.selectedBlock.load()) ? on : 0;
    }

    // 0 δεν παίζει · 1 παίζει · 2 σταματά στο μέτρο
    int playing (int b) const
    {
        const auto ub = (size_t) b;
        const int st = engine.loopStateOut[ub].load();
        if ((st != loopPlay && st != loopOver) || engine.loopLayersOut[ub].load() <= 0 || engine.loopsStopped.load() != 0 || engine.loopStoppedOut[ub].load() != 0) return 0;
        return engine.loopStopPendOut[ub].load() != 0 ? 2 : 1;
    }

    uint8_t tile (int b, int r) const
    {
        const auto ub = (size_t) b;
        const bool live = engine.liveRow[ub].load() == r, pend = engine.rowPend[ub].load() == r;
        const int st = engine.loopStateOut[ub].load();
        if (live && st == loopRec) return blink() ? red : off;
        if ((pend && engine.rowPendRec[ub].load() != 0) || (live && engine.startFromOut[ub].load() >= 0.0)) return blink() ? red : redDim;   // θα γράψει από το μέτρο
        if (engine.padBlock.load() == b && engine.padRow.load() == r) return redDim;                                                       // εδώ θα γράψει το πετάλι
        if (! engine.tileHasLoop (b, r)) return off;
        const uint8_t col = colour (hueOf (b), 1);
        if (dupBlock == b && dupRow == r) return blink() ? white : col;
        if (live && st == loopOver) return blink() ? red : white;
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

    // σταυρός ◄►: η νότα πάει ένα 1/16 νωρίτερα ή αργότερα (γύρω γύρω στη λούπα), και η σελίδα την ακολουθεί
    void nudge (int d)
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
        if (stepCursor (c)) { put (stepOf (c), white); for (auto l : { ledUp, ledDown, ledLeft, ledRight }) key (l) = on; }
    }

    //==================== Linear ====================
    int linRev = -1, linSet = -1, partBars = 2, parts = 0;
    double linOff = 0.0;
    std::array<std::array<bool, 8>, setSize> filled {};

    double partStart (int c) const { return juce::jmax (0.0, c * partBars * (double) beatsPerBar + (linOff > 0.0 && c > 0 ? linOff - beatsPerBar : 0.0)); }
    void scan (int set)
    {
        const auto& t = engine.linear;
        if (t.revision() == linRev && set == linSet) return;
        linRev = t.revision(); linSet = set; linOff = t.barOffset();
        const double len = t.length(), org = t.originBeat();
        const int bars = juce::jmax (1, (int) std::ceil ((len - (linOff > 0.0 ? linOff - beatsPerBar : 0.0) - 0.05) / beatsPerBar));
        partBars = (bars + 7) / 8;
        parts = 0; while (parts < 8 && (parts == 0 || partStart (parts) < len - 0.05)) ++parts;
        for (int c = 0; c < setSize; ++c)
        {
            auto& f = filled[(size_t) c]; f.fill (false);
            const auto& l = t.lane (set * setSize + c);
            auto mark = [&] (double a, double e) { for (int p = 0; p < parts; ++p) if (a < (p + 1 < parts ? partStart (p + 1) : len) - 0.02 && e > partStart (p) + 0.02) f[(size_t) p] = true; };
            for (const auto& n : l.notes) mark (n.t - org, n.open ? len : n.e - org);
            for (const auto& s : l.segs) mark (s.s - org, s.open ? len : s.e - org);
        }
    }
    void renderLinear (int set)
    {
        scan (set);
        const double pos = seekPos();
        int cur = 0; for (int p = 1; p < parts; ++p) if (pos >= partStart (p) - 1.0e-3) cur = p;
        for (int p = 0; p < parts; ++p)
        {
            pads[(size_t) p] = p == cur ? white : whiteDim;
            for (int c = 0; c < setSize; ++c)
                if (filled[(size_t) c][(size_t) p]) pad (c, p) = p == cur ? white : colour (hueOf (set * setSize + c), 1);
        }
        key (ledPlay) = engine.piecePlaying.load() != 0 ? full : on;
    }
    double seekPos() const { const double s = engine.pieceSeek.load(); return s >= 0.0 ? s : engine.piecePos.load(); }
    void seekPart (int c) { scan (curSet()); if (c < parts) engine.pieceSeek = partStart (c); }
    void seekBars (int d)
    {
        scan (curSet());
        const double len = engine.linear.length(), bar = (double) beatsPerBar;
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
