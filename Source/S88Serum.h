#pragma once
// Οι σελίδες του Serum 2 στις δύο οθόνες του S88 (στρώση plugin, κουμπί PLUG-IN). Πρώτη σελίδα: OSC (A, B, C, SUB + NOISE).
//   κουμπί OSC: επόμενο (A, B, C, SUB + NOISE), κρατημένο = ο oscillator ανοίγει / κλείνει
//   5ο knob: βελάκι, ένα άγγιγμα αλλάζει τις τρεις παραμέτρους δίπλα του
//   encoder: γύρισμα = wave, κλίση αριστερά / δεξιά = φάκελος, πάτημα = τύπος του oscillator
// Οι παράμετροι βρίσκονται με το VST3 id τους (A = 1000000, B = 1001000, C = 1002000, NOISE = 1003000, SUB = 1004000)· όσες αλλάζουν με τον τύπο, με το όνομά τους.
#include "SerumState.h"
#include "SerumWaves.h"
#include <functional>

namespace flow
{
struct S88Serum
{
    using Param = juce::AudioProcessorParameter;
    enum Type { wavetable, multisample, sample, granular, spectral };
    struct Knob { juce::String label; Param* prm = nullptr; bool arrow = false; };

    std::function<void (const juce::String&)> log = [] (const juce::String&) {};
    std::function<void()> changed = [] {};            // ο ήχος άλλαξε με νέα κατάσταση
    SerumWaves tables { "Tables" }, noises { "Noises" };

    static bool isSerum (const juce::String& name) { return name.removeCharacters (" ").equalsIgnoreCase ("Serum2"); }
    bool usable() const { return ids.count (1000000) != 0; }   // αλλιώς μένουν οι κοινές σελίδες παραμέτρων

