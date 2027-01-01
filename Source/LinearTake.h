#pragma once
// Linear: τι παίχτηκε όσο έγραφε το Rec Audio. Δύο ειδών περιεχόμενο ανά block:
//   ελεύθερο παίξιμο = νότες (Note), λούπα = κομμάτι χρόνου (Seg) που δείχνει πού άρχισε, πόσο διαρκεί ο κύκλος και τις νότες του.
// Αυτά είναι η εικόνα. Δίπλα κρατιέται ακριβώς ό,τι MIDI πήρε κάθε όργανο (Midi: και λούπες, Follow, πετάλι, bend), για να μπορεί το κομμάτι να ξαναπαιχτεί όπως ακούστηκε.
// Ο audio thread μόνο σπρώχνει μικρά γεγονότα σε ουρά χωρίς κλείδωμα (clock, note, sample). Το poll (message thread) χτίζει τη γραμμή.
// Μόνο std: δοκιμάζεται χωρίς JUCE. Χρόνος = beats του ρολογιού της Engine.
#include <array>
#include <atomic>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "LinearEdit.h"

namespace flow
{
struct LinearSound;
class LinearTake
{
public:
    static constexpr int kBlocks = 12, audio = 12, kLanes = 13;   // η τελευταία σειρά είναι το Audio In, κοινή για τα δύο sets
    static constexpr size_t kMaxNotes = 20000;                 // ανά block
    struct LoopNote { float t, d; int note; };                 // beats από την αρχή του κύκλου
    struct Note { double t, e; int note; bool open; };
    struct Seg
    {
        double s = 0.0, e = 0.0, a = 0.0, L = 0.0;             // αρχή, τέλος, αρχή κύκλου, μήκος κύκλου
        bool rec = false, first = false, open = true;          // γράφεται τώρα · το πρώτο πλακίδιο είναι η ίδια η εγγραφή · παίζει ακόμα
        std::vector<LoopNote> notes;
    };
    struct Midi { double t; uint8_t b0, b1, b2; };
    struct Tempo { double t, bpm; };
    struct Run { double t; bool on; };                         // το Play/Stop όλων, όπως το είδαν τα plugins: τα δικά τους sequencers δεν περνούν από το Midi
    static constexpr size_t kMaxMidi = 200000;                 // ανά block
    // κομμάτι ήχου: από s ως e του κομματιού ακούγεται η ηχογράφηση από το beat from της λήψης. in = πόσα beats μπαίνει μέσα στο προηγούμενο
    struct Clip { double s, e, from, in; };
    struct Lane { std::vector<Clip> clips; std::vector<Note> notes; std::vector<Seg> segs; std::vector<Midi> midi; std::vector<double> cuts; std::vector<LinearCurve> curves; };   // cuts: όπου πέρασε το μαχαιράκι, beats από την αρχή
    using Edit = LinearEdit<Lane>;
    using Part = typename Edit::Part;
    // μια λήψη έξω από το ρολόι: χρόνοι από το 0, τίποτα ανοιχτό (αποθήκευση στο set)
    // clock = το beat του ρολογιού στην αρχή της λήψης: ένα sequencer μετράει τη θέση του από εκεί
    // bar = πού πέφτει η πρώτη γραμμή μέτρου, κρατημένη από την πρώτη διόρθωση (-1 = την ορίζουν οι λούπες)
    struct Data { double length = 0.0, clock = 0.0, bar = -1.0; std::vector<Tempo> tempo; std::vector<Run> runs; std::array<Lane, kLanes> lanes; std::shared_ptr<const LinearSound> sound; std::string soundName; std::vector<double> marks; };
    // κατάσταση της λούπας ενός block στο τέλος κάθε buffer. kind: 0 δεν ακούγεται, 1 γράφεται, 2 παίζει
    struct State { int kind = 0; double a = 0.0, L = 0.0; int key = 0; };

    LinearTake() : ring (1u << 15) {}

    //==================== audio thread ====================
    // αρχή κάθε buffer: πήρε μπρος ή σταμάτησε το Rec Audio; back = πόσα beats πίσω ανήκουν στη λήψη (μόνο στο αυτόματο Rec Audio)
    void begin (double beat, bool recording, double back, bool trim, double bpm = 120.0) noexcept
    {
        jump (beat);
        listen = recording || trim;
        if (recording && (! running || std::abs (bpm - lastBpm) > 0.005)) { lastBpm = bpm; tempoNow = true; }
        if (recording && ! running) runNow = true;
        if (recording == running) { sendTempo (beat); return; }
        running = recording;
        push ({ recording ? (uint8_t) evStart : (uint8_t) evStop, 0, (uint8_t) (trim ? 1 : 0), 0, beat, back, 0.0 });
        if (recording) { for (auto& x : last) x = State(); lastLevel.fill (-1.0f); }
        sendTempo (beat);
    }
    // πριν από τα plugins κάθε buffer: τι θα δουν ως Play/Stop
    void transport (double beat, bool run) noexcept
    {
        if (running && (runNow || run != lastRun)) push ({ evRun, 0, (uint8_t) (run ? 1 : 0), 0, beat, 0.0, 0.0 });
        lastRun = run; runNow = false;
    }
    void noteOn (int b, double beat, int note) noexcept
    {
        held[(size_t) b].set ((size_t) note);
        push ({ evOn, (uint8_t) b, (uint8_t) note, 0, beat, 0.0, 0.0 });
    }
    // ό,τι φεύγει προς το όργανο του block (νότες, CC, bend, πίεση)
    void midi (int b, double beat, uint8_t b0, uint8_t b1, uint8_t b2) noexcept
    {
        if (listen) push ({ evMidi, (uint8_t) b, b0, b1, beat, (double) b2, 0.0 });
    }
    // τέλος κάθε buffer: beat1 = εκεί που έφτασε, next = εκεί που συνεχίζει (διαφέρει όταν η πρώτη λούπα ορίζει το tempo)
    void clock (double beat1, double next) noexcept { expected = beat1; jump (next); }
    void sample (int b, double beat, const State& st, const std::bitset<128>& sounding) noexcept
    {
        auto& h = held[(size_t) b];
        if ((h & ~sounding).any())
            for (int n = 0; n < 128; ++n)
                if (h[(size_t) n] && ! sounding[(size_t) n]) { h.reset ((size_t) n); push ({ evOff, (uint8_t) b, (uint8_t) n, 0, beat, 0.0, 0.0 }); }
        if (! running) return;
        auto& o = last[(size_t) b];
        if (o.kind == st.kind && (st.kind == 0 || (o.key == st.key && std::abs (o.a - st.a) < 1.0e-6 && std::abs (o.L - st.L) < 1.0e-6))) return;
        o = st;
        push ({ evLoop, (uint8_t) b, (uint8_t) st.kind, 0, beat, st.a, st.L });
    }

