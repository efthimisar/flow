#pragma once
// Ο ήχος του Rec Audio-In loop στην αυτόματη αποθήκευση. Ζει σε δικό του αρχείο (έως ~46 MB) δίπλα στο Flow-session.xml, ώστε να γράφεται
// μόνο όταν αλλάζει ο ήχος και όχι σε κάθε αποθήκευση. Κάθε αρχείο έχει μοναδικό όνομα και το session λέει ποιο είναι το δικό του.
// Μορφή: "FLAL", έκδοση, μήκος, στρώσεις (int32), μετά ανά στρώση L και R σε int16.
// Έκδοση 2: μετά τις στρώσεις το μήκος του loop σε beats (double), και πριν από κάθε στρώση το μήκος της (int32) και ο ρυθμός δειγματοληψίας της (double).
#include <juce_core/juce_core.h>
#include "AudioLoop.h"
#include <cmath>
#include <vector>

namespace flow
{
struct SessionAudio
{
    using Layers = std::vector<std::vector<float>>;   // όπως το AudioLoop::snapshot
    juce::String name;                                // κενό = δεν υπάρχει loop
    int length = 0;
    Layers layers;
    AudioLoop::Timing timing;

    static constexpr const char* pattern = "Flow-session-audio-*.bin";
    static juce::String newName() { return "Flow-session-audio-" + juce::Uuid().toString() + ".bin"; }
    static bool isOurs (const juce::String& n) { return n.startsWith ("Flow-session-audio-") && n.endsWith (".bin") && ! n.containsAnyOf ("/\\"); }

    bool write (const juce::File& target) const
    {
        juce::TemporaryFile tmp (target);
        {
            juce::FileOutputStream out (tmp.getFile(), 1 << 16);
            if (! out.openedOk()) return false;
            out.write ("FLAL", 4); out.writeInt (2); out.writeInt (length); out.writeInt ((int) layers.size()); out.writeDouble (timing.beats);
            std::vector<juce::int16> q;
            for (size_t l = 0; l < layers.size(); ++l)
            {
                const auto& v = layers[l];
                out.writeInt ((int) (v.size() / 2)); out.writeDouble (l < timing.rates.size() ? timing.rates[l] : 0.0);
                q.resize (v.size());
                for (size_t i = 0; i < v.size(); ++i)
                    q[i] = (juce::int16) juce::ByteOrder::swapIfBigEndian ((juce::uint16) (juce::int16) std::lround (juce::jlimit (-1.0f, 1.0f, v[i]) * 32767.0f));
                out.write (q.data(), q.size() * sizeof (juce::int16));
            }
            out.flush();
            if (out.getStatus().failed()) return false;
        }
        return tmp.overwriteTargetFileWithTemporary();
    }

    static bool read (const juce::File& f, int& length, Layers& layers, AudioLoop::Timing& timing)
    {
        layers.clear(); length = 0; timing = {};
        juce::FileInputStream in (f);
        char magic[4] {};
        if (! in.openedOk() || in.read (magic, 4) != 4 || std::memcmp (magic, "FLAL", 4) != 0) return false;
        const int version = in.readInt();
        if (version != 1 && version != 2) return false;
        const int len = in.readInt(), n = in.readInt();
        if (len <= 0 || n <= 0 || n > 16) return false;
        if (version == 2) timing.beats = in.readDouble();
        std::vector<juce::int16> q;
        for (int l = 0; l < n; ++l)
        {
            const int own = version == 2 ? in.readInt() : len;
            if (version == 2) timing.rates.push_back (in.readDouble());
            if (own <= 0 || (juce::int64) own * 4 > in.getNumBytesRemaining()) { layers.clear(); return false; }
            q.resize ((size_t) own * 2);
            const int bytes = (int) (q.size() * sizeof (juce::int16));
            if (in.read (q.data(), bytes) != bytes) { layers.clear(); return false; }
            std::vector<float> v (q.size());
            for (size_t i = 0; i < v.size(); ++i) v[i] = (float) (juce::int16) juce::ByteOrder::swapIfBigEndian ((juce::uint16) q[i]) / 32767.0f;
            layers.push_back (std::move (v));
        }
        length = len;
        return true;
    }

    // σβήνει τα παλιά αρχεία ήχου· μένουν μόνο όσα χρησιμοποιεί το session και το αντίγραφό του
    static void removeOthers (const juce::File& dir, const juce::StringArray& keep)
    {
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, pattern))
            if (isOurs (f.getFileName()) && ! keep.contains (f.getFileName())) f.deleteFile();
    }
};
}