    void attach (juce::AudioProcessor* p)
    {
        if (p == proc) return;
        proc = p; ids.clear(); state = {}; lastRead = 0; item = 0; sets = {}; listMode = none; pendingAt = 0; pressAt = 0; touchAt = 0; named.clear();
        if (p == nullptr) return;
        for (auto* q : p->getParameters())
            if (auto* h = dynamic_cast<juce::HostedAudioProcessorParameter*> (q))
                if (const int id = h->getParameterID().getIntValue(); id > 0 || h->getParameterID() == "0") ids[id] = q;
        if (! scanned) { scanned = true; rescan (SerumWaves::defaultRoot()); }
        log ("serum: " + juce::String ((int) ids.size()) + " parameters by id" + (ids.count (1000000) == 0 ? ", OSC A NOT found" : ""));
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
        if (i != 0) return;                           // οι υπόλοιπες σελίδες δεν έχουν γραφτεί ακόμη
        const auto now = juce::Time::getMillisecondCounter();
        if (down) { pressAt = now; return; }
        if (pressAt == 0) return;
        const bool held = now - pressAt >= 400;
        pressAt = 0;
        if (held)
        {
            if (item < 3) if (auto* e = at (base (item))) e->setValueNotifyingHost (e->getValue() >= 0.5f ? 0.0f : 1.0f);
            return;
        }
        flush();
        item = (item + 1) % 4; listMode = none;
        refresh();
    }
    void touch (int k, bool down)
    {
        if (k != 4 || item > 2 || ! hasArrow()) return;
        const auto now = juce::Time::getMillisecondCounter();
        if (down) { touchAt = now; return; }
        if (touchAt != 0 && now - touchAt < 300) sets[(size_t) item] ^= 1;
        touchAt = 0;
    }
    void turned (int k)                               // μετά από κάθε αλλαγή τιμής
    {
        if (k == 4) touchAt = 0;
        lastKnob = k; lastKnobAt = juce::Time::getMillisecondCounter();
        if (item == 3 && (k == 3 || k == 7))          // SUB / NOISE: η ένταση ανοίγει, το 0 κλείνει
        {
            auto* l = at (base (k == 3 ? 4 : 3) + 1); auto* e = at (base (k == 3 ? 4 : 3));
            if (l == nullptr || e == nullptr) return;
            const bool on = l->getValue() > 0.0005f;
            if (on != (e->getValue() >= 0.5f)) e->setValueNotifyingHost (on ? 1.0f : 0.0f);
        }
    }
    void encoder (int d)
    {
        if (listMode == types) { typeSel = juce::jlimit (0, 4, typeSel + (d > 0 ? 1 : -1)); arm(); return; }
        browse ([d] (const SerumWaves& w, int i) { return w.step (i, d > 0 ? 1 : -1); });
    }
    void folder (int d)
    {
        if (listMode == types) return;
        browse ([d] (const SerumWaves& w, int i) { return w.stepFolder (i, d); });
    }
    void encoderPush()
    {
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
        if (listMode != none && pendingAt == 0 && now - listAt >= (listMode == types ? 4000u : 1500u)) listMode = none;
        const auto n = item < 3 ? nameOf (at (base (item) + 39)) : juce::String();
        if (proc != nullptr && listMode == none && (n != typeName || now - lastRead > (readMs > 15.0 ? 15000u : 3000u))) { typeName = n; refresh(); }
    }
    // ---- τα 8 knobs ----
    bool hasArrow() const { const int t = type(); return item < 3 && (t == wavetable || t == granular); }
    Knob knob (int k) const
    {
        if (proc == nullptr || k < 0 || k > 7) return {};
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
        if (k.prm == nullptr) return "-";
        auto s = k.prm->getText (k.prm->getValue(), 32).upToFirstOccurrenceOf ("[", false, false).trim();
        if ((k.label == "OCT" || k.label == "SEM" || k.label == "PAN") && s.containsOnly ("0123456789") && s.getIntValue() > 0) s = "+" + s;
        return s;
    }
    juce::String sig() const
    {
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
        g.setColour (cDisplay); g.fillRect (0, 0, 480, 272);
        g.setColour (cBox); g.fillRect (0, 0, 480, 38);
        static const char* tabs[] = { "OSC", "FILTER", "ENV", "LFO", "FX", "MACRO", "", "" };
        for (int i = 0; i < 4; ++i)
        {
            const int n = screen * 4 + i;
            const float x = (float) i * 120.0f + 4.0f;
            g.setColour (n == 0 ? cPanel : cIdle); g.fillRoundedRectangle (x, 5.0f, 112.0f, 28.0f, 6.0f);
            if (n == 0) { g.setColour (cLed); g.fillRoundedRectangle (x + 10.0f, 13.0f, 12.0f, 12.0f, 3.0f); }
            text (g, font, x + 56.0f, 25.0f, 17.0f, tabs[n], n == 0 ? cInk : cPanel.withAlpha (0.55f), 0);
        }
        if (screen == 0) { if (item == 3) drawSub (g); else drawLeft (g, font); drawItems (g, font); }
        else if (listMode != none) drawList (g, font);
        else if (item == 3) { drawNoise (g); text (g, font, 14.0f, 61.0f, 15.0f, "NOISE", cPanel, -1); }
        else drawRight (g);

        g.setColour (cPanel); g.fillRect (0, 232, 480, 40);
        for (int i = 0; i < 4; ++i)
        {
            const auto k = knob (screen * 4 + i);
            const float x = (float) i * 120.0f + 4.0f;
            g.setColour (k.arrow ? cIdle : cBox); g.fillRoundedRectangle (x, 237.0f, 112.0f, 30.0f, 5.0f);
            if (k.arrow)
            {
                juce::Path p;
                for (float a : { 26.0f, 38.0f }) { p.startNewSubPath (x + a, 245.0f); p.lineTo (x + a + 8.0f, 252.0f); p.lineTo (x + a, 259.0f); }
                g.setColour (cYellow); g.strokePath (p, round (3.5f));
                for (int s = 0; s < 2; ++s) { g.setColour (s == sets[(size_t) item] ? cYellow : cPanel); g.fillEllipse (x + 67.0f + (float) s * 16.0f, 247.0f, 10.0f, 10.0f); }
                continue;
            }
            const auto lf = sized (font, 15.0f);
            text (g, font, x + 6.0f, 258.0f, 15.0f, k.label, k.prm != nullptr ? juce::Colour (0xffc9d6df) : cPanel, -1);
            const auto v = value (k);
            const float room = 112.0f - 6.0f - 7.0f - 6.0f - width (lf, k.label), w = width (sized (font, 22.0f), v);
            text (g, font, x + 105.0f, 259.0f, w > room ? juce::jmax (11.0f, 22.0f * room / w) : 22.0f, v, k.prm != nullptr ? cValue : cPanel, 1);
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
                       cLed { 0xff61d727 }, cYellow { 0xfffffd38 }, cGreen { 0xff5fae7c }, cWave { 0xff6fbf4b }, cNoise { 0xffa9dccb };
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
        readMs = ms() - t0;
        lastRead = juce::Time::getMillisecondCounter();
        if (! state.ok && (before || ! complained)) { complained = true; log ("serum: cannot read the state (" + state.error + "), " + juce::String ((int) b.getSize()) + " bytes"); }
        describe (b.getSize());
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
    int item = 0, listMode = none, sel = -1, typeSel = 0, lastKnob = -1;
    juce::uint32 lastRead = 0, pressAt = 0, touchAt = 0, pendingAt = 0, listAt = 0, lastKnobAt = 0;
    double readMs = 0;
    bool scanned = false, complained = false;
};
}