    // η ένταση του block (0..1, θέση πεταλιού), κάθε buffer: γράφεται μόνο όταν αλλάζει
    void level (int b, double beat, float pos) noexcept
    {
        if (! running) return;
        auto& o = lastLevel[(size_t) b];
        if (std::abs (o - pos) < 1.0e-5f) return;
        push ({ evLevel, (uint8_t) b, (uint8_t) (o < 0.0f ? 1 : 0), 0, beat, (double) pos, 0.0 }); o = pos;
    }

    //==================== message thread ====================
    // κίνηση ενός knob όσο γράφει το Rec Audio. first = η τιμή του όταν άρχισε η λήψη
    void knob (int b, int slot, int index, double beat, float v, float first, const std::string& pid, const std::string& name, bool stepped, const std::string& owner = {})
    {
        if (! on || b < 0 || b >= kBlocks) return;
        auto& r = raw[(size_t) b];
        for (auto& k : r) if (k.slot == slot && k.index == index) { if (k.pts.size() < 100000) k.pts.push_back ({ beat, v }); return; }
        if (r.size() < kMaxCurves) r.push_back ({ slot, index, pid, name, owner, stepped, first, { { beat, v } } });
    }
    // fetch (block) → οι νότες της λούπας που παίζει τώρα. Επιστρέφει true αν άλλαξε κάτι
    template <typename Fetch> bool poll (double now, Fetch&& fetch)
    {
        bool any = false; const bool was = on;
        for (;;)
        {
            const uint32_t r = rd.load (std::memory_order_relaxed);
            if (r == wr.load (std::memory_order_acquire)) break;
            const Ev e = ring[r & (uint32_t) (ring.size() - 1)];
            rd.store (r + 1, std::memory_order_release);
            apply (e, fetch); any = true;
        }
        if (on) end = std::max (origin, now);
        any = any && (was || on);           // νότες χωρίς λήψη δεν αλλάζουν τη γραμμή
        if (any) ++rev;
        return any;
    }
    bool isOn() const { return on; }
    bool empty() const { return ! on && end <= origin; }
    double length() const { return end - origin; }              // beats
    double originBeat() const { return origin; }
    double endBeat() const { return end; }
    int revision() const { return rev; }
    const std::vector<Tempo>& tempoMap() const { return tempo; }
    const std::vector<Run>& runMap() const { return runs; }
    double clockAtStart() const { return origin + clock0; }
    double seconds() const { return secondsAt (tempo, origin, end); }
    double secondsTo (double beats) const { return secondsAt (tempo, origin, origin + beats); }
    static double secondsAt (const std::vector<Tempo>& m, double from, double to)
    {
        double s = 0.0, t = from, bpm = m.empty() ? 120.0 : m.front().bpm;
        for (const auto& q : m) { if (q.t >= to) break; if (q.t > t) { s += (q.t - t) * 60.0 / bpm; t = q.t; } bpm = q.bpm; }
        return s + std::max (0.0, to - t) * 60.0 / bpm;
    }
    // αντίγραφο της λήψης ως τώρα, ακόμη και στη μέση της εγγραφής
    Data snapshot() const
    {
        Data d; d.length = std::max (0.0, end - origin); d.lanes = lanes; d.sound = sound; d.soundName = soundName; d.marks = marks;
        for (const auto& q : tempo) d.tempo.push_back ({ std::max (0.0, q.t - origin), q.bpm });
        d.bar = bar; d.clock = clockAtStart(); for (const auto& q : runs) d.runs.push_back ({ std::max (0.0, q.t - origin), q.on });
        for (auto& l : d.lanes)
        {
            if (! l.segs.empty() && l.segs.back().open && l.segs.back().rec) l.segs.pop_back();
            for (auto& n : l.notes) { n.t -= origin; n.e = n.open ? d.length : n.e - origin; n.open = false; }
            for (auto& s : l.segs) { s.s -= origin; s.a -= origin; s.e = s.open ? d.length : s.e - origin; s.open = false; }
            for (auto& m : l.midi) m.t -= origin;
        }
        return d;
    }
    // από το set. Όσο γράφει το Rec Audio η λήψη που τρέχει έχει προτεραιότητα
    bool restore (Data d)
    {
        if (on) return false;
        sound = std::move (d.sound); soundName = std::move (d.soundName); marks = std::move (d.marks);
        lanes = std::move (d.lanes); tempo = std::move (d.tempo); runs = std::move (d.runs); clock0 = d.clock; bar = d.bar; origin = 0.0; end = std::max (0.0, d.length); ++rev; fresh();
        return true;
    }
    // ο ήχος της λήψης που μόλις τελείωσε, και πού ακούγεται κάτι (δευτερόλεπτα από την αρχή)
    void attachSound (std::shared_ptr<const LinearSound> s, const std::string& name, const std::vector<std::pair<double, double>>& spans)
    {
        if (on || s == nullptr) return;
        auto& l = lanes[audio]; l = Lane();
        for (const auto& q : spans)
        {
            const double a = beatsAt (q.first), e = std::min (beatsAt (q.second), stopEnd - origin);
            if (e - a > 0.05) l.clips.push_back ({ a, e, a, 0.0 });
        }
        if (l.clips.empty()) return;
        end = std::max (end, std::min (stopEnd, origin + l.clips.back().e + 4.0));   // το αυτόματο Rec Audio δεν κόβει ήχο που ακουγόταν μετά την τελευταία νότα
        for (auto& x : lanes) for (auto& c : x.curves) { c.now = c.played = stretched (*c.played); }
        sound = std::move (s); soundName = name; ++rev;
    }
    // ο ήχος ενός set έρχεται από το δίσκο λίγο αργότερα
    bool setSound (std::shared_ptr<const LinearSound> s, const std::string& name) { if (on || s == nullptr || name != soundName) return false; sound = std::move (s); ++rev; return true; }
    std::shared_ptr<const LinearSound> getSound() const { return sound; }
    const std::string& getSoundName() const { return soundName; }
    double beatsAt (double secs) const               // από την αρχή του κομματιού, στο tempo της λήψης
    {
        double t = origin, bpm = tempo.empty() ? 120.0 : tempo.front().bpm;
        for (const auto& q : tempo)
        {
            if (q.t > t) { const double d = (q.t - t) * 60.0 / bpm; if (d >= secs) break; secs -= d; t = q.t; }
            bpm = q.bpm;
        }
        return t - origin + secs * bpm / 60.0;
    }
    void clear() { if (! on) restore ({}); }
    // τα blocks άλλαξαν θέση: dest[i] = νέα θέση του i
    void permute (const std::array<int, kBlocks>& dest)
    {
        std::array<Lane, kLanes> n; n[audio] = std::move (lanes[audio]);
        for (size_t i = 0; i < kBlocks; ++i) n[(size_t) dest[i]] = std::move (lanes[i]);
        std::array<std::vector<Raw>, kBlocks> r; for (size_t i = 0; i < kBlocks; ++i) r[(size_t) dest[i]] = std::move (raw[i]);
        raw = std::move (r); lanes = std::move (n); ++rev; fresh();
    }
    const Lane& lane (int b) const { return lanes[(size_t) b]; }
    int droppedEvents() const { return dropped.load(); }
    // πού πέφτουν τα μέτρα: beats από την αρχή της λήψης ως την πρώτη γραμμή μέτρου των λουπών (0 όσο δεν υπάρχει λούπα)
    double barOffset() const
    {
        if (bar >= 0.0) return bar;
        const Seg* f = nullptr;
        for (const auto& l : lanes) for (const auto& s : l.segs) if (! s.rec && (f == nullptr || s.s < f->s)) f = &s;
        if (f == nullptr) return 0.0;
        double p = std::fmod (f->a - origin, 4.0); if (p < 0.0) p += 4.0;
        return p > 3.98 || p < 0.02 ? 0.0 : p;
    }

