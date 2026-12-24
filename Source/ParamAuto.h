#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// Αυτοματοποίηση παραμέτρων plugin από τα knobs του S88 (οθόνη Params): ηχογραφείται η κίνηση ελεύθερου μήκους (από την πρώτη κίνηση ως το τέλος της ηχογράφησης)
// και παίζει σε επανάληψη. Μόνο std, ώστε να ελέγχεται headless. Οι χρόνοι είναι σε δευτερόλεπτα.
namespace flow
{
struct ParamAutoLoop
{
    struct Ev { double t = 0.0; int idx = 0; float v = 0.0f; };

    bool has = false;
    double len = 0.0, start = 0.0, lastPh = 0.0;
    size_t next = 0;
    std::vector<Ev> ev;

    // rec: συμβάντα με χρόνο από την αρχή της ηχογράφησης, stopT: πότε πατήθηκε το τέλος (ίδια αρχή), nowAbs: τώρα (για να ξεκινήσει η αναπαραγωγή)
    static ParamAutoLoop fromRecording (std::vector<Ev> rec, double stopT, double nowAbs)
    {
        ParamAutoLoop p;
        if (rec.empty()) return p;
        const double t0 = rec.front().t;   // το μήκος αρχίζει από την πρώτη κίνηση: το άδειο διάστημα στην αρχή κόβεται
        for (auto& e : rec) e.t -= t0;
        p.len = stopT - t0;
        if (p.len < 0.2) return p;
        p.ev = std::move (rec);
        p.start = nowAbs;
        p.has = true;
        return p;
    }

    // apply(idx, value) για κάθε συμβάν που έφτασε η ώρα του
    template <class F>
    void tick (double nowAbs, F&& apply)
    {
        if (! has || len <= 0.0) return;
        const double ph = std::fmod (std::max (0.0, nowAbs - start), len);
        if (ph < lastPh) { while (next < ev.size()) { apply (ev[next].idx, ev[next].v); ++next; } next = 0; }
        while (next < ev.size() && ev[next].t <= ph) { apply (ev[next].idx, ev[next].v); ++next; }
        lastPh = ph;
    }

    // κείμενο για αποθήκευση: "χρόνος_ms:παράμετρος:τιμή" χωρισμένα με κενό
    std::string toText() const
    {
        std::string s;
        char b[64];
        for (auto& e : ev) { std::snprintf (b, sizeof (b), "%d:%d:%.4f ", (int) std::lround (e.t * 1000.0), e.idx, (double) e.v); s += b; }
        return s;
    }
    bool fromText (double length, const std::string& text, double nowAbs)
    {
        *this = ParamAutoLoop();
        const char* p = text.c_str();
        while (*p != 0)
        {
            char* end = nullptr;
            const long ms = std::strtol (p, &end, 10); if (end == p || *end != ':') break; p = end + 1;
            const long idx = std::strtol (p, &end, 10); if (end == p || *end != ':') break; p = end + 1;
            const double v = std::strtod (p, &end); if (end == p) break; p = end;
            while (*p == ' ') ++p;
            ev.push_back ({ (double) ms * 0.001, (int) idx, (float) v });
        }
        if (ev.empty() || length < 0.2) { ev.clear(); return false; }
        len = length; start = nowAbs; has = true;
        return true;
    }
};
}
