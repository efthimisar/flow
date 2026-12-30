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
#include <utility>
#include <vector>

namespace flow
{
class LinearTake
{
public:
    static constexpr int kBlocks = 12;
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
    struct Lane { std::vector<Note> notes; std::vector<Seg> segs; std::vector<Midi> midi; };
    // μια λήψη έξω από το ρολόι: χρόνοι από το 0, τίποτα ανοιχτό (αποθήκευση στο set)
    // clock = το beat του ρολογιού στην αρχή της λήψης: ένα sequencer μετράει τη θέση του από εκεί
    struct Data { double length = 0.0, clock = 0.0; std::vector<Tempo> tempo; std::vector<Run> runs; std::array<Lane, kBlocks> lanes; };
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
        if (recording) for (auto& x : last) x = State();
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

    //==================== message thread ====================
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
        Data d; d.length = std::max (0.0, end - origin); d.lanes = lanes;
        for (const auto& q : tempo) d.tempo.push_back ({ std::max (0.0, q.t - origin), q.bpm });
        d.clock = clockAtStart(); for (const auto& q : runs) d.runs.push_back ({ std::max (0.0, q.t - origin), q.on });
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
        lanes = std::move (d.lanes); tempo = std::move (d.tempo); runs = std::move (d.runs); clock0 = d.clock; origin = 0.0; end = std::max (0.0, d.length); ++rev;
        return true;
    }
    void clear() { if (! on) restore ({}); }
    // τα blocks άλλαξαν θέση: dest[i] = νέα θέση του i
    void permute (const std::array<int, kBlocks>& dest)
    {
        std::array<Lane, kBlocks> n;
        for (size_t i = 0; i < lanes.size(); ++i) n[(size_t) dest[i]] = std::move (lanes[i]);
        lanes = std::move (n); ++rev;
    }
    const Lane& lane (int b) const { return lanes[(size_t) b]; }
    int droppedEvents() const { return dropped.load(); }
    // πού πέφτουν τα μέτρα: beats από την αρχή της λήψης ως την πρώτη γραμμή μέτρου των λουπών (0 όσο δεν υπάρχει λούπα)
    double barOffset() const
    {
        const Seg* f = nullptr;
        for (const auto& l : lanes) for (const auto& s : l.segs) if (! s.rec && (f == nullptr || s.s < f->s)) f = &s;
        if (f == nullptr) return 0.0;
        double p = std::fmod (f->a - origin, 4.0); if (p < 0.0) p += 4.0;
        return p > 3.98 || p < 0.02 ? 0.0 : p;
    }

private:
    enum : uint8_t { evStart, evStop, evShift, evOn, evOff, evLoop, evMidi, evTempo, evRun };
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
    // message thread
    std::array<Lane, kBlocks> lanes;
    std::vector<Tempo> tempo;
    std::vector<Run> runs;
    double clock0 = 0.0, origin = 0.0, end = 0.0;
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
                tempo.clear(); runs.clear(); clock0 = 0.0;
                if (e.x > 0.0)   // αυτόματο Rec Audio: η νότα που το ξεκίνησε παίχτηκε λίγο πριν
                    for (const auto& p : pre) if (p.n.t >= origin) lanes[(size_t) p.b].notes.push_back (p.n);
                if (e.x > 0.0) for (const auto& p : preMidi) if (p.second.t >= origin) lanes[p.first].midi.push_back (p.second);
                pre.clear(); preMidi.clear();
                break;
            }
            case evStop:
            {
                if (! on) break;
                end = e.beat; on = false;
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