    //==================== διορθώσεις (message thread) ====================
    // Χρόνοι σε beats από την αρχή του κομματιού. b = block, ή all για όλα μαζί. false = δεν άλλαξε τίποτα (και όσο γράφει το Rec Audio).
    // Κάθε κλήση που πετυχαίνει είναι ένα βήμα αναίρεσης. Ένα σύρσιμο (beginMove, moveTo..., endMove) είναι ένα βήμα όλο μαζί.
    static constexpr int all = -1;
    std::vector<Part> parts (int b) const
    {
        if (on || b < 0 || b >= kLanes) return {};
        return Edit::parts (lanes[(size_t) b], length(), barOffset());
    }
    // το κομμάτι που πιάνει μεγαλύτερο μέρος του [from, to)· ένα pad είναι συνήθως ένα μέτρο
    bool partAt (int b, double from, double to, Part& p) const
    {
        double best = 1.0e-6;
        for (const auto& q : parts (b)) if (const double o = std::min (to, q.e) - std::max (from, q.s); o > best) { best = o; p = q; }
        return best > 1.0e-6;
    }
    bool hasContent (int b, double from, double to) const
    {
        for (int i = b < 0 ? 0 : b; i < (b < 0 ? kLanes : b + 1); ++i) { Part p; if (partAt (i, from, to, p)) return true; }
        return false;
    }
    bool split (int b, double at)
    {
        if (at < 0.05 || at > length() - 0.05) return false;
        return edit (b, [&] (Lane& l, int i)
        {
            bool in = false; for (const auto& p : parts (i)) in |= at > p.s + 0.05 && at < p.e - 0.05;
            if (! in) return false;
            l.cuts.insert (std::upper_bound (l.cuts.begin(), l.cuts.end(), at), at);
            return true;
        });
    }
    bool erase (int b, double from, double to)
    {
        from = std::max (0.0, from); to = std::min (length(), to);
        if (to - from < 0.05) return false;
        return edit (b, [&] (Lane& l, int i) { if (! hasContent (i, from, to)) return false; Edit::put (l, from, to, nullptr, length()); return true; });
    }
    // ό,τι υπήρχε στον προορισμό αντικαθίσταται. Αν περισσεύει στο τέλος, το κομμάτι μεγαλώνει
    bool copy (int b, double from, double to, double dest)
    {
        from = std::max (0.0, from); to = std::min (length(), to); dest = std::max (0.0, dest);
        if (to - from < 0.05 || std::abs (dest - from) < 0.01 || dest + to - from > kMaxBeats) return false;
        const double was = length(), now = std::max (was, dest + to - from);
        if (b != all && ! hasContent (b, from, to)) return false;
        return edit (b, [&] (Lane& l, int i)
        {
            if (! hasContent (i, from, to) && ! hasContent (i, dest, dest + to - from)) return false;
            auto c = Edit::cut (l, from, to, was); for (auto& s : c.segs) s.first = false;
            Edit::put (l, dest, dest + to - from, &c, was); return true;
        }, now);
    }
    // η λούπα [from, to) φτάνει ως το newTo: επαναλαμβάνεται, ή κόβεται αν είναι πιο κοντά
    bool setLoopEnd (int b, double from, double to, double newTo)
    {
        if (b < 0 || b >= kBlocks || on || newTo - from < 0.25 || newTo > kMaxBeats) return false;
        if (newTo < to) return erase (b, newTo, to);
        double L = 0.0; for (const auto& s : lanes[(size_t) b].segs) if (s.s - origin < to - 0.02 && s.e - origin > to - 0.05) L = s.L;
        L = std::min (L, to - from);
        if (L < 0.05 || newTo - to < 0.05) return false;
        const double was = length();
        return edit (b, [&] (Lane& l, int)
        {
            for (double t = to; t < newTo - 0.05; t += L)
            {
                const double n = std::min (L, newTo - t), len = std::max (was, t);
                auto c = Edit::cut (l, t - L, t - L + n, len); for (auto& s : c.segs) s.first = false; c.cuts.clear();
                Edit::put (l, t, t + n, &c, len);
                l.cuts.erase (std::remove_if (l.cuts.begin(), l.cuts.end(), [t] (double q) { return std::abs (q - t) < 0.01; }), l.cuts.end());
            }
            return true;
        }, std::max (was, newTo));
    }
    // σύρσιμο: το [from, to) πηγαίνει delta beats πιο πέρα από εκεί που ξεκίνησε
    bool beginMove (int b, double from, double to)
    {
        endMove(); endCurve();
        from = std::max (0.0, from); to = std::min (length(), to);
        if (on || to - from < 0.05 || ! hasContent (b, from, to)) return false;
        moving = true; moved = false; mvB = b; mvFrom = from; mvTo = to; mvBy = 0.0;
        return true;
    }
    bool moveTo (double delta)
    {
        if (! moving || on) return false;
        delta = std::max (-mvFrom, std::min (kMaxBeats - mvTo, delta));
        if (std::abs (delta - mvBy) < 1.0e-6) return false;
        if (moved) { undo (false); moved = false; }
        mvBy = delta;
        if (std::abs (delta) < 0.01) { mvBy = 0.0; return true; }
        const double was = length();
        moved = edit (mvB, [&] (Lane& l, int i)
        {
            if (! hasContent (i, mvFrom, mvTo)) return false;
            const auto c = Edit::cut (l, mvFrom, mvTo, was);
            Edit::put (l, mvFrom, mvTo, nullptr, was);
            Edit::put (l, mvFrom + mvBy, mvTo + mvBy, &c, was); return true;
        }, std::max (was, mvTo + mvBy));
        return moved;
    }
    void endMove() { moving = moved = false; }
    bool isMoving() const { return moving; }
    Part movingPart() const { return { mvFrom + mvBy, mvTo + mvBy, false }; }
    int movingBlock() const { return mvB; }

