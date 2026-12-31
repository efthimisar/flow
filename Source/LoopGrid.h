#pragma once
// Loop view: 6 στήλες (τα blocks του ενεργού set, πάνω από τα 6 πετάλια έντασης) × 8 γραμμές πλακιδίων, δεξιά ▶ 1-8.
// Ζωγραφίζει και ελέγχει μόνο· όλη η λογική είναι στην Engine (pressTile, launchRow, pressRec), ώστε το Maschine Jam να καλεί τα ίδια.
#include "Engine.h"
#include "HobbyStyle.h"

namespace flow
{
class LoopGrid
{
public:
    using Hot = std::vector<std::pair<juce::Rectangle<float>, std::function<void()>>>;
    LoopGrid (Engine& e) : engine (e) {}

    std::function<juce::String (int)> blockName;
    std::function<void (int)> onRow;           // ▶ γραμμής
    std::function<int()> pendingRow;           // σκηνή που περιμένει (-1 καμία)
    std::function<void (int)> onSet, onTile;   // set 0/1 · block του πλακιδίου που πατήθηκε

    // σχεδιασμένο σε 1400 × 657· απλώνεται στο πραγματικό μέγεθος
    struct Geo
    {
        float kx, ky, s;
        // διάταξη Maschine Jam: πάνω τα 1-8, στη μέση 8 × 8 pads, κάτω η σειρά A-H (6 blocks και η εναλλαγή set στις θέσεις G-H)
        juce::Rectangle<float> tile (int c, int r) const { return { (68.0f + 162.0f * (float) c) * kx, (124.0f + 59.0f * (float) r) * ky, 152.0f * kx, 52.0f * ky }; }
        juce::Rectangle<float> row (int r) const        { return { (68.0f + 162.0f * (float) r) * kx, 70.0f * ky, 152.0f * kx, 38.0f * ky }; }
        juce::Rectangle<float> group (int c) const      { return { (68.0f + 162.0f * (float) c) * kx, 602.0f * ky, 152.0f * kx, 36.0f * ky }; }
        juce::Rectangle<float> set (int i) const        { return group (setSize + i); }
    };
    static Geo geo (juce::Rectangle<int> r) { const float kx = (float) r.getWidth() / 1400.0f, ky = (float) r.getHeight() / 657.0f; return { kx, ky, juce::jmin (kx, ky) }; }

    void paint (juce::Graphics& g, juce::Rectangle<int> area, juce::Typeface::Ptr face, juce::Colour (*light) (int), Hot& hot)
    {
        refresh();
        const Geo q = geo (area);
        const float fs = juce::jmax (0.62f, q.s);
        const juce::Colour dark (0xff262220), base (0xff2d2926), white (0xfff3f4f6), dim (0xff968e86), faint (0xff5a514a), panel (0xff3a332e);
        const int set = juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load());
        const bool blink = ((juce::Time::getMillisecondCounter() / 250) & 1) != 0;
        const double now = engine.beatPosOut.load();
        auto font = [&] (float h) { return hobby::makeFont (face, h * fs); };

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const auto ub = (size_t) b;
            const bool act = engine.active[ub].load() != 0;
            const juce::Colour col = light (b);
            const auto gr = q.group (c);
            const float d = 28.0f * fs;
            const juce::Rectangle<float> dot (gr.getX(), gr.getCentreY() - d * 0.5f, d, d);
            g.setColour (act ? col : base.brighter (0.1f)); g.fillEllipse (dot);
            g.setColour (act ? dark : faint); g.setFont (font (18.0f).boldened());
            g.drawText (juce::String (b + 1), dot, juce::Justification::centred, false);
            if (act && blockName)
            {
                g.setColour (juce::Colour (0xffe6e0d8)); g.setFont (font (18.0f));
                g.drawText (blockName (b), dot.withX (dot.getRight() + 8.0f * q.kx).withRight (gr.getRight()), juce::Justification::centredLeft, true);
            }

            const int live = engine.liveRow[ub].load(), pend = engine.rowPend[ub].load(), st = engine.loopStateOut[ub].load();
            const bool pendRec = engine.rowPendRec[ub].load() != 0;
            for (int r = 0; r < numRows; ++r)
            {
                const auto t = q.tile (c, r);
                paintTile (g, t, q, fs, face, { b, r, act, live == r, pend == r, pendRec, st, blink, now }, col);
                if (act) hot.push_back ({ t.expanded (4.0f * q.kx, 3.0f * q.ky), [this, b, r] { engine.pressTile (b, r); if (onTile) onTile (b); } });
            }
        }

