#pragma once
// Οι σελίδες του Serum 2 στις δύο οθόνες του S88 (κουμπί PLUG-IN): OSC (A, B, C, SUB + NOISE), FILTER, ENV, LFO | FX, MACRO.
//   κουμπί σελίδας ξανά = το επόμενο (FILTER 1, 2, ποιος ήχος πάει πού · ENV 1-4 · LFO 1-10 · τα δύο επόμενα effects), κρατημένο = ανοίγει / κλείνει
//   FX: το + βάζει effect (πρώτο knob = λίστα, πάτημα encoder = μπαίνει) · MACRO, LFO: άγγιγμα ενός + και πάτημα encoder, μετά κουνάς αυτό που θέλεις να συνδεθεί
// Στο OSC:
//   κουμπί OSC: επόμενο (A, B, C, SUB + NOISE), κρατημένο = ο oscillator ανοίγει / κλείνει
//   5ο knob: βελάκι, ένα άγγιγμα αλλάζει τις τρεις παραμέτρους δίπλα του
//   encoder: γύρισμα = wave, κλίση αριστερά / δεξιά = φάκελος, πάτημα = τύπος του oscillator
// Οι παράμετροι βρίσκονται με το VST3 id τους (A = 1000000, B = 1001000, C = 1002000, NOISE = 1003000, SUB = 1004000)· όσες αλλάζουν με τον τύπο, με το όνομά τους.
#include "SerumState.h"
#include "SerumWaves.h"
#include <algorithm>
#include <functional>

namespace flow
{
struct S88Serum
{
    using Param = juce::AudioProcessorParameter;
    enum Type { wavetable, multisample, sample, granular, spectral };
    struct Knob { juce::String label; Param* prm = nullptr; bool arrow = false; int act = 0, n = 0; juce::String txt {}; };

    std::function<void (const juce::String&)> log = [] (const juce::String&) {};
    std::function<void()> changed = [] {};            // ο ήχος άλλαξε με νέα κατάσταση
    SerumWaves tables { "Tables" }, noises { "Noises" };

    static bool isSerum (const juce::String& name) { return name.removeCharacters (" ").equalsIgnoreCase ("Serum2"); }
    bool usable() const { return ids.count (1000000) != 0; }   // αλλιώς μένουν οι κοινές σελίδες παραμέτρων

    void attach (juce::AudioProcessor* p)
    {
        if (p == proc) return;
        proc = p; ids.clear(); state = {}; lastRead = 0; item = 0; sets = {}; listMode = none; pendingAt = 0; pressAt = 0; touchAt = 0; named.clear(); told.clear();
        edits.clear(); page = 0; subs = {}; fset = lset = 0; pick = -1; armed = 0; touched = -1; acc = {}; filters.clear(); ++rev;
        if (p == nullptr) return;
        for (auto* q : p->getParameters())
            if (auto* h = dynamic_cast<juce::HostedAudioProcessorParameter*> (q))
                if (const int id = h->getParameterID().getIntValue(); id > 0 || h->getParameterID() == "0") ids[id] = q;
        if (! scanned) { scanned = true; rescan (SerumWaves::defaultRoot()); }
        log ("serum: " + juce::String ((int) ids.size()) + " parameters by id" + (ids.count (1000000) == 0 ? ", OSC A NOT found" : ""));
        readFilterTypes();
        refresh();
    }
    void rescan (const juce::File& presets)
    {
        tables.scan (presets); noises.scan (presets);
        log ("serum: folder '" + presets.getFullPathName() + "', " + juce::String ((int) tables.list.size()) + " wavetables, " + juce::String ((int) noises.list.size()) + " noises");
    }
    // ---- χειριστήρια ----
    void button (int i, bool down)
    {
        if (i < 0 || i > pMacro) return;
        const auto now = juce::Time::getMillisecondCounter();
        if (down) { pressAt = now; pressed = i; return; }
        if (pressAt == 0 || pressed != i) return;
        const bool held = now - pressAt >= 400;
        pressAt = 0;
        if (i != page)                                // πρώτα ανοίγει η σελίδα, εκεί που την άφησες
        {
            flush();
            page = i; listMode = none; pick = -1; lastKnob = -1; acc = {};
            refresh();
            return;
        }
        if (held)
        {
            if (page == pFilter && sub() < 2) { if (auto* e = at (filterId (sub()))) e->setValueNotifyingHost (e->getValue() >= 0.5f ? 0.0f : 1.0f); }
            if (page == 0 && item < 3) if (auto* e = at (base (item))) e->setValueNotifyingHost (e->getValue() >= 0.5f ? 0.0f : 1.0f);
            return;
        }
        flush();
        if (page != 0) { refresh(); stepView (1); return; }
        item = (item + 1) % 4; listMode = none;
        refresh();
    }
    void touch (int k, bool down)
    {
        touched = down ? k : touched == k ? -1 : touched;
        if (k != 4 || ! knob (4).arrow) return;
        const auto now = juce::Time::getMillisecondCounter();
        if (down) { touchAt = now; return; }
        if (touchAt != 0 && now - touchAt < 300)
        {
            if (page == pFilter) fset ^= 1; else if (page == pLfo) lset = (lset + 1) % 3; else sets[(size_t) item] ^= 1;
        }
        touchAt = 0;
    }
    void turned (int k)                               // μετά από κάθε αλλαγή τιμής
    {
        if (k == 4) touchAt = 0;
        lastKnob = k; lastKnobAt = juce::Time::getMillisecondCounter();
        if (page == 0 && item == 3 && (k == 3 || k == 7))          // SUB / NOISE: η ένταση ανοίγει, το 0 κλείνει
        {
            auto* l = at (base (k == 3 ? 4 : 3) + 1); auto* e = at (base (k == 3 ? 4 : 3));
            if (l == nullptr || e == nullptr) return;
            const bool on = l->getValue() > 0.0005f;
            if (on != (e->getValue() >= 0.5f)) e->setValueNotifyingHost (on ? 1.0f : 0.0f);
        }
    }
    void encoder (int d)
    {
        if (page != 0) { stepView (d > 0 ? 1 : -1); return; }
        if (listMode == types) { typeSel = juce::jlimit (0, 4, typeSel + (d > 0 ? 1 : -1)); arm(); return; }
        browse ([d] (const SerumWaves& w, int i) { return w.step (i, d > 0 ? 1 : -1); });
    }
    void folder (int d)
    {
        if (page != 0) { stepView (d); return; }
        if (listMode == types) return;
        browse ([d] (const SerumWaves& w, int i) { return w.stepFolder (i, d); });
    }
    void encoderPush()
    {
        if (page != 0) { pagePush(); return; }
        if (item > 2) return;
        flush();
        if (listMode == types) { listMode = none; return; }
        refresh();
        listMode = types; typeSel = juce::jmax (0, type()); listAt = juce::Time::getMillisecondCounter();
    }
    void tick()                                       // 30 φορές το δευτερόλεπτο, όσο φαίνονται οι σελίδες
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (pendingAt != 0 && now - pendingAt >= 250) flush();
        watchLink();
        if (listMode != none && pendingAt == 0 && now - listAt >= (listMode == types ? 4000u : 1500u)) listMode = none;
        const auto n = page == 0 && item < 3 ? nameOf (at (base (item) + 39)) : juce::String();
        if (proc != nullptr && pendingAt == 0 && listMode == none && (n != typeName || now - lastRead > (readMs > 15.0 ? 15000u : 3000u))) { typeName = n; refresh(); }
    }
    // ---- τα 8 knobs ----
    bool hasArrow() const { const int t = type(); return item < 3 && (t == wavetable || t == granular); }
    Knob knob (int k) const
    {
        if (proc == nullptr || k < 0 || k > 7) return {};
        if (page != 0) return pageKnob (k);
        if (item == 3)
        {
            const int s = base (4), n = base (3);
            switch (k)
            {
                case 0: return { "SHAPE", named1 (s, { "shape", "wave" }, 33) };
                case 1: return { "OCT", at (s + 3) };
                case 2: return { "PAN", at (s + 2) };
                case 3: return { "LEVEL", at (s + 1) };
                case 4: return { "FILTER", named1 (n, { "color", "colour", "filter", "tone" }) };
                case 5: return { "STEREO", named1 (n, { "stereo", "width" }) };
                case 6: return { "PAN", at (n + 2) };
                default: return { "LEVEL", at (n + 1) };
            }
        }
        const int b = base (item), t = type(), set = sets[(size_t) item];
        if (k == 2) return { "OCT", at (b + 3) };
        if (k == 3) return { "SEM", at (b + 4) };
        const Knob uni { "UNISON", at (b + 24) }, det { "DETUNE", at (b + 26) }, blend { "BLEND", at (b + 27) }, level { "LEVEL", at (b + 1) }, pan { "PAN", at (b + 2) };
        const Knob scan { "SCAN", at (b + 13) }, w1 { "WARP", warp (b, 0) };
        Knob arr; arr.arrow = true;
        if (k == 4 && hasArrow()) return arr;
        switch (t)
        {
            case granular:
                if (k == 0) return scan;
                if (k == 1) return { "DENS", named1 (b, { "density" }, 39) };
                if (set == 0) return k == 5 ? Knob { "LENGTH", named1 (b, { "grain length", "length" }) } : k == 6 ? Knob { "OFFSET", named1 (b, { "rand offset", "offset", "rand start" }) } : level;
                return k == 5 ? Knob { "PITCH", named1 (b, { "rand pitch", "pitch rand" }) } : k == 6 ? Knob { "SPREAD", named1 (b, { "rand pan", "pan rand", "spread" }) } : Knob { "DIR", named1 (b, { "rand dir", "dir rand", "grain reverse", "direction" }) };
            case spectral:
                return k == 0 ? scan : k == 1 ? w1 : k == 4 ? Knob { "CUT", named1 (b, { "shift", "cut" }) } : k == 5 ? Knob { "MIX", named1 (b, { "mix", "wet" }) } : k == 6 ? uni : level;
            case sample: case multisample:
                return k == 0 ? (t == sample ? scan : Knob { "TIMBRE", at (b + 39) }) : k == 1 ? w1 : k == 4 ? uni : k == 5 ? det : k == 6 ? blend : level;
            default: break;
        }
        if (k == 0) return { "WT POS", at (b + 39) };
        if (k == 1) return w1;
        if (set == 0) return k == 5 ? uni : k == 6 ? det : level;
        return k == 5 ? blend : k == 6 ? Knob { "WARP 2", warp (b, 1) } : pan;
    }
    juce::String value (const Knob& k) const
    {
        if (k.txt.isNotEmpty() || k.act != 0) { if (k.act != macroKnob || k.txt.isNotEmpty()) return k.txt; }
        if (k.prm == nullptr) return k.label.isEmpty() ? "" : "-";
        auto s = k.prm->getText (k.prm->getValue(), 32).upToFirstOccurrenceOf ("[", false, false).trim();
        if (page == 0 && (k.label == "OCT" || k.label == "SEM" || k.label == "PAN") && s.containsOnly ("0123456789") && s.getIntValue() > 0) s = "+" + s;
        return s;
    }
    juce::String sig() const
    {
        if (page != 0) return "SER" + pageSig();
        juce::String s = "SER" + juce::String (item) + "/" + juce::String (type()) + "/" + juce::String (sets[(size_t) juce::jmin (2, item)]) + "/" + juce::String (listMode) + "," + juce::String (sel) + "," + juce::String (typeSel) + "," + shownWave();
        for (int k = 0; k < 8; ++k) if (auto* p = knob (k).prm) s << "," << juce::roundToInt (p->getValue() * 2000.0f);
        for (int i = 0; i < 5; ++i) s << (on (i) ? "1" : "0");
        return s;
    }
    bool on (int i) const { auto* e = at (base (i)); return e != nullptr && e->getValue() >= 0.5f; }   // 0-2 = A B C, 3 = NOISE, 4 = SUB
    int type() const
    {
        if (item > 2) return wavetable;
        const int t = const_cast<SerumState&> (state).type (item);
        return t >= 0 ? t : wavetable;
    }
    int getItem() const { return item; }

