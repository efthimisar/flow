#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// Αυτοματοποίηση παραμέτρων plugin από τα knobs του S88 (οθόνες plugin): ηχογραφείται η κίνηση ελεύθερου μήκους (από την πρώτη κίνηση ως το τέλος της ηχογράφησης)
// και παίζει σε επανάληψη. Μόνο std, ώστε να ελέγχεται headless. Οι χρόνοι είναι σε δευτερόλεπτα του tempo που είχε το Flow στην ηχογράφηση (bpm): σε άλλο tempo η κίνηση παίζει ανάλογα πιο γρήγορα ή αργά, μαζί με τις λούπες.
namespace flow
{
struct ParamAutoLoop
{
    struct Ev { double t = 0.0; int idx = 0; float v = 0.0f; };

    bool has = false;
    double len = 0.0, start = 0.0, lastPh = 0.0;
    double bpm = 0.0;               // tempo της ηχογράφησης (0 = άγνωστο, παλιό set: παίρνει το πρώτο που θα δει)
    double pos = 0.0;               // πού βρίσκεται η αναπαραγωγή, σε δευτερόλεπτα της ηχογράφησης
    size_t next = 0;
    std::vector<Ev> ev;

    // rec: συμβάντα με χρόνο από την αρχή της ηχογράφησης, stopT: πότε πατήθηκε το τέλος (ίδια αρχή), nowAbs: τώρα (για να ξεκινήσει η αναπαραγωγή)
    static ParamAutoLoop fromRecording (std::vector<Ev> rec, double stopT, double nowAbs, double bpmNow = 0.0)
    {
        ParamAutoLoop p;
        if (rec.empty()) return p;
        const double t0 = rec.front().t;   // το μήκος αρχίζει από την πρώτη κίνηση: το άδειο διάστημα στην αρχή κόβεται
        for (auto& e : rec) e.t -= t0;
        p.len = stopT - t0;
        if (p.len < 0.2) return p;
        p.ev = std::move (rec);
        p.start = nowAbs;
        p.bpm = bpmNow;
        p.has = true;
        return p;
    }

    // apply(idx, value) για κάθε συμβάν που έφτασε η ώρα του
    template <class F>
    void tick (double nowAbs, double bpmNow, F&& apply)
    {
        if (! has || len <= 0.0) return;
        if (bpm <= 0.0) bpm = bpmNow;
        const double speed = bpm > 0.0 && bpmNow > 0.0 ? bpmNow / bpm : 1.0;
        pos = std::fmod (pos + std::max (0.0, nowAbs - start) * speed, len);   // start = η προηγούμενη κλήση: η αλλαγή tempo δεν κάνει άλμα
        start = nowAbs;
        const double ph = pos;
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
    bool fromText (double length, const std::string& text, double nowAbs, double bpmRec = 0.0)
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
        len = length; start = nowAbs; bpm = bpmRec; has = true;
        return true;
    }
};
}