    //==================== καμπύλες ====================
    // ένα πιάσιμο (beginCurve, shapeCurve..., endCurve) είναι ένα βήμα αναίρεσης. j = ποια καμπύλη του block. Χωρίς καμπύλη έντασης, φτιάχνεται μία ίσια στο level
    bool beginCurve (int b, int j, float level = 1.0f)
    {
        endMove(); endCurve();
        if (on || b < 0 || b >= kBlocks || length() <= 0.0) return false;
        const auto& c = lanes[(size_t) b].curves;
        if (j < 0 || (j >= (int) c.size() && ! (j == 0 && c.empty()))) return false;
        shaping = true; shaped = false; cvB = b; cvJ = (size_t) j; cvLevel = level;
        cvBase = c.empty() ? std::make_shared<const LinearCurve::Line> (LinearCurve::count (length()), level) : c[(size_t) j].now;
        return true;
    }
    bool shapeCurve (const std::vector<LinearCurve::Bump>& bumps)
    {
        if (! shaping || on) return false;
        if (shaped) { undo (false); shaped = false; }
        LinearCurve::Line l = *cvBase; bool any = false;
        cvBumps = bumps;
        const auto& cs = lanes[(size_t) cvB].curves;
        if (cvJ < cs.size() && cs[cvJ].stepped) for (auto& q : cvBumps) q.flat = true;
        for (const auto& q : cvBumps) if (q.up != 0.0f || q.move != 0.0) { l = LinearCurve::bend (l, q); any = true; }
        if (any) shaped = setLine (cvB, cvJ, std::move (l), cvLevel);
        return true;
    }
    void endCurve() { shaping = shaped = false; cvBase.reset(); cvBumps.clear(); }
    bool isShaping() const { return shaping; }
    int shapingBlock() const { return cvB; }
    const std::vector<LinearCurve::Bump>& curveBumps() const { return cvBumps; }   // όσο κρατιέται
    int numCurves (int b) const { return (int) lanes[(size_t) b].curves.size(); }
    // πίσω σε αυτό που παίχτηκε (played) ή ίσιωμα, από from ως to
    bool healCurve (int b, int j, double from, double to, bool played)
    {
        if (on || b < 0 || b >= kBlocks || j < 0 || j >= (int) lanes[(size_t) b].curves.size()) return false;
        const auto& c = lanes[(size_t) b].curves[(size_t) j];
        from = std::max (0.0, from); to = std::min (length(), to);
        if (to - from < 0.05 || (played && ! c.edited())) return false;
        LinearCurve::Line l = *c.now;
        if (! played) LinearCurve::bridge (l, from, to, c.stepped);
        else if (from < 0.01 && to > length() - 0.01) return edit (b, [&] (Lane& x, int) { x.curves[(size_t) j].now = x.curves[(size_t) j].played; return true; });
        else LinearCurve::put (l, from, LinearCurve::part (*c.played, from, to, c.stepped), to - from, c.stepped);
        if (l == *c.now) return false;
        return setLine (b, (size_t) j, std::move (l), 1.0f);
    }

