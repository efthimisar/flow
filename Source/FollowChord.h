#pragma once
// Follow: ποια συγχορδία ακούγεται σε κάθε σημείο της λούπας του Master, και από ποια κλίμακα ξεκινά η λούπα που ακολουθεί. Καθαρή λογική, χωρίς Engine.
// Συμπεριλαμβάνεται από το Engine.h, μετά το LoopEvent.
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace flow
{
    struct FollowChord   // root -1 = καμία. type 0 μείζονα, 1 ελάσσονα, -1 χωρίς τρίτη (power chord, sus)
    {
        int root = -1, type = -1, n = 0;
        std::array<int, 3> voice {};                      // οι έως 3 χαμηλότερες διαφορετικές νότες (Poly)
        bool ok() const { return root >= 0; }
        bool same (const FollowChord& o) const { return root == o.root && type == o.type && n == o.n && voice == o.voice; }
        int pack() const { return root < 0 ? -1 : root | ((type < 0 ? 2 : type) << 4); }   // για το LoopEvent::src
        static int rootOf (int p) { return p & 15; }
        static int typeOf (int p) { return (p >> 4) == 2 ? -1 : (p >> 4) & 1; }
    };

    // mask = οι 12 τονικότητες, lowest = η χαμηλότερη νότα. Ρίζα είναι η χαμηλότερη, εκτός αν είναι καθαρή αναστροφή:
    // η χαμηλότερη δεν έχει δική της τρίτη και πέμπτη, και είναι η τρίτη ή η πέμπτη μιας πλήρους τρίφωνης που υπάρχει στις νότες
    inline void identifyChord (int mask, int lowest, int& root, int& type)
    {
        auto has = [mask] (int pc) { return ((mask >> (((pc % 12) + 12) % 12)) & 1) != 0; };
        auto triad = [&] (int r) { return has (r) && has (r + 7) && (has (r + 3) || has (r + 4)); };
        root = ((lowest % 12) + 12) % 12;
        if (! triad (root))
            for (const int down : { 4, 3, 7 })            // η χαμηλότερη είναι τρίτη μείζονας, τρίτη ελάσσονας, πέμπτη
            {
                const int r = (root - down + 12) % 12;
                if (triad (r) && (down == 7 || (down == 3) == (has (r + 3) && ! has (r + 4)))) { root = r; break; }
            }
        const bool m3 = has (root + 3), M3 = has (root + 4);
        type = m3 && ! M3 ? 1 : M3 && ! m3 ? 0 : -1;
    }

    // Οι συγχορδίες ενός κύκλου λούπας, με τη σειρά τους. Μια συγχορδία ισχύει από την πρώτη της νότα ως την επόμενη, και κυκλικά ως την αρχή.
    struct ChordTrack
    {
        struct Ev { double at; bool on; int note; bool pedal; };   // pedal: sustain (CC 64), on = πατημένο
        struct At { double at; FollowChord c; };
        std::vector<Ev> ev;
        std::vector<At> list;
        double len = 0.0;
        uint64_t key = 0;

        static constexpr double gap = 0.2;                // beats: νότες πιο κοντά από αυτό στην προηγούμενη είναι μία συγχορδία (στρωτό ή απλωμένο πάτημα)

        ChordTrack() { ev.reserve (4096); list.reserve (512); }

        static int pcs (int m) { int c = 0; for (; m != 0; m &= m - 1) ++c; return c; }

        static FollowChord make (const std::array<bool, 128>& on)
        {
            FollowChord c; int mask = 0, lowest = -1;
            for (int n = 0; n < 128; ++n)
                if (on[(size_t) n])
                {
                    if (lowest < 0) lowest = n;
                    if (((mask >> (n % 12)) & 1) == 0 && c.n < 3) c.voice[(size_t) c.n++] = n % 12;
                    mask |= 1 << (n % 12);
                }
            if (pcs (mask) < 3) return {};
            identifyChord (mask, lowest, c.root, c.type);
            return c;
        }

        void build()
        {
            list.clear();
            if (len <= 0.0 || ev.empty()) return;
            std::sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : a.on < b.on; });   // ίδια στιγμή: πρώτα ό,τι αφήνεται
            std::array<bool, 128> held {}, ring {}, group {};
            bool sus = false;
            double start = -1.0e9, last = -1.0e9;
            for (int turn = 0; turn < 2; ++turn)          // ο πρώτος γύρος μόνο βρίσκει τι κρατιέται ήδη στην αρχή του κύκλου
                for (const auto& e : ev)
                {
                    const double t = e.at + turn * len;
                    if (e.pedal) { sus = e.on; if (! sus) ring.fill (false); continue; }
                    const auto n = (size_t) (e.note & 127);
                    if (! e.on) { held[n] = false; if (sus) ring[n] = true; continue; }
                    if (t - last > gap) { group.fill (false); start = t; }
                    last = t;
                    held[n] = true; group[n] = true;
                    auto c = make (group);                // νέα συγχορδία: μόνη της, χωρίς ό,τι κρατιέται ακόμη από την προηγούμενη
                    if (! c.ok())
                    {
                        std::array<bool, 128> all {};
                        for (size_t i = 0; i < 128; ++i) all[i] = group[i] || held[i] || (sus && ring[i]);
                        c = make (all);                   // κοινές νότες που έμειναν πατημένες
                    }
                    if (turn == 0 || ! c.ok()) continue;
                    const double at = start - len;
                    if (! list.empty() && list.back().at == at) list.back().c = c;
                    else if (list.size() < list.capacity()) list.push_back ({ at, c });
                }
            if (list.empty()) byBar();
            if (! list.empty() && list.front().at < 0.0)  // απλώθηκε πάνω στην αρχή του κύκλου: η ομάδα άρχισε λίγο πριν
            {
                auto f = list.front(); list.erase (list.begin()); f.at += len;
                if (! list.empty() && list.back().at >= f.at) list.back().c = f.c; else list.push_back (f);
            }
        }

        // νότες μία μία (αρπισμός με το χέρι): καμία συγχορδία δεν ακούγεται μαζί, μετρά ό,τι παίζεται μέσα στο κάθε μέτρο
        void byBar()
        {
            const int bars = std::max (1, (int) std::ceil (len / 4.0 - 1.0e-6));
            for (int b = 0; b < bars; ++b)
            {
                std::array<bool, 128> on {};
                for (const auto& e : ev)
                    if (! e.pedal && e.on && e.at >= b * 4.0 - gap && e.at < (b + 1) * 4.0 - gap) on[(size_t) (e.note & 127)] = true;
                const auto c = make (on);
                if (c.ok()) list.push_back ({ b * 4.0, c });
            }
        }

        const FollowChord* at (double phase) const
        {
            if (list.empty() || len <= 0.0) return nullptr;
            phase = std::fmod (phase, len); if (phase < 0.0) phase += len;
            const FollowChord* c = &list.back().c;        // πριν από την πρώτη: ακούγεται ακόμη η τελευταία του προηγούμενου γύρου
            for (const auto& a : list) { if (a.at > phase + 1.0e-9) break; c = &a.c; }
            return c;
        }
    };
}
