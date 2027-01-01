#pragma once
// Linear: όλο το κομμάτι από την αρχή ως τώρα, μία σειρά ανά block του ενεργού set. Χωράει πάντα ολόκληρο: 16 μέτρα, μετά 32, 64...
// Σκέτες νότες = ελεύθερο παίξιμο. Γεμάτο πλακίδιο = η λούπα τη στιγμή που γράφτηκε, αχνά = οι επαναλήψεις της. Μόνο ζωγραφίζει· τα δεδομένα είναι στο LinearTake.
#include "Engine.h"
#include "HobbyStyle.h"
#include "LoopGrid.h"

namespace flow
{
class LinearView
{
public:
    using Hot = LoopGrid::Hot;
    LinearView (Engine& e) : engine (e) {}

    std::function<juce::String (int)> blockName;
    std::function<void (int)> onSet;
    std::function<void()> onRec;                 // Rec Audio, ό,τι και το πλήκτρο A#0

    // σχεδιασμένο σε 1400 × 657, όπως το Loop view
    static constexpr float laneX = 212.0f, laneW = 1148.0f, laneY = 122.0f, laneH = 70.0f, laneStep = 79.0f;
    static juce::Rectangle<float> recRect (const LoopGrid::Geo& q) { return { 40.0f * q.kx, 22.0f * q.ky, 196.0f * q.kx, 42.0f * q.ky }; }
    static int spanBars (double beats) { int s = 16; while ((double) (s * beatsPerBar) < beats && s < 1 << 14) s *= 2; return s; }

    // όταν σταματήσει η λήψη απλώνεται σε όλο το πλάτος (ανά 4 μέτρα, τουλάχιστον 16)· λίγα ms μετά τη γραμμή του μέτρου δεν ανοίγουν νέο
    static int fitBars (double beats) { return juce::jmax (16, 4 * (int) std::ceil ((beats - 0.5) / (4.0 * beatsPerBar))); }

    // από το χρονόμετρο της οθόνης, ακόμη και όταν φαίνεται άλλη προβολή
    void poll (bool visible)
    {
        const bool was = engine.linear.isOn();
        engine.linear.poll (engine.beatPosOut.load(), [this] (int b) { return engine.liveLoopNotes (b); });
        if (was && ! engine.linear.isOn()) ++engine.changeCount;   // τελείωσε μια λήψη: να σωθεί
        // το Play παίζει αντίγραφο της τελευταίας λήψης
        const bool have = ! engine.linear.isOn() && engine.linear.length() > 0.0;
        if (! engine.linear.isOn() && pieceRev != engine.linear.revision())
        {
            pieceRev = engine.linear.revision();
            auto d = have ? std::make_shared<const LinearTake::Data> (engine.linear.snapshot()) : nullptr;
            const uint32_t changedBlocks = engine.linear.takeDirty();
            if (have && pieceTake == engine.linear.takeId()) { engine.editPiece (std::move (d), changedBlocks); ++engine.changeCount; }   // διόρθωση: συνεχίζει να παίζει, και να σωθεί
            else engine.setPiece (std::move (d), engine.linear.barOffset());
            pieceTake = engine.linear.takeId();
        }
        engine.pieceView = visible && have ? 1 : 0;
        const auto st = engine.recorder.getState();
        if (st == RecorderEngine::State::Recording) seconds = engine.recorder.getElapsedSeconds();
    }

    void paint (juce::Graphics& g, juce::Rectangle<int> area, juce::Typeface::Ptr face, juce::Colour (*light) (int), Hot& hot)
    {
        const auto q = LoopGrid::geo (area);
        const float fs = juce::jmax (0.62f, q.s);
        const juce::Colour dark (0xff262220), white (0xfff3f4f6), dim (0xff968e86), panel (0xff3a332e);
        const auto& take = engine.linear;
        const int set = juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load());
        const int span = take.isOn() ? spanBars (take.length()) : fitBars (take.length());

