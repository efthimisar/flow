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
    std::function<void (int)> onSet, onSelect;
    std::function<void()> onRec;                 // Rec Audio, ό,τι και το REC του Jam

    // σχεδιασμένο σε 1400 × 657, όπως το Loop view
    static constexpr float laneX = 212.0f, laneW = 1148.0f, laneY = 122.0f, laneH = 70.0f, laneStep = 79.0f;
    // το επιλεγμένο block έχει ψηλότερη σειρά: πάνω οι νότες, κάτω η καμπύλη. Όσο γράφει το Rec Audio όλες είναι ίσες
    static constexpr float tallH = 134.0f, shortH = 60.0f, soundH = 46.0f, laneGap = 8.0f, curveY = 62.0f, curveH = 64.0f;
    struct Row { float y, h; bool curve; };
    mutable std::array<int, 4> tallSeen { -1, -1, -1, -1 }; mutable int tallWas = -1;
    int tallRow (int set) const
    {
        const auto& t = engine.linear;
        const int b = engine.selectedBlock.load();
        if (t.revision() == tallSeen[0] && b == tallSeen[1] && set == tallSeen[2] && t.isOn() == (tallSeen[3] != 0)) return tallWas;
        tallSeen = { t.revision(), b, set, t.isOn() ? 1 : 0 };
        return tallWas = ! t.isOn() && t.length() > 0.0 && b >= set * setSize && b < (set + 1) * setSize && t.hasContent (b, 0.0, t.length()) ? b - set * setSize : -1;
    }
    // ο ήχος του Audio In, κοινός για τα δύο sets: μια χαμηλή σειρά πάνω από όλες, μόνο όταν υπάρχει
    static constexpr int soundRow = setSize;
    static juce::Colour soundColour() { return juce::Colour (0xffd9d2ca); }
    bool showSound() const { return engine.linear.isOn() ? engine.linearCapture.heard() : ! engine.linear.lane (LinearTake::audio).clips.empty(); }
    int numRowsShown() const { return showSound() ? setSize + 1 : setSize; }
    static int blockAt (int row, int set) { return row == soundRow ? LinearTake::audio : set * setSize + row; }
    Row rowAt (int c, int set) const
    {
        const bool snd = showSound(); const int tall = tallRow (set);
        if (c == soundRow) return { laneY, soundH, false };
        const float y0 = laneY + (snd ? soundH + laneGap : 0.0f), room = 6.0f * laneStep - (y0 - laneY);
        if (tall < 0) return { y0 + room / 6.0f * (float) c, room / 6.0f - (laneStep - laneH), false };
        const float low = snd ? shortH - 10.0f : shortH, high = room - 5.0f * (low + laneGap);
        return { y0 + (low + laneGap) * (float) c + (c > tall ? high - low : 0.0f), c == tall ? juce::jmin (tallH, high) : low, c == tall };
    }
    int rowFrom (float y, int set) const { for (int c = 0; c < numRowsShown(); ++c) { const auto r = rowAt (c, set); if (y >= r.y - 0.5f * laneGap && y < r.y + r.h + 0.5f * laneGap) return c; } return -1; }
    static juce::Rectangle<float> recRect (const LoopGrid::Geo& q) { return { 40.0f * q.kx, 22.0f * q.ky, 196.0f * q.kx, 42.0f * q.ky }; }
    static int spanBars (double beats) { int s = 16; while ((double) (s * beatsPerBar) < beats && s < 1 << 14) s *= 2; return s; }

    // όταν σταματήσει η λήψη απλώνεται σε όλο το πλάτος (ανά 4 μέτρα, τουλάχιστον 16)· λίγα ms μετά τη γραμμή του μέτρου δεν ανοίγουν νέο
    static int fitBars (double beats) { return juce::jmax (16, 4 * (int) std::ceil ((beats - 0.5) / (4.0 * beatsPerBar))); }

    // από το χρονόμετρο της οθόνης, ακόμη και όταν φαίνεται άλλη προβολή
    void poll (bool visible)
    {
        const bool was = engine.linear.isOn();
        syncPiece();                         // ό,τι διορθώθηκε, πριν το πάρει μια νέα λήψη
        engine.pollKnobs();
        engine.pollHeard();
        engine.linear.poll (engine.beatPosOut.load(), [this] (int b) { return engine.liveLoopNotes (b); });
        if (! was && engine.linear.isOn()) engine.markKnobs();
        engine.linearCapture.poll();
        engine.pollPunch();
        if (! engine.linear.isOn()) if (auto s = engine.linearCapture.take()) { const auto spans = s->spans(); const auto name = s->name; engine.linear.attachSound (std::move (s), name, spans); }
        if (was && ! engine.linear.isOn()) ++engine.changeCount;   // τελείωσε μια λήψη: να σωθεί
        syncPiece();
        engine.pieceView = visible && ! engine.linear.isOn() && engine.linear.length() > 0.0 ? 1 : 0;
        const auto st = engine.recorder.getState();
        if (st == RecorderEngine::State::Recording) seconds = engine.recorder.getElapsedSeconds();
    }
    // το Play παίζει αντίγραφο της τελευταίας λήψης, και το ίδιο αντίγραφο μένει στα τελευταία κομμάτια
    void syncPiece()
    {
        const bool have = ! engine.linear.isOn() && engine.linear.length() > 0.0;
        if (! engine.linear.isOn() && pieceRev != engine.linear.revision())
        {
            pieceRev = engine.linear.revision();
            auto d = have ? std::make_shared<const LinearTake::Data> (engine.linear.snapshot()) : nullptr;
            const uint32_t changedBlocks = engine.linear.takeDirty(); const auto moves = engine.linear.takeMoves();
            if (have && pieceTake == engine.linear.takeId()) engine.takes.edited (d);
            else if (! have) engine.takes.none();
            else if (engine.linear.takeId() != engine.takeOpened) engine.takes.add (d, true);
            if (have && pieceTake == engine.linear.takeId()) { engine.editPiece (std::move (d), changedBlocks, moves); ++engine.changeCount; }   // διόρθωση: συνεχίζει να παίζει, και να σωθεί
            else { if (engine.linear.takeId() == engine.takeOpened) ++engine.changeCount; engine.setPiece (std::move (d), engine.linear.barOffset()); }
            pieceTake = engine.linear.takeId();
        }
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
        juce::String sig; sig << set << '|' << (showSound() ? 1 : 0) << '|' << tallRow (set) << '|' << engine.linearCurve << '|' << span << '|' << area.getWidth() << 'x' << area.getHeight() << '|' << k << '|' << (take.isOn() ? 1 : 0);
        for (int c = 0; c < setSize; ++c) { const int b = set * setSize + c; if (engine.active[(size_t) b].load() != 0) sig << '|' << b << (blockName ? blockName (b) : juce::String()); }
        const double ms = juce::Time::getMillisecondCounterHiRes();
        const bool changed = sig != seenSig || cache.isNull();
        if (changed || ((take.isOn() || take.revision() != seenRev) && ms - seenMs >= (take.isShaping() || take.isMoving() ? juce::jmax (15.0, 2.0 * cost) : juce::jmax (100.0, 12.0 * cost))))
        {
            const int w = juce::roundToInt ((float) area.getWidth() * k), h = juce::roundToInt ((float) area.getHeight() * k);
            if (cache.getWidth() != w || cache.getHeight() != h) cache = juce::Image (juce::Image::ARGB, juce::jmax (1, w), juce::jmax (1, h), true);
            else cache.clear (cache.getBounds());
            { juce::Graphics ig (cache); ig.addTransform (juce::AffineTransform::scale (k)); content (ig, q, fs, face, light, set, span, k); }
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
            typeface = face; overlay (g, q, beats, set, light);
            for (const double at : take.markers())         // πάτημα στο σημαιάκι: πάει εκεί
                if (at < beats) hot.push_back ({ { (laneX + laneW * (float) (at / beats)) * q.kx - 2.0f, (laneY - 54.0f) * q.ky, 29.0f * q.kx, 18.0f * q.ky }, [this, at] { engine.pieceSeek = at; } });
        }

        // Rec Audio: ξεκινά και σταματά μαζί με το Linear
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
        g.drawText (mmss (idle ? (int) (take.secondsTo (engine.piecePos.load()) + 1.0e-3) : sec),
                    r.withTrimmedLeft (44.0f * q.kx), juce::Justification::centredLeft, false);
        if (idle)
        {
            g.setColour (dim); g.setFont (hobby::makeFont (face, 18.0f * fs));
            g.drawText ("/ " + mmss (sec), r.withTrimmedLeft (90.0f * q.kx), juce::Justification::centredLeft, false);
        }
        hot.push_back ({ r.expanded (6.0f * q.kx, 8.0f * q.ky), [this] { if (onRec) onRec(); } });

        for (int c = 0; c < setSize; ++c)                 // όνομα του block: επιλογή
            if (const int b = set * setSize + c; engine.active[(size_t) b].load() != 0)
            {
                const auto w = rowAt (c, set);
                hot.push_back ({ { 34.0f * q.kx, w.y * q.ky, (laneX - 44.0f) * q.kx, (w.curve ? chipY - 2.0f : w.h) * q.ky }, [this, b] { if (onSelect) onSelect (b); } });
            }
        if (! take.isOn()) paintTakes (g, q, fs, face, hot);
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
    bool mouseDown (juce::Point<float> p, juce::Rectangle<int> area, bool fine, bool twice = false)
    {
        drag = Drag();
        auto& t = engine.linear;
        const auto q = LoopGrid::geo (area);
        if (t.isOn() || t.length() <= 0.0 || p.x < laneX * q.kx || p.x > (laneX + laneW + 10.0f) * q.kx || p.y < (laneY - 36.0f) * q.ky || p.y > (laneY + 6.0f * laneStep) * q.ky) return chipDown (p, q);
        const int set = juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load()), row = rowFrom (p.y / q.ky, set), b = blockAt (row, set);
        const double perPx = (double) (fitBars (t.length()) * beatsPerBar) / (double) (laneW * q.kx), at = (p.x - laneX * q.kx) * perPx;
        if (row >= 0)
            if (const auto w = rowAt (row, set); w.curve && p.y / q.ky >= w.y + curveY && (tool == hand || tool == eraser))
            {
                drag.on = true; drag.x0 = p.x; drag.y0 = p.y; drag.at = at; drag.perPx = perPx; drag.row = row; drag.block = b; drag.perY = 1.0f / (curveH * q.ky);
                const int j = engine.curveOf (b);
                const auto& cs = t.lane (b).curves;
                const auto d = cs.empty() ? std::pair<double, double> (8.0, 8.0) : LinearCurve::reach (*cs[(size_t) j].now, at);
                drag.bump = {}; drag.bump.at = juce::jlimit (0.0, t.length(), at); drag.bump.left = d.first; drag.bump.right = d.second;
                if (twice) { t.healCurve (b, j, at - d.first, at + d.second, true); drag = Drag(); return true; }
                drag.what = tool == eraser ? Drag::flatten : t.beginCurve (b, j, engine.volPos[(size_t) b].load()) ? Drag::bend : Drag::none;
                return true;
            }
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
        const bool curve = drag.what == Drag::bend || drag.what == Drag::whole;
        if (! drag.moved && std::abs (p.x - drag.x0) < 4.0f && ! (curve && std::abs (p.y - drag.y0) >= 3.0f)) return;
        if (curve)
        {
            drag.moved = true;
            drag.bump.up = (drag.y0 - p.y) * drag.perY * (fine ? 0.25f : 1.0f);
            if (drag.what == Drag::bend) drag.bump.move = (p.x - drag.x0) * drag.perPx;
            engine.linear.shapeCurve ({ drag.bump });
            return;
        }
        if (drag.what == Drag::flatten) { drag.moved = true; drag.by = (p.x - drag.x0) * drag.perPx; return; }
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
    bool mouseWheel (float d)                     // όσο κρατάς την καμπύλη: πόσο πλατιά σε ακολουθεί
    {
        if (! drag.on || drag.what != Drag::bend) return false;
        const double k = std::exp ((double) juce::jlimit (-0.5f, 0.5f, d)), len = engine.linear.length();
        drag.bump.left = juce::jlimit (0.5, juce::jmax (1.0, len), drag.bump.left * k); drag.bump.right = juce::jlimit (0.5, juce::jmax (1.0, len), drag.bump.right * k);
        engine.linear.shapeCurve ({ drag.bump });
        return true;
    }
    void mouseUp()
    {
        if (! drag.on) return;
        auto& t = engine.linear; const auto d = drag; drag = Drag();
        if (t.isMoving()) t.endMove();
        if (d.what == Drag::bend || d.what == Drag::whole) { t.endCurve(); if (! d.moved && d.what == Drag::bend) seekNear (d.at); return; }
        if (d.what == Drag::flatten)                 // γόμα στην καμπύλη: ίσιωμα, εκεί που έσυρες ή ως τις δύο πλευρές του λόφου
        {
            const double a = d.moved ? juce::jmin (d.at, d.at + d.by) : d.at - d.bump.left, e = d.moved ? juce::jmax (d.at, d.at + d.by) : d.at + d.bump.right;
            t.healCurve (d.block, engine.curveOf (d.block), a, e, false);
            return;
        }
        if (! d.moved && d.row >= 0 && d.row != soundRow && onSelect && d.block != engine.selectedBlock.load() && engine.active[(size_t) d.block].load() != 0) onSelect (d.block);
        if (! d.moved) { if (tool == hand) seekNear (d.at); }
        else if (d.what == Drag::copy) t.copy (d.block, d.part.s, d.part.e, d.part.s + d.by);
    }

private:
    Engine& engine;
    int tool = hand;
    struct Drag { enum What { none, move, copy, edge, bend, whole, flatten }; bool on = false, moved = false, edited = false; What what = none; float x0 = 0.0f, y0 = 0.0f, perY = 0.0f; LinearCurve::Bump bump {}; double at = 0.0, perPx = 1.0, by = 0.0; int row = 0, block = 0; LinearTake::Part part {}; } drag;

    // τα ονόματα των καμπυλών κάτω από το όνομα του block, έως τρία: πάτημα = αυτή, σύρσιμο πάνω ή κάτω = ολόκληρη η καμπύλη
    static constexpr float chipY = 46.0f, chipStep = 29.0f, chipH = 25.0f;
    static juce::Rectangle<float> chipRect (const LoopGrid::Geo& q, float rowY, int i) { return { 40.0f * q.kx, (rowY + chipY + chipStep * (float) i) * q.ky, 156.0f * q.kx, chipH * q.ky }; }
    int firstChip (int b) const { const int n = juce::jmax (1, engine.linear.numCurves (b)); return juce::jlimit (0, juce::jmax (0, n - 3), engine.curveOf (b) - 1); }
    bool chipDown (juce::Point<float> p, const LoopGrid::Geo& q)
    {
        const int set = juce::jlimit (0, numBlocks / setSize - 1, engine.activeSet.load()), row = tallRow (set);
        if (row < 0) return false;
        const int b = set * setSize + row, n = juce::jmax (1, engine.linear.numCurves (b)), first = firstChip (b);
        for (int i = 0; i < juce::jmin (3, n); ++i)
            if (chipRect (q, rowAt (row, set).y, i).expanded (4.0f * q.kx, 2.0f * q.ky).contains (p))
            {
                engine.linearCurve = first + i;
                drag.on = true; drag.x0 = p.x; drag.y0 = p.y; drag.block = b; drag.row = row; drag.perY = 1.0f / (curveH * q.ky); drag.bump = {}; drag.bump.left = drag.bump.right = 0.0;
                drag.what = engine.linear.beginCurve (b, first + i, engine.volPos[(size_t) b].load()) ? Drag::whole : Drag::none;
                return true;
            }
        return false;
    }
    static juce::Path curvePath (const LinearCurve& c, double from, double to, double pxStep, const std::function<float (double)>& X, float top, float room)
    {
        juce::Path p; bool first = true; float last = 0.0f;
        for (double t = from; ; t += pxStep)
        {
            const double x = juce::jmin (t, to); const float y = top + room * (1.0f - c.at (x));
            if (first) p.startNewSubPath (X (x), y); else { if (c.stepped && y != last) p.lineTo (X (x), last); p.lineTo (X (x), y); }
            first = false; last = y;
            if (t >= to) break;
        }
        return p;
    }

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
            for (int c = 0; c < numRowsShown(); ++c)
                if (b < 0 || b == blockAt (c, set))
                {
                    const auto w = rowAt (c, set);
                    const juce::Rectangle<float> r (X (s), w.y * q.ky, juce::jmax (4.0f, X (e) - X (s)), w.h * q.ky);
                    g.setColour ((c == soundRow ? soundColour() : light (set * setSize + c)).withAlpha (0.22f)); g.fillRoundedRectangle (r, 9.0f * q.s);
                    g.setColour (juce::Colours::white); g.drawRoundedRectangle (r.reduced (1.0f), 9.0f * q.s, 2.4f * juce::jmax (0.7f, q.s));
                }
        };
        if (t.isMoving()) { const auto k = t.movingPart(); box (t.movingBlock(), k.s, k.e); }
        else if (drag.on && drag.moved && drag.what == Drag::copy) box (drag.block, drag.part.s + drag.by, drag.part.e + drag.by);
        if (const int row = tallRow (set); row >= 0)
        {
            const int b = set * setSize + row; const auto& cs = t.lane (b).curves; const float top = (rowAt (row, set).y + curveY) * q.ky;
            if (t.isShaping() && t.shapingBlock() == b && ! cs.empty())      // λευκό: ό,τι ακολουθεί το χέρι σου, από ποντίκι ή strips
                for (const auto& k : t.curveBumps())
                {
                    const bool whole = k.left <= 0.0;
                    const double a = whole ? 0.0 : juce::jmax (0.0, k.at - k.left), e = whole ? t.length() : juce::jmin (t.length(), k.at + k.right);
                    g.setColour (juce::Colours::white);
                    if (e > a) g.strokePath (curvePath (cs[(size_t) engine.curveOf (b)], a, e, beats / (laneW * q.kx), X, top, curveH * q.ky), juce::PathStrokeType (3.0f * juce::jmax (0.7f, q.s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            if (drag.on && drag.what == Drag::flatten && drag.moved)
            {
                const float a = X (juce::jmin (drag.at, drag.at + drag.by)), e = X (juce::jmax (drag.at, drag.at + drag.by));
                g.setColour (juce::Colours::white.withAlpha (0.14f)); g.fillRect (a, top, e - a, curveH * q.ky);
            }
        }
        if (const auto& k = engine.linearMark; k.on() && ! t.isMoving() && ! engine.punch.on())      // διαλεγμένο μέρος
            for (int c = 0; c < numRowsShown(); ++c)
                if (k.lane < 0 || k.lane == blockAt (c, set))
                {
                    const auto r = rowAt (c, set);
                    g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (X (k.s), r.y * q.ky, X (k.e) - X (k.s), r.h * q.ky, 9.0f * q.s);
                    g.setColour (juce::Colours::white.withAlpha (0.75f)); g.drawRoundedRectangle (X (k.s) + 1.0f, r.y * q.ky + 1.0f, X (k.e) - X (k.s) - 2.0f, r.h * q.ky - 2.0f, 9.0f * q.s, 1.6f * juce::jmax (0.7f, q.s));
                }
        marks (g, q, beats, X);
        if (const auto& k = engine.punch; k.on()) punched (g, q, set, X, light);
        if (engine.cycleOn())                        // κύκλος: λευκή μπάρα πάνω από τα μέτρα, με το σύμβολο της επανάληψης
        {
            const float a = X (engine.pieceCycle.first), e = X (engine.pieceCycle.second), h = 22.0f * q.ky, y = (laneY - 37.0f) * q.ky;
            g.setColour (juce::Colour (0xfff3f4f6)); g.fillRoundedRectangle (a, y, e - a, h, 6.0f * q.s);
            auto p = juce::Drawable::parseSVGPath ("M-8 -1V-2A3 3 0 0 1 -5 -5H6M3.5 -8L6.5 -5L3.5 -2M8 1V2A3 3 0 0 1 5 5H-6M-3.5 2L-6.5 5L-3.5 8");
            g.setColour (juce::Colour (0xff262220));
            g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::scale (h / 22.0f).translated ((a + e) * 0.5f, y + h * 0.5f));
        }
        const auto& w = engine.linearWindow;
        if (w.second > w.first)
        {
            g.setColour (juce::Colour (0xfff3f4f6).withAlpha (0.07f)); g.fillRect (X (w.first), (laneY - 12.0f) * q.ky, X (w.second) - X (w.first), (6.0f * laneStep + 8.0f) * q.ky);
            g.setColour (juce::Colour (0xfff3f4f6)); g.fillRoundedRectangle (X (w.first), (laneY - 15.0f) * q.ky, juce::jmax (3.0f, X (w.second) - X (w.first)), 3.0f * juce::jmax (0.7f, q.s), 1.5f);
        }
    }

    // σημάδια A, B, C: σημαιάκια πάνω από τα νούμερα των μέτρων
    template <typename F> void marks (juce::Graphics& g, const LoopGrid::Geo& q, double beats, F&& X)
    {
        const auto& v = engine.linear.markers();
        const float fs = juce::jmax (0.62f, q.s), w = 25.0f * q.kx, h = 17.0f * q.ky, y = (laneY - 53.0f) * q.ky, lw = juce::jmax (1.0f, 1.6f * q.s);
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (v[i] > beats) break;
            const float x = X (v[i]);
            g.setColour (juce::Colour (0xfff3f4f6).withAlpha (0.5f)); g.fillRect (x - lw * 0.5f, y, lw, (laneY + 6.0f * laneStep - 4.0f) * q.ky - y);
            g.setColour (juce::Colour (0xfff3f4f6)); g.fillRoundedRectangle (x - lw * 0.5f, y, w, h, 3.0f * q.s);
            g.setColour (juce::Colour (0xff262220)); g.setFont (hobby::makeFont (typeface, 15.0f * fs).boldened());
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + (int) i)), juce::Rectangle<float> (x, y, w, h), juce::Justification::centred, false);
        }
    }
    // ξαναγράψιμο: κόκκινο πλαίσιο, μέσα του μόνο ό,τι έχεις παίξει ως τώρα
    template <typename F> void punched (juce::Graphics& g, const LoopGrid::Geo& q, int set, F&& X, juce::Colour (*)(int))
    {
        const auto& k = engine.punch; const float a = X (k.s), e = X (k.e), lw = 2.6f * juce::jmax (0.7f, q.s);
        g.setColour (hobby::kRed); g.fillRoundedRectangle (a, (laneY - 15.0f) * q.ky, e - a, 5.0f * juce::jmax (0.7f, q.s), 2.5f);
        const int row = k.b - set * setSize;
        if (row < 0 || row >= setSize) return;
        const auto w = rowAt (row, set);
        const juce::Rectangle<float> r (a, w.y * q.ky, e - a, (w.curve ? curveY - 4.0f : w.h) * q.ky);
        g.setColour (juce::Colour (0xff471f21)); g.fillRoundedRectangle (r, 9.0f * q.s);
        std::vector<LinearTake::Edit::Key> keys; std::vector<LinearTake::Midi> ctl;
        LinearTake::Edit::parse (engine.punchPlayed, juce::jlimit (k.s, k.e, engine.piecePos.load()), keys, ctl);
        int lo = 127, hi = 0; auto fit = [&] (int n) { lo = juce::jmin (lo, n); hi = juce::jmax (hi, n); };
        for (const auto& n : engine.linear.lane (k.b).notes) fit (n.note);
        for (const auto& n : keys) fit (n.note);
        if (hi < lo) lo = hi = 60;
        if (hi - lo < 12) { lo = (lo + hi) / 2 - 6; hi = lo + 12; }
        const float nh = juce::jmax (2.0f, 5.0f * q.ky), top = r.getY() + 11.0f * q.ky, room = r.getHeight() - 22.0f * q.ky - nh;
        g.setColour (juce::Colours::white);
        for (const auto& n : keys)
        {
            if (n.t < k.s - LinearTake::Edit::early || n.t >= k.e) continue;
            const float x0 = juce::jmax (a + 3.0f, X (n.t)), x1 = juce::jmin (e - 3.0f, X (n.e));
            g.fillRoundedRectangle (x0, top + room * (float) (hi - n.note) / (float) (hi - lo), juce::jmax (2.0f, x1 - x0 - 1.0f), nh, nh * 0.5f);
        }
        g.setColour (hobby::kRed); g.drawRoundedRectangle (r.reduced (lw * 0.5f), 9.0f * q.s, lw);
    }

    // τα τελευταία κομμάτια: ‹ 1 / 5 ›, 1 = το πιο καινούριο, ‹ = προηγούμενο
    static juce::Rectangle<float> takesRect (const LoopGrid::Geo& q) { return { 252.0f * q.kx, 22.0f * q.ky, 138.0f * q.kx, 42.0f * q.ky }; }
    void paintTakes (juce::Graphics& g, const LoopGrid::Geo& q, float fs, juce::Typeface::Ptr face, Hot& hot)
    {
        const int n = engine.takes.size(), now = engine.takes.current();
        if (n < 2) return;
        const auto r = takesRect (q); const float a = 5.5f * fs;
        g.setColour (juce::Colour (0xff3a332e)); g.fillRoundedRectangle (r, 11.0f * q.s);
        for (int side = 0; side < 2; ++side)
        {
            const int to = now < 0 ? 0 : now + (side == 0 ? 1 : -1); const bool can = to >= 0 && to < n && to != now;
            const float x = side == 0 ? r.getX() + 20.0f * q.kx : r.getRight() - 20.0f * q.kx, d = side == 0 ? -a * 0.5f : a * 0.5f, y = r.getCentreY();
            juce::Path p; p.startNewSubPath (x - d, y - a); p.lineTo (x + d, y); p.lineTo (x - d, y + a);
            g.setColour (can ? juce::Colour (0xffd9d2ca) : juce::Colour (0xff6a615a)); g.strokePath (p, juce::PathStrokeType (2.4f * juce::jmax (0.7f, q.s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            if (can) hot.push_back ({ r.withWidth (r.getWidth() * 0.5f).translated (side == 0 ? 0.0f : r.getWidth() * 0.5f, 0.0f).expanded (0.0f, 8.0f * q.ky), [this, to] { engine.openTake (to); } });
        }
        const auto mid = r.reduced (34.0f * q.kx, 0.0f);
        g.setFont (hobby::makeFont (face, 20.0f * fs).boldened()); g.setColour (juce::Colour (0xfff3f4f6));
        g.drawText (now < 0 ? juce::String::fromUTF8 ("\xe2\x80\x93") : juce::String (now + 1), mid.withTrimmedRight (mid.getWidth() * 0.62f), juce::Justification::centredRight, false);
        g.setColour (juce::Colour (0xff968e86)); g.setFont (hobby::makeFont (face, 18.0f * fs));
        g.drawText ("/ " + juce::String (n), mid.withTrimmedLeft (mid.getWidth() * 0.46f), juce::Justification::centredLeft, false);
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

    juce::Typeface::Ptr typeface;
    juce::Image cache;
    juce::String seenSig;
    int seenRev = -1, pieceRev = -1, pieceTake = -1;
    double seenMs = 0.0, cost = 0.0, seconds = 0.0;

    // Audio In: η κυματομορφή κάθε κομματιού. Όσο γράφει, ό,τι έχει μπει ως τώρα
    void sounds (juce::Graphics& g, const LoopGrid::Geo& q, float fs, juce::Typeface::Ptr face, int span)
    {
        const auto& t = engine.linear; const auto col = soundColour();
        const auto row = rowAt (soundRow, 0); const float cr = 9.0f * q.s;
        const juce::Rectangle<float> lane (laneX * q.kx, row.y * q.ky, laneW * q.kx, row.h * q.ky);
        const double beats = (double) (span * beatsPerBar);
        auto X = [&] (double beat) { return (laneX + laneW * (float) (beat / beats)) * q.kx; };
        g.setColour (juce::Colour (0xff2d2926).withAlpha (0.75f)); g.fillRoundedRectangle (lane, cr);
        const float d = 30.0f * fs;
        const juce::Rectangle<float> dot (40.0f * q.kx, lane.getCentreY() - d * 0.5f, d, d);
        g.setColour (col); g.fillEllipse (dot);
        g.setColour (juce::Colour (0xff262220));
        for (int i = 0; i < 5; ++i) { static const float hs[] { 0.16f, 0.36f, 0.56f, 0.3f, 0.14f }; const float w = d * 0.075f, h = d * hs[i]; g.fillRoundedRectangle (dot.getCentreX() + d * 0.14f * (float) (i - 2) - w * 0.5f, dot.getCentreY() - h * 0.5f, w, h, w * 0.5f); }
        g.setColour (juce::Colour (0xffe6e0d8)); g.setFont (hobby::makeFont (face, 19.0f * fs));
        g.drawText ("Audio In", dot.withX (dot.getRight() + 8.0f * q.kx).withRight (lane.getX() - 6.0f * q.kx), juce::Justification::centredLeft, true);

        const auto sound = t.isOn() ? nullptr : t.getSound();
        const auto& peaks = sound != nullptr ? sound->peaks : engine.linearCapture.livePeaks();
        if (! t.isOn() && sound == nullptr) return;   // ο ήχος ενός set έρχεται από το δίσκο σε λίγο
        std::vector<LinearTake::Clip> clips; if (t.isOn()) clips.push_back ({ 0.0, t.length(), 0.0, 0.0 }); else clips = t.lane (LinearTake::audio).clips;
        const float step = juce::jmax (1.0f, 2.0f * q.s), mid = lane.getCentreY(), half = lane.getHeight() * 0.5f - 5.0f * q.ky;
        for (const auto& c : clips)
        {
            const float x0 = X (c.s), x1 = X (juce::jmin (beats, c.e));
            if (! t.isOn()) { g.setColour (col.withAlpha (0.14f)); g.fillRoundedRectangle (x0 + 1.0f, lane.getY(), juce::jmax (2.0f, x1 - x0 - 2.0f), lane.getHeight(), cr); }
            g.setColour (col.withAlpha (0.85f));
            const double from = t.secondsTo (c.from), at = t.secondsTo (c.s);
            auto index = [&] (float x) { return (int) ((from + t.secondsTo ((double) ((x / q.kx - laneX) / laneW) * beats) - at) * 100.0); };
            int i = index (x0 + 1.0f);
            for (float x = x0 + 1.0f; x < x1 - 1.0f; x += step)
            {
                const int e = juce::jmin ((int) peaks.size(), juce::jmax (i + 1, index (x + step))); int p = 0;
                for (int k = juce::jmax (0, i); k < e; ++k) p = juce::jmax (p, (int) peaks[(size_t) k]);
                i = juce::jmax (i, e);
                float h = half * (float) p / 255.0f;
                if (c.in > 0.0) h *= juce::jlimit (0.0f, 1.0f, (x - x0) / juce::jmax (1.0f, X (c.in) - X (0.0)));   // μπαίνει σιγά μέσα στο προηγούμενο
                if (h > 0.4f) g.fillRect (x, mid - h, step * 0.72f, 2.0f * h);
            }
        }
        const auto parts = t.parts (LinearTake::audio);
        for (size_t i = 1; i < parts.size(); ++i)
            if (std::abs (parts[i].s - parts[i - 1].e) < 0.02)
            {
                const float w = juce::jmax (2.0f, 3.0f * q.s);
                g.setColour (juce::Colour (0xff262220)); g.fillRect (X (parts[i].s) - w * 0.5f, lane.getY(), w, lane.getHeight());
            }
    }

    // ψηλή σειρά: η επιλεγμένη καμπύλη και τα ονόματα
    void curves (juce::Graphics& g, const LoopGrid::Geo& q, float fs, juce::Typeface::Ptr face, juce::Rectangle<float> full, const Row& row, int b, juce::Colour col, const std::function<float (double)>& absX, double org, double beats, float k)
    {
        const auto& t = engine.linear; const auto& cs = t.lane (b).curves;
        const double len = juce::jmin (beats, t.length()), px = beats / (double) (laneW * q.kx * k);
        const std::function<float (double)> X = [&] (double beat) { return absX (org + beat); };
        const float lw = 2.4f * juce::jmax (0.7f, q.s);
        const juce::PathStrokeType pen (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        if (! row.curve) return;
        const int sel = engine.curveOf (b), n = juce::jmax (1, (int) cs.size()), first = firstChip (b);
        LinearCurve flat; flat.name = "Volume"; flat.now = flat.played = std::make_shared<const LinearCurve::Line> (2, engine.volPos[(size_t) b].load());
        const LinearCurve& c = cs.empty() ? flat : cs[(size_t) sel];
        const float top = full.getY() + curveY * q.ky, room = curveH * q.ky, bottom = top + room;
        g.setColour (juce::Colour (0xff262220).withAlpha (0.55f)); g.fillRect (full.getX(), top - 3.0f * q.ky, full.getWidth(), 1.5f * juce::jmax (0.7f, q.s));
        if (c.edited()) { LinearCurve was = c; was.now = was.played; g.setColour (col.withAlpha (0.33f)); g.strokePath (curvePath (was, 0.0, len, px, X, top, room), juce::PathStrokeType (1.5f * juce::jmax (0.7f, q.s))); }
        auto p = curvePath (c, 0.0, len, px, X, top, room);
        { auto fill = p; fill.lineTo (X (len), bottom); fill.lineTo (X (0.0), bottom); fill.closeSubPath(); g.setColour (col.withAlpha (0.15f)); g.fillPath (fill); }
        g.setColour (cs.empty() ? col.withAlpha (0.5f) : col); g.strokePath (p, pen);

        for (int i = 0; i < juce::jmin (3, n); ++i)
        {
            const auto r = chipRect (q, row.y, i); const bool on = first + i == sel;
            g.setColour (on ? juce::Colour (0xfff3f4f6) : juce::Colour (0xff3a332e)); g.fillRoundedRectangle (r, 7.0f * q.s);
            g.setColour (on ? juce::Colour (0xff262220) : juce::Colour (0xffd9d2ca)); g.setFont (hobby::makeFont (face, 16.0f * fs));
            g.drawText (cs.empty() ? juce::String ("Volume") : juce::String::fromUTF8 (cs[(size_t) (first + i)].name.c_str()), r.reduced (10.0f * q.kx, 0.0f), juce::Justification::centredLeft, true);
        }
    }

    void content (juce::Graphics& g, const LoopGrid::Geo& q, float fs, juce::Typeface::Ptr face, juce::Colour (*light) (int), int set, int span, float k)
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

        if (showSound()) sounds (g, q, fs, face, span);

        for (int c = 0; c < setSize; ++c)
        {
            const int b = set * setSize + c;
            const bool act = engine.active[(size_t) b].load() != 0;
            const juce::Colour col = light (b);
            const auto row = rowAt (c, set);
            const juce::Rectangle<float> full (laneX * q.kx, row.y * q.ky, laneW * q.kx, row.h * q.ky), lane = row.curve ? full.withHeight ((curveY - 4.0f) * q.ky) : full;
            const float cr = 9.0f * q.s;
            g.setColour (base.withAlpha (0.75f)); g.fillRoundedRectangle (full, cr);

            const float d = 30.0f * fs;
            const juce::Rectangle<float> dot (40.0f * q.kx, (row.curve ? full.getY() + 21.0f * q.ky : lane.getCentreY()) - d * 0.5f, d, d);
            g.setColour (act ? col : base.brighter (0.1f)); g.fillEllipse (dot);
            g.setColour (act ? dark : faint); g.setFont (hobby::makeFont (face, 18.0f * fs).boldened());
            g.drawText (juce::String (b + 1), dot, juce::Justification::centred, false);
            if (act && blockName)
            {
                g.setColour (juce::Colour (0xffe6e0d8)); g.setFont (hobby::makeFont (face, 19.0f * fs));
                g.drawText (blockName (b), dot.withX (dot.getRight() + 8.0f * q.kx).withRight (lane.getX() - 6.0f * q.kx), juce::Justification::centredLeft, true);
            }

            const auto& l = take.lane (b);
            if (! take.isOn()) curves (g, q, fs, face, full, row, b, col, X, org, beats, k);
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