    //==================== χρόνος, σημάδια, ξαναγράψιμο ====================
    // τα μέτρα [from, to) φεύγουν από όλο το κομμάτι και το υπόλοιπο έρχεται μπροστά
    bool removeTime (double from, double to)
    {
        from = std::max (0.0, from); to = std::min (length(), to);
        if (on || to - from < 0.05 || length() - (to - from) < 0.25) return false;
        endMove(); endCurve(); settleOrigin();
        const double len = to - from, was = length();
        Map m = map();
        Edit::closeMap (m.tempo, from, to, [] (const Tempo& x, const Tempo& y) { return std::abs (x.bpm - y.bpm) < 1.0e-6; });
        Edit::closeMap (m.runs, from, to, [] (const Run& x, const Run& y) { return x.on == y.on; });
        m.marks.clear(); for (const double q : marks) if (q < from - 0.01) m.marks.push_back (q); else if (q >= to - 0.01) m.marks.push_back (q - len);
        if (from <= bar + 0.01) m.bar = phase (bar - len);      // έφυγε η αρχή: τα μέτρα μετρούν από ό,τι έμεινε
        return retime (std::move (m), was - len, { from, -len }, [&] (Lane& l) { Edit::close (l, from, to, was); });
    }
    // ανοίγουν len beats κενά στο at, όλα από εκεί και μετά πάνε πιο πέρα
    bool insertTime (double at, double len)
    {
        at = std::max (0.0, at);
        if (on || length() <= 0.0 || len < 0.05 || at > length() - 0.01 || length() + len > kMaxBeats) return false;
        endMove(); endCurve(); settleOrigin();
        const double was = length();
        Map m = map();
        Edit::openMap (m.tempo, at, len); Edit::openMap (m.runs, at, len);
        for (double& q : m.marks) if (q >= at - 0.01) q += len;
        if (at < bar - 0.01) m.bar = phase (bar + len);
        return retime (std::move (m), was + len, { at, len }, [&] (Lane& l) { Edit::open (l, at, len, was); });
    }
    static constexpr size_t kMaxMarks = 26;                    // A ως Z
    const std::vector<double>& markers() const { return marks; }
    // σημάδι στο at, ή βγαίνει αν υπάρχει ήδη εκεί. 1 μπήκε, -1 βγήκε, 0 τίποτα
    int toggleMarker (double at)
    {
        if (on || length() <= 0.0 || at < 0.0 || at > length()) return 0;
        endMove(); endCurve(); settleOrigin();
        Map m = map(); int did = 1;
        for (size_t i = 0; i < m.marks.size() && did > 0; ++i) if (std::abs (m.marks[i] - at) < 0.05) { m.marks.erase (m.marks.begin() + (std::ptrdiff_t) i); did = -1; }
        if (did > 0) { if (m.marks.size() >= kMaxMarks) return 0; m.marks.insert (std::upper_bound (m.marks.begin(), m.marks.end(), at), at); }
        Step st; st.end = end; st.map = std::make_shared<Map> (std::move (m)); swapMap (st); keep (std::move (st));
        return did;
    }
    // ό,τι παίχτηκε από πάνω παίρνει τη θέση των παλιών νοτών του b στο [from, to). Χωρίς καμία νότα μένει το παλιό
    bool rewrite (int b, double from, double to, const std::vector<Midi>& played, double playedEnd)
    {
        from = std::max (0.0, from); to = std::min (length(), to);
        if (on || b < 0 || b >= kBlocks || to - from < 0.05) return false;
        endMove(); endCurve();
        Lane in; in.midi = played;
        std::vector<typename Edit::Key> keys; std::vector<Midi> ctl; Edit::parse (played, std::max (to, playedEnd), keys, ctl);
        for (const auto& k : keys) in.notes.push_back ({ k.t, k.e, k.note, false });
        const auto c = Edit::cut (in, from, to, std::max (to, playedEnd));
        if (c.keys.empty()) return false;
        return edit (b, [&] (Lane& l, int) { Edit::put (l, from, to, &c, length()); return true; });
    }
    struct Move { double at = 0.0, len = 0.0; };                // μπήκαν len beats στο at, ή έφυγαν (len < 0)
    std::vector<Move> takeMoves() { return std::exchange (moves, {}); }

