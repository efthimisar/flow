#pragma once
// Καμπύλη του Linear (ένταση block ή knob ενός plugin): μια συνεχής γραμμή, 24 τιμές ανά beat, χωρίς σημεία για πιάσιμο και χωρίς σκαλιά.
// Το πετάλι δίνει 128 τιμές και ένα knob λίγες δεκάδες το δευτερόλεπτο: ανάμεσά τους περνά ευθεία που μαλακώνει στις γωνίες.
// Μόνο std. Τα δείγματα μοιράζονται (shared_ptr), ώστε η αναίρεση να μην κοστίζει.
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace flow
{
struct LinearCurve
{
    static constexpr int rate = 24;                       // ανά beat
    static constexpr int volume = -1;
    using Line = std::vector<float>;
    int slot = volume, index = 0;                         // volume, ή 0 = όργανο, 1.. = εφέ του block · θέση της παραμέτρου στο plugin
    std::string id, name, owner;                          // owner = το plugin: αν στη θέση του μπει άλλο, η καμπύλη δεν το αγγίζει
    bool stepped = false;                                 // διακόπτης ή λίστα: μένει με σκαλιά
    std::shared_ptr<const Line> now, played;              // όπως είναι · όπως παίχτηκε

    bool is (int s, int i) const { return slot == s && index == i; }
    bool edited() const { return now != played; }
    static float at (const Line& l, double beat, bool steps)
    {
        if (l.empty()) return 0.0f;
        const double x = std::max (0.0, beat * rate);
        const size_t i = (size_t) x;
        if (i + 1 >= l.size()) return l.back();
        return steps ? l[i] : l[i] + (l[i + 1] - l[i]) * (float) (x - (double) i);
    }
    float at (double beat) const { return now == nullptr ? 0.0f : at (*now, beat, stepped); }
    static size_t count (double beats) { return (size_t) std::ceil (std::max (0.0, beats) * rate) + 1; }

    // pts = (beat, τιμή), όπως ήρθαν
    static Line draw (const std::vector<std::pair<double, float>>& pts, float first, double length, bool steps)
    {
        Line l (count (length), first);
        if (steps)
        {
            size_t k = 0; float v = first;
            for (size_t i = 0; i < l.size(); ++i) { while (k < pts.size() && pts[k].first <= (double) i / rate + 1.0e-9) v = pts[k++].second; l[i] = v; }
            return l;
        }
        std::vector<std::pair<double, float>> n; n.reserve (pts.size() * 2 + 2); n.push_back ({ -1.0, first });
        for (const auto& p : pts)
        {
            if (p.first - n.back().first > 0.75) n.push_back ({ p.first - 0.12, n.back().second });   // έμενε ακίνητο: η κίνηση αρχίζει εδώ
            n.push_back ({ std::max (p.first, n.back().first), p.second });
        }
        size_t k = 0;
        for (size_t i = 0; i < l.size(); ++i)
        {
            const double t = (double) i / rate;
            while (k + 1 < n.size() && n[k + 1].first <= t) ++k;
            if (k + 1 >= n.size()) { l[i] = n.back().second; continue; }
            const double w = n[k + 1].first - n[k].first;
            l[i] = w < 1.0e-9 ? n[k + 1].second : n[k].second + (n[k + 1].second - n[k].second) * (float) ((t - n[k].first) / w);
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            const Line s = l; const int e = (int) s.size() - 1;
            for (int i = 0; i <= e; ++i) { float q = 0.0f; for (int d = -2; d <= 2; ++d) q += s[(size_t) std::max (0, std::min (e, i + d))]; l[(size_t) i] = q * 0.2f; }
        }
        return l;
    }

    //==================== πιάσιμο με το χέρι ====================
    // ένας λόφος: at = πού το έπιασες, left / right = ως πού ακολουθεί (<= 0: όλη η γραμμή), up = πόσο πάνω ή κάτω, move = πόσο πιο αργά (beats)
    struct Bump { double at = 0.0, left = 1.0, right = 1.0; float up = 0.0f; double move = 0.0; bool flat = false; };   // flat: ίδια μετακίνηση παντού (διακόπτες)
    static Line bend (const Line& src, const Bump& b)
    {
        Line out = src; if (src.empty()) return out;
        const bool whole = b.left <= 0.0 || b.right <= 0.0;
        const double mv = whole || b.flat ? 0.0 : std::max (-0.55 * b.left, std::min (0.55 * b.right, b.move));
        const float v0 = whole ? mean (src) : at (src, b.at, false), to = std::max (0.0f, std::min (1.0f, v0 + b.up)), d = to - v0;
        const double c = b.at + mv;
        const int e = (int) src.size() - 1, i0 = whole ? 0 : std::max (0, (int) std::floor ((b.at - b.left) * rate)), i1 = whole ? e : std::min (e, (int) std::ceil ((b.at + b.right) * rate));
        for (int i = i0; i <= i1; ++i)
        {
            const double t = (double) i / rate;
            const float w = whole || b.flat ? 1.0f : bell (t, c, b.at - b.left, b.at + b.right);
            const float v = mv == 0.0 ? src[(size_t) i] : at (src, t - mv * bell (t, c, b.at - b.left, b.at + b.right), false);
            // προς τα πάνω γεμίζει ό,τι λείπει ως το 1, προς τα κάτω μικραίνει ό,τι υπάρχει: δεν βγαίνει έξω και δεν κάνει γωνία
            const float q = d > 0.0f ? v + w * d * (1.0f - v) / std::max (0.001f, 1.0f - v0) : v + w * d * v / std::max (0.001f, v0);
            out[(size_t) i] = std::max (0.0f, std::min (1.0f, v0 > 0.999f && d > 0.0f ? v : v0 < 0.001f && d < 0.0f ? v : q));
        }
        return out;
    }
    static float bell (double t, double c, double a, double b)
    {
        if (t <= a || t >= b) return 0.0f;
        return (float) (0.5 + 0.5 * std::cos (3.14159265358979 * (t <= c ? (c - t) / std::max (1.0e-6, c - a) : (t - c) / std::max (1.0e-6, b - c))));
    }
    static float mean (const Line& l) { double s = 0.0; for (const float v : l) s += v; return l.empty() ? 0.0f : (float) (s / (double) l.size()); }
    // ως την κοντινή κορυφή ή κοιλάδα προς τα δύο πλευρά, 1.5 ως 6 μέτρα
    static std::pair<double, double> reach (const Line& l, double beat)
    {
        const int e = (int) l.size() - 1, i = std::max (0, std::min (e, (int) (beat * rate))), lo = 6 * rate, hi = 24 * rate;
        auto go = [&] (int dir)
        {
            float mn = l[(size_t) i], mx = mn; int j = i, turn = i;
            for (; j >= 0 && j <= e && std::abs (j - i) < hi; j += dir)
            {
                const float v = l[(size_t) j];
                if (v < mn) { mn = v; if (v < l[(size_t) i]) turn = j; }
                if (v > mx) { mx = v; if (v > l[(size_t) i]) turn = j; }
                if (std::abs (j - i) >= lo && mx - mn > 0.05f && (v > mn + 0.03f && v < mx - 0.03f) && std::abs (turn - i) >= lo) return (double) std::abs (turn - i) / rate;
            }
            return (double) std::max (lo, std::min (hi, std::abs (j - i))) / rate;
        };
        return { go (-1), go (1) };
    }

    //==================== διορθώσεις χρόνου ====================
    // ομαλό πέρασμα από την τιμή στο a ως την τιμή στο b
    static void bridge (Line& l, double a, double b, bool steps)
    {
        if (l.empty()) return;
        const float va = at (l, a, steps), vb = at (l, b, steps);
        const int e = (int) l.size() - 1;
        for (int i = std::max (0, (int) std::ceil (a * rate)); i <= std::min (e, (int) std::floor (b * rate - 1.0e-6)); ++i)
        {
            const float t = (float) (((double) i / rate - a) / std::max (1.0e-6, b - a));
            l[(size_t) i] = steps ? va : va + (vb - va) * t * t * (3.0f - 2.0f * t);
        }
    }
    static Line part (const Line& l, double a, double b, bool steps)
    {
        Line o (count (b - a)); for (size_t i = 0; i < o.size(); ++i) o[i] = at (l, std::min (b, a + (double) i / rate), steps); return o;
    }
    static void put (Line& l, double a, const Line& in, double len, bool steps)   // τα άκρα δένουν μέσα σε μισό beat
    {
        if (l.size() < count (a + len)) l.resize (count (a + len), l.empty() ? 0.0f : l.back());
        const double f = std::min (0.5, len * 0.25);
        for (size_t i = (size_t) std::ceil (a * rate); i < l.size() && (double) i / rate < a + len; ++i)
        {
            const double t = (double) i / rate - a, w = steps ? 1.0 : std::min (1.0, std::min (t, len - t) / f);
            l[i] += (at (in, t, steps) - l[i]) * (float) (w * w * (3.0 - 2.0 * w));
        }
    }
    // φεύγει ο χρόνος [a, a + len): ό,τι ακολουθεί έρχεται μπροστά, και μαλακώνει η ένωση μέσα σε μισό beat
    static void close (Line& l, double a, double len, bool steps)
    {
        if (l.empty()) return;
        const float gap = at (l, a, steps) - at (l, a + len, steps);
        const size_t n = count ((double) (l.size() - 1) / rate - len); Line o (n);
        for (size_t i = 0; i < n; ++i)
        {
            const double t = (double) i / rate; if (t < a - 1.0e-6) { o[i] = l[i]; continue; }
            const double w = steps ? 1.0 : std::min (1.0, (t - a) * 2.0);
            o[i] = std::max (0.0f, std::min (1.0f, at (l, t + len, steps) + gap * (float) (1.0 - w * w * (3.0 - 2.0 * w))));
        }
        l = std::move (o);
    }
    static void open (Line& l, double a, double len, bool steps)   // ανοίγει χρόνος στο a: η γραμμή μένει εκεί που ήταν
    {
        if (l.empty()) return;
        Line o (count ((double) (l.size() - 1) / rate + len));
        for (size_t i = 0; i < o.size(); ++i) { const double t = (double) i / rate; o[i] = at (l, t < a ? t : std::max (a, t - len), steps); }
        l = std::move (o);
    }
    template <typename Fn> void change (Fn&& fn)          // την ίδια διόρθωση χρόνου παίρνουν και οι δύο γραμμές
    {
        const bool same = now == played;
        if (now != nullptr) { auto l = std::make_shared<Line> (*now); fn (*l, true); now = l; }
        if (same) played = now; else if (played != nullptr) { auto l = std::make_shared<Line> (*played); fn (*l, false); played = l; }
    }
};
}