        // το περιεχόμενο κρατιέται σε εικόνα και ξαναζωγραφίζεται έως 10 φορές το δευτερόλεπτο (πιο αραιά σε πολύ γεμάτο κομμάτι)· η γραμμή κινείται ομαλά από πάνω
        const float k = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        juce::String sig; sig << set << '|' << span << '|' << area.getWidth() << 'x' << area.getHeight() << '|' << k << '|' << (take.isOn() ? 1 : 0);
        for (int c = 0; c < setSize; ++c) { const int b = set * setSize + c; if (engine.active[(size_t) b].load() != 0) sig << '|' << b << (blockName ? blockName (b) : juce::String()); }
        const double ms = juce::Time::getMillisecondCounterHiRes();
        const bool changed = sig != seenSig || cache.isNull();
        if (changed || ((take.isOn() || take.revision() != seenRev) && ms - seenMs >= juce::jmax (100.0, 12.0 * cost)))
        {
            const int w = juce::roundToInt ((float) area.getWidth() * k), h = juce::roundToInt ((float) area.getHeight() * k);
            if (cache.getWidth() != w || cache.getHeight() != h) cache = juce::Image (juce::Image::ARGB, juce::jmax (1, w), juce::jmax (1, h), true);
            else cache.clear (cache.getBounds());
            { juce::Graphics ig (cache); ig.addTransform (juce::AffineTransform::scale (k)); content (ig, q, fs, face, light, set, span); }
            seenSig = sig; seenRev = take.revision(); seenMs = ms;
            cost = juce::Time::getMillisecondCounterHiRes() - ms;
        }
        g.drawImageTransformed (cache, juce::AffineTransform::scale (1.0f / k));

        if (take.isOn())
        {
            const float x = (laneX + laneW * (float) (take.length() / (double) (span * beatsPerBar))) * q.kx, lw = 3.0f * juce::jmax (0.7f, q.s);
            g.setColour (juce::Colours::white);
            g.fillRect (x - lw * 0.5f, (laneY - 12.0f) * q.ky, lw, (6.0f * laneStep + 8.0f) * q.ky);
        }

        else if (take.length() > 0.0)
        {   // η θέση του Play. Πάτημα πάνω στη γραμμή = από εκεί, στην πιο κοντινή αρχή μέτρου
            const double beats = (double) (span * beatsPerBar);
            const float x = (laneX + laneW * (float) (juce::jlimit (0.0, beats, engine.piecePos.load()) / beats)) * q.kx, lw = 3.0f * juce::jmax (0.7f, q.s);
            const float y = (laneY - 12.0f) * q.ky, w = 8.0f * q.s;
            g.setColour (juce::Colours::white);
            g.fillRect (x - lw * 0.5f, y, lw, (6.0f * laneStep + 8.0f) * q.ky);
            juce::Path flag; flag.startNewSubPath (x - w, y); flag.lineTo (x + w, y); flag.lineTo (x, y + 1.4f * w); flag.closeSubPath(); g.fillPath (flag);
            overlay (g, q, beats, set, light);
        }