    // ---- ζωγραφική ----
    void draw (juce::Graphics& g, int screen, const juce::Font& font) const
    {
        g.setColour (dark() ? cDark : cDisplay); g.fillRect (0, 0, 480, 272);
        g.setColour (cBox); g.fillRect (0, 0, 480, 38);
        static const char* tabs[] = { "OSC", "FILTER", "ENV", "LFO", "FX", "MACRO" };
        for (int i = 0; i < 4; ++i)
        {
            const int n = screen * 4 + i;
            const float x = (float) i * 120.0f + 4.0f;
            if (n > pMacro) continue;
            g.setColour (n == page ? cPanel : cIdle); g.fillRoundedRectangle (x, 5.0f, 112.0f, 28.0f, 6.0f);
            if (n == page) { g.setColour (cLed); g.fillRoundedRectangle (x + 10.0f, 13.0f, 12.0f, 12.0f, 3.0f); }
            text (g, font, x + 56.0f, 25.0f, 17.0f, tabs[n], n == page ? cInk : cPanel, 0);
        }
        if (page != 0) drawPage (g, screen, font);
        else if (screen == 0) { if (item == 3) drawSub (g); else drawLeft (g, font); drawItems (g, font); }
        else if (listMode != none) drawList (g, font);
        else if (item == 3) { drawNoise (g); text (g, font, 14.0f, 61.0f, 15.0f, "NOISE", cPanel, -1); }
        else drawRight (g);

        g.setColour (dark() ? cMovePanel : cPanel); g.fillRect (0, 232, 480, 40);
        for (int i = 0; i < 4; ++i)
        {
            const int n = screen * 4 + i;
            const auto k = knob (n);
            const float x = (float) i * 120.0f + 4.0f;
            g.setColour (k.arrow ? cIdle : dark() ? cMoveBox : cBox); g.fillRoundedRectangle (x, 237.0f, 112.0f, 30.0f, 5.0f);
            if (k.arrow)
            {
                const int dots = page == pLfo ? 3 : 2, now = page == pFilter ? fset : page == pLfo ? lset : sets[(size_t) item];
                juce::Path p;
                for (float a : { 26.0f, 38.0f }) { p.startNewSubPath (x + a, 245.0f); p.lineTo (x + a + 8.0f, 252.0f); p.lineTo (x + a, 259.0f); }
                g.setColour (cYellow); g.strokePath (p, round (3.5f));
                for (int s = 0; s < dots; ++s) { g.setColour (s == now ? cYellow : cPanel.withMultipliedAlpha (dark() ? 0.7f : 1.0f)); g.fillEllipse (x + (dots == 3 ? 59.5f : 67.0f) + (float) s * (dots == 3 ? 14.0f : 16.0f), dots == 3 ? 247.5f : 247.0f, dots == 3 ? 9.0f : 10.0f, dots == 3 ? 9.0f : 10.0f); }
                continue;
            }
            const bool lives = k.prm != nullptr || (k.txt.isNotEmpty() && k.txt != "-");
            if (k.act == dest && k.label == "+") { plus (g, x + 56.0f, 252.0f, 7.0f, armed != 0 ? cYellow : cPanel); continue; }
            const auto v = value (k);
            const float lw0 = width (sized (font, 15.0f), k.label), lpx = lw0 > 62.0f ? 15.0f * 62.0f / lw0 : 15.0f, lw = juce::jmin (lw0, 62.0f);
            text (g, font, x + 6.0f, 258.0f, lpx, k.label, lives ? juce::Colour (dark() ? 0xffc3cbd6 : 0xffc9d6df) : cPanel, -1);
            const float room = 112.0f - 6.0f - 7.0f - 6.0f - lw, w = width (sized (font, 22.0f), v);
            text (g, font, x + 105.0f, 259.0f, w > room ? juce::jmax (11.0f, 22.0f * room / w) : 22.0f, v, ! lives ? cPanel : page != 0 && hot (n) ? cYellow : accent (screen), 1);
        }
    }
    static constexpr int none = 0, waves = 1, types = 2;
    int mode() const { return listMode; }
    SerumState& getState() { return state; }
    juce::String shownWave() const
    {
        if (listMode == waves && sel >= 0 && sel < (int) library().list.size()) return library().list[(size_t) sel].path;
        return const_cast<SerumState&> (state).wave (item);
    }
    void flush()                                      // γράφει ό,τι διάλεξες στο Serum
    {
        if (pendingAt == 0) return;
        pendingAt = 0;
        if (proc == nullptr) return;
        if (! edits.empty()) { flushEdits(); return; }
        const double t0 = ms();
        juce::MemoryBlock now, next;
        proc->getStateInformation (now);
        const double t1 = ms();
        SerumState s;
        juce::String what;
        if (! s.read (now)) { log ("serum: cannot read the state (" + s.error + ")"); return; }
        if (! s.lossless()) { log ("serum: the state does not round-trip, nothing written"); return; }
        bool ok = false;
        if (listMode == types) { what = "type " + SerumState::typeKeys()[typeSel]; if (s.type (item) == typeSel) return; ok = s.setType (item, typeSel); }
        else
        {
            auto& lib = library();
            if (sel < 0 || sel >= (int) lib.list.size()) return;
            const auto& e = lib.list[(size_t) sel];
            const auto& sh = lib.shape (e.path);
            what = "wave '" + e.path + "'";
            if (s.wave (item) == e.path) return;
            ok = sh.ok && s.setWave (item, e.path, sh.samples, sh.channels, sh.rate);
        }
        if (! ok || ! s.write (next)) { log ("serum: " + what + " NOT written, unknown structure"); return; }
        const double t2 = ms();
        proc->setStateInformation (next.getData(), (int) next.getSize());
        const double t3 = ms();
        refresh();
        const bool kept = listMode == types ? state.type (item) == typeSel : state.wave (item) == s.wave (item);
        log ("serum: osc " + juce::String (item) + " " + what + (kept ? " OK" : " REJECTED by Serum") + ", state " + juce::String ((int) now.getSize()) + " bytes, read " + juce::String (t1 - t0, 1) + " ms, set " + juce::String (t3 - t2, 1) + " ms");
        changed();
    }

private:
    const juce::Colour cPanel { 0xff8293a1 }, cInk { 0xff22272b }, cDisplay { 0xff1f2a2d }, cBox { 0xff1c262b }, cIdle { 0xff2e4044 }, cValue { 0xffa1d68e },
                       cLed { 0xff61d727 }, cYellow { 0xfffffd38 }, cGreen { 0xff5fae7c }, cWave { 0xff6fbf4b }, cNoise { 0xffa9dccb },
                       cBlue { 0xff1fb7fc }, cText { 0xffe6eef2 }, cDark { 0xff22252b }, cMove { 0xff3dc4fd }, cMovePanel { 0xff272c32 }, cMoveBox { 0xff191d21 }, cSoft { 0xff8b94a0 }, cFillA { 0xff1b5563 }, cFillB { 0xff1f3350 };
    static juce::PathStrokeType round (float w) { return { w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded }; }
    static juce::Font sized (const juce::Font& f, float px) { return f.withPointHeight (px); }
    static float width (const juce::Font& f, const juce::String& s) { juce::GlyphArrangement a; a.addLineOfText (f, s, 0.0f, 0.0f); return a.getBoundingBox (0, -1, true).getWidth(); }
    static void text (juce::Graphics& g, const juce::Font& f, float x, float y, float px, const juce::String& s, juce::Colour c, int align)   // y = γραμμή βάσης
    {
        if (s.isEmpty()) return;
        g.setColour (c); g.setFont (sized (f, px));
        g.drawSingleLineText (s, juce::roundToInt (x), juce::roundToInt (y), align < 0 ? juce::Justification::left : align > 0 ? juce::Justification::right : juce::Justification::horizontallyCentred);
    }
    static double ms() { return juce::Time::getMillisecondCounterHiRes(); }
    static int base (int i) { return 1000000 + i * 1000; }
    Param* at (int id) const { const auto it = ids.find (id); return it != ids.end() ? it->second : nullptr; }
    static juce::String nameOf (Param* p) { return p != nullptr ? p->getName (64) : juce::String(); }
    static juce::String field (Param* p) { return nameOf (p).fromFirstOccurrenceOf (" ", false, false).toLowerCase(); }   // "A WT Pos" -> "wt pos"
    static bool generic (const juce::String& f) { return f.startsWith ("param") && f.substring (5).containsOnly ("0123456789"); }
    Param* named1 (int b, std::initializer_list<const char*> names, int fallback = -1) const   // μόνο στα πεδία που αλλάζουν με τον τύπο (33-54)
    {
        for (auto* n : names)
            for (int i = 33; i < 55; ++i)
                if (auto* p = at (b + i); p != nullptr && field (p).contains (n)) return p;
        return fallback >= 0 ? at (b + fallback) : nullptr;
    }
    Param* warp (int b, int nth) const
    {
        for (int i = 33; i < 55; ++i)
            if (auto* p = at (b + i))
            {
                const auto f = field (p);
                if (f.contains ("warp") && ! f.contains ("mode") && ! f.contains ("type") && ! f.contains ("menu") && ! f.contains ("var") && nth-- == 0) return p;
            }
        return nullptr;
    }
    SerumWaves& library() { return item == 3 ? noises : tables; }
    const SerumWaves& library() const { return item == 3 ? noises : tables; }
    void arm() { pendingAt = listAt = juce::Time::getMillisecondCounter(); if (pendingAt == 0) pendingAt = 1; }
    template <typename F> void browse (F next)
    {
        auto& lib = library();
        if (lib.list.empty() || (item < 3 && type() != wavetable)) return;   // τα samples των άλλων τύπων: όταν δούμε πώς τα γράφει το Serum
        if (listMode != waves) { sel = lib.indexOf (state.wave (item)); listMode = waves; }
        sel = next (lib, sel);
        arm();
    }
    void refresh()
    {
        if (proc == nullptr) return;
        const double t0 = ms();
        juce::MemoryBlock b;
        proc->getStateInformation (b);
        const bool before = state.ok;
        state.read (b);
        if (const auto st = state.ok ? state.stamp() : 0; st != stamp) { stamp = st; ++rev; }
        readMs = ms() - t0;
        lastRead = juce::Time::getMillisecondCounter();
        if (! state.ok && (before || ! complained)) { complained = true; log ("serum: cannot read the state (" + state.error + "), " + juce::String ((int) b.getSize()) + " bytes"); }
        describe (b.getSize());
        describePages();
    }
    void describe (size_t bytes)                      // μία φορά ανά oscillator και τύπο: τα αληθινά ονόματα και τα πεδία, για το Flow-log
    {
        if (! state.ok) return;
        for (int i : { item == 3 ? 3 : item, item == 3 ? 4 : item })
        {
            const int t = i < 3 ? state.type (i) : 0;
            const auto key = juce::String (i) + "/" + juce::String (t);
            if (named.contains (key)) continue;
            named.add (key);
            juce::String s = "serum: osc " + juce::String (i) + " type " + juce::String (t) + ", wave '" + (i < 4 ? state.wave (i) : juce::String()) + "', state " + juce::String ((juce::int64) bytes) + " bytes in " + juce::String (readMs, 1) + " ms, names:";
            for (int f = 33; f < 55; ++f) if (auto* p = at (base (i) + f); p != nullptr && ! generic (field (p))) s << " " << f << "=" << nameOf (p) << ";";
            if (auto* o = state.osc (i))
            {
                s << " fields:";
                for (size_t n = 0; n < o->keys.size(); ++n)
                {
                    s << " " << juce::String (o->keys[n]);
                    if (o->items[n].kind == Cbor::map) { s << "("; for (size_t q = 0; q < o->items[n].keys.size(); ++q) s << (q ? "," : "") << juce::String (o->items[n].keys[q]); s << ")"; }
                }
            }
            log (s);
        }
    }

public:
    // ================= FILTER, ENV, LFO, FX, MACRO =================
    // ---- ό,τι δεν είναι παράμετρος: αλλάζει αμέσως στην οθόνη, στο Serum 250 ms αφού σταματήσεις ----
    struct Edit { juce::String key, what; std::function<bool (SerumState&)> apply; std::function<juce::String (SerumState&)> look; };
    void edit (Edit e)
    {
        if (! state.ok || ! e.apply (state)) { log ("serum: " + e.what + " NOT possible in this state"); return; }
        ++rev;
        for (auto& o : edits) if (o.key == e.key) { o = std::move (e); arm(); return; }
        edits.push_back (std::move (e));
        arm();
    }
    void flushEdits()
    {
        auto list = std::move (edits); edits.clear();
        const double t0 = ms();
        juce::MemoryBlock now, next;
        proc->getStateInformation (now);
        const double t1 = ms();
        SerumState s;
        if (! s.read (now)) { log ("serum: cannot read the state (" + s.error + ")"); return; }
        if (! s.lossless()) { log ("serum: the state does not round-trip, nothing written"); refresh(); return; }
        juce::String what;
        for (auto& e : list) what << (what.isEmpty() ? "" : ", ") << e.what << (e.apply (s) ? "" : " (NOT possible)");
        if (! s.write (next)) { log ("serum: " + what + " NOT written"); refresh(); return; }
        const double t2 = ms();
        proc->setStateInformation (next.getData(), (int) next.getSize());
        const double t3 = ms();
        refresh();
        bool kept = true;
        for (auto& e : list) kept = kept && e.look (s) == e.look (state);
        log ("serum: " + what + (kept ? " OK" : " REJECTED by Serum") + ", state " + juce::String ((int) now.getSize()) + " bytes, read " + juce::String (t1 - t0, 1) + " ms, set " + juce::String (t3 - t2, 1) + " ms");
        changed();
    }
    void putText (const juce::String& module, const juce::String& key, const juce::String& v)   // κενό = η προεπιλογή του Serum
    {
        edit ({ module + "/" + key, module + " " + key + " = " + (v.isEmpty() ? juce::String ("default") : v),
                [=] (SerumState& s) { const auto c = Cbor::str (v); return s.put (module, key, v.isEmpty() ? nullptr : &c); },
                [=] (SerumState& s) { return s.str (module, key); } });
    }

    static constexpr int pFilter = 1, pEnv = 2, pLfo = 3, pFx = 4, pMacro = 5;
    int getPage() const { return page; }
    int arming() const { return armed; }              // ποια πηγή περιμένει να συνδεθεί, 0 = καμία
    int sub() const { return subs[(size_t) page]; }
    int views() const { static const int n[] = { 4, 3, 4, 10, 1, 1 }; return page == pFx ? state.fxCount() / 2 + 1 : n[page]; }
    void stepView (int d)
    {
        if (page == 0 || views() < 2) return;
        subs[(size_t) page] = (juce::jmin (sub(), views() - 1) + d + views()) % views();
        pick = -1;
    }
    static int filterId (int i) { return 2000000 + 1000 * i; }
    static int envId (int i) { return 3000000 + 1000 * i; }
    static int lfoId (int i) { return 4000000 + 1000 * i; }
    float pv (int id, float otherwise = 0.0f) const { auto* p = at (id); return p != nullptr ? p->getValue() : otherwise; }
    juce::String pt (int id) const { auto* p = at (id); return p != nullptr ? p->getText (p->getValue(), 32).upToFirstOccurrenceOf ("[", false, false).trim() : juce::String(); }

