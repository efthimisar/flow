#pragma once
// Loop view: 6 στήλες (τα blocks του ενεργού set, πάνω από τα 6 πετάλια έντασης) × 8 γραμμές πλακιδίων, δεξιά ▶ και ■ των σκηνών 1-8.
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
        juce::Rectangle<float> tile (int c, int r) const { return { (40.0f + 202.0f * (float) c) * kx, (122.0f + 59.0f * (float) r) * ky, 192.0f * kx, 52.0f * ky }; }
        juce::Rectangle<float> row (int r) const        { return { 1252.0f * kx, (122.0f + 59.0f * (float) r) * ky, 58.0f * kx, 52.0f * ky }; }    // ▶ σκηνής
        juce::Rectangle<float> stop (int r) const       { return { 1317.0f * kx, (122.0f + 59.0f * (float) r) * ky, 43.0f * kx, 52.0f * ky }; }    // ■ σκηνής
        juce::Rectangle<float> set (int i) const        { return { (1252.0f + 47.0f * (float) i) * kx, 604.0f * ky, 45.0f * kx, 30.0f * ky }; }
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
        const double now = engine.heardBeatOut.load();
        auto font = [&] (float h) { return hobby::makeFont (face, h * fs); };

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const auto ub = (size_t) b;
            const bool act = engine.active[ub].load() != 0;
            const juce::Colour col = light (b);
            const auto t0 = q.tile (c, 0);
            const float d = 30.0f * fs;
            const juce::Rectangle<float> dot (t0.getX(), t0.getY() - 32.0f * q.ky - d * 0.5f, d, d);
            g.setColour (act ? col : base.brighter (0.1f)); g.fillEllipse (dot);
            g.setColour (act ? dark : faint); g.setFont (font (18.0f).boldened());
            g.drawText (juce::String (b + 1), dot, juce::Justification::centred, false);
            if (act && blockName)
            {
                g.setColour (juce::Colour (0xffe6e0d8)); g.setFont (font (19.0f));
                g.drawText (blockName (b), dot.withX (dot.getRight() + 8.0f * q.kx).withRight (t0.getRight()), juce::Justification::centredLeft, true);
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

        const int wait = pendingRow ? pendingRow() : -1;
        for (int r = 0; r < numRows; ++r)
        {
            bool any = false;
            for (int b = 0; b < numBlocks && ! any; ++b) any = engine.active[(size_t) b].load() != 0 && engine.tileHasLoop (b, r);
            const auto t = q.row (r);
            const float cr = 9.0f * q.s;
            g.setColour (any ? panel : base); g.fillRoundedRectangle (t, cr);
            if (r == wait) { g.setColour (blink ? white : dim); g.drawRoundedRectangle (t.reduced (1.5f), cr, 2.5f * q.s); }
            g.setColour (any ? white : faint);
            triangle (g, { t.getX() + t.getWidth() * 0.30f, t.getCentreY() }, 8.0f * fs);
            g.setFont (font (20.0f).boldened());
            g.drawText (juce::String (r + 1), t.withTrimmedLeft (t.getWidth() * 0.5f), juce::Justification::centred, false);
            if (any) hot.push_back ({ t.expanded (3.0f * q.kx, 3.0f * q.ky), [this, r] { if (onRow) onRow (r); } });

            // ■ σκηνής, όπως η στήλη 8 του Jam: σταματά στο μέτρο ό,τι παίζει σε αυτή τη γραμμή. Όσο περιμένει αναβοσβήνει, ξανά = ακύρωση
            const auto u = q.stop (r);
            const int on = engine.rowPlaying (r);
            g.setColour (on != 0 ? panel : base); g.fillRoundedRectangle (u, cr);
            g.setColour (on == 0 ? faint : on == 2 && ! blink ? dim : white);
            g.fillRoundedRectangle (juce::Rectangle<float> (15.0f * fs, 15.0f * fs).withCentre (u.getCentre()), 2.0f * fs);
            if (on == 2) { g.setColour (blink ? white : dim); g.drawRoundedRectangle (u.reduced (1.5f), cr, 2.5f * q.s); }
            if (any) hot.push_back ({ u.expanded (3.0f * q.kx, 3.0f * q.ky), [this, r] { engine.stopRow (r); } });
        }

        for (int i = 0; i < numBlocks / setSize; ++i)   // 1–6 / 7–12: το ίδιο set με το sustain, άρα πλήκτρα και πετάλια πάνε μαζί
        {
            const auto t = q.set (i);
            if (i == set) { g.setColour (white); g.fillRoundedRectangle (t, 8.0f * q.s); }
            g.setColour (i == set ? dark : dim); g.setFont (font (16.0f).boldened());
            g.drawText (juce::String (i * setSize + 1) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String ((i + 1) * setSize), t, juce::Justification::centred, false);
            hot.push_back ({ t.expanded (1.0f, 8.0f * q.ky), [this, i] { if (onSet) onSet (i); } });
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
        const bool rec = x.live && x.st == loopRec;
        const bool stopped = engine.loopsStopped.load() != 0 || engine.loopStoppedOut[ub].load() != 0;
        const bool playing = loop && x.live && ! stopped && x.st == loopPlay;
        const bool leaving = playing && engine.loopStopPendOut[ub].load() != 0;
        const juce::Rectangle<float> num (t.getX(), t.getY(), 34.0f * q.kx, t.getHeight());
        const juce::Point<float> right (t.getRight() - 21.0f * q.kx, t.getCentreY());
        auto fill = [&] (juce::Colour c) { g.setColour (c); g.fillRoundedRectangle (t, cr); };
        auto dot = [&] (juce::Point<float> c, float rad, juce::Colour k) { g.setColour (k); g.fillEllipse (c.x - rad, c.y - rad, 2.0f * rad, 2.0f * rad); };
        auto number = [&] (juce::Colour c)   // ποια λούπα του block είναι: 1-8 από πάνω προς τα κάτω, σε κάθε block από την αρχή
        {
            g.setColour (c); g.setFont (hobby::makeFont (face, 18.0f * fs).boldened());
            g.drawText (juce::String (x.r + 1), num, juce::Justification::centred, false);
        };
        const float x0 = t.getX() + 36.0f * q.kx, span = 146.0f * q.kx;   // η λούπα από την αρχή ως το τέλος της, δεξιά από τον αριθμό. Νότες και γραμμή στον ίδιο χώρο: η γραμμή περνά από τη νότα όταν ακούγεται
        auto notes = [&] (juce::Colour c)
        {
            g.setColour (c);
            const float w = span, h = juce::jmax (2.0f, 4.5f * q.ky), y0 = t.getY() + 9.0f * q.ky, hh = t.getHeight() - 18.0f * q.ky - h;
            for (const auto& n : tiles[ub][(size_t) x.r].notes)
            {
                const float nx = juce::jlimit (0.0f, 1.0f, n.x);
                g.fillRoundedRectangle (x0 + nx * w, y0 + n.y * hh, juce::jmax (2.0f, juce::jmin (n.w, 1.0f - nx) * w - 1.0f), h, h * 0.5f);
            }
        };

        if (rec || (x.pend && x.pendRec))
        {
            if (! rec && engine.countLeft (x.b) > beatsPerBar)   // σιωπηλή αναμονή: κόκκινο περίγραμμα και κύκλος, ακίνητα. Το 4-3-2-1 αρχίζει με το μέτρο
            {
                fill (base); number (hobby::kRed);
                g.setColour (hobby::kRed); g.drawRoundedRectangle (t.reduced (1.5f), cr, 2.5f * q.s);
                const float rad = 8.0f * fs; g.drawEllipse (t.getCentreX() - rad, t.getCentreY() - rad, 2.0f * rad, 2.0f * rad, 2.5f * fs);
                return;
            }
            const bool lit = rec ? engine.recClosing[ub].load() == 0 || x.blink : engine.countBlink (x.b);   // περιμένει: αναβοσβήνει στο beat · γράφει: σταθερό κόκκινο · κλείνει: αναβοσβήνει ως το τέλος του μέτρου
            fill (lit ? hobby::kRed : base);
            number (lit ? white : hobby::kRed);
            if (const int left = rec ? 0 : engine.countLeft (x.b); left > 0)   // 4-3-2-1
            {
                g.setColour (lit ? white : hobby::kRed); g.setFont (hobby::makeFont (face, 38.0f * fs).boldened());
                g.drawText (juce::String (left), t, juce::Justification::centred, false);
            }
            else dot (t.getCentre(), 8.0f * fs, lit ? white : hobby::kRed);
            return;
        }
        if (! loop) { fill (base); if (x.act) number (juce::Colour (0xff5a514a)); return; }

        if (playing && ! (leaving && x.blink))
        {
            fill (col);
            const double L = engine.loopBeatsOut[ub].load(), a = engine.loopAnchorOut[ub].load();
            if (L > 0.0)
            {
                const float ph = (float) (std::fmod (std::fmod (x.now - a, L) + L, L) / L), px = x0 + ph * span;
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    g.reduceClipRegion (t.withRight (px).getSmallestIntegerContainer());
                    g.setColour (juce::Colours::white.withAlpha (0.22f)); g.fillRoundedRectangle (t, cr);
                }
                notes (dark.withAlpha (0.75f));
                g.setColour (juce::Colours::white); g.fillRect (px, t.getY(), 3.0f * juce::jmax (0.7f, q.s), t.getHeight());
            }
            number (dark);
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
        number (x.pend ? white : col);
    }
};
}
