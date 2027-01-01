#pragma once
// Οι διορθώσεις του Linear πάνω σε μία σειρά (Lane): γόμα, αντιγραφή, μετακίνηση. Αλλάζουν μαζί την εικόνα (νότες, λούπες) και το MIDI που παίζει.
// Ό,τι μένει έξω από την περιοχή ακούγεται όπως πριν: οι κρατημένες νότες κόβονται στα όρια, τα χειριστήρια (πετάλι, bend, CC) γυρίζουν στην τιμή που θα είχαν εκεί.
// Μόνο std, μόνο message thread. Χρόνοι σε beats από την αρχή του κομματιού.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>
#include "LinearCurve.h"

namespace flow
{
template <typename Lane> struct LinearEdit
{
    using Note = typename decltype (Lane::notes)::value_type;
    using Seg  = typename decltype (Lane::segs)::value_type;
    using Midi = typename decltype (Lane::midi)::value_type;
    using Sound = typename decltype (Lane::clips)::value_type;

    static constexpr double early = 0.12;   // νότα παιγμένη λίγο πριν από το μέτρο ανήκει στο μέτρο
    static constexpr double ring  = 0.5;    // ουρά νότας ως μισό beat μετά το όριο δεν κόβεται

    struct Key { double t, e; uint8_t ch, note, vel, rel; };
    using State = std::map<int, Midi>;      // χειριστήριο → τελευταία τιμή
    struct Clip { double len = 0.0; std::vector<Note> notes; std::vector<Seg> segs; std::vector<Key> keys; std::vector<Midi> ctl; State state; std::vector<double> cuts; std::vector<std::pair<LinearCurve::Line, LinearCurve::Line>> curves; std::vector<Sound> clips; };

    //==================== MIDI ====================
    static int ctlKey (const Midi& m)       // -1 = δεν κρατά κατάσταση
    {
        const int ch = m.b0 & 15;
        switch (m.b0 & 0xf0) { case 0xb0: return ch << 7 | m.b1; case 0xe0: return 2048 + ch; case 0xd0: return 2064 + ch; case 0xc0: return 2080 + ch; default: return -1; }
    }
    static bool same (const Midi& a, const Midi& b) { return a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2; }
    static State stateAt (const std::vector<Midi>& ctl, double t)
    {
        State s;
        for (const auto& m : ctl) { if (m.t >= t - 1.0e-9) break; if (const int k = ctlKey (m); k >= 0) s[k] = m; }
        return s;
    }
    static void parse (const std::vector<Midi>& midi, double end, std::vector<Key>& keys, std::vector<Midi>& ctl)
    {
        std::map<int, size_t> open;
        for (const auto& m : midi)
        {
            const int st = m.b0 & 0xf0, ch = m.b0 & 15, k = ch << 7 | m.b1;
            if (st != 0x80 && st != 0x90) { ctl.push_back (m); continue; }
            if (const auto it = open.find (k); it != open.end())
            {
                auto& q = keys[it->second]; q.e = std::max (q.t, m.t); q.rel = st == 0x80 ? m.b2 : (uint8_t) 0; open.erase (it);
            }
            if (st == 0x90 && m.b2 > 0) { open[k] = keys.size(); keys.push_back ({ m.t, std::max (end, m.t), (uint8_t) ch, m.b1, m.b2, 0 }); }
        }
    }
    static std::vector<Midi> join (const std::vector<Key>& keys, const std::vector<Midi>& ctl)
    {
        struct E { Midi m; int cls; };
        std::vector<E> ev; ev.reserve (keys.size() * 2 + ctl.size());
        for (const auto& m : ctl) ev.push_back ({ m, 1 });
        auto sorted = keys; std::stable_sort (sorted.begin(), sorted.end(), [] (const Key& x, const Key& y) { return x.t < y.t; });
        std::map<int, Key*> before;             // η ουρά μιας νότας δεν κόβει την ίδια νότα που ξαναπαίζεται αμέσως μετά
        for (auto& k : sorted) { auto& p = before[k.ch << 7 | k.note]; if (p != nullptr && p->e > k.t && k.t > p->t) p->e = k.t; p = &k; }
        for (const auto& k : sorted)
        {
            ev.push_back ({ { k.t, (uint8_t) (0x90 | k.ch), k.note, k.vel }, 2 });
            ev.push_back ({ { std::max (k.e, k.t + 1.0e-3), (uint8_t) (0x80 | k.ch), k.note, k.rel }, 0 });
        }
        std::stable_sort (ev.begin(), ev.end(), [] (const E& a, const E& b) { return a.m.t != b.m.t ? a.m.t < b.m.t : a.cls < b.cls; });
        std::vector<Midi> out; out.reserve (ev.size());
        for (const auto& x : ev) out.push_back (x.m);
        return out;
    }
    // φέρνει τα χειριστήρια στην κατάσταση want από το at και μετά
    static void settle (std::vector<Midi>& ctl, double at, const State& want)
    {
        const State have = stateAt (ctl, at);
        std::vector<Midi> add;
        for (const auto& [k, m] : want) if (const auto it = have.find (k); it == have.end() || ! same (it->second, m)) { add.push_back (m); add.back().t = at; }
        for (const auto& [k, m] : have)     // πριν από την αλλαγή δεν είχε έρθει ποτέ: πετάλι πάνω, bend στη μέση
            if (want.find (k) == want.end())
            {
                if (k < 2048 && (k & 127) == 64 && m.b2 > 0) add.push_back ({ at, m.b0, 64, 0 });
                if (k >= 2048 && k < 2064 && (m.b1 != 0 || m.b2 != 64)) add.push_back ({ at, m.b0, 0, 64 });
            }
        const auto pos = std::lower_bound (ctl.begin(), ctl.end(), at - 1.0e-9, [] (const Midi& m, double t) { return m.t < t; });
        ctl.insert (pos, add.begin(), add.end());
    }

    //==================== νότες, με τον ίδιο κανόνα για εικόνα και MIDI ====================
    template <typename N> static void wipe (std::vector<N>& v, double a, double b)
    {
        std::vector<N> out; out.reserve (v.size() + 8);
        for (const auto& n : v)
        {
            const bool in = n.t >= a - early && n.t < b - early;
            if (! in && ! (n.t < a && n.e > a + ring)) { out.push_back (n); continue; }
            if (! in) { out.push_back (n); out.back().e = a; }
            if (n.e > b + ring) { out.push_back (n); out.back().t = b; }
        }
        v = std::move (out);
    }
    template <typename N> static std::vector<N> pick (const std::vector<N>& v, double a, double b)
    {
        std::vector<N> out;
        for (auto n : v)
        {
            if (! (n.t >= a - early && n.t < b - early) && ! (n.t < a && n.e > a + ring)) continue;
            if (n.t < a - early) n.t = a;
            if (n.e > b + ring) n.e = b;
            n.t -= a; n.e -= a; out.push_back (n);
        }
        return out;
    }
    template <typename N> static void add (std::vector<N>& v, const std::vector<N>& from, double at)
    {
        for (auto n : from) { n.t = std::max (0.0, n.t + at); n.e = std::max (n.t, n.e + at); v.push_back (n); }
        std::stable_sort (v.begin(), v.end(), [] (const N& x, const N& y) { return x.t < y.t; });
    }

    //==================== οι πράξεις ====================
    static Clip cut (const Lane& l, double a, double b, double end)
    {
        Clip c; c.len = b - a;
        std::vector<Key> keys; std::vector<Midi> ctl; parse (l.midi, end, keys, ctl);
        c.keys = pick (keys, a, b); c.notes = pick (l.notes, a, b); c.state = stateAt (ctl, a);
        for (auto m : ctl) if (m.t >= a - 1.0e-9 && m.t < b - 1.0e-9) { m.t -= a; c.ctl.push_back (m); }
        for (auto s : l.segs)
        {
            s.s = std::max (s.s, a); s.e = std::min (s.e, b);
            if (s.e - s.s < 0.05) continue;
            s.s -= a; s.e -= a; s.a -= a; c.segs.push_back (std::move (s));
        }
        for (const double q : l.cuts) if (q > a + 0.01 && q < b - 0.01) c.cuts.push_back (q - a);
        for (const auto& k : l.curves) c.curves.push_back ({ LinearCurve::part (*k.now, a, b, k.stepped), LinearCurve::part (*k.played, a, b, k.stepped) });
        for (auto k : l.clips)
        {
            const double s = std::max (k.s, a), e = std::min (k.e, b);
            if (e - s < 0.01) continue;
            k.from += s - k.s; k.in = s > k.s ? 0.0 : k.in; k.s = s - a; k.e = e - a; c.clips.push_back (k);
        }
        return c;
    }
    //==================== ήχος ====================
    // ό,τι μπαίνει αντικαθιστά την περιοχή. Αν πέφτει πάνω στην άκρη άλλου κομματιού, μπαίνουν το ένα μέσα στο άλλο: σβήνει το πρώτο όσο ανεβαίνει το δεύτερο, ως ένα μέτρο
    static constexpr double blend = 4.0;
    static void sounds (std::vector<Sound>& v, double a, double b, const std::vector<Sound>* c)
    {
        std::vector<Sound> in, out;
        if (c != nullptr) for (auto k : *c) { k.s += a; k.e += a; in.push_back (k); }
        const double first = in.empty() ? 1.0e18 : in.front().s, last = in.empty() ? -1.0e18 : in.back().e;
        for (auto k : v)
        {
            if (k.e <= a + 1.0e-9 || k.s >= b - 1.0e-9) { out.push_back (k); continue; }
            if (k.s < a - 0.01)                       // μένει η αρχή του
            {
                auto h = k; h.e = a; out.push_back (h);
                if (! in.empty() && first < a + 0.02 && k.e < b - 0.02) in.front().in = std::max (in.front().in, std::min ({ blend, k.e - a, 0.5 * (in.front().e - in.front().s) }));
            }
            if (k.e > b + 0.01)                       // μένει το τέλος του
            {
                auto t = k; double at = b;
                if (! in.empty() && last > b - 0.02 && k.s > a + 0.02)
                {
                    t.in = std::min ({ blend, b - k.s, 0.5 * (k.e - k.s), 0.5 * (in.back().e - in.back().s) });
                    at = b - t.in; in.back().e = at;
                }
                else t.in = 0.0;
                t.from += at - k.s; t.s = at; out.push_back (t);
            }
        }
        out.insert (out.end(), in.begin(), in.end());
        std::stable_sort (out.begin(), out.end(), [] (const Sound& x, const Sound& y) { return x.s < y.s; });
        v = std::move (out);
    }
    // σβήνει την περιοχή και, αν δοθεί clip, βάζει αυτό στη θέση της
    static void put (Lane& l, double a, double b, const Clip* c, double end)
    {
        std::vector<Key> keys; std::vector<Midi> ctl; parse (l.midi, end, keys, ctl);
        const State after = stateAt (ctl, b); State start = stateAt (ctl, a);
        wipe (keys, a, b); wipe (l.notes, a, b);
        ctl.erase (std::remove_if (ctl.begin(), ctl.end(), [a, b] (const Midi& m) { return m.t >= a - 1.0e-9 && m.t < b - 1.0e-9; }), ctl.end());
        for (auto& [k, m] : start) if (k < 2048 && (k & 127) == 64) m.b2 = 0;   // το πετάλι δεν κρατά ό,τι ακουγόταν πριν
        if (c != nullptr) for (const auto& [k, m] : c->state) start[k] = m;
        settle (ctl, a, start);
        if (c != nullptr)
        {
            auto pos = std::lower_bound (ctl.begin(), ctl.end(), b - 1.0e-9, [] (const Midi& m, double t) { return m.t < t; });
            std::vector<Midi> in = c->ctl; for (auto& m : in) m.t += a;
            ctl.insert (pos, in.begin(), in.end());
            add (keys, c->keys, a); add (l.notes, c->notes, a);
        }
        settle (ctl, b, after);
        l.midi = join (keys, ctl);

        std::vector<Seg> segs;
        for (const auto& s : l.segs)
        {
            if (s.e <= a + 1.0e-9 || s.s >= b - 1.0e-9) { segs.push_back (s); continue; }
            if (a - s.s >= 0.05) { segs.push_back (s); segs.back().e = a; }
            if (s.e - b >= 0.05) { segs.push_back (s); segs.back().s = b; }
        }
        if (c != nullptr) for (auto s : c->segs) { s.s += a; s.e += a; s.a += a; segs.push_back (std::move (s)); }
        std::stable_sort (segs.begin(), segs.end(), [] (const Seg& x, const Seg& y) { return x.s < y.s; });
        l.segs = std::move (segs);

        l.cuts.erase (std::remove_if (l.cuts.begin(), l.cuts.end(), [a, b] (double q) { return q > a - 0.01 && q < b + 0.01; }), l.cuts.end());
        l.cuts.push_back (a); l.cuts.push_back (b);
        if (c != nullptr) for (const double q : c->cuts) l.cuts.push_back (a + q);
        std::sort (l.cuts.begin(), l.cuts.end());
        sounds (l.clips, a, b, c == nullptr ? nullptr : &c->clips);

        // οι καμπύλες πηγαίνουν μαζί με τις νότες. Όπου σβήστηκε, ομαλό πέρασμα από το πριν στο μετά
        for (size_t i = 0; i < l.curves.size(); ++i)
        {
            auto& k = l.curves[i];
            k.change ([&] (LinearCurve::Line& line, bool first)
            {
                if (c == nullptr) LinearCurve::bridge (line, a, b, k.stepped);
                else if (i < c->curves.size()) LinearCurve::put (line, a, first ? c->curves[i].first : c->curves[i].second, b - a, k.stepped);
            });
        }
    }

    //==================== χρόνος που φεύγει ή μπαίνει, για όλο το κομμάτι ====================
    template <typename N> static void closeNotes (std::vector<N>& v, double a, double b)
    {
        std::vector<N> out; out.reserve (v.size());
        for (auto n : v)
        {
            if (n.t >= b - early) { n.t = std::max (0.0, n.t - (b - a)); n.e -= b - a; }
            else if (n.t < a - early) { if (n.e > b) n.e -= b - a; else if (n.e > a + ring) n.e = a; }   // κρατιόταν από πριν ως μετά: συνεχίζει
            else if (n.e > b + ring) { n.t = a; n.e -= b - a; }
            else continue;
            out.push_back (n);
        }
        std::stable_sort (out.begin(), out.end(), [] (const N& x, const N& y) { return x.t < y.t; });
        v = std::move (out);
    }
    template <typename N> static void openNotes (std::vector<N>& v, double a, double len)
    {
        std::vector<N> out; out.reserve (v.size() + 8);
        for (auto n : v)
        {
            if (n.t >= a - early) { n.t += len; n.e += len; }
            else if (n.e > a + ring) { out.push_back (n); out.back().e = a; n.t = a + len; n.e += len; }   // κόβεται, και ξαναπιάνει μετά το κενό
            out.push_back (n);
        }
        std::stable_sort (out.begin(), out.end(), [] (const N& x, const N& y) { return x.t < y.t; });
        v = std::move (out);
    }
    static bool bare (const Lane& l) { return l.midi.empty() && l.notes.empty() && l.segs.empty() && l.clips.empty(); }
    static void close (Lane& l, double a, double b, double end)
    {
        const double len = b - a; const bool none = bare (l);
        std::vector<Key> keys; std::vector<Midi> ctl; parse (l.midi, end, keys, ctl);
        const State after = stateAt (ctl, b);
        closeNotes (keys, a, b); closeNotes (l.notes, a, b);
        std::vector<Midi> rest;
        for (auto m : ctl) { if (m.t >= b - 1.0e-9) m.t -= len; else if (m.t >= a - 1.0e-9) continue; rest.push_back (m); }
        // η κατάσταση μετά την ένωση είναι αυτή που ίσχυε στο b: μπαίνει πριν από ό,τι γράφτηκε ακριβώς εκεί
        settle (rest, a, after); l.midi = join (keys, rest);
        std::vector<Seg> segs;
        for (auto s : l.segs)
        {
            if (s.e <= a + 1.0e-9) { segs.push_back (s); continue; }
            if (s.s < a - 0.05) { segs.push_back (s); segs.back().e = a; }
            if (s.e - b >= 0.05) { s.s = std::max (s.s, b) - len; s.e -= len; s.a -= len; segs.push_back (std::move (s)); }
        }
        l.segs = std::move (segs);
        std::vector<Sound> clips;
        for (auto k : l.clips)
        {
            if (k.e <= a + 1.0e-9) { clips.push_back (k); continue; }
            if (k.s < a - 0.01) { clips.push_back (k); clips.back().e = a; }
            if (k.e > b + 0.01) { if (k.s < b - 1.0e-9) { k.from += b - k.s; k.s = b; k.in = 0.0; } k.s -= len; k.e -= len; clips.push_back (k); }
        }
        l.clips = std::move (clips);
        std::vector<double> cuts;
        for (const double q : l.cuts) if (q < a - 0.01) cuts.push_back (q); else if (q > b + 0.01) cuts.push_back (q - len);
        if (! none) { cuts.push_back (a); std::sort (cuts.begin(), cuts.end()); }
        l.cuts = std::move (cuts);
        for (auto& k : l.curves) k.change ([&] (LinearCurve::Line& line, bool) { LinearCurve::close (line, a, len, k.stepped); });
    }
    static void open (Lane& l, double a, double len, double end)
    {
        const double b = a + len; const bool none = bare (l);
        std::vector<Key> keys; std::vector<Midi> ctl; parse (l.midi, end, keys, ctl);
        const State after = stateAt (ctl, a); State gap = after;
        openNotes (keys, a, len); openNotes (l.notes, a, len);
        for (auto& m : ctl) if (m.t >= a - 1.0e-9) m.t += len;
        for (auto& [k, m] : gap) { if (k < 2048 && (k & 127) == 64) m.b2 = 0; if (k >= 2048 && k < 2064) { m.b1 = 0; m.b2 = 64; } }   // στο κενό κανένα πετάλι δεν κρατά
        settle (ctl, a, gap); settle (ctl, b, after); l.midi = join (keys, ctl);
        std::vector<Seg> segs;
        for (auto s : l.segs)
        {
            if (s.e <= a + 0.02) { segs.push_back (s); continue; }
            if (s.s < a - 0.02) { segs.push_back (s); segs.back().e = a; s.s = a; }
            s.s += len; s.e += len; s.a += len; segs.push_back (std::move (s));
        }
        l.segs = std::move (segs);
        std::vector<Sound> clips;
        for (auto k : l.clips)
        {
            if (k.e <= a + 0.01) { clips.push_back (k); continue; }
            if (k.s < a - 0.01) { clips.push_back (k); clips.back().e = a; k.from += a - k.s; k.s = a; k.in = 0.0; }
            k.s += len; k.e += len; clips.push_back (k);
        }
        l.clips = std::move (clips);
        for (double& q : l.cuts) if (q >= a - 0.01) q += len;
        if (! none) { l.cuts.push_back (a); l.cuts.push_back (b); std::sort (l.cuts.begin(), l.cuts.end()); }
        for (auto& k : l.curves) k.change ([&] (LinearCurve::Line& line, bool) { LinearCurve::open (line, a, len, k.stepped); });
    }
    // ό,τι ισχύει από ένα σημείο και μετά (tempo, Play/Stop των plugins)
    template <typename M, typename Same> static void closeMap (std::vector<M>& v, double a, double b, Same&& same)
    {
        if (v.empty()) return;
        M now = v.front(); std::vector<M> out, rest;
        for (auto q : v) { if (q.t < a - 1.0e-6) out.push_back (q); if (q.t <= b + 1.0e-6) now = q; else { q.t -= b - a; rest.push_back (q); } }
        now.t = a; if (out.empty() || ! same (out.back(), now)) out.push_back (now);
        out.insert (out.end(), rest.begin(), rest.end()); v = std::move (out);
    }
    template <typename M> static void openMap (std::vector<M>& v, double a, double len) { for (size_t i = 1; i < v.size(); ++i) if (v[i].t >= a - 1.0e-6) v[i].t += len; }

    //==================== τα κομμάτια μιας σειράς, όπως τα βλέπει το μάτι ====================
    struct Part { double s, e; bool loop; };
    static std::vector<Part> parts (const Lane& l, double end, double barOff)
    {
        if (! l.clips.empty())                        // ήχος: τα ίδια τα κομμάτια του, και όπου πέρασε το μαχαιράκι
        {
            std::vector<Part> out;
            for (const auto& k : l.clips)
            {
                double s = k.s; const double e = std::min (end, k.e);
                for (const double q : l.cuts) if (q > s + 0.05 && q < e - 0.05) { out.push_back ({ s, q, false }); s = q; }
                if (e - s >= 0.05) out.push_back ({ s, e, false });
            }
            return out;
        }
        std::vector<double> edge { 0.0, end };
        for (const double q : l.cuts) if (q > 0.01 && q < end - 0.01) edge.push_back (q);
        for (const auto& s : l.segs) { edge.push_back (s.s); edge.push_back (std::min (end, s.e)); }
        std::sort (edge.begin(), edge.end());
        std::vector<std::pair<double, double>> ns;
        for (const auto& n : l.notes) ns.push_back ({ n.t, n.e });
        std::sort (ns.begin(), ns.end());
        std::vector<Part> out;
        for (size_t i = 0; i + 1 < edge.size(); ++i)
        {
            const double a = edge[i], b = edge[i + 1];
            if (b - a < 0.05) continue;
            bool loop = false;
            for (const auto& s : l.segs) loop |= s.s <= a + 0.02 && s.e >= b - 0.02;
            if (loop) { out.push_back ({ a, b, true }); continue; }
            double from = -1.0, to = 0.0;   // ελεύθερο παίξιμο: μια σιωπή ενός μέτρου χωρίζει δύο κομμάτια
            auto shut = [&]
            {
                if (from < 0.0) return;
                const double s = std::max (a, barOff + 4.0 * std::floor ((from + early - barOff) / 4.0)), e = std::min (b, barOff + 4.0 * std::ceil ((to - ring * 0.5 - barOff) / 4.0));
                if (! out.empty() && ! out.back().loop && out.back().s >= a - 1.0e-9 && s < out.back().e) out.back().e = std::max (out.back().e, e);
                else out.push_back ({ s, std::max (e, std::min (b, s + 0.25)), false });
                from = -1.0;
            };
            for (const auto& n : ns)
            {
                if (n.second <= a + ring && n.first < a - early) continue;
                if (n.first >= b - early) break;
                const double t = std::max (a, n.first), e = std::min (b, std::max (n.second, t));
                if (from >= 0.0 && t - to >= 4.0) shut();
                if (from < 0.0) { from = t; to = e; } else to = std::max (to, e);
            }
            shut();
        }
        return out;
    }
};
}