    bool canUndo() const { return ! on && ! past.empty(); }
    bool canRedo() const { return ! on && ! next.empty(); }
    bool undo() { endMove(); endCurve(); return undo (true); }
    bool redo() { endMove(); endCurve(); return canRedo() && swapStep (next, past); }

    int takeId() const { return id; }                     // αλλάζει όταν έρχεται άλλο κομμάτι, όχι με μια διόρθωση
    uint32_t takeDirty() { return std::exchange (dirty, 0u); }   // blocks που άλλαξαν από διόρθωση από την προηγούμενη φορά

private:
    static constexpr double kMaxBeats = 20000.0;
    static constexpr size_t kMaxUndo = 64;
    struct Map { std::vector<Tempo> tempo; std::vector<Run> runs; std::vector<double> marks; double bar = -1.0; };   // ό,τι αφορά όλο το κομμάτι
    struct Step { std::vector<std::pair<int, Lane>> lanes; double end = 0.0; std::shared_ptr<Map> map; Move move; };
    std::vector<double> marks; std::vector<Move> moves;
    Map map() const { return { tempo, runs, marks, bar }; }
    static double phase (double x) { x = std::fmod (x, 4.0); if (x < 0.0) x += 4.0; return x > 3.98 || x < 0.02 ? 0.0 : x; }
    void swapMap (Step& s)
    {
        if (s.map == nullptr) return;
        std::swap (tempo, s.map->tempo); std::swap (runs, s.map->runs); std::swap (marks, s.map->marks); std::swap (bar, s.map->bar);
    }
    void keep (Step st) { past.push_back (std::move (st)); if (past.size() > kMaxUndo) past.erase (past.begin()); next.clear(); ++rev; }
    template <typename Fn> bool retime (Map m, double newEnd, Move mv, Fn&& fn)
    {
        Step st; st.end = end; st.map = std::make_shared<Map> (std::move (m)); st.move = { mv.at, -mv.len };
        for (int i = 0; i < kLanes; ++i) { st.lanes.push_back ({ i, lanes[(size_t) i] }); fn (lanes[(size_t) i]); dirty |= 1u << i; }
        swapMap (st); end = newEnd; moves.push_back (mv); keep (std::move (st));
        return true;
    }
    std::vector<Step> past, next;
    bool moving = false, moved = false; int mvB = 0; double mvFrom = 0.0, mvTo = 0.0, mvBy = 0.0;
    std::vector<LinearCurve::Bump> cvBumps;
    bool shaping = false, shaped = false; int cvB = 0; size_t cvJ = 0; float cvLevel = 1.0f; std::shared_ptr<const LinearCurve::Line> cvBase;
    bool setLine (int b, size_t j, LinearCurve::Line l, float level)
    {
        return edit (b, [&] (Lane& x, int)
        {
            if (x.curves.empty())
            {
                LinearCurve c; c.name = "Volume";
                c.now = c.played = std::make_shared<const LinearCurve::Line> (l.size(), level);
                x.curves.push_back (std::move (c));
            }
            x.curves[j].now = std::make_shared<const LinearCurve::Line> (std::move (l));
            return true;
        });
    }
    int id = 0; uint32_t dirty = 0;
    void fresh() { past.clear(); next.clear(); moving = moved = false; endCurve(); moves.clear(); dirty = 0; ++id; }
    void settleOrigin()   // μετά την εγγραφή οι χρόνοι είναι του ρολογιού: από την πρώτη διόρθωση μετρούν από το 0
    {
        if (bar >= 0.0 && origin == 0.0) return;
        auto d = snapshot(); d.bar = barOffset();
        lanes = std::move (d.lanes); tempo = std::move (d.tempo); runs = std::move (d.runs); clock0 = d.clock; bar = d.bar; origin = 0.0; end = d.length;
    }
    template <typename Fn> bool edit (int b, Fn&& fn, double newEnd = -1.0)
    {
        if (on || b >= kLanes || length() <= 0.0) return false;
        settleOrigin();
        Step st; st.end = end;
        for (int i = b < 0 ? 0 : b; i < (b < 0 ? kLanes : b + 1); ++i)
        {
            Lane l = lanes[(size_t) i];
            if (! fn (l, i)) continue;
            st.lanes.push_back ({ i, std::move (l) });
        }
        if (st.lanes.empty()) return false;
        for (auto& x : st.lanes) { std::swap (lanes[(size_t) x.first], x.second); dirty |= 1u << x.first; }
        if (newEnd > end) end = newEnd;
        keep (std::move (st));
        return true;
    }
    bool undo (bool keep)
    {
        if (! canUndo()) return false;
        swapStep (past, next); if (! keep) next.pop_back();
        return true;
    }
    bool swapStep (std::vector<Step>& from, std::vector<Step>& to)
    {
        Step s = std::move (from.back()); from.pop_back();
        for (auto& x : s.lanes) { std::swap (lanes[(size_t) x.first], x.second); dirty |= 1u << x.first; }
        if (s.move.len != 0.0) { moves.push_back (s.move); s.move.len = -s.move.len; }
        swapMap (s); std::swap (end, s.end); to.push_back (std::move (s)); ++rev;
        return true;
    }