        // Rec Audio (A#0): ξεκινά και σταματά μαζί με το Linear
        const auto st = engine.recorder.getState();
        const bool rec = st == RecorderEngine::State::Recording;
        const auto r = recRect (q);
        g.setColour (rec ? hobby::kRed : panel); g.fillRoundedRectangle (r, 11.0f * q.s);
        const float d = 8.0f * fs;
        g.setColour (rec ? white : hobby::kRed); g.fillEllipse (r.getX() + 24.0f * q.kx - d, r.getCentreY() - d, 2.0f * d, 2.0f * d);
        const int sec = (int) (rec || take.isOn() ? seconds : take.seconds());
        auto mmss = [] (int s) { return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2); };
        const bool idle = ! rec && ! take.isOn() && take.length() > 0.0;
        g.setColour (rec ? white : juce::Colour (0xffe6e0d8)); g.setFont (hobby::makeFont (face, 21.0f * fs).boldened());
        g.drawText (st == RecorderEngine::State::Error ? juce::String ("ERROR") : mmss (idle ? (int) (take.secondsTo (engine.piecePos.load()) + 1.0e-3) : sec),
                    r.withTrimmedLeft (44.0f * q.kx), juce::Justification::centredLeft, false);
        if (idle && st != RecorderEngine::State::Error)
        {
            g.setColour (dim); g.setFont (hobby::makeFont (face, 18.0f * fs));
            g.drawText ("/ " + mmss (sec), r.withTrimmedLeft (90.0f * q.kx), juce::Justification::centredLeft, false);
        }
        g.setColour (rec ? white : dim); g.setFont (hobby::makeFont (face, 16.0f * fs));
        g.drawText ("A#0", r.withTrimmedRight (14.0f * q.kx), juce::Justification::centredRight, false);
        hot.push_back ({ r.expanded (6.0f * q.kx, 8.0f * q.ky), [this] { if (onRec) onRec(); } });

        if (idle) paintTools (g, q, hot); else { tool = hand; drag = Drag(); }

        for (int i = 0; i < numBlocks / setSize; ++i)   // 1–6 / 7–12, στην ίδια θέση με το Loop view
        {
            const auto t = q.set (i);
            if (i == set) { g.setColour (white); g.fillRoundedRectangle (t, 8.0f * q.s); }
            g.setColour (i == set ? dark : dim); g.setFont (hobby::makeFont (face, 16.0f * fs).boldened());
            g.drawText (juce::String (i * setSize + 1) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String ((i + 1) * setSize), t, juce::Justification::centred, false);
            hot.push_back ({ t.expanded (1.0f, 8.0f * q.ky), [this, i] { if (onSet) onSet (i); } });
        }
    }

    //==================== ποντίκι: τα ίδια εργαλεία με το Jam ====================
    enum Tool { hand, knife, copier, eraser, undoKey, redoKey, numTools };
    static juce::Rectangle<float> toolRect (const LoopGrid::Geo& q, int i) { return { (444.0f + 58.0f * (float) i + (i > eraser ? 26.0f : 0.0f)) * q.kx, 20.0f * q.ky, 52.0f * q.kx, 46.0f * q.ky }; }
    // πάνω στη γραμμή χρόνου: true = το πήρε το Linear. fine = SHIFT, πιο λεπτό βήμα
    bool mouseDown (juce::Point<float> p, juce::Rectangle<int> area, bool fine)
    {
        drag = Drag();
        auto& t = engine.linear;
        const auto q = LoopGrid::geo (area);
        if (t.isOn() || t.length() <= 0.0 || p.x < laneX * q.kx || p.x > (laneX + laneW + 10.0f) * q.kx || p.y < (laneY - 36.0f) * q.ky || p.y > (laneY + 6.0f * laneStep) * q.ky) return false;
        const int row = (int) std::floor ((p.y / q.ky - laneY) / laneStep), b = juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load()) * setSize + row;
        const double perPx = (double) (fitBars (t.length()) * beatsPerBar) / (double) (laneW * q.kx), at = (p.x - laneX * q.kx) * perPx;
        LinearTake::Part part {};
        const bool on = row >= 0 && t.partAt (b, at - 4.0 * perPx, at + 4.0 * perPx, part);
        if (tool == knife)  { if (on) t.split (b, snap (at, fine)); return true; }
        if (tool == eraser) { if (on) t.erase (b, part.s, part.e); return true; }
        drag.on = true; drag.x0 = p.x; drag.at = at; drag.perPx = perPx; drag.row = row; drag.block = b; drag.part = part;
        drag.what = ! on ? Drag::none : tool == copier ? Drag::copy : part.loop && (part.e - at) < 9.0 * perPx ? Drag::edge : Drag::move;
        return true;
    }
    void mouseDrag (juce::Point<float> p, bool fine)
    {
        if (! drag.on || drag.what == Drag::none) return;
        if (! drag.moved && std::abs (p.x - drag.x0) < 4.0f) return;
        auto& t = engine.linear; const auto& k = drag.part;
        const double raw = (p.x - drag.x0) * drag.perPx, step = fine ? 0.25 : 1.0;
        if (drag.what == Drag::edge)
        {
            const double to = juce::jmax (k.s + 0.25, snap (k.e + raw, fine));
            if (std::abs (to - drag.by) < 1.0e-6) return;
            if (drag.edited) t.undo();
            drag.by = to; drag.edited = t.setLoopEnd (drag.block, k.s, k.e, to); drag.moved = true;
            return;
        }
        drag.by = juce::jmax (-k.s, std::round (raw / step) * step);
        if (! drag.moved && drag.what == Drag::move && ! t.beginMove (drag.block, k.s, k.e)) { drag.what = Drag::none; return; }
        drag.moved = true;
        if (drag.what == Drag::move) t.moveTo (drag.by);
    }
    void mouseUp()
    {
        if (! drag.on) return;
        auto& t = engine.linear; const auto d = drag; drag = Drag();
        if (t.isMoving()) t.endMove();
        if (! d.moved) { if (tool == hand) seekNear (d.at); }
        else if (d.what == Drag::copy) t.copy (d.block, d.part.s, d.part.e, d.part.s + d.by);
    }