        for (int c = setSize; c < 8; ++c)   // G-H: δεν έχουν block
            for (int r = 0; r < numRows; ++r) { g.setColour (base.withAlpha (0.45f)); g.fillRoundedRectangle (q.tile (c, r), 9.0f * q.s); }

        const int wait = pendingRow ? pendingRow() : -1, cur = engine.sceneIndexNow.load();
        for (int r = 0; r < numRows; ++r)   // 1-8 πάνω, όπως στο Jam. Το κάθε ένα βάζει τη ΣΕΙΡΑ του, γι' αυτό ο ίδιος αριθμός φαίνεται και αριστερά της
        {
            bool any = false;
            for (int b = 0; b < numBlocks && ! any; ++b) any = engine.active[(size_t) b].load() != 0 && engine.tileHasLoop (b, r);
            const auto t = q.row (r);
            const float cr = 8.0f * q.s;
            const bool on = any && (r == wait ? blink : r == cur && wait < 0);
            g.setColour (on ? white : any ? panel : base); g.fillRoundedRectangle (t, cr);
            g.setColour (on ? dark : any ? white : faint); g.setFont (font (20.0f).boldened());
            g.drawText (juce::String (r + 1), t, juce::Justification::centred, false);
            const auto t0 = q.tile (0, r);
            g.setColour (any && r == cur ? white : any ? dim : faint); g.setFont (font (18.0f).boldened());
            g.drawText (juce::String (r + 1), t0.withX (34.0f * q.kx).withWidth (22.0f * q.kx), juce::Justification::centred, false);
            if (any) hot.push_back ({ t.expanded (4.0f * q.kx, 6.0f * q.ky), [this, r] { if (onRow) onRow (r); } });
        }

        for (int i = 0; i < numBlocks / setSize; ++i)   // 1–6 / 7–12: το ίδιο set με το sustain, άρα πλήκτρα και πετάλια πάνε μαζί
        {
            const auto t = q.set (i);
            if (i == set) { g.setColour (white); g.fillRoundedRectangle (t, 8.0f * q.s); }
            g.setColour (i == set ? dark : dim); g.setFont (font (16.0f).boldened());
            g.drawText (juce::String (i * setSize + 1) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String ((i + 1) * setSize), t, juce::Justification::centred, false);
            hot.push_back ({ t.expanded (1.0f, 6.0f * q.ky), [this, i] { if (onSet) onSet (i); } });
        }
    }