    enum : uint8_t { evStart, evStop, evShift, evOn, evOff, evLoop, evMidi, evTempo, evRun, evLevel };
    struct Ev { uint8_t type, b, n, pad; double beat, x, y; };
    std::vector<Ev> ring;
    std::atomic<uint32_t> wr { 0 }, rd { 0 };
    std::atomic<int> dropped { 0 };
    // audio thread
    bool running = false, listen = false, tempoNow = false, lastRun = true, runNow = false;
    double lastBpm = 0.0;
    void sendTempo (double beat) noexcept { if (tempoNow && running) push ({ evTempo, 0, 0, 0, beat, lastBpm, 0.0 }); tempoNow = false; }
    double expected = -1.0e18;
    std::array<State, kBlocks> last {};
    std::array<std::bitset<128>, kBlocks> held {};
    std::array<float, kBlocks> lastLevel {};
    // message thread
    static constexpr size_t kMaxCurves = 24;               // ανά block
    struct Raw { int slot, index; std::string id, name, owner; bool stepped; float first; std::vector<std::pair<double, float>> pts; };
    std::array<std::vector<Raw>, kBlocks> raw;             // ό,τι κουνήθηκε, ως το τέλος της λήψης
    std::shared_ptr<const LinearCurve::Line> stretched (const LinearCurve::Line& l) const
    {
        auto o = std::make_shared<LinearCurve::Line> (l); if (! l.empty()) o->resize (std::max (l.size(), LinearCurve::count (length())), l.back()); return o;
    }
    void drawCurves()
    {
        for (size_t b = 0; b < kBlocks; ++b)
        {
            auto& l = lanes[b]; l.curves.clear();
            std::stable_sort (raw[b].begin(), raw[b].end(), [] (const Raw& x, const Raw& y) { return (x.slot < 0) > (y.slot < 0); });   // η ένταση πάντα πρώτη
            for (auto& k : raw[b])
            {
                if (k.slot < 0 && l.midi.empty() && l.notes.empty() && l.segs.empty()) continue;
                for (auto& p : k.pts) p.first -= origin;
                LinearCurve c; c.slot = k.slot; c.index = k.index; c.id = k.id; c.name = k.name; c.owner = k.owner; c.stepped = k.stepped;
                auto line = LinearCurve::draw (k.pts, k.first, end - origin, k.stepped);
                if (k.slot >= 0) { const auto m = std::minmax_element (line.begin(), line.end()); if (*m.second - *m.first < 0.004f) continue; }
                c.now = c.played = std::make_shared<const LinearCurve::Line> (std::move (line));
                l.curves.push_back (std::move (c));
            }
            raw[b].clear();
        }
    }
    std::array<Lane, kLanes> lanes;
    std::shared_ptr<const LinearSound> sound; std::string soundName; double stopEnd = 0.0;
    std::vector<Tempo> tempo;
    std::vector<Run> runs;
    double clock0 = 0.0, origin = 0.0, end = 0.0, bar = -1.0;
    bool on = false;
    int rev = 0;

    void push (const Ev& e) noexcept
    {
        const uint32_t w = wr.load (std::memory_order_relaxed);
        if (w - rd.load (std::memory_order_acquire) >= (uint32_t) ring.size()) { ++dropped; return; }
        ring[w & (uint32_t) (ring.size() - 1)] = e;
        wr.store (w + 1, std::memory_order_release);
    }
    void jump (double beat) noexcept   // το ρολόι πήδηξε (νέο tempo από λούπα, Ableton Link): ό,τι έχει γραφτεί μετακινείται μαζί του
    {
        if (expected > -1.0e17 && std::abs (beat - expected) > 0.01) push ({ evShift, 0, 0, 0, beat, beat - expected, 0.0 });
        expected = beat;
    }

    static void close (Seg& s, double t)
    {
        if (s.L > 0.0) { const double q = s.a + std::round (t - s.a); if (std::abs (q - t) < 0.1) t = q; }   // τα στοπ πέφτουν σε beat: το buffer αργεί λίγα ms
        s.e = std::max (s.s, t); s.open = false;
    }