private:
    Engine& engine;
    int tool = hand;
    struct Drag { enum What { none, move, copy, edge }; bool on = false, moved = false, edited = false; What what = none; float x0 = 0.0f; double at = 0.0, perPx = 1.0, by = 0.0; int row = 0, block = 0; LinearTake::Part part {}; } drag;

    double snap (double beat, bool fine) const
    {
        const double st = fine ? 0.25 : 1.0, o = std::fmod (engine.linear.barOffset(), st);
        return o + std::round ((beat - o) / st) * st;
    }
    void seekNear (double beat)   // στην πιο κοντινή αρχή μέτρου· το πρώτο σημείο είναι πάντα η αρχή της λήψης
    {
        const double len = engine.linear.length(), off = engine.linear.barOffset();
        double best = 0.0;
        for (double t = off > 0.0 ? off : (double) beatsPerBar; t < len - 0.05; t += beatsPerBar) { if (std::abs (t - beat) > std::abs (best - beat)) break; best = t; }
        engine.pieceSeek = best;
    }

    // ό,τι κρατιέται τώρα (από ποντίκι ή Jam), και τι δείχνουν τα 8 pads του Jam όταν έχει zoom
    void overlay (juce::Graphics& g, const LoopGrid::Geo& q, double beats, int set, juce::Colour (*light) (int))
    {
        const auto& t = engine.linear;
        auto X = [&] (double beat) { return (laneX + laneW * (float) (juce::jlimit (0.0, beats, beat) / beats)) * q.kx; };
        auto box = [&] (int b, double s, double e)
        {
            for (int c = 0; c < setSize; ++c)
                if (b < 0 || b == set * setSize + c)
                {
                    const juce::Rectangle<float> r (X (s), (laneY + laneStep * (float) c) * q.ky, juce::jmax (4.0f, X (e) - X (s)), laneH * q.ky);
                    g.setColour (light (set * setSize + c).withAlpha (0.22f)); g.fillRoundedRectangle (r, 9.0f * q.s);
                    g.setColour (juce::Colours::white); g.drawRoundedRectangle (r.reduced (1.0f), 9.0f * q.s, 2.4f * juce::jmax (0.7f, q.s));
                }
        };
        if (t.isMoving()) { const auto k = t.movingPart(); box (t.movingBlock(), k.s, k.e); }
        else if (drag.on && drag.moved && drag.what == Drag::copy) box (drag.block, drag.part.s + drag.by, drag.part.e + drag.by);
        const auto& w = engine.linearWindow;
        if (w.second > w.first)
        {
            g.setColour (juce::Colour (0xfff3f4f6).withAlpha (0.07f)); g.fillRect (X (w.first), (laneY - 12.0f) * q.ky, X (w.second) - X (w.first), (6.0f * laneStep + 8.0f) * q.ky);
            g.setColour (juce::Colour (0xfff3f4f6)); g.fillRoundedRectangle (X (w.first), (laneY - 15.0f) * q.ky, juce::jmax (3.0f, X (w.second) - X (w.first)), 3.0f * juce::jmax (0.7f, q.s), 1.5f);
        }
    }

    void paintTools (juce::Graphics& g, const LoopGrid::Geo& q, Hot& hot)
    {
        g.setColour (juce::Colour (0xff3a332e));
        g.fillRoundedRectangle (toolRect (q, hand).getUnion (toolRect (q, eraser)).expanded (4.0f * q.kx, 4.0f * q.ky), 13.0f * q.s);
        g.fillRoundedRectangle (toolRect (q, undoKey).getUnion (toolRect (q, redoKey)).expanded (4.0f * q.kx, 4.0f * q.ky), 13.0f * q.s);
        for (int i = 0; i < numTools; ++i)
        {
            const auto r = toolRect (q, i);
            const bool on = i == tool, can = i == undoKey ? engine.linear.canUndo() : i == redoKey ? engine.linear.canRedo() : true;
            if (on) { g.setColour (juce::Colour (0xfff3f4f6)); g.fillRoundedRectangle (r, 10.0f * q.s); }
            g.setColour (on ? juce::Colour (0xff262220) : can ? juce::Colour (0xffd9d2ca) : juce::Colour (0xff6a615a));
            icon (g, i, r.getCentre(), juce::jmin (r.getWidth() / 52.0f, r.getHeight() / 46.0f));
            hot.push_back ({ r.expanded (2.0f * q.kx, 4.0f * q.ky), [this, i] { if (i == undoKey) engine.linear.undo(); else if (i == redoKey) engine.linear.redo(); else tool = i; } });
        }
    }
    static void icon (juce::Graphics& g, int i, juce::Point<float> c, float k)
    {
        static const char* fill[numTools] { "M-7 -11L-7 8L-2 4L2 12L5.5 10.5L2 3L8.5 2.5Z", "", "M-1 -4H7A3 3 0 0 1 10 -1V7A3 3 0 0 1 7 10H-1A3 3 0 0 1 -4 7V-1A3 3 0 0 1 -1 -4Z", "M-3.5 -3L4.5 4.5L0 9H-5L-9 3Z", "", "" };
        static const char* line[numTools] { "", "M-10 10L-2 2M-3.5 3.5L6 -10C11 -5 9 1 2.5 6.5Z", "M-7 1H-7.5A2.5 2.5 0 0 1 -10 -1.5V-7.5A2.5 2.5 0 0 1 -7.5 -10H-1.5A2.5 2.5 0 0 1 1 -7.5V-7", "M-9 3L2 -9L10 -2L0 9H-5Z",
                                            "M-9 -3H4A6 6 0 0 1 4 9H-3M-4 -8.5L-9.5 -3L-4 2.5", "M9 -3H-4A6 6 0 0 0 -4 9H3M4 -8.5L9.5 -3L4 2.5" };
        const auto at = juce::AffineTransform::scale (k).translated (c);
        if (fill[i][0] != 0) { auto p = juce::Drawable::parseSVGPath (fill[i]); g.fillPath (p, at); }
        if (line[i][0] != 0) { auto p = juce::Drawable::parseSVGPath (line[i]); g.strokePath (p, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), at); }
    }

    juce::Image cache;
    juce::String seenSig;
    int seenRev = -1, pieceRev = -1, pieceTake = -1;
    double seenMs = 0.0, cost = 0.0, seconds = 0.0;

    void content (juce::Graphics& g, const LoopGrid::Geo& q, float fs, juce::Typeface::Ptr face, juce::Colour (*light) (int), int set, int span)
    {
        const auto& take = engine.linear;
        const juce::Colour dark (0xff262220), base (0xff2d2926), white (0xfff3f4f6), dim (0xff968e86), faint (0xff5a514a);
        const double org = take.originBeat(), now = juce::jmin (take.endBeat(), org + (double) (span * beatsPerBar)), beats = (double) (span * beatsPerBar);
        auto X = [&] (double beat) { return (laneX + laneW * (float) ((beat - org) / beats)) * q.kx; };

        const double off = take.barOffset();             // τα μέτρα είναι αυτά των λουπών: πριν από το 1 μένει ό,τι έπαιξες ως την πρώτη γραμμή
        int step = 1; while (span / step > 10) step *= 2;
        g.setFont (hobby::makeFont (face, 15.0f * fs));
        for (int bar = 0; bar <= span; bar += step)
        {
            const double t = off + bar * (double) beatsPerBar;
            if (t > beats + 1.0e-6) break;
            const float x = X (org + t);
            g.setColour (juce::Colour (0xff37312d)); g.fillRect (x, (laneY - 12.0f) * q.ky, juce::jmax (1.0f, 1.5f * q.s), (6.0f * laneStep + 8.0f) * q.ky);
            if (bar < span) { g.setColour (dim); g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 6.0f * q.kx, (laneY - 36.0f) * q.ky, 80.0f * q.kx, 22.0f * q.ky), juce::Justification::centredLeft, false); }
        }

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const bool act = engine.active[(size_t) b].load() != 0;
            const juce::Colour col = light (b);
            const juce::Rectangle<float> lane (laneX * q.kx, (laneY + laneStep * (float) c) * q.ky, laneW * q.kx, laneH * q.ky);
            const float cr = 9.0f * q.s;
            g.setColour (base.withAlpha (0.75f)); g.fillRoundedRectangle (lane, cr);

            const float d = 30.0f * fs;
            const juce::Rectangle<float> dot (40.0f * q.kx, lane.getCentreY() - d * 0.5f, d, d);
            g.setColour (act ? col : base.brighter (0.1f)); g.fillEllipse (dot);
            g.setColour (act ? dark : faint); g.setFont (hobby::makeFont (face, 18.0f * fs).boldened());
            g.drawText (juce::String (b + 1), dot, juce::Justification::centred, false);
            if (act && blockName)
            {
                g.setColour (juce::Colour (0xffe6e0d8)); g.setFont (hobby::makeFont (face, 19.0f * fs));
                g.drawText (blockName (b), dot.withX (dot.getRight() + 8.0f * q.kx).withRight (lane.getX() - 6.0f * q.kx), juce::Justification::centredLeft, true);
            }

            const auto& l = take.lane (b);
            int lo = 127, hi = 0;                         // κοινό ύψος για ελεύθερες νότες και λούπες του block, τουλάχιστον μία οκτάβα
            for (const auto& n : l.notes) { lo = juce::jmin (lo, n.note); hi = juce::jmax (hi, n.note); }
            for (const auto& s : l.segs) for (const auto& n : s.notes) { lo = juce::jmin (lo, n.note); hi = juce::jmax (hi, n.note); }
            if (hi < lo) lo = hi = 60;
            if (hi - lo < 12) { lo = (lo + hi) / 2 - 6; hi = lo + 12; }
            const float nh = juce::jmax (2.0f, 5.0f * q.ky), top = lane.getY() + 11.0f * q.ky, room = lane.getHeight() - 22.0f * q.ky - nh;
            auto note = [&] (juce::Graphics& gg, double t0, double t1, int n, float left = -1.0e6f, float right = 1.0e6f)
            {
                const float x0 = juce::jlimit (left, juce::jmax (left, right - 2.0f), X (t0)), x1 = juce::jmin (right, X (t1));   // μέσα στο πλακίδιο
                gg.fillRoundedRectangle (x0, top + room * (float) (hi - n) / (float) (hi - lo), juce::jmax (2.0f, x1 - x0 - 1.0f), nh, nh * 0.5f);
            };

            const auto pieces = take.parts (b);           // ελεύθερο παίξιμο: αχνό φόντο, ώστε να φαίνεται τι θα πιάσεις
            for (const auto& p : pieces)
                if (! p.loop) { g.setColour (col.withAlpha (0.09f)); g.fillRoundedRectangle (X (org + p.s) + 1.0f, lane.getY(), juce::jmax (2.0f, X (org + p.e) - X (org + p.s) - 2.0f), lane.getHeight(), cr); }
            for (const auto& s : l.segs)
            {
                const double e = juce::jmin (now, s.open ? now : s.e);
                if (e <= s.s) continue;
                const float gap = juce::jmin (1.0f, 0.08f * (float) (s.L > 0.0 ? s.L : 4.0) * laneW * q.kx / (float) beats);
                if (s.rec)
                {
                    g.setColour (hobby::kRed); g.fillRoundedRectangle (X (s.s) + gap, lane.getY(), juce::jmax (1.0f, X (e) - X (s.s) - 2.0f * gap), lane.getHeight(), cr);
                    continue;
                }
                const int k0 = (int) std::floor ((s.s - s.a) / s.L + 1.0e-6), k1 = juce::jmin (k0 + 20000, (int) std::ceil ((e - s.a) / s.L - 1.0e-6));
                for (int i = k0; i < k1; ++i)
                {
                    const double a = s.a + i * s.L, t0 = juce::jmax (s.s, a), t1 = juce::jmin (e, a + s.L);
                    if (t1 <= t0) continue;
                    const bool first = s.first && i == 0;
                    const juce::Rectangle<float> t (X (t0) + gap, lane.getY(), juce::jmax (1.0f, X (t1) - X (t0) - 2.0f * gap), lane.getHeight());
                    g.setColour (first ? col : base.interpolatedWith (col, 0.34f)); g.fillRoundedRectangle (t, juce::jmin (cr, t.getWidth() * 0.3f));
                    g.setColour (first ? dark.withAlpha (0.8f) : col);
                    const float in = juce::jmin (4.0f * q.kx, t.getWidth() * 0.12f);
                    for (const auto& n : s.notes)
                    {
                        const double x0 = a + n.t, x1 = juce::jmin (x0 + n.d, t1);
                        if (x0 >= t0 - 1.0e-3 && x0 < t1) note (g, x0, x1, n.note, t.getX() + in, t.getRight() - in);
                    }
                }
            }
            for (const auto& n : l.notes)
            {
                const double e = n.open ? now : juce::jmin (n.e, now);
                bool in = false;
                for (const auto& s : l.segs) if (n.t >= s.s - 0.05 && n.t < (s.open ? now + 1.0 : s.e)) { in = true; break; }
                g.setColour (in ? white : col);           // παίξιμο πάνω από τη λούπα του ίδιου block, ή όσο γράφεται: λευκό
                note (g, n.t, juce::jmax (e, n.t), n.note);
            }
            for (size_t i = 1; i < pieces.size(); ++i)    // κοψιά ανάμεσα σε δύο κομμάτια που ακουμπούν
                if (std::abs (pieces[i].s - pieces[i - 1].e) < 0.02)
                {
                    const float x = X (org + pieces[i].s), w = juce::jmax (2.0f, 3.0f * q.s);
                    g.setColour (juce::Colour (0xff262220)); g.fillRect (x - w * 0.5f, lane.getY(), w, lane.getHeight());
                }
        }
    }
};
}
