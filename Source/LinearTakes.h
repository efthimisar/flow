#pragma once
// Τα τελευταία κομμάτια του Linear, το πιο καινούριο πρώτο: ό,τι έγραψε το Rec Audio και ό,τι άκουσε το Flow χωρίς αυτό (Capture, κουμπί LEVEL του Jam).
// Ζουν μόνο στη μνήμη. Στο set σώζεται το κομμάτι που φαίνεται. Κάθε set έχει τα δικά του, γιατί παίζουν με τα δικά του όργανα.
// Μόνο message thread.
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "LinearTake.h"

namespace flow
{
class LinearTakes
{
public:
    using Data = LinearTake::Data;
    using Ptr = std::shared_ptr<const Data>;
    static constexpr size_t most = 5, mostSets = 4;
    struct Entry { Ptr d; bool opened = false; };

    int size() const { return (int) list.size(); }
    int current() const { return now; }                          // ποιο φαίνεται στο Linear, -1 κανένα
    bool fresh() const { return ! list.empty() && ! list.front().opened; }
    Ptr at (int i) const { return i >= 0 && i < size() ? list[(size_t) i].d : nullptr; }

    static int notes (const Data& d) { size_t n = 0; for (const auto& l : d.lanes) n += l.notes.size(); return (int) std::min<size_t> (n, 1000000); }
    static bool any (const Data& d) { for (const auto& l : d.lanes) if (! l.notes.empty() || ! l.segs.empty() || ! l.clips.empty() || ! l.midi.empty()) return true; return false; }
    // κάτι που αξίζει να κρατηθεί μόνο του: όχι μια νότα που πατήθηκε κατά λάθος
    static bool worth (const Data& d)
    {
        double sound = 0.0; for (const auto& k : d.lanes[LinearTake::audio].clips) sound += k.e - k.s;
        for (const auto& l : d.lanes) if (! l.segs.empty()) return true;
        return sound > 4.0 || notes (d) >= 3;
    }

    void add (Ptr d, bool open)                                  // καινούριο κομμάτι. open: είναι ήδη στο Linear
    {
        if (d == nullptr || ! any (*d)) { if (open) now = -1; return; }
        if (open) for (size_t i = 0; i < list.size(); ++i) if (same (*list[i].d, *d)) { list[i] = { std::move (d), true }; now = (int) i; return; }   // γύρισε το set: είναι το ίδιο κομμάτι
        list.insert (list.begin(), { std::move (d), open });
        now = open ? 0 : now >= 0 ? now + 1 : -1;
        while (list.size() > most)                               // φεύγει το πιο παλιό, ποτέ αυτό που φαίνεται
        {
            const int last = size() - 1, out = last == now ? last - 1 : last;
            list.erase (list.begin() + out); if (now > out) --now;
        }
    }
    void edited (Ptr d) { if (now >= 0 && now < size() && d != nullptr) list[(size_t) now].d = std::move (d); }
    void none() { now = -1; }
    Ptr open (int i) { if (i < 0 || i >= size()) return nullptr; now = i; list[(size_t) i].opened = true; return list[(size_t) i].d; }
    void gotSound (const std::string& name, const std::shared_ptr<const LinearSound>& s)   // ο ήχος ενός set ήρθε από το δίσκο αφού είχε αλλάξει κομμάτι
    {
        for (auto& e : list) if (e.d->sound == nullptr && e.d->soundName == name) { auto c = std::make_shared<Data> (*e.d); c->sound = s; e.d = std::move (c); }
    }
    void permute (const std::array<int, LinearTake::kBlocks>& dest)
    {
        for (auto& e : list)
        {
            auto c = std::make_shared<Data> (*e.d);
            for (size_t i = 0; i < LinearTake::kBlocks; ++i) c->lanes[(size_t) dest[i]] = e.d->lanes[i];
            e.d = std::move (c);
        }
    }
    // αλλάζει set: τα κομμάτια του μένουν στην άκρη, ως να ξανανοίξει. Σετ χωρίς όνομα δεν ξανανοίγει
    void leave (const std::string& set)
    {
        if (! set.empty() && ! list.empty())
        {
            aside.erase (std::remove_if (aside.begin(), aside.end(), [&] (const auto& a) { return a.first == set; }), aside.end());
            aside.push_back ({ set, std::move (list) }); if (aside.size() > mostSets) aside.erase (aside.begin());
        }
        list.clear(); now = -1;
    }
    void enter (const std::string& set)
    {
        for (size_t i = 0; i < aside.size(); ++i) if (aside[i].first == set) { list = std::move (aside[i].second); aside.erase (aside.begin() + (std::ptrdiff_t) i); break; }
        now = -1;
    }

private:
    static bool same (const Data& a, const Data& b)
    {
        if (std::abs (a.length - b.length) > 0.001 || a.soundName != b.soundName || a.marks.size() != b.marks.size()) return false;
        for (size_t i = 0; i < a.lanes.size(); ++i) { const auto& x = a.lanes[i]; const auto& y = b.lanes[i]; if (x.notes.size() != y.notes.size() || x.midi.size() != y.midi.size() || x.segs.size() != y.segs.size() || x.clips.size() != y.clips.size() || x.curves.size() != y.curves.size()) return false; }
        return true;
    }
    std::vector<Entry> list;
    std::vector<std::pair<std::string, std::vector<Entry>>> aside;
    int now = -1;
};
}