    template <typename Fetch> void apply (const Ev& e, Fetch& fetch)
    {
        auto& l = lanes[(size_t) e.b];
        switch (e.type)
        {
            case evStart:
            {
                origin = e.beat - e.x; end = e.beat; on = true;
                for (auto& x : lanes) { x.segs.clear(); x.notes.clear(); x.midi.clear(); }
                for (auto& x : lanes) { x.cuts.clear(); x.curves.clear(); x.clips.clear(); }
                sound.reset(); soundName.clear(); marks.clear();
                for (auto& x : raw) x.clear();
                tempo.clear(); runs.clear(); clock0 = 0.0; bar = -1.0; fresh();
                if (e.x > 0.0)   // αυτόματο Rec Audio: η νότα που το ξεκίνησε παίχτηκε λίγο πριν
                    for (const auto& p : pre) if (p.n.t >= origin) lanes[(size_t) p.b].notes.push_back (p.n);
                if (e.x > 0.0) for (const auto& p : preMidi) if (p.second.t >= origin) lanes[p.first].midi.push_back (p.second);
                pre.clear(); preMidi.clear();
                break;
            }
            case evStop:
            {
                if (! on) break;
                stopEnd = end = e.beat; on = false;
                double lastT = origin; bool loop = false;
                for (auto& x : lanes)
                {
                    for (auto& n : x.notes) { if (n.open) { n.e = end; n.open = false; } lastT = std::max (lastT, n.e); }
                    if (! x.segs.empty() && x.segs.back().open)
                    {
                        if (x.segs.back().rec) x.segs.pop_back();   // μισή εγγραφή: οι νότες της μένουν ως ελεύθερες
                        else { x.segs.back().e = end; x.segs.back().open = false; loop = true; }
                    }
                    if (! x.segs.empty()) lastT = std::max (lastT, x.segs.back().e);
                }
                if (e.n != 0 && ! loop) { end = std::min (end, lastT + 4.0); for (auto& x : lanes) while (! x.midi.empty() && x.midi.back().t > end) x.midi.pop_back(); }   // αυτόματο Rec Audio: κόβει κι αυτό την ησυχία στο τέλος
                drawCurves();
                break;
            }
            case evShift:
                origin += e.x; end += e.x;
                for (auto& x : lanes)
                {
                    for (auto& n : x.notes) { n.t += e.x; n.e += e.x; }
                    for (auto& s : x.segs) { s.s += e.x; s.e += e.x; s.a += e.x; }
                    for (auto& m : x.midi) m.t += e.x;
                }
                for (auto& x : raw) for (auto& k : x) for (auto& p : k.pts) p.first += e.x;
                for (auto& p : pre) { p.n.t += e.x; p.n.e += e.x; }
                for (auto& p : preMidi) p.second.t += e.x;
                for (auto& q : tempo) q.t += e.x;
                for (auto& q : runs) q.t += e.x;
                break;
            case evOn:
                if (! on) { hold (e); break; }
                shut (l, e.n, e.beat);
                if (l.notes.size() < kMaxNotes) l.notes.push_back ({ e.beat, e.beat, (int) e.n, true });
                break;
            case evOff:
                if (on) shut (l, e.n, e.beat);
                else for (auto& p : pre) if (p.b == e.b && p.n.note == e.n && p.n.open) { p.n.e = e.beat; p.n.open = false; }
                break;
            case evLoop:
                if (on) loop (l, e, fetch);
                break;
            case evMidi:
            {
                const Midi m { e.beat, e.n, e.pad, (uint8_t) e.x };
                if (on) { if (l.midi.size() < kMaxMidi) l.midi.push_back (m); }
                else { if (preMidi.size() >= 256) preMidi.erase (preMidi.begin(), preMidi.begin() + 128); preMidi.push_back ({ (size_t) e.b, m }); }
                break;
            }
            case evTempo:
                if (on) tempo.push_back ({ tempo.empty() ? origin : e.beat, e.x });
                break;
            case evLevel:
                if (on) knob (e.b, LinearCurve::volume, 0, e.n != 0 ? origin : e.beat, (float) e.x, (float) e.x, {}, "Volume", false);
                break;
            case evRun:
                if (on) runs.push_back ({ runs.empty() ? origin : e.beat, e.n != 0 });
                break;
            default: break;
        }
    }

    static void shut (Lane& l, int note, double t)
    {
        for (size_t i = l.notes.size(), k = 0; i-- > 0 && k < 256; ++k)
            if (l.notes[i].open && l.notes[i].note == note) { l.notes[i].e = std::max (t, l.notes[i].t); l.notes[i].open = false; return; }
    }

    template <typename Fetch> void loop (Lane& l, const Ev& e, Fetch& fetch)
    {
        Seg* cur = ! l.segs.empty() && l.segs.back().open ? &l.segs.back() : nullptr;
        if (e.n == 0)
        {
            if (cur == nullptr) return;
            if (cur->rec) l.segs.pop_back(); else close (*cur, e.beat);
            return;
        }
        if (e.n == 1)
        {
            if (cur != nullptr && cur->rec) { cur->s = cur->a = std::max (origin, e.x); return; }   // η αρχή κουμπώνει στην πρώτη νότα
            if (cur != nullptr) close (*cur, e.beat);
            Seg s; s.rec = true; s.s = s.a = std::max (origin, e.x);
            l.segs.push_back (std::move (s));
            return;
        }
        Seg s; s.a = e.x; s.L = e.y; s.notes = fetch ((int) e.b);
        if (cur != nullptr && cur->rec)
        {
            s.first = e.x >= origin - 1.0e-6; s.s = std::max (origin, e.x);
            // οι νότες της εγγραφής ζουν πια μέσα στο πλακίδιο
            l.notes.erase (std::remove_if (l.notes.begin(), l.notes.end(), [&s] (const Note& n) { return n.t >= s.s - 0.05; }), l.notes.end());
            l.segs.pop_back();
        }
        else
        {
            if (cur != nullptr) close (*cur, e.beat);
            s.s = std::abs (e.x - e.beat) < 0.1 ? e.x : e.beat;
            if (cur != nullptr) s.s = cur->e;
            s.s = std::max (origin, s.s);
            if (s.s - origin < 0.1) s.s = origin;   // έπαιζε ήδη όταν ξεκίνησε η λήψη
        }
        l.segs.push_back (std::move (s));
    }

    struct Pre { uint8_t b; Note n; };
    std::vector<std::pair<size_t, Midi>> preMidi;
    std::vector<Pre> pre;                          // λίγες νότες πριν από τη λήψη
    void hold (const Ev& e)
    {
        if (pre.size() >= 64) pre.erase (pre.begin(), pre.begin() + 32);
        pre.push_back ({ e.b, { e.beat, e.beat, (int) e.n, true } });
    }
};
}
