#pragma once
// Τέντωμα ήχου χωρίς αλλαγή τόνου για το Rec Audio-In loop, με τη βιβλιοθήκη Signalsmith Stretch (MIT, Source/ThirdParty). Μόνο std. Δουλεύει εκτός thread ήχου.
#include "ThirdParty/signalsmith-stretch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace flow
{
// Ένας κύκλος loop (inL/inR, n δείγματα) σε outN δείγματα. Ο ήχος διαβάζεται κυκλικά πριν και μετά τον κύκλο, ώστε η ένωση να μένει ομαλή.
// pitch: 1 = ίδιος τόνος· αλλιώς ρυθμός δειγματοληψίας της ηχογράφησης / τωρινός. false = ζητήθηκε διακοπή.
inline bool stretchLoop (const std::vector<float>& inL, const std::vector<float>& inR, std::vector<float>& outL, std::vector<float>& outR,
                         size_t outN, double sampleRate, double pitch, const std::atomic<bool>& stop)
{
    const long long n = (long long) std::min (inL.size(), inR.size());
    outL.assign (outN, 0.0f); outR.assign (outN, 0.0f);
    if (n <= 0 || outN == 0) return false;
    const double rate = (double) n / (double) outN;   // δείγματα εισόδου ανά δείγμα εξόδου

    signalsmith::stretch::SignalsmithStretch<float> st (1);   // σταθερό seed: το ίδιο loop δίνει πάντα το ίδιο αποτέλεσμα
    st.presetDefault (2, (float) sampleRate);
    st.setTransposeFactor ((float) pitch);

    std::vector<float> iL, iR;
    auto fetch = [&] (long long from, int count)
    {
        iL.resize ((size_t) count); iR.resize ((size_t) count);
        long long p = from % n; if (p < 0) p += n;
        for (int i = 0; i < count; ++i) { iL[(size_t) i] = inL[(size_t) p]; iR[(size_t) i] = inR[(size_t) p]; if (++p == n) p = 0; }
    };
    const int pre = (int) (sampleRate * 0.25);        // προθέρμανση πριν την αρχή του κύκλου
    const long long t0 = -(long long) std::llround (pre * rate);
    const int seek = st.blockSamples() + st.intervalSamples();
    long long inPos = t0 + st.inputLatency();         // το επόμενο δείγμα εισόδου, ώστε ο χρόνος επεξεργασίας να είναι στο t0
    fetch (inPos - seek, seek);
    { float* in[2] = { iL.data(), iR.data() }; st.seek (in, seek, rate); }
    const long long start = inPos;

    const int chunk = 2048;
    const long long skip = (long long) pre + st.outputLatency(), total = skip + (long long) outN;
    std::vector<float> oL ((size_t) chunk), oR ((size_t) chunk);
    for (long long o = 0; o < total; o += chunk)
    {
        if (stop.load()) return false;
        const int count = (int) std::min<long long> (chunk, total - o);
        const long long until = start + std::llround ((double) (o + count) * rate);
        fetch (inPos, (int) (until - inPos));
        float* in[2] = { iL.data(), iR.data() };
        float* out[2] = { oL.data(), oR.data() };
        st.process (in, (int) (until - inPos), out, count);
        inPos = until;
        for (int i = 0; i < count; ++i)
            if (const long long k = o + i - skip; k >= 0) { outL[(size_t) k] = oL[(size_t) i]; outR[(size_t) k] = oR[(size_t) i]; }
    }
    return true;
}
}