    // ---- FILTER: ομάδες και τύποι, με τα ονόματα που δίνει το Serum ----
    static int filterGroup (const juce::String& n)   // 0 Normal, 1 Multi, 2 Flanges, 3 Misc, 4 New (Serum 2 User Guide, σελ. 135-139)
    {
        const auto w = n.upToFirstOccurrenceOf (" ", false, false);
        if (w == "Cmb" || w == "Flg" || w == "Phs") return 2;
        for (auto* x : { "Wsp", "DJ", "Diffus", "MG Ladder", "Acid", "EMS", "MG Dirty", "PZ", "Exp" }) if (n.startsWithIgnoreCase (x)) return 4;
        if (n == "Comb 2") return 4;
        if (n.contains ("EQ")) return 3;
        if (n.startsWith ("MG Low") || w == "Low" || w == "High" || w == "Band" || w == "Peak" || w == "Notch") return 0;
        if (w.length() >= 2 && w.length() <= 3 && w.containsOnly ("LHBPN")) return 1;
        return 3;
    }
    static juce::String varName (const juce::String& n)
    {
        const int g = filterGroup (n);
        const auto w = n.upToFirstOccurrenceOf (" ", false, false);
        if (g == 0) return "FAT";
        if (g == 1) return w.length() == 3 ? "MORPH" : "FREQ";
        if (g == 2) return n.contains ("HL") ? "HL WID" : n.contains ("H") && ! n.contains ("L") ? "HP FRQ" : n.contains ("L") ? "LP FRQ" : "VAR";
        if (n.contains ("EQ")) return "DB +/-";
        if (n.containsIgnoreCase ("Modx2") || n.containsIgnoreCase ("Mod x2")) return "SPREAD";
        if (n.startsWith ("French")) return "BOEUF";
        if (n.startsWith ("Combs") || n.startsWith ("Allpass") || n.startsWith ("Reverb")) return "DAMP";
        if (n.startsWith ("Formant")) return "FORMNT";
        if (n.startsWith ("Bandreject")) return "WIDTH";
        if (n.startsWith ("Dist")) return "COMBFRQ";
        if (n.startsWith ("Scream")) return "SCREAM";
        if (n.startsWith ("Wsp")) return "MORPH";
        if (n.startsWith ("Diffus")) return "STAGES";
        if (n.startsWith ("MG Dirty")) return "PAIN";
        if (n.contains ("Ladder") || n.startsWith ("PZ")) return "SMOOTH";
        if (n == "Comb 2") return "FRQ2";
        if (n.startsWith ("Exp MM")) return "MIX";
        return "VAR";
    }
    void readFilterTypes()
    {
        filters.clear();
        auto* p = at (filterId (0) + 2);
        if (p == nullptr) return;
        const int steps = p->getNumSteps(), n = steps > 1 && steps < 1000 ? steps : 107;
        for (int i = 0; i < n; ++i) filters.add (p->getText ((float) i / (float) (n - 1), 32).trim());
        log ("serum: filter types " + juce::String (n) + " (" + juce::String (steps) + " steps): " + filters.joinIntoString (", "));
    }
    int filterType (int f) const { return filters.size() > 1 ? juce::jlimit (0, filters.size() - 1, juce::roundToInt (pv (filterId (f) + 2) * (float) (filters.size() - 1))) : 0; }
    juce::String filterName (int f) const { return filters.size() > 1 ? filters[filterType (f)] : pt (filterId (f) + 2); }
    std::vector<int> typesOf (int group) const { std::vector<int> v; for (int i = 0; i < filters.size(); ++i) if (filterGroup (filters[i]) == group) v.push_back (i); return v; }
    void setFilterType (int f, int t) { if (auto* p = at (filterId (f) + 2); p != nullptr && filters.size() > 1) p->setValueNotifyingHost ((float) t / (float) (filters.size() - 1)); }
    // πηγές με τη σειρά του Serum: S A B C N (θέση στο RoutingSlot και στις παραμέτρους: A B C Noise Sub)
    static int routeOf (int i) { static const int r[] = { 4, 0, 1, 2, 3 }; return r[i]; }
    int routed (int i) const                          // 0 = όχι σε φίλτρο, 1 = FILTER 1, 2 = και στα δύο, 3 = FILTER 2
    {
        const int r = routeOf (i);
        const auto d = state.str ("RoutingSlot" + juce::String (r), "kParamRoutingDest");
        if (d.isEmpty() ? r != 0 : d != "kRoutingDestFilter") return 0;
        const float b = pv (9000000 + 1000 * r);
        return b < 0.02f ? 1 : b > 0.98f ? 3 : 2;
    }
    void route (int i, int want)
    {
        const int r = routeOf (i), was = routed (i);
        if (want == was) return;
        if ((want == 0) != (was == 0)) putText ("RoutingSlot" + juce::String (r), "kParamRoutingDest", want == 0 ? "kRoutingDestMaster" : "kRoutingDestFilter");
        if (want > 0) if (auto* p = at (9000000 + 1000 * r)) p->setValueNotifyingHost ((float) (want - 1) * 0.5f);
    }

    // ---- ποιος κουνάει τι ----
    const std::vector<SerumState::Mod>& mods() const { if (modsRev != rev) { modsRev = rev; modList = state.mods(); } return modList; }
    std::vector<SerumState::Mod> modsFrom (int source) const { std::vector<SerumState::Mod> v; for (auto& m : mods()) if (m.source == source) v.push_back (m); return v; }
    static juce::String modName (const SerumState::Mod& m)
    {
        static const char* osc[] = { "A", "B", "C", "N", "S" };
        const auto o = m.module >= 0 && m.module < 5 ? juce::String (osc[m.module]) + " " : juce::String();
        auto p = m.name.startsWith ("kParam") ? m.name.substring (6) : m.name;
        static const std::pair<const char*, const char*> shorter[] = { { "TablePos", "WT POS" }, { "Volume", "LEVEL" }, { "Freq", "CUTOFF" }, { "Reso", "RES" }, { "Wet", "MIX" }, { "Attack", "ATK" }, { "Decay", "DEC" }, { "Sustain", "SUS" }, { "Release", "REL" }, { "Octave", "OCT" }, { "Value", "" }, { "Stereo", "PAN" } };
        for (auto& s : shorter) if (p == s.first) { p = s.second; break; }
        p = p.toUpperCase();
        if (m.type == "VoiceFilter") return p + (m.module > 0 ? " " + juce::String (m.module + 1) : juce::String());
        if (m.type == "Env" || m.type == "LFO" || m.type == "Macro") return ((m.type == "Macro" ? juce::String ("M") : m.type.toUpperCase() + " ") + juce::String (m.module + 1) + " " + p).trim();
        if (m.type.startsWith ("FX")) return fxTitle (m.type).upToFirstOccurrenceOf ("TORTION", false, false) + " " + p;
        if (m.type.contains ("Osc")) return o + p;
        return p.isNotEmpty() ? p : m.type.toUpperCase();
    }
    bool target (int id, SerumState::Mod& m) const    // παράμετρος του host -> προορισμός, μόνο όσα ξέρουμε πώς τα γράφει το Serum (αριθμός = θέση της παραμέτρου στο module)
    {
        const int group = id / 1000000, mod = id / 1000 % 1000, off = id % 1000;
        static const std::map<int, const char*> osc { { 1, "kParamVolume" }, { 2, "kParamPan" }, { 3, "kParamOctave" }, { 4, "kParamPitch" }, { 5, "kParamFine" }, { 24, "kParamUnison" }, { 26, "kParamDetune" } },
            fil { { 1, "kParamWet" }, { 3, "kParamFreq" }, { 4, "kParamReso" }, { 5, "kParamDrive" }, { 6, "kParamVar" }, { 7, "kParamStereo" }, { 9, "kParamX" }, { 10, "kParamY" } },
            env { { 0, "kParamAttack" }, { 1, "kParamHold" }, { 2, "kParamDecay" }, { 3, "kParamSustain" }, { 4, "kParamRelease" }, { 5, "kParamCurve1" }, { 6, "kParamCurve2" }, { 7, "kParamCurve3" } },
            lfo { { 0, "kParamRate" }, { 1, "kParamSmooth" }, { 2, "kParamRise" }, { 3, "kParamDelay" }, { 4, "kParamPhase" } }, mac { { 0, "kParamValue" } };
        m.module = mod; m.param = off;
        if (group == 1 && mod < 3 && off == 39 && state.ok && const_cast<SerumState&> (state).type (mod) == 0) { m.type = "WTOsc"; m.param = 6; m.name = "kParamTablePos"; return true; }
        const std::map<int, const char*>* t = group == 1 && mod < 5 ? &osc : group == 2 && mod < 2 ? &fil : group == 3 && mod < 4 ? &env : group == 4 && mod < 10 ? &lfo : group == 7 && mod < 8 ? &mac : nullptr;
        if (t == nullptr) return false;
        const auto it = t->find (off);
        if (it == t->end()) return false;
        m.type = group == 1 ? "Oscillator" : group == 2 ? "VoiceFilter" : group == 3 ? "Env" : group == 4 ? "LFO" : "Macro";
        m.name = it->second;
        return true;
    }
    void makeLink (SerumState::Mod m, double amount)
    {
        for (auto& x : mods()) if (x.source == m.source && x.type == m.type && x.module == m.module && x.name == m.name) return;   // υπάρχει ήδη
        auto count = [m] (SerumState& s) { int n = 0; for (auto& x : s.mods()) if (x.source == m.source && x.type == m.type && x.module == m.module && x.name == m.name) ++n; return juce::String (n); };
        edit ({ "link" + juce::String (m.source) + m.type + juce::String (m.module) + m.name, "source " + juce::String (m.source) + " > " + m.type + juce::String (m.module) + " " + m.name,
                [m, amount, count] (SerumState& s) { return count (s) != "0" || s.link (m, amount); }, count });
        flush();                                      // αμέσως, ώστε το knob της ποσότητας να δουλεύει από την επόμενη κίνηση
    }
    void armLink (int source, int k)
    {
        armed = armed == source ? 0 : source; armedKnob = k; armedAt = juce::Time::getMillisecondCounter(); before.clear();
        SerumState::Mod m;
        if (armed != 0) for (auto& p : ids) if (target (p.first, m) && p.first != ownId (armed)) before[p.first] = p.second->getValue();
    }
    static int ownId (int source) { return source >= 25 && source <= 32 ? 7000000 + 1000 * (source - 25) : -1; }
    void watchLink()
    {
        if (armed == 0) return;
        if (juce::Time::getMillisecondCounter() - armedAt > 30000) { armed = 0; return; }
        for (auto& b : before)
            if (auto* p = at (b.first); p != nullptr && std::abs (p->getValue() - b.second) > 0.004f)
            {
                SerumState::Mod m; m.source = armed;
                armed = 0;
                if (target (b.first, m)) makeLink (m, m.source >= 25 ? 100.0 : 50.0);
                return;
            }
    }