private:
    Engine& engine;
    std::array<std::array<TileInfo, numRows>, numBlocks> tiles;
    int seenVer = -1, seenChange = -1;
    juce::uint32 seenMs = 0;

    // οι νότες διαβάζονται ξανά μόνο όταν κάτι άλλαξε: όλα όταν αλλάζει πλακίδιο, αλλιώς μόνο οι ζωντανές και το πολύ 4 φορές το δευτερόλεπτο
    void refresh()
    {
        const int ver = engine.slotVer.load(), ch = engine.changeCount.load();
        const auto ms = juce::Time::getMillisecondCounter();
        const bool all = ver != seenVer;
        if (! all && (ch == seenChange || ms - seenMs < 250)) return;
        seenVer = ver; seenChange = ch; seenMs = ms;
        for (int b = 0; b < numBlocks; ++b)
            for (int r = 0; r < numRows; ++r)
                if (all || engine.liveRow[(size_t) b].load() == r) engine.getTile (b, r, tiles[(size_t) b][(size_t) r]);
    }

    static void triangle (juce::Graphics& g, juce::Point<float> c, float h)
    {
        juce::Path p; p.addTriangle (c.x - h * 0.8f, c.y - h, c.x + h, c.y, c.x - h * 0.8f, c.y + h);
        g.fillPath (p);
    }

    struct Cell { int b, r; bool act, live, pend, pendRec; int st; bool blink; double now; };
    void paintTile (juce::Graphics& g, juce::Rectangle<float> t, const Geo& q, float fs, juce::Typeface::Ptr face, const Cell& x, juce::Colour col)
    {
        const auto ub = (size_t) x.b;
        const juce::Colour dark (0xff262220), base (0xff2d2926), white (0xfff3f4f6);
        const float cr = 9.0f * q.s;
        const bool loop = x.act && engine.tileHasLoop (x.b, x.r);
        const bool rec = x.live && x.st == loopRec, over = x.live && x.st == loopOver;
        const bool stopped = engine.loopsStopped.load() != 0 || engine.loopStoppedOut[ub].load() != 0;
        const bool playing = loop && x.live && ! stopped && (x.st == loopPlay || over);
        const bool leaving = playing && engine.loopStopPendOut[ub].load() != 0;
        const bool pad = x.act && engine.padBlock.load() == x.b && engine.padRow.load() == x.r;
        const juce::Rectangle<float> num (t.withTrimmedLeft (t.getWidth() * 0.78f).withTrimmedRight (13.0f * q.kx));
        const juce::Point<float> right (t.getRight() - 21.0f * q.kx, t.getCentreY());
        auto fill = [&] (juce::Colour c) { g.setColour (c); g.fillRoundedRectangle (t, cr); };
        auto dot = [&] (juce::Point<float> c, float rad, juce::Colour k) { g.setColour (k); g.fillEllipse (c.x - rad, c.y - rad, 2.0f * rad, 2.0f * rad); };
        auto bars = [&] (juce::Colour c, double beats)
        {
            g.setColour (c); g.setFont (hobby::makeFont (face, 18.0f * fs).boldened());
            g.drawText (juce::String (juce::roundToInt (juce::jmax (1.0, beats / beatsPerBar))), num, juce::Justification::centredRight, false);
        };
        auto notes = [&] (juce::Colour c)
        {
            g.setColour (c);
            const float x0 = t.getX() + 14.0f * q.kx, w = t.getWidth() - 62.0f * q.kx, h = juce::jmax (2.0f, 4.5f * q.ky), y0 = t.getY() + 9.0f * q.ky, hh = t.getHeight() - 18.0f * q.ky - h;
            for (const auto& n : tiles[ub][(size_t) x.r].notes)
            {
                const float nx = juce::jlimit (0.0f, 1.0f, n.x);
                g.fillRoundedRectangle (x0 + nx * w, y0 + n.y * hh, juce::jmax (2.0f, juce::jmin (n.w, 1.0f - nx) * w - 1.0f), h, h * 0.5f);
            }
        };

        if (rec || (x.pend && x.pendRec) || (x.live && x.act && engine.startFromOut[ub].load() >= 0.0))
        {
            const double from = engine.recStartBeatOut[ub].load();
            fill (rec || x.blink ? hobby::kRed : base);
            if (rec && from >= 0.0 && x.now > from) bars (white, std::ceil ((x.now - from) / beatsPerBar) * beatsPerBar);
            dot (t.getCentre(), 8.0f * fs, rec || x.blink ? white : hobby::kRed);
            return;
        }
        if (pad) { fill (white); dot (t.getCentre(), 8.0f * fs, hobby::kRed); return; }
        if (! loop) { fill (base); if (x.act) dot (t.getCentre(), 3.0f * fs, juce::Colour (0xff5a514a)); return; }

        const double beats = tiles[ub][(size_t) x.r].beats;
        if (playing && ! (leaving && x.blink))
        {
            fill (col);
            const double L = engine.loopBeatsOut[ub].load(), a = engine.loopAnchorOut[ub].load();
            if (L > 0.0)
            {
                const float ph = (float) (std::fmod (std::fmod (x.now - a, L) + L, L) / L), px = t.getX() + ph * t.getWidth();
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    g.reduceClipRegion (t.withRight (px).getSmallestIntegerContainer());
                    g.setColour (juce::Colours::white.withAlpha (0.22f)); g.fillRoundedRectangle (t, cr);
                }
                notes (dark.withAlpha (0.75f));
                g.setColour (juce::Colours::white); g.fillRect (juce::jmin (px, t.getRight() - 3.0f), t.getY(), 3.0f * juce::jmax (0.7f, q.s), t.getHeight());
            }
            if (over) dot (right, 7.0f * fs, hobby::kRed); else bars (dark, L);   // overdub: κόκκινη τελεία στη θέση του αριθμού
            return;
        }
        fill (base); fill (col.withAlpha (x.pend ? 0.30f : 0.20f));
        notes (col.withAlpha (x.pend ? 0.9f : 0.75f));
        if (x.pend)
        {
            juce::Path p, d; p.addRoundedRectangle (t.reduced (1.5f), cr);
            const float dash[2] { 9.0f * q.s, 6.0f * q.s };
            juce::PathStrokeType (3.0f * juce::jmax (0.6f, q.s)).createDashedStroke (d, p, dash, 2);
            g.setColour (col.withAlpha (x.blink ? 1.0f : 0.35f)); g.fillPath (d);
            g.setColour (white); triangle (g, right, 8.0f * fs);
        }
        else bars (col, beats);
    }
};
}
