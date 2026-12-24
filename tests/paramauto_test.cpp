#include "../Source/ParamAuto.h"
#include <cstdio>
using namespace flow;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf ("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
int main()
{
    // ηχογράφηση: 1ο συμβάν στο 0.5 s (κόβεται), τέλος στο 2.5 s → μήκος 2.0 s
    std::vector<ParamAutoLoop::Ev> rec { { 0.5, 3, 0.1f }, { 1.0, 3, 0.5f }, { 1.5, 7, 0.9f }, { 2.0, 3, 0.8f } };
    auto p = ParamAutoLoop::fromRecording (rec, 2.5, 100.0);
    CHECK (p.has); CHECK (std::fabs (p.len - 2.0) < 1e-9); CHECK (std::fabs (p.ev.front().t) < 1e-9);
    std::vector<std::pair<int, float>> got;
    auto ap = [&] (int i, float v) { got.push_back ({ i, v }); };
    p.tick (100.0, ap);                       // ph = 0 → πρώτο συμβάν
    CHECK (got.size() == 1 && got[0].first == 3);
    p.tick (100.6, ap);                       // ph 0.6 → συμβάν στο 0.5
    CHECK (got.size() == 2 && std::fabs (got[1].second - 0.5f) < 1e-6f);
    p.tick (101.1, ap);                       // 1.1 → συμβάν στο 1.0 (idx 7)
    CHECK (got.size() == 3 && got[2].first == 7);
    p.tick (101.9, ap);                       // 1.9 → συμβάν στο 1.5 (idx3, 0.8)
    CHECK (got.size() == 4 && std::fabs (got[3].second - 0.8f) < 1e-6f);
    p.tick (102.2, ap);                       // wrap: ph 0.2 → ξανά το πρώτο
    CHECK (got.size() == 5 && got[4].first == 3 && std::fabs (got[4].second - 0.1f) < 1e-6f);
    // κείμενο
    ParamAutoLoop q;
    CHECK (q.fromText (p.len, p.toText(), 5.0));
    CHECK (q.ev.size() == 4 && q.ev[2].idx == 7 && std::fabs (q.ev[3].v - 0.8f) < 1e-3f);
    // πολύ μικρό μήκος / κενό
    CHECK (! ParamAutoLoop::fromRecording ({}, 3.0, 0.0).has);
    CHECK (! ParamAutoLoop::fromRecording ({ { 1.0, 1, 0.5f } }, 1.1, 0.0).has);
    printf (fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails != 0;
}