    // ---- FX ----
    struct FxKnob { const char* label; const char* key; double lo, hi; char law, unit; };   // law: l ευθεία, q = n^4, s = n^2, e = εκθετική
    struct FxKind { const char* name; const char* brief; juce::uint32 colour; FxKnob k[4]; };
    static const FxKind& fxKind (int type)
    {
        static const FxKind t[] = {
            { "DISTORTION", "DIST", 0xfff2622e, { { "DRIVE", "kParamDrive", 0, 100, 'l', '%' }, { "FREQ", "kParamFreq", 0, 1, 'l', 'n' }, { "LEVEL", "kParamLevelOut", 0, 1, 'l', 'p' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "FLANGER", "FLNG", 0xff2cc4d4, { { "RATE", "kParamRate", 0, 20, 'q', 'h' }, { "DEPTH", "kParamDepth", 0, 100, 'l', '%' }, { "FEED", "kParamFeedback", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "PHASER", "PHAS", 0xffe0b040, { { "RATE", "kParamRate", 0, 20, 'q', 'h' }, { "DEPTH", "kParamDepth", 0, 100, 'l', '%' }, { "FEED", "kParamFeedback", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "CHORUS", "CHOR", 0xff2cc4d4, { { "RATE", "kParamRate", 0, 20, 'q', 'h' }, { "DEPTH", "kParamDepth", 0, 26, 'l', 'r' }, { "FEED", "kParamFeedback", 0, 95, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "DELAY", "DELAY", 0xffa070e0, { { "TIME", "kParamTimeL", 0.001, 0.5, 'e', 't' }, { "FEED", "kParamFeedback", 0, 100, 'l', '%' }, { "FREQ", "kParamFreq", 40, 18000, 'e', 'f' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "COMPRESSOR", "COMP", 0xfff2622e, { { "THRESH", "kParamThresh", 0, 1, 'l', 'p' }, { "ATK", "kParamAttack", 0.1, 1000, 's', 'm' }, { "REL", "kParamRelease", 0.1, 1000, 's', 'm' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "REVERB", "REV", 0xff86d23a, { { "SIZE", "kParamSize", 0, 100, 'l', '%' }, { "DAMP", "kParamFreqC", 0, 100, 'l', '%' }, { "WIDTH", "kParamWidth", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "EQUALIZER", "EQ", 0xff4aa8ff, { { "LOW F", "kParamFreq1", 22, 20000, 'e', 'f' }, { "LOW", "kParamGain1", -24, 24, 'l', 'd' }, { "HIGH F", "kParamFreq2", 22, 20000, 'e', 'f' }, { "HIGH", "kParamGain2", -24, 24, 'l', 'd' } } },
            { "FILTER", "FILT", 0xff1fb7fc, { { "CUTOFF", "kParamFreq", 0, 1, 'l', 'n' }, { "RES", "kParamReso", 0, 100, 'l', '%' }, { "DRIVE", "kParamDrive", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "HYPER", "HYP", 0xffe07ab0, { { "RATE", "kParamRate", 0, 100, 'l', '%' }, { "DETUNE", "kParamDetune", 0, 100, 'l', '%' }, { "DIM", "kParamDimEWet", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "BODE", "BODE", 0xffe0b040, { {}, {}, {}, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "CONVOLVE", "CONV", 0xff86d23a, { { "SIZE", "kParamSize", 10, 1000, 'e', '%' }, { "TONE", "kParamTone", -100, 100, 'l', '%' }, { "DAMP", "kParamDamping", 0, 100, 'l', '%' }, { "MIX", "kParamWet", 0, 100, 'l', '%' } } },
            { "UTILITY", "UTIL", 0xffc3cbd6, { { "HPF", "kParamHPF", 1, 400, 'e', 'f' }, { "LPF", "kParamLPF", 50, 20000, 'e', 'f' }, { "WIDTH", "kParamWidth", 0, 800, 's', '%' }, {} } },
            { "SPLITTER", "SPLIT", 0xffc3cbd6, { {}, {}, {}, {} } } };
        return t[type >= 0 && type < 13 ? type : 13];
    }
    static juce::String fxTitle (const juce::String& key) { for (int i = 0; i < 13; ++i) if (SerumState::fxKey (i) == key) return fxKind (i).name; return key.toUpperCase(); }
    static int fxMenu (int i) { static const int o[] = { 10, 3, 5, 11, 4, 0, 7, 8, 1, 9, 2, 6, 12 }; return o[i]; }   // αλφαβητικά, όπως στο Serum
    static double fxFrom (const FxKnob& k, double n) { n = juce::jlimit (0.0, 1.0, n); return k.law == 'q' ? k.lo + (k.hi - k.lo) * n * n * n * n : k.law == 's' ? k.lo + (k.hi - k.lo) * n * n : k.law == 'e' ? k.lo * std::pow (k.hi / k.lo, n) : k.lo + (k.hi - k.lo) * n; }
    static double fxTo (const FxKnob& k, double v)
    {
        v = juce::jlimit (k.lo, k.hi, v);
        const double u = (v - k.lo) / (k.hi - k.lo);
        return k.law == 'q' ? std::pow (u, 0.25) : k.law == 's' ? std::sqrt (u) : k.law == 'e' ? std::log (v / k.lo) / std::log (k.hi / k.lo) : u;
    }
    bool fxSynced (int e) const { const double d = state.fxNum (e, "kParamBeatSync"); return std::isnan (d) ? state.fxType (e) == 4 : d > 0.5; }   // το delay ξεκινάει δεμένο στο BPM
    double fxPos (int e, int q) const { const auto& k = fxKind (state.fxType (e)).k[q]; const double v = k.key != nullptr ? state.fxNum (e, k.key) : std::numeric_limits<double>::quiet_NaN(); return std::isnan (v) ? v : fxTo (k, v); }
    juce::String fxText (int e, int q) const
    {
        const auto& k = fxKind (state.fxType (e)).k[q];
        if (k.key == nullptr) return {};
        const double v = state.fxNum (e, k.key);
        if (std::isnan (v)) return "-";
        auto hz = [] (double f) { return f >= 10000.0 ? juce::String (f / 1000.0, 1) + "k" : juce::String (juce::roundToInt (f)); };
        if ((k.unit == 'h' || k.unit == 't') && fxSynced (e)) return juce::String (juce::roundToInt (fxTo (k, v) * 100.0));   // δεμένο στο BPM: η θέση του knob
        switch (k.unit)
        {
            case 'n': return hz (8.18 * std::pow (2697.0, v));
            case 'p': return juce::String (juce::roundToInt (v * 100.0));
            case 'h': return juce::String (v, v < 1.0 ? 2 : 1) + " Hz";
            case 'r': return juce::String (juce::roundToInt (v / k.hi * 100.0));
            case 'f': return hz (v);
            case 't': return juce::String (juce::roundToInt (v * 1000.0)) + " ms";
            case 'm': return juce::String (v, v < 10.0 ? 1 : 0) + " ms";
            case 'd': return (v > 0.0 ? "+" : "") + juce::String (v, 1);
            default: return juce::String (juce::roundToInt (v));
        }
    }
    void fxTurn (int e, int q, int d)
    {
        const int t = state.fxType (e);
        const auto& k = fxKind (t).k[q];
        if (k.key == nullptr) return;
        double n = fxPos (e, q);
        if (std::isnan (n)) n = k.lo < 0.0 ? 0.5 : 0.0;
        const double v = fxFrom (k, n + (double) d / 512.0);
        const juce::String key (k.key);
        const bool both = t == 4 && key == "kParamTimeL";   // ένα knob TIME για αριστερά και δεξιά
        edit ({ "fx" + juce::String (e) + key, juce::String ("FX ") + fxKind (t).name + " " + key + " = " + juce::String (v, 3),
                [=] (SerumState& s) { return s.fxPut (e, t, key, v) && (! both || s.fxPut (e, t, "kParamTimeR", v)); },
                [=] (SerumState& s) { return juce::String (s.fxNum (e, key), 3); } });
    }
    void fxPush()
    {
        if (pick < 0) return;
        const int t = fxMenu (pick);
        pick = -1;
        const int n = state.fxCount();
        edit ({ "fxadd" + juce::String (n), juce::String ("add FX ") + fxKind (t).name, [t] (SerumState& s) { return s.fxAdd (t); }, [] (SerumState& s) { juce::String l; for (int i = 0; i < s.fxCount(); ++i) l << s.fxType (i) << ","; return l; } });
        flush();                                      // πάτημα: δεν περιμένει
        subs[(size_t) pFx] = n / 2;
    }

    // ---- τα knobs των πέντε σελίδων ----
    enum Act { plainKnob, fGroup, fType, fEnv2, fRoute, lMode, lType, lSync, lNone, dest, fxKnob, fxPick, macroKnob };
    Knob act (const juce::String& label, int a, int n, const juce::String& t) const { Knob k; k.label = label; k.act = a; k.n = n; k.txt = t; return k; }
    Knob arrowKnob (int dots) const { Knob k; k.arrow = true; k.n = dots; return k; }
    static juce::String percent (float v) { const int n = juce::roundToInt ((v - 0.5f) * 200.0f); return (n > 0 ? "+" : "") + juce::String (n); }
    const SerumState::Mod* env2Mod() const { for (auto& m : mods()) if (m.source == 3 && m.type == "VoiceFilter" && m.module == sub() && m.name == "kParamFreq") return &m; return nullptr; }
    int lfoMode (int i) const { const auto m = state.str ("LFO" + juce::String (i), "kParamMode"); return m == "Free" ? 0 : m == "Envelope" ? 2 : 1; }
    static juce::StringArray lfoTypes() { return { "", "Path", "Lorenz", "Rossler", "RandomSH" }; }
    int lfoType (int i) const { return juce::jmax (0, lfoTypes().indexOf (state.str ("LFO" + juce::String (i), "kParamType"))); }
    juce::String lfoTypeName (int i) const { const auto t = state.str ("LFO" + juce::String (i), "kParamType"); return t.isEmpty() ? "NORMAL" : t == "RandomSH" ? "S&H" : t.toUpperCase(); }
    int lfoSync (int i) const
    {
        const juce::String m = "LFO" + juce::String (i);
        if (state.num (m, "kParamBeatSync", 1.0) < 0.5) return 0;
        return 1 + (state.num (m, "kParamTriplets", 0.0) > 0.5 ? 1 : 0) + (state.num (m, "kParamDotted", 0.0) > 0.5 ? 2 : 0);
    }
    Knob pageKnob (int k) const
    {
        const int v = juce::jmin (sub(), views() - 1);
        if (page == pFilter)
        {
            static const char* src[] = { "SUB", "OSC A", "OSC B", "OSC C", "NOISE" };
            static const char* where[] = { "-", "1", "1+2", "2" };
            if (v == 2) return k < 5 ? act (src[k], fRoute, k, where[routed (k)]) : Knob {};
            const int b = filterId (v);
            switch (k)
            {
                case 0: return { "CUTOFF", at (b + 3) };
                case 1: return { "RES", at (b + 4) };
                case 2: return { "DRIVE", at (b + 5) };
                case 3: return { varName (filterName (v)), at (b + 6) };
                case 4: return arrowKnob (2);
                default: break;
            }
            if (fset == 0) return k == 5 ? Knob { "PAN", at (b + 7) } : k == 6 ? Knob { "MIX", at (b + 1) } : Knob { "LEVEL", at (b + 8) };
            const int t = filterType (v), g = filterGroup (filterName (v));
            const auto in = typesOf (g);
            if (k == 5) return act ("GROUP", fGroup, v, juce::String (g + 1) + "/5");
            if (k == 6) return act ("TYPE", fType, v, juce::String ((int) (std::find (in.begin(), in.end(), t) - in.begin()) + 1) + "/" + juce::String ((int) in.size()));
            const auto* m = env2Mod();
            auto* amount = m != nullptr ? at (6000000 + 1000 * m->slot) : nullptr;
            return act ("ENV 2", fEnv2, v, amount != nullptr ? percent (amount->getValue()) : "0");
        }
        if (page == pEnv)
        {
            static const char* n[] = { "ATK", "HOLD", "DEC", "SUS", "REL", "A CRV", "D CRV", "R CRV" };
            return { n[k], at (envId (v) + k) };
        }
        if (page == pLfo)
        {
            const int b = lfoId (v);
            static const int off[] = { 0, 2, 3, 1 };
            static const char* n[] = { "RATE", "RISE", "DELAY", "SMOOTH" };
            if (k < 4) return { n[k], at (b + off[k]) };
            if (k == 4) return arrowKnob (3);
            if (lset == 0)
            {
                static const char* mode[] = { "FREE", "RETRIG", "ENV" };
                static const char* type[] = { "Normal", "Path", "Lorenz", "Rossler", "S&H" };
                return k == 5 ? Knob { "PHASE", at (b + 4) } : k == 6 ? act ("MODE", lMode, v, mode[lfoMode (v)]) : act ("TYPE", lType, v, type[lfoType (v)]);
            }
            if (lset == 1)
            {
                static const char* sync[] = { "HZ", "BPM", "TRIP", "DOT", "T+D" };
                return k == 5 ? act ("SYNC", lSync, v, sync[lfoSync (v)]) : act (k == 6 ? "DIR" : "MONO", lNone, v, "-");   // DIR και MONO: το πεδίο τους στην κατάσταση δεν είναι γνωστό ακόμη
            }
            const auto m = modsFrom (6 + v);
            const int i = k - 5;
            if (i >= (int) m.size()) return act (i == (int) m.size() ? "+" : "", dest, -1, {});
            auto* p = at (6000000 + 1000 * m[(size_t) i].slot);
            auto q = act (modName (m[(size_t) i]), dest, m[(size_t) i].slot, p != nullptr ? percent (p->getValue()) : "-");
            q.prm = p;
            return q;
        }
        if (page == pFx)
        {
            const int e = v * 2 + k / 4, q = k % 4;
            if (e < state.fxCount()) { const auto& f = fxKind (state.fxType (e)).k[q]; return f.key != nullptr ? act (f.label, fxKnob, e * 4 + q, fxText (e, q)) : Knob {}; }
            if (q != 0) return {};
            return pick >= 0 && pickScreen == k / 4 ? act ("FX", fxPick, k / 4, juce::String (pick + 1) + "/13") : act ("", fxPick, k / 4, {});
        }
        const auto name = state.macroName (k);
        auto q = act (name.isEmpty() || name.startsWithIgnoreCase ("macro ") ? "M" + juce::String (k + 1) : name.toUpperCase(), macroKnob, k, {});
        q.prm = at (7000000 + 1000 * k);
        if (modsFrom (25 + k).empty()) q.txt = "-"; else q.act = plainKnob;
        return q;
    }
    bool notch (int k, int d, float per)              // βηματικά knobs: πόση περιστροφή θέλει κάθε βήμα· true = βήμα προς το d
    {
        if ((float) d * acc[(size_t) k] < 0.0f) acc[(size_t) k] = 0.0f;
        acc[(size_t) k] += (float) d;
        if (std::abs (acc[(size_t) k]) < per) return false;
        acc[(size_t) k] = 0.0f;
        return true;
    }
    bool turnRaw (int k, int d)                       // true = το knob δεν είναι παράμετρος και το χειρίστηκε η σελίδα
    {
        if (page == 0 || proc == nullptr) return false;
        const auto q = knob (k);
        if (q.arrow) { turned (k); return true; }
        if (q.act == plainKnob || q.act == macroKnob || (q.act == dest && q.prm != nullptr)) return false;
        turned (k);
        const int s = d > 0 ? 1 : -1, v = q.n;
        switch (q.act)
        {
            case fGroup:
                if (notch (k, d, 110.0f))
                {
                    const int g = juce::jlimit (0, 4, filterGroup (filterName (v)) + s);
                    if (const auto in = typesOf (g); g != filterGroup (filterName (v)) && ! in.empty()) setFilterType (v, in.front());
                }
                break;
            case fType:
                if (notch (k, d, 48.0f))
                {
                    const auto in = typesOf (filterGroup (filterName (v)));
                    const int i = (int) (std::find (in.begin(), in.end(), filterType (v)) - in.begin()) + s;
                    if (i >= 0 && i < (int) in.size()) setFilterType (v, in[(size_t) i]);
                }
                break;
            case fEnv2:
                if (const auto* m = env2Mod())
                {
                    if (auto* p = at (6000000 + 1000 * m->slot)) p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + (float) d / 512.0f));
                }
                else if (notch (k, d, 16.0f)) { SerumState::Mod m; m.source = 3; if (target (filterId (v) + 3, m)) makeLink (m, s * 5.0); }
                break;
            case fRoute: if (notch (k, d, 110.0f)) route (v, juce::jlimit (0, 3, routed (v) + s)); break;
            case lMode: if (notch (k, d, 110.0f)) { static const char* m[] = { "Free", "", "Envelope" }; const int n = juce::jlimit (0, 2, lfoMode (v) + s); if (n != lfoMode (v)) putText ("LFO" + juce::String (v), "kParamMode", m[n]); } break;
            case lType: if (notch (k, d, 110.0f)) { const int n = juce::jlimit (0, 4, lfoType (v) + s); if (n != lfoType (v)) putText ("LFO" + juce::String (v), "kParamType", lfoTypes()[n]); } break;
            case lSync:
                if (notch (k, d, 110.0f))
                {
                    const int n = juce::jlimit (0, 4, lfoSync (v) + s);
                    if (n == lfoSync (v)) break;
                    const juce::String m = "LFO" + juce::String (v);
                    edit ({ m + "/sync", m + " sync " + juce::String (n),
                            [=] (SerumState& st)
                            {
                                const auto zero = Cbor::number (0.0), one = Cbor::number (1.0);
                                return st.put (m, "kParamBeatSync", n == 0 ? &zero : nullptr) && st.put (m, "kParamTriplets", n == 2 || n == 4 ? &one : nullptr) && st.put (m, "kParamDotted", n == 3 || n == 4 ? &one : nullptr);
                            },
                            [=] (SerumState& st) { return juce::String (st.num (m, "kParamBeatSync", 1)) + juce::String (st.num (m, "kParamTriplets", 0)) + juce::String (st.num (m, "kParamDotted", 0)); } });
                }
                break;
            case fxKnob: fxTurn (q.n / 4, q.n % 4, d); break;
            case fxPick: if (pick < 0 || pickScreen != v) { pick = pick < 0 ? 5 : pick; pickScreen = v; acc[(size_t) k] = 0.0f; } else if (notch (k, d, 48.0f)) pick = juce::jlimit (0, 12, pick + s); break;
            default: break;
        }
        return true;
    }
    void pagePush()
    {
        if (page == pFx) { fxPush(); return; }
        if (page == pMacro && touched >= 0) { armLink (25 + touched, touched); return; }
        if (page == pLfo && lset == 2 && touched >= 5 && modsFrom (6 + sub()).size() < 3) { armLink (6 + sub(), touched); return; }
        if (armed != 0) armed = 0;
    }

    // ---- ζωγραφική των πέντε σελίδων ----
    bool hot (int k) const { return k == lastKnob && lastKnobAt != 0 && juce::Time::getMillisecondCounter() - lastKnobAt < 1500; }
    bool dark() const { return page == pEnv || page == pLfo || page == pFx; }
    juce::Colour accent (int screen) const
    {
        if (page == pFx) { const int e = juce::jmin (sub(), views() - 1) * 2 + screen; return e < state.fxCount() ? juce::Colour (fxKind (state.fxType (e)).colour) : pick >= 0 && pickScreen == screen ? juce::Colour (fxKind (fxMenu (pick)).colour) : cMove; }
        return dark() ? cMove : cValue;
    }
    static void line (juce::Graphics& g, const std::vector<juce::Point<float>>& p, juce::Colour c, float w, bool dashed = false)
    {
        if (p.size() < 2) return;
        juce::Path q; q.startNewSubPath (p[0]);
        for (size_t i = 1; i < p.size(); ++i) q.lineTo (p[i]);
        g.setColour (c);
        if (dashed) { const float d[] = { 2.0f, 9.0f }; juce::Path o; round (w).createDashedStroke (o, q, d, 2); g.fillPath (o); }
        else g.strokePath (q, round (w));
    }
    static void area (juce::Graphics& g, const std::vector<juce::Point<float>>& p, float floor)
    {
        if (p.size() < 2) return;
        juce::Path q; q.startNewSubPath (p.front().x, floor);
        for (auto& a : p) q.lineTo (a);
        q.lineTo (p.back().x, floor); q.closeSubPath();
        g.fillPath (q);
    }
    static void box (juce::Graphics& g, float x, float y, float w, float h, juce::Colour c, float r = 6.0f) { g.setColour (c); g.fillRoundedRectangle (x, y, w, h, r); }
    static void plus (juce::Graphics& g, float x, float y, float r, juce::Colour c) { juce::Path p; p.startNewSubPath (x, y - r); p.lineTo (x, y + r); p.startNewSubPath (x - r, y); p.lineTo (x + r, y); g.setColour (c); g.strokePath (p, round (5.0f)); }
    static void dashedBox (juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour c) { juce::Path p, o; p.addRoundedRectangle (r, corner); const float d[] = { 8.0f, 9.0f }; juce::PathStrokeType (3.0f).createDashedStroke (o, p, d, 2); g.setColour (c); g.fillPath (o); }
    void numbers (juce::Graphics& g, const juce::Font& f, int count, int shown, bool lamps, int id) const
    {
        float x = 470.0f;
        for (int i = count; --i >= 0;)
        {
            if (lamps) { g.setColour (pv (id + 1000 * i) >= 0.5f ? cBlue : juce::Colour (0xff3a4a4d)); g.fillEllipse (x - 5.0f, 49.5f, 5.0f, 5.0f); x -= 8.0f; }
            text (g, f, x, 56.0f, 12.0f, juce::String (i + 1), i == shown ? juce::Colours::white : juce::Colour (0xff64757d), 1);
            x -= 17.0f;
        }
    }
    float chips (juce::Graphics& g, const juce::Font& f, const juce::StringArray& n, std::initializer_list<int> lit) const
    {
        float x = 472.0f;
        for (int i = n.size(); --i >= 0;)
        {
            const float w = width (sized (f, 15.0f), n[i]) + 18.0f;
            x -= w;
            const bool on1 = std::find (lit.begin(), lit.end(), i) != lit.end();
            if (on1) box (g, x, 44.0f, w, 26.0f, juce::Colour (0xff3f4752), 5.0f);
            text (g, f, x + w * 0.5f, 62.0f, 15.0f, n[i], on1 ? cMove : juce::Colour (0xff64757d), 0);
            x -= 4.0f;
        }
        return x;
    }
    void drawPage (juce::Graphics& g, int screen, const juce::Font& font) const
    {
        const int v = juce::jmin (sub(), views() - 1);
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (0, 38, 480, 194);
        auto wide = [&] (auto draw) { juce::Graphics::ScopedSaveState s (g); g.addTransform (juce::AffineTransform::translation (-480.0f * (float) screen, 0.0f)); draw(); };   // μία εικόνα 960 px στις δύο οθόνες
        if (page == pFilter)
        {
            if (v == 2) { drawRoutes (g, screen, font); if (screen == 0) filterTabs (g, font, v); return; }
            if (screen == 1 && fset == 1) { drawTypes (g, font, v); return; }
            wide ([&] { drawCurve (g, font, v); });
            if (screen == 0) { text (g, font, 14.0f, 61.0f, 15.0f, filterName (v).toUpperCase(), cPanel, -1); filterTabs (g, font, v); }
            else
            {
                static const char* n[] = { "S", "A", "B", "C", "N" };
                for (int i = 0; i < 5; ++i) { const int r = routed (i); text (g, font, 388.0f + (float) i * 19.0f, 56.0f, 13.0f, n[i], r == 2 || r == (v == 0 ? 1 : 3) ? cBlue : juce::Colour (0xff64757d), 0); }
            }
        }
        else if (page == pEnv)
        {
            wide ([&] { drawEnv (g, font, v); });
            if (screen == 0) { if (v == 0) text (g, font, 14.0f, 61.0f, 15.0f, "VOLUME", cSoft, -1); numbers (g, font, 4, v, false, 0); }
        }
        else if (page == pLfo)
        {
            wide ([&] { drawLfo (g, v); });
            if (screen == 0) { text (g, font, 14.0f, 61.0f, 15.0f, lfoTypeName (v), cSoft, -1); numbers (g, font, 10, v, false, 0); }
            else if (lset == 1) { const int s = lfoSync (v); if (s == 4) chips (g, font, { "HZ", "BPM", "TRIP", "DOT" }, { 2, 3 }); else chips (g, font, { "HZ", "BPM", "TRIP", "DOT" }, { s }); }
            else if (lset == 0) chips (g, font, { "FREE", "RETRIG", "ENVELOPE" }, { lfoMode (v) });
        }
        else if (page == pFx) drawFx (g, screen, font, v);
        else drawMacros (g, screen, font);
    }
    void filterTabs (juce::Graphics& g, const juce::Font& font, int v) const
    {
        const auto c = v == 2 ? juce::Colours::white : juce::Colour (0xff64757d);
        juce::Path p;                                 // ⇄ = ποιος ήχος πάει πού
        p.startNewSubPath (456.0f, 49.0f); p.lineTo (470.0f, 49.0f); p.lineTo (466.0f, 45.5f); p.startNewSubPath (470.0f, 55.0f); p.lineTo (456.0f, 55.0f); p.lineTo (460.0f, 58.5f);
        g.setColour (c); g.strokePath (p, round (1.8f));
        float x = 446.0f;
        for (int i = 1; i >= 0; --i)
        {
            g.setColour (pv (filterId (i)) >= 0.5f ? cBlue : juce::Colour (0xff3a4a4d)); g.fillEllipse (x - 5.0f, 49.5f, 5.0f, 5.0f);
            text (g, font, x - 8.0f, 56.0f, 12.0f, juce::String (i + 1), i == v ? juce::Colours::white : juce::Colour (0xff64757d), 1);
            x -= 25.0f;
        }
    }
    static float response (const juce::String& n, double f, double q, double var)   // dB· το σχήμα του τύπου, όχι η ακριβής καμπύλη του Serum (δεν τη δίνει)
    {
        auto one = [] (char c, double x, double q) -> double
        {
            const double d = std::sqrt ((1 - x * x) * (1 - x * x) + x * x / (q * q));
            return c == 'L' ? 1 / d : c == 'H' ? x * x / d : c == 'B' ? x / q / d : c == 'N' ? std::abs (1 - x * x) / d : 1 + 2.5 * (x / q / d) * juce::jmin (1.0, q / 2);
        };
        const int g = filterGroup (n);
        const auto w = n.upToFirstOccurrenceOf (" ", false, false);
        double m = 1;
        if (g == 1 && w.length() == 3) m = var < 0.5 ? one ((char) w[0], f, q) * (1 - 2 * var) + one ((char) w[1], f, q) * 2 * var : one ((char) w[1], f, q) * (2 - 2 * var) + one ((char) w[2], f, q) * (2 * var - 1);
        else if (g == 1) m = juce::jmax (one ((char) w[0], f, q), one ((char) w[1], f / std::pow (10.0, (var - 0.5) * 3), q));
        else if (g == 2 || n.startsWith ("Comb") || n.startsWith ("Dist") || n.startsWith ("Allpass") || n.startsWith ("Reverb") || n.startsWith ("Diffus"))
        {
            const double k = juce::jlimit (0.1, 0.95, 0.35 + q * 0.07) * std::exp (-f / 7);   // σβήνει ψηλά, εκεί που οι κορυφές πυκνώνουν πιο πολύ από τα pixel
            m = (1 - k * 0.5) / std::sqrt (1 + k * k - 2 * k * std::cos (juce::MathConstants<double>::twoPi * f));
        }
        else if (n.contains ("EQ")) { const double b = one (w == "High" ? 'H' : w == "Band" ? 'B' : 'L', f, q); m = 1 + b * (std::pow (10.0, (var - 0.5) * 1.8) - 1); }
        else
        {
            const char c = w == "High" ? 'H' : w == "Band" || n.endsWith ("BP") || n.startsWith ("Exp BPF") ? 'B' : w == "Notch" || w == "Bandreject" ? 'N' : w == "Peak" || w == "Formant" ? 'P' : 'L';
            m = one (c, f, q);
            const int db = n.fromLastOccurrenceOf (" ", false, false).getIntValue();
            if (db >= 6 && db <= 24 && c != 'P' && c != 'N') m *= std::pow (juce::jmax (1.0e-6, one (c, f, 0.707)), db / 12.0 - 1.0);   // 6, 18, 24 dB ανά οκτάβα
        }
        const double y = 20 * std::log10 (juce::jmax (1.0e-5, m));
        return (float) juce::jlimit (-60.0, 40.0, y);
    }
    void drawCurve (juce::Graphics& g, const juce::Font& font, int f) const
    {
        const int b = filterId (f);
        const auto n = filterName (f);
        const double fc = pv (b + 3, 0.5f), q = 0.7 * std::exp ((double) pv (b + 4, 0.1f) * 2.7), pan = pv (b + 7, 0.5f) - 0.5, var = pv (b + 6);
        const float a = pv (b) >= 0.5f ? 1.0f : 0.35f;
        const bool two = std::abs (pan) > 0.005;
        auto curve = [&] (double c, juce::Colour col, float fill, const char* name)
        {
            std::vector<juce::Point<float>> p;
            for (int i = 0; i <= 480; ++i) p.push_back ({ (float) i * 2.0f, 128.0f - response (n, std::pow (10.0, ((double) i / 480.0 - c) * 3.0), q, var) * 4.3f });
            g.setColour (col.withAlpha (fill * a)); area (g, p, 240.0f);
            line (g, p, hot (0) || hot (1) ? cYellow.withAlpha (a) : col.withAlpha (a), 5.0f);
            if (name != nullptr) text (g, font, 960.0f * (float) c, 118.0f, 20.0f, name, col, 0);
        };
        if (two) curve (fc + pan * 0.24, cNoise, 0.10f, "R");
        curve (two ? fc - pan * 0.24 : fc, cBlue, two ? 0.18f : 0.22f, two ? "L" : nullptr);
    }
    void drawTypes (juce::Graphics& g, const juce::Font& font, int f) const
    {
        static const char* groups[] = { "Normal", "Multi", "Flanges", "Misc", "New" };
        const int gr = filterGroup (filterName (f)), t = filterType (f);
        const auto in = typesOf (gr);
        const int cur = (int) (std::find (in.begin(), in.end(), t) - in.begin()), top = juce::jlimit (0, juce::jmax (0, (int) in.size() - 5), cur - 2);
        for (int i = 0; i < 5; ++i)
        {
            const float y = 46.0f + (float) i * 37.0f;
            box (g, 8.0f, y, 140.0f, 32.0f, i == gr ? cBlue : cIdle); text (g, font, 78.0f, y + 22.0f, 18.0f, groups[i], i == gr ? cInk : cPanel, 0);
            if (top + i >= (int) in.size()) continue;
            const bool on1 = top + i == cur;
            box (g, 164.0f, y, 308.0f, 32.0f, on1 ? cBox : juce::Colour (0xff26353a));
            if (on1) { g.setColour (cBlue); g.drawRoundedRectangle (165.5f, y + 1.5f, 305.0f, 29.0f, 5.0f, 3.0f); }
            text (g, font, 180.0f, y + 22.0f, on1 ? 20.0f : 18.0f, filters[in[(size_t) (top + i)]], on1 ? cText : cPanel, -1);
        }
    }
    void drawRoutes (juce::Graphics& g, int screen, const juce::Font& font) const
    {
        static const char* n[] = { "S", "A", "B", "C", "N" };
        for (int j = 0; j < 2; ++j)
        {
            const float y = j == 0 ? 70.0f : 152.0f;
            if (screen == 1) text (g, font, 472.0f, y + 41.0f, 20.0f, "FILTER " + juce::String (j + 1), cPanel, 1);
            for (int i = screen * 4; i < juce::jmin (5, screen * 4 + 4); ++i)
            {
                const int r = routed (i);
                const bool lit = r == 2 || r == (j == 0 ? 1 : 3);
                const float x = 4.0f + 120.0f * (float) (i % 4);
                box (g, x, y, 112.0f, 66.0f, lit ? cBlue : juce::Colour (0xff26353a)); text (g, font, x + 56.0f, y + 43.0f, 30.0f, n[i], lit ? cInk : cPanel, 0);
            }
        }
    }
    void drawEnv (juce::Graphics& g, const juce::Font& font, int e) const
    {
        struct Shape { float t[6]; float s, c[3]; };
        auto shapeOf = [this] (int i)
        {
            const int b = envId (i);
            auto sec = [&] (int o) { const float n = pv (b + o); return 32.0f * n * n * n * n * n; };
            return Shape { { sec (0), sec (1), sec (2), 0.0f, sec (4), 0.0f }, pv (b + 3, 1.0f), { pv (b + 5, 0.5f), pv (b + 6, 0.5f), pv (b + 7, 0.5f) } };
        };
        const auto s = shapeOf (e);
        const float sum = s.t[0] + s.t[1] + s.t[2] + s.t[4], hold = juce::jmax (0.05f, sum * 0.3f), px = 930.0f / juce::jmax (0.05f, sum + hold);   // όλη η envelope χωράει πάντα
        auto parts = [&] (const Shape& q, float stay)
        {
            auto seg = [] (float x0, float x1, float v0, float v1, float c)
            {
                std::vector<juce::Point<float>> p;
                const float k = (c - 0.5f) * 8.0f;   // καμπύλη: 50 = ευθεία
                for (int i = 0; i <= 40; ++i) { const float u = (float) i / 40.0f, w = std::abs (k) < 0.01f ? u : (1.0f - std::exp (-k * u)) / (1.0f - std::exp (-k)); p.push_back ({ x0 + (x1 - x0) * u, 222.0f - 150.0f * (v0 + (v1 - v0) * w) }); }
                return p;
            };
            const float a = 10.0f + q.t[0] * px, h = a + q.t[1] * px, d = h + q.t[2] * px, u = d + stay * px, r = u + q.t[4] * px;
            return std::array<std::vector<juce::Point<float>>, 5> { seg (10.0f, a, 0, 1, q.c[0]), seg (a, h, 1, 1, 0.5f), seg (h, d, 1, q.s, q.c[1]), seg (d, u, q.s, q.s, 0.5f), seg (u, r, q.s, 0, q.c[2]) };
        };
        static const float steps[] = { 0.001f, 0.005f, 0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f };
        float step = 30.0f;
        for (float t : steps) if (t * px >= 75.0f) { step = t; break; }
        for (int m = 1; (float) m * step * px < 950.0f && m < 200; ++m)
        {
            const float x = 10.0f + (float) m * step * px;
            const bool big = m % 2 == 0;
            g.setColour (big ? juce::Colour (0xff4a4e57) : juce::Colour (0xff2e323a)); g.fillRect (x - 0.75f, 40.0f, 1.5f, 190.0f);
        }
        if (e > 0)                                    // πίσω αχνά ο ENV 1: η ένταση του ήχου
        {
            std::vector<juce::Point<float>> all;
            for (auto& p : parts (shapeOf (0), hold)) all.insert (all.end(), p.begin(), p.end());
            g.setColour (juce::Colour (0xff7d858f).withAlpha (0.10f)); area (g, all, 222.0f); line (g, all, juce::Colour (0xff7d858f).withAlpha (0.7f), 3.0f);
        }
        const auto p = parts (s, hold);
        std::vector<juce::Point<float>> all;
        for (auto& q : p) all.insert (all.end(), q.begin(), q.end());
        g.setGradientFill (juce::ColourGradient (cFillA.withAlpha (0.85f), 0.0f, 72.0f, cFillB.withAlpha (0.85f), 0.0f, 222.0f, false)); area (g, all, 222.0f);
        for (int m = 2; (float) m * step * px < 950.0f && m < 200; m += 2)
        {
            const float x = 10.0f + (float) m * step * px, t = (float) m * step;
            text (g, font, x - 7.0f, 222.0f, 15.0f, t < 1.0f ? juce::String (juce::roundToInt (t * 1000.0f)) + " ms" : juce::String (t, std::abs (t - std::round (t)) < 0.01f ? 0 : 1) + " s", juce::Colour (0xff8b94a0), 1);
        }
        const int seg = hot (0) || hot (5) ? 0 : hot (1) ? 1 : hot (2) || hot (6) ? 2 : hot (3) ? 3 : hot (4) || hot (7) ? 4 : -1;
        for (int i = 0; i < 5; ++i) line (g, p[(size_t) i], i == seg ? cYellow : cMove, i == seg ? 6.0f : 4.5f, i == 3);
        g.setColour (juce::Colours::white);
        for (auto& q : p) g.fillEllipse (q.front().x - 6.0f, q.front().y - 6.0f, 12.0f, 12.0f);
        g.fillEllipse (p[4].back().x - 6.0f, p[4].back().y - 6.0f, 12.0f, 12.0f);
        for (int i : { 0, 2, 4 })
            if (p[(size_t) i].back().x - p[(size_t) i].front().x > 26.0f)
            { const auto c = p[(size_t) i][20]; g.setColour (cDark); g.fillEllipse (c.x - 5.5f, c.y - 5.5f, 11.0f, 11.0f); g.setColour (cMove); g.drawEllipse (c.x - 5.5f, c.y - 5.5f, 11.0f, 11.0f, 3.0f); }
    }
    std::vector<juce::Point<float>> lfoShape (int i) const   // x 0..1, y 0..1 (πάνω = 1), από την κατάσταση
    {
        std::vector<juce::Point<float>> o;
        auto* m = state.ok ? state.root.get ("LFO" + juce::String (i)) : nullptr;
        auto* c = m != nullptr ? m->get ("curveData") : nullptr;
        auto* xs = c != nullptr ? c->get ("xVals") : nullptr; auto* ys = c != nullptr ? c->get ("yVals") : nullptr; auto* ts = c != nullptr ? c->get ("curveVals") : nullptr;
        std::vector<float> x { 0.0f, 0.5f, 1.0f }, y { 0.0f, 1.0f, 1.0f }, t { 0.5f, 0.5f };
        if (xs != nullptr && ys != nullptr && xs->items.size() > 1 && xs->items.size() == ys->items.size())
        {
            x.clear(); y.clear(); t.clear();
            for (size_t k = 0; k < xs->items.size(); ++k)
            {
                x.push_back ((float) xs->items[k].num (0)); y.push_back ((float) ys->items[k].num (0)); t.push_back (ts != nullptr && k < ts->items.size() ? (float) ts->items[k].num (0.5) : 0.5f);
                if (x.back() >= 1.0f - 1.0e-6f) break;
            }
        }
        for (size_t k = 0; k + 1 < x.size(); ++k)
            for (int q = 0; q <= 24; ++q)
            {
                const float u = (float) q / 24.0f, e = (t[k] - 0.5f) * 10.0f, w = std::abs (e) < 0.01f ? u : (1.0f - std::exp (-e * u)) / (1.0f - std::exp (-e));
                o.push_back ({ x[k] + (x[k + 1] - x[k]) * u, 1.0f - (y[k] + (y[k + 1] - y[k]) * w) });
            }
        return o;
    }
    float lfoCycles (int i) const                     // κύκλοι στα 960 px = 2 μέτρα, ή 4 δευτερόλεπτα όταν μετράει σε Hz
    {
        const auto r = pt (lfoId (i));
        const float n = r.getFloatValue();
        float c = 2.0f;
        if (r.containsIgnoreCase ("hz")) c = n * 4.0f;
        else if (r.contains ("/")) { const float d = r.fromFirstOccurrenceOf ("/", false, false).getFloatValue(); c = n > 0.0f && d > 0.0f ? 2.0f * d / n : 2.0f; if (r.containsIgnoreCase ("T")) c *= 1.5f; else if (r.contains (".") || r.containsIgnoreCase ("D")) c /= 1.5f; }
        else if (r.containsIgnoreCase ("bar")) c = 2.0f / juce::jmax (1.0f, n);
        return juce::jlimit (0.125f, 48.0f, c);
    }
    void drawLfo (juce::Graphics& g, int i) const
    {
        for (int k = 1; k < 8; ++k) { g.setColour (k % 4 == 0 ? juce::Colour (0xff4a4e57) : juce::Colour (0xff2e323a)); g.fillRect ((float) k * 120.0f - 0.75f, 40.0f, 1.5f, 190.0f); }
        const int b = lfoId (i), type = lfoType (i);
        const bool env = lfoMode (i) == 2;
        const float cycles = lfoCycles (i), per = 960.0f / cycles, delay = pv (b + 3) * 480.0f, rise = juce::jmax (1.0f, pv (b + 2) * 480.0f), phase = pv (b + 4);
        auto gain = [&] (float x) { return juce::jlimit (0.0f, 1.0f, (x - delay) / rise); };
        if (type >= 1 && type <= 3)                   // Path, Lorenz, Rossler: δεν ξέρουμε τη διαδρομή, άρα ένα κουτί ανά κύκλο και όχι ψεύτικη καμπύλη
        {
            for (float x = 0.0f; x < 960.0f; x += per)
            {
                const float h = juce::jmax (4.0f, 140.0f * gain (x + per * 0.5f)), a = env && x > 0.0f ? 0.38f : 1.0f;
                box (g, x + 2.0f, 220.0f - h, juce::jmax (1.0f, per - 4.0f), h, juce::Colour (0xff1f4a5e).withAlpha (a)); g.setColour (cMove.withAlpha (a)); g.fillRect (x + 2.0f, 220.0f - h, juce::jmax (1.0f, per - 4.0f), 4.0f);
            }
            return;
        }
        const auto sh = lfoShape (i);
        auto at01 = [&] (float ph) { for (size_t k = 1; k < sh.size(); ++k) if (ph <= sh[k].x) { const float w = sh[k].x - sh[k - 1].x; return w < 1.0e-6f ? sh[k].y : sh[k - 1].y + (sh[k].y - sh[k - 1].y) * (ph - sh[k - 1].x) / w; } return sh.empty() ? 0.0f : sh.back().y; };
        const float smooth = 1.0f / (1.0f + pv (b + 1) * 44.0f), start = type == 4 ? 0.5f : at01 (phase);
        std::vector<juce::Point<float>> p;
        float y = start;
        for (float x = 0.0f; x <= 960.0f; x += 1.0f)
        {
            const float n = x / per + phase;
            float v = 0;
            if (type == 4) { juce::Random r ((int) n + 77); r.nextInt(); v = r.nextFloat(); }
            else v = env && x / per + phase >= 1.0f ? (sh.empty() ? 0.0f : sh.back().y) : at01 (n - std::floor (n));
            y += (start + (v - start) * gain (x) - y) * smooth;
            p.push_back ({ x, 218.0f - 140.0f * y });
        }
        g.setGradientFill (juce::ColourGradient (cFillA.withAlpha (0.85f), 0.0f, 78.0f, cFillB.withAlpha (0.85f), 0.0f, 220.0f, false)); area (g, p, 220.0f);
        line (g, p, hot (0) || hot (1) || hot (2) || hot (3) ? cYellow : cMove, 5.0f);
    }
    void drawFx (juce::Graphics& g, int screen, const juce::Font& font, int v) const
    {
        const int e = v * 2 + screen, count = state.fxCount();
        if (e >= count)
        {
            if (pick >= 0 && pickScreen == screen)
            {
                const auto c = juce::Colour (fxKind (fxMenu (pick)).colour);
                const int top = juce::jlimit (0, 8, pick - 2);
                for (int i = 0; i < 5; ++i)
                {
                    const bool on1 = top + i == pick; const float y = 46.0f + (float) i * 37.0f;
                    box (g, 90.0f, y, 300.0f, 32.0f, on1 ? juce::Colour (0xff171a1f) : juce::Colour (0xff2b2f37));
                    if (on1) { g.setColour (c); g.drawRoundedRectangle (91.5f, y + 1.5f, 297.0f, 29.0f, 5.0f, 3.0f); }
                    text (g, font, 240.0f, y + 23.0f, on1 ? 20.0f : 18.0f, fxKind (fxMenu (top + i)).name, on1 ? c : juce::Colour (0xff7d8792), 0);
                }
                return;
            }
            dashedBox (g, { 176.0f, 71.0f, 128.0f, 128.0f }, 16.0f, juce::Colour (0xff4a505a));
            plus (g, 240.0f, 135.0f, 30.0f, juce::Colour (0xff8b94a0));
            return;
        }
        const int t = state.fxType (e);
        const auto& kind = fxKind (t);
        const juce::Colour c (kind.colour), grid (0xff3a3f48);
        auto n = [&] (int q, float d) { const double x = fxPos (e, q); return std::isnan (x) ? d : (float) x; };
        const float mix = n (3, 0.5f), alpha = kind.k[3].key != nullptr && t != 7 && mix < 0.005f ? 0.4f : 1.0f;   // MIX στο 0 = δεν ακούγεται
        std::vector<juce::Point<float>> p;
        if (t == 0)
        {
            const float dr = 0.3f + 7.0f * n (0, 0.25f);
            g.setColour (grid); g.fillRect (60.0f, 134.0f, 360.0f, 1.5f); g.fillRect (239.0f, 52.0f, 1.5f, 166.0f);
            line (g, { { 60.0f, 213.0f }, { 420.0f, 57.0f } }, juce::Colour (0xff4a505a), 2.5f, true);
            for (int i = 0; i <= 80; ++i) p.push_back ({ 60.0f + 4.5f * (float) i, 135.0f - 78.0f * std::tanh (dr * ((float) i / 40.0f - 1.0f)) / std::tanh (dr) });
            g.setColour (c.withAlpha (0.2f * alpha)); area (g, p, 135.0f); line (g, p, c.withAlpha (alpha), 6.0f);
        }
        else if (t == 1 || t == 2 || t == 3 || t == 9)
        {
            const float dep = 0.1f + 1.6f * n (1, 0.3f), turns = 2.0f + 6.0f * n (0, 0.3f); const float o[] = { 1.0f, 0.7f, 0.45f, 0.28f };
            for (int k = 3; k >= 0; --k) { p.clear(); for (int x = 0; x <= 480; x += 3) p.push_back ({ (float) x, 135.0f - 44.0f * std::sin ((float) x / 480.0f * turns * juce::MathConstants<float>::pi + ((float) k - 1.5f) * dep) }); line (g, p, c.withAlpha (o[k] * alpha), 5.0f); }
        }
        else if (t == 4)
        {
            g.setColour (grid); g.fillRect (0.0f, 218.0f, 480.0f, 2.0f);
            const float gap = 34.0f + 120.0f * n (0, 0.5f), fb = n (1, 0.4f); float h = 1.0f, x = 24.0f;
            for (int i = 0; x < 470.0f && h > 0.03f; ++i) { box (g, x, 218.0f - 140.0f * h, 26.0f, 140.0f * h, i == 0 ? juce::Colour (0xffe6ecf2) : c.withAlpha ((0.35f + 0.65f * h) * alpha), 5.0f); x += gap; h = i == 0 ? 0.25f + 0.65f * mix : h * fb; }
        }
        else if (t == 6 || t == 11)
        {
            g.setColour (grid); g.fillRect (0.0f, 134.0f, 480.0f, 1.5f); box (g, 16.0f, 76.0f, 8.0f, 118.0f, juce::Colour (0xffe6ecf2), 4.0f);
            juce::Random r (3); const float size = 40.0f + 380.0f * n (0, 0.4f);
            for (float x = 34.0f; x < 474.0f; x += 9.0f) { const float h = 2.0f + 72.0f * std::exp (-(x - 34.0f) / size) * (0.55f + 0.45f * r.nextFloat()); box (g, x, 135.0f - h, 5.0f, 2.0f * h, c.withAlpha (alpha), 2.5f); }
        }
        else if (t == 7 || t == 8)
        {
            for (int i = 0; i <= 240; ++i)
            {
                const double u = (double) i / 240.0; double y = 0;
                if (t == 8) y = response ("Low 12", std::pow (10.0, (u - n (0, 0.5f)) * 3.0), 0.7 * std::exp (n (1, 0.1f) * 2.7), 0);
                else for (int q = 0; q < 4; q += 2) { const double s = (u - n (q, q == 0 ? 0.3f : 0.7f)) / 0.06; y += (n (q + 1, 0.5f) - 0.5) * 36.0 / (1.0 + std::exp (q == 0 ? s : -s)); }
                p.push_back ({ (float) i * 2.0f, 138.0f - (float) y * 3.4f });
            }
            g.setColour (grid); g.fillRect (0.0f, 138.0f, 480.0f, 1.5f); g.setColour (c.withAlpha (0.2f * alpha)); area (g, p, t == 8 ? 240.0f : 138.0f); line (g, p, c.withAlpha (alpha), 5.0f);
        }
        else
            for (int q = 0; q < 4; ++q)
            {
                if (kind.k[q].key == nullptr) continue;
                const float h = 150.0f * n (q, 0.0f);
                box (g, 4.0f + 120.0f * (float) q, 74.0f, 112.0f, 150.0f, juce::Colour (0xff2b2f37)); box (g, 4.0f + 120.0f * (float) q, 224.0f - h, 112.0f, h, c.withAlpha (0.7f));
            }
        text (g, font, 14.0f, 62.0f, 18.0f, kind.name, c, -1);
        if (screen == 1)                              // η σειρά των effects
        {
            float x = 470.0f;
            for (int i = juce::jmin (count, 8); --i >= 0;)
            {
                const auto& k = fxKind (state.fxType (i));
                text (g, font, x, 57.0f, 13.0f, k.brief, i / 2 == v ? juce::Colour (k.colour) : juce::Colour (0xff5a6570), 1);
                x -= width (sized (font, 13.0f), k.brief) + 12.0f;
                if (x < 190.0f) break;
            }
        }
    }
    void drawMacros (juce::Graphics& g, int screen, const juce::Font& font) const
    {
        for (int i = 0; i < 4; ++i)
        {
            const int k = screen * 4 + i;
            const float x = 4.0f + 120.0f * (float) i, v = pv (7000000 + 1000 * k);
            const auto m = modsFrom (25 + k);
            const bool wait = armed == 25 + k;
            if (m.empty())
            {
                const auto c = wait ? cYellow : juce::Colour (0xff4a5d63);
                dashedBox (g, { x + 1.5f, 47.5f, 109.0f, 177.0f }, 8.0f, c); plus (g, x + 56.0f, 136.0f, 22.0f, c);
                continue;
            }
            box (g, x, 46.0f, 112.0f, 180.0f, juce::Colour (0xff26353a));
            box (g, x, 226.0f - 180.0f * v, 112.0f, 180.0f * v, hot (k) ? juce::Colour (0xff4c6a2c) : juce::Colour (0xff35603c));
            box (g, x, juce::jmax (46.0f, 224.0f - 180.0f * v), 112.0f, 5.0f, hot (k) ? cYellow : cWave, 2.0f);
            for (int j = 0; j < juce::jmin (3, (int) m.size()); ++j)
            {
                const auto s = modName (m[(size_t) j]); const float w = width (sized (font, 16.0f), s);
                text (g, font, x + 56.0f, 72.0f + 22.0f * (float) j, w > 104.0f ? 16.0f * 104.0f / w : 16.0f, s, cText, 0);
            }
            if (m.size() > 3) text (g, font, x + 56.0f, 138.0f, 16.0f, "+" + juce::String ((int) m.size() - 3), cPanel, 0);
            if (wait) plus (g, x + 56.0f, 190.0f, 16.0f, cYellow);
        }
    }
    juce::String pageSig() const
    {
        juce::String s = "/" + juce::String (page) + "," + juce::String (sub()) + "," + juce::String (fset) + juce::String (lset) + "," + juce::String (pick) + "," + juce::String (pickScreen) + "," + juce::String (armed) + "," + juce::String (rev) + ",";
        for (int k = 0; k < 8; ++k) if (hot (k)) s << "h" << k;
        auto add = [&] (int id) { s << "," << juce::roundToInt (pv (id) * 2000.0f); };
        if (page == pFilter) { for (int f = 0; f < 2; ++f) for (int i = 0; i < 9; ++i) add (filterId (f) + i); for (int i = 0; i < 5; ++i) add (9000000 + 1000 * i); }
        if (page == pEnv) for (int i = 0; i < 8; ++i) { add (envId (0) + i); add (envId (sub()) + i); }
        if (page == pLfo) for (int i = 0; i < 5; ++i) add (lfoId (sub()) + i);
        if (page == pMacro) for (int i = 0; i < 8; ++i) add (7000000 + 1000 * i);
        for (int k = 0; k < 8; ++k) if (auto* p = pageKnob (k).prm) s << "," << juce::roundToInt (p->getValue() * 2000.0f);
        if (page == pFilter && fset == 1) if (const auto* m = env2Mod()) add (6000000 + 1000 * m->slot);
        return s;
    }
    void describePages()                              // μία φορά ανά ήχο: τα πεδία που δεν ξέρουμε ακόμη (MONO, DIR, effects), για το Flow-log
    {
        if (! state.ok) return;
        auto dump = [] (const Cbor* c) { juce::String s; if (c != nullptr) for (size_t i = 0; i < c->keys.size(); ++i) { const auto& v = c->items[i]; s << " " << juce::String (c->keys[i]) << "=" << (v.kind == Cbor::text ? v.string() : v.kind == Cbor::scalar ? juce::String (v.num (0), 3) : "{" + juce::String ((int) v.items.size()) + "}"); } return s; };
        juce::StringArray now;
        for (int i = 0; i < 10; ++i)
            if (auto* m = state.root.get ("LFO" + juce::String (i)))
                if (auto* pp = m->get ("plainParams"); pp != nullptr && ! pp->keys.empty()) { juce::String path; if (auto* q = m->get ("pathData")) path = dump (q); now.add ("lfo " + juce::String (i + 1) + ":" + dump (pp) + (path.isNotEmpty() ? ", path:" + path : juce::String())); }
        for (int i = 0; i < 5; ++i) if (const auto d = state.str ("RoutingSlot" + juce::String (i), "kParamRoutingDest"); d.isNotEmpty()) now.add ("route " + juce::String (i) + ": " + d);
        for (auto& m : mods()) now.add ("mod " + juce::String (m.slot + 1) + ": " + juce::String (m.source) + " > " + m.type + juce::String (m.module) + " " + m.name + " #" + juce::String (m.param));
        for (int i = 0; i < state.fxCount(); ++i)
        {
            auto* e = state.fxList()->items[(size_t) i].get (SerumState::fxKey (state.fxType (i)));
            now.add ("fx " + juce::String (i) + " type " + juce::String (state.fxType (i)) + ":" + dump (e != nullptr ? e->get ("plainParams") : nullptr));
            if (auto* r = state.view.get ("FXRack0")) { if (auto* l = r->get ("FX"); l != nullptr && (size_t) i < l->items.size()) now.add ("fx " + juce::String (i) + " defaults:" + dump (l->items[(size_t) i].get ("defaultPlainValues"))); }
        }
        if (auto* r = state.viewOk ? state.view.get ("FXRack0") : nullptr)
            if (auto* x = r->get ("proxyParams")) for (size_t i = 0; i < x->keys.size(); ++i) now.add ("fx link " + juce::String (x->keys[i]) + ":" + dump (&x->items[i]) + " '" + nameOf (at (17000000 + juce::String (x->keys[i]).getIntValue())) + "'");
        for (auto& l : now) if (! told.contains (l) && told.size() < 400) { told.add (l); log ("serum: " + l); }
    }

private:
    // ---- εικόνες ----
    void drawItems (juce::Graphics& g, const juce::Font& font) const
    {
        static const char* n[] = { "A", "B", "C", "S", "N" };
        float x = 470.0f;
        for (int i = 4; i >= 0; --i)
        {
            const bool shown = i < 3 ? i == item : item == 3, lit = on (i == 3 ? 4 : i == 4 ? 3 : i);
            g.setColour (lit ? cLed : juce::Colour (0xff3a4a4d)); g.fillEllipse (x - 5.0f, 49.5f, 5.0f, 5.0f);
            text (g, font, x - 8.0f, 56.0f, 12.0f, n[i], shown ? juce::Colours::white : juce::Colour (0xff64757d), 1);
            x -= 25.0f;
        }
    }
    void drawLeft (juce::Graphics& g, const juce::Font& font) const
    {
        const int t = type();
        const float a = on (item) ? 1.0f : 0.35f;     // κλειστός oscillator: αχνός
        if (t == wavetable) drawTable (g, font, a);
        else if (t == spectral) drawSpectrum (g, a);
        else if (t == multisample)
        {
            for (int r = 0; r < 4; ++r) for (int c = 0; c < 8; ++c)
            { g.setColour (cGreen.withAlpha (a * (0.75f - 0.15f * (float) r))); g.fillRoundedRectangle (10.0f + (float) c * 57.6f, 72.0f + (float) r * 38.0f, 53.0f, 34.0f, 4.0f); }
        }
        else
        {
            g.setColour (cWave.withAlpha (a));
            juce::Path p;
            for (int s = 1; s >= -1; s -= 2)
                for (int i = 0; i <= 230; ++i)
                {
                    const float u = (float) (s > 0 ? i : 230 - i) / 230.0f, h = (0.95f * std::exp (-u * 2.6f) + 0.3f * std::exp (-((u - 0.42f) / 0.12f) * ((u - 0.42f) / 0.12f))) * (0.55f + 0.45f * std::abs (std::sin (u * 61.0f)));
                    const juce::Point<float> q (10.0f + 460.0f * u, 148.0f - (float) s * 72.0f * h);
                    if (s > 0 && i == 0) p.startNewSubPath (q); else p.lineTo (q);
                }
            p.closeSubPath(); g.fillPath (p);
            if (t == granular)
                for (int i = 0; i < 13; ++i) { const float h = 74.0f * std::exp (-std::pow (((float) i - 6.0f) / 3.6f, 2.0f)) + 3.0f; g.setColour (juce::Colour (0xffe6eef5).withAlpha (a)); g.fillRect (174.0f + (float) i * 22.0f, 148.0f - h, 2.5f, 2.0f * h); }
        }
        static const char* names[] = { "WAVETABLE", "MULTISAMPLE", "SAMPLE", "GRANULAR", "SPECTRAL" };
        text (g, font, 14.0f, 61.0f, 15.0f, names[juce::jlimit (0, 4, t)], cPanel, -1);
    }
    void drawTable (juce::Graphics& g, const juce::Font& font, float alpha) const
    {
        const auto path = shownWave();
        const auto& s = const_cast<SerumWaves&> (tables).shape (path);
        if (! s.ok) { text (g, font, 240.0f, 150.0f, 20.0f, path.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false), cPanel, 0); return; }
        const int n = (int) s.lines.size();
        auto line = [&] (float f, const std::vector<float>& d, const std::vector<float>* d2, float mix, float closed) -> juce::Path
        {
            juce::Path p;
            for (size_t i = 0; i < d.size(); ++i)
            {
                const float u = (float) i / (float) (d.size() - 1), v = d2 != nullptr ? d[i] + ((*d2)[i] - d[i]) * mix : d[i];
                const juce::Point<float> q (14.0f + 310.0f * u + 142.0f * f, 190.0f - 80.0f * f + 8.0f * u * (1.0f - f) - v * 32.0f);
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
            }
            juce::ignoreUnused (closed);
            return p;
        };
        const int shown = juce::jmin (n, 14);
        for (int k = shown - 1; k >= 0; --k)
        {
            const float f = shown > 1 ? (float) k / (float) (shown - 1) : 0.0f;
            const auto p = line (f, s.lines[(size_t) juce::roundToInt (f * (float) (n - 1))], nullptr, 0.0f, 0.0f);
            auto fill = p; fill.closeSubPath();
            g.setColour (cGreen.withAlpha (0.08f * alpha)); g.fillPath (fill);
            g.setColour (cGreen.withAlpha (0.6f * alpha)); g.strokePath (p, round (1.6f));
        }
        auto* pos = at (base (item) + 39);
        const float f = n > 1 && pos != nullptr ? juce::jlimit (0.0f, 1.0f, pos->getValue()) : 0.0f, fr = f * (float) (n - 1);
        const int i0 = juce::jmin (n - 1, (int) fr), i1 = juce::jmin (n - 1, i0 + 1);
        g.setColour (cYellow.withAlpha (alpha));
        g.strokePath (line (f, s.lines[(size_t) i0], &s.lines[(size_t) i1], fr - (float) i0, 0.0f), round (4.0f));
    }
    void drawSpectrum (juce::Graphics& g, float a) const
    {
        juce::Random r (7);
        for (int y = 0; y < 15; ++y) for (int x = 0; x < 46; ++x)
        { g.setColour (cWave.withAlpha (a * juce::jlimit (0.03f, 0.8f, (float) y / 15.0f * (1.0f - (float) x / 60.0f) * (0.35f + 0.65f * r.nextFloat())))); g.fillRect (10.0f + (float) x * 10.0f, 72.0f + (float) y * 10.0f, 9.5f, 9.5f); }
    }
    void drawRight (juce::Graphics& g) const          // οι φωνές του unison σαν κορυφές
    {
        const int b = base (item);
        auto val = [this] (int id, float d) { auto* p = at (id); return p != nullptr ? p->getValue() : d; };
        auto* up = at (b + 24);
        const int n = up != nullptr ? juce::jlimit (1, 16, juce::jmax (1, up->getText (up->getValue(), 8).getIntValue())) : 1;
        const float det = val (b + 26, 0.5f), blend = val (b + 27, 0.75f), lev = juce::jmax (0.02f, val (b + 1, 0.75f)), alpha = on (item) ? 1.0f : 0.35f;
        const float spread = n > 1 ? 160.0f * std::sqrt (det) : 0.0f, w = n > 7 ? 34.0f : n > 1 ? 52.0f : 70.0f, mid = (float) (n - 1) * 0.5f;
        for (int pass = 0; pass < 2; ++pass)
            for (int v = 0; v < n; ++v)
            {
                const float o = (float) v - mid;
                const bool centre = std::abs (o) < 0.6f;
                if (centre != (pass == 1)) continue;
                const float x0 = 240.0f + (n > 1 ? o / mid * spread : 0.0f), h = 165.0f * lev * (centre ? 1.0f : 0.15f + 0.85f * blend);
                juce::Path p;
                for (int i = 0; i <= 80; ++i) { const float z = (float) (i - 40) / 40.0f; const juce::Point<float> q (x0 + z * w, 228.0f - h * std::exp (-9.0f * z * z)); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); }
                const auto c = centre ? cYellow : cGreen;
                auto fill = p; fill.closeSubPath();
                g.setColour (c.withAlpha (alpha * 0.28f)); g.fillPath (fill);
                g.setColour (c.withAlpha (alpha)); g.strokePath (p, round (centre ? 4.0f : 3.0f));
            }
    }
    void drawSub (juce::Graphics& g) const
    {
        auto* sh = knob (0).prm;
        const int cur = sh != nullptr ? juce::jlimit (0, 5, juce::roundToInt (sh->getValue() * 5.0f)) : -1;
        const float a = on (4) ? 1.0f : 0.45f;
        const float pts[6][10] = { {}, { 0, 0, .12f, 1, .4f, 1, .6f, -1, .88f, -1 }, { 0, 0, .25f, 1, .75f, -1, 1, 0, 1, 0 }, { 0, 1, .99f, -1, 1, 1, 1, 1, 1, 1 }, { 0, 1, .5f, 1, .5f, -1, .99f, -1, 1, 1 }, { 0, 1, .25f, 1, .25f, -1, .99f, -1, 1, 1 } };
        for (int i = 0; i < 6; ++i)
        {
            const juce::Rectangle<float> r (14.0f + (float) (i % 3) * 153.0f, 68.0f + (float) (i / 3) * 80.0f, 146.0f, 74.0f);
            const bool s = i == cur;
            g.setColour (s ? juce::Colour (0xff3c4f4e) : cIdle); g.fillRoundedRectangle (r, 6.0f);
            if (s) { g.setColour (cPanel); g.drawRoundedRectangle (r, 6.0f, 2.5f); }
            juce::Path p;
            auto pt = [&r] (float u, float v) { return juce::Point<float> (r.getX() + 23.0f + 100.0f * u, r.getCentreY() - 22.0f * v); };
            if (i == 0) for (int k = 0; k <= 40; ++k) { const auto q = pt ((float) k / 40.0f, std::sin (juce::MathConstants<float>::twoPi * (float) k / 40.0f)); if (k == 0) p.startNewSubPath (q); else p.lineTo (q); }
            else { for (int k = 0; k < 5; ++k) { const auto q = pt (pts[i][k * 2], pts[i][k * 2 + 1]); if (k == 0) p.startNewSubPath (q); else p.lineTo (q); } if (i == 1) p.lineTo (pt (1.0f, 0.0f)); }
            g.setColour ((s ? cLed : cGreen.withAlpha (0.7f)).withMultipliedAlpha (a)); g.strokePath (p, round (s ? 5.0f : 3.0f));
        }
    }
    void drawNoise (juce::Graphics& g) const
    {
        const auto& s = const_cast<SerumWaves&> (noises).shape (shownWave());
        g.setColour (cNoise.withAlpha (on (3) ? 1.0f : 0.4f));
        juce::Path p;
        for (int i = 0; i < 230; ++i)
        {
            const float h = s.ok && i < (int) s.peaks.size() ? s.peaks[(size_t) i] : 0.0f;
            p.addRectangle (10.0f + (float) i * 2.0f, 148.0f - 74.0f * h - 1.0f, 2.0f, 148.0f * h + 2.0f);
        }
        g.fillPath (p);
    }
    void drawList (juce::Graphics& g, const juce::Font& font) const
    {
        const auto& lib = library();
        juce::StringArray rows; juce::String head; int cur = 0;
        if (listMode == types) { rows = { "WAVETABLE", "MULTISAMPLE", "SAMPLE", "GRANULAR", "SPECTRAL" }; cur = typeSel; head = "TYPE"; }
        else
        {
            if (sel < 0 || sel >= (int) lib.list.size()) return;
            const int a = lib.first (sel), e = lib.last (sel), top = juce::jlimit (a, juce::jmax (a, e - 4), sel - 2);
            for (int i = top; i <= juce::jmin (e, top + 4); ++i) rows.add (lib.list[(size_t) i].name);
            cur = sel - top;
            head = lib.list[(size_t) sel].folder.fromLastOccurrenceOf ("/", false, false);
            juce::Path p;
            p.startNewSubPath (26.0f, 52.0f); p.lineTo (16.0f, 60.0f); p.lineTo (26.0f, 68.0f);
            p.startNewSubPath (454.0f, 52.0f); p.lineTo (464.0f, 60.0f); p.lineTo (454.0f, 68.0f);
            g.setColour (cPanel); g.strokePath (p, round (4.0f));
        }
        text (g, font, 240.0f, 66.0f, 20.0f, head, juce::Colours::white, 0);
        for (int i = 0; i < rows.size(); ++i)
        {
            const int y = 82 + i * 29;
            if (i == cur) { g.setColour (cPanel); g.fillRoundedRectangle (4.0f, (float) y, 472.0f, 28.0f, 5.0f); }
            g.setColour (i == cur ? cInk : juce::Colour (0xffc9d6df)); g.setFont (sized (font, 20.0f));
            g.drawText (rows[i], 24, y, 440, 28, juce::Justification::centredLeft, true);
        }
    }

    juce::AudioProcessor* proc = nullptr;
    std::map<int, Param*> ids;
    SerumState state;
    juce::StringArray named;
    juce::String typeName;
    std::array<int, 3> sets {};
    std::array<int, 6> subs {};                       // τι φαίνεται σε κάθε σελίδα (FILTER 1 / 2 / πού πάει, ENV, LFO, ζευγάρι FX)
    std::array<float, 8> acc {};
    juce::StringArray filters, told;
    std::vector<Edit> edits;
    std::map<int, float> before;
    mutable std::vector<SerumState::Mod> modList;
    mutable int modsRev = -1;
    size_t stamp = 0;
    int page = 0, pressed = -1, fset = 0, lset = 0, pick = -1, pickScreen = 0, armed = 0, armedKnob = -1, touched = -1, rev = 0;
    juce::uint32 armedAt = 0;
    int item = 0, listMode = none, sel = -1, typeSel = 0, lastKnob = -1;
    juce::uint32 lastRead = 0, pressAt = 0, touchAt = 0, pendingAt = 0, listAt = 0, lastKnobAt = 0;
    double readMs = 0;
    bool scanned = false, complained = false;
};
}
