#pragma once
// Linear: τι παίχτηκε όσο έγραφε το Rec Audio. Δύο ειδών περιεχόμενο ανά block:
//   ελεύθερο παίξιμο = νότες (Note), λούπα = κομμάτι χρόνου (Seg) που δείχνει πού άρχισε, πόσο διαρκεί ο κύκλος και τις νότες του.
// Ο audio thread μόνο σπρώχνει μικρά γεγονότα σε ουρά χωρίς κλείδωμα (clock, note, sample). Το poll (message thread) χτίζει τη γραμμή.
// Μόνο std: δοκιμάζεται χωρίς JUCE. Χρόνος = beats του ρολογιού της Engine.
#include <array>
#include <atomic>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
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
    struct Lane { std::vector<Note> notes; std::vector<Seg> segs; };
    // κατάσταση της λούπας ενός block στο τέλος κάθε buffer. kind: 0 δεν ακούγεται, 1 γράφεται, 2 παίζει
    struct State { int kind = 0; double a = 0.0, L = 0.0; int key = 0; };

    LinearTake() : ring (1u << 15) {}

    //==================== audio thread ====================
    // αρχή κάθε buffer: πήρε μπρος ή σταμάτησε το Rec Audio; back = πόσα beats πίσω ανήκουν στη λήψη (μόνο στο αυτόματο Rec Audio)
    void begin (double beat, bool recording, double back, bool trim) noexcept
    {
        jump (beat);
        if (recording == running) return;
        running = recording;
        push ({ recording ? (uint8_t) evStart : (uint8_t) evStop, 0, (uint8_t) (trim ? 1 : 0), 0, beat, back, 0.0 });
        if (recording) for (auto& x : last) x = State();
    }
    void noteOn (int b, double beat, int note) noexcept
    {
        held[(size_t) b].set ((size_t) note);
        push ({ evOn, (uint8_t) b, (uint8_t) note, 0, beat, 0.0, 0.0 });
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
        bool any = false;
        for (;;)
        {
            const uint32_t r = rd.load (std::memory_order_relaxed);
            if (r == wr.load (std::memory_order_acquire)) break;
            const Ev e = ring[r & (uint32_t) (ring.size() - 1)];
            rd.store (r + 1, std::memory_order_release);
            apply (e, fetch); any = true;
        }
        if (on) end = std::max (origin, now);
        if (any) ++rev;
        return any;
    }
    bool isOn() const { return on; }
    bool empty() const { return ! on && end <= origin; }
    double length() const { return end - origin; }              // beats
    double originBeat() const { return origin; }
    double endBeat() const { return end; }
    int revision() const { return rev; }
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
    enum : uint8_t { evStart, evStop, evShift, evOn, evOff, evLoop };
    struct Ev { uint8_t type, b, n, pad; double beat, x, y; };
    std::vector<Ev> ring;
    std::atomic<uint32_t> wr { 0 }, rd { 0 };
    std::atomic<int> dropped { 0 };
    // audio thread
    bool running = false;
    double expected = -1.0e18;
    std::array<State, kBlocks> last {};
    std::array<std::bitset<128>, kBlocks> held {};
    // message thread
    std::array<Lane, kBlocks> lanes;
    double origin = 0.0, end = 0.0;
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
                for (auto& x : lanes) { x.segs.clear(); x.notes.clear(); }
                if (e.x > 0.0)   // αυτόματο Rec Audio: η νότα που το ξεκίνησε παίχτηκε λίγο πριν
                    for (const auto& p : pre) if (p.n.t >= origin) lanes[(size_t) p.b].notes.push_back (p.n);
                pre.clear();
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
                if (e.n != 0 && ! loop) end = std::min (end, lastT + 4.0);   // αυτόματο Rec Audio: κόβει κι αυτό την ησυχία στο τέλος
                break;
            }
            case evShift:
                origin += e.x; end += e.x;
                for (auto& x : lanes)
                {
                    for (auto& n : x.notes) { n.t += e.x; n.e += e.x; }
                    for (auto& s : x.segs) { s.s += e.x; s.e += e.x; s.a += e.x; }
                }
                for (auto& p : pre) { p.n.t += e.x; p.n.e += e.x; }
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
    std::vector<Pre> pre;                          // λίγες νότες πριν από τη λήψη
    void hold (const Ev& e)
    {
        if (pre.size() >= 64) pre.erase (pre.begin(), pre.begin() + 32);
        pre.push_back ({ e.b, { e.beat, e.beat, (int) e.n, true } });
    }
};
}
