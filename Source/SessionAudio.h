#pragma once
// Ο ήχος του Rec Audio-In loop στην αυτόματη αποθήκευση. Ζει σε δικό του αρχείο (έως ~46 MB) δίπλα στο Flow-session.xml, ώστε να γράφεται
// μόνο όταν αλλάζει ο ήχος και όχι σε κάθε αποθήκευση. Κάθε αρχείο έχει μοναδικό όνομα και το session λέει ποιο είναι το δικό του.
// Μορφή: "FLAL", έκδοση, μήκος, στρώσεις (int32), μετά ανά στρώση L και R σε int16.
#include <juce_core/juce_core.h>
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

    static constexpr const char* pattern = "Flow-session-audio-*.bin";
    static juce::String newName() { return "Flow-session-audio-" + juce::Uuid().toString() + ".bin"; }
    static bool isOurs (const juce::String& n) { return n.startsWith ("Flow-session-audio-") && n.endsWith (".bin") && ! n.containsAnyOf ("/\\"); }

    bool write (const juce::File& target) const
    {
        juce::TemporaryFile tmp (target);
        {
            juce::FileOutputStream out (tmp.getFile(), 1 << 16);
            if (! out.openedOk()) return false;
            out.write ("FLAL", 4); out.writeInt (1); out.writeInt (length); out.writeInt ((int) layers.size());
            std::vector<juce::int16> q;
            for (const auto& v : layers)
            {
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

    static bool read (const juce::File& f, int& length, Layers& layers)
    {
        layers.clear(); length = 0;
        juce::FileInputStream in (f);
        char magic[4] {};
        if (! in.openedOk() || in.read (magic, 4) != 4 || std::memcmp (magic, "FLAL", 4) != 0 || in.readInt() != 1) return false;
        const int len = in.readInt(), n = in.readInt();
        if (len <= 0 || n <= 0 || n > 16 || in.getTotalLength() != 16 + (juce::int64) len * 4 * n) return false;
        std::vector<juce::int16> q ((size_t) len * 2);
        for (int l = 0; l < n; ++l)
        {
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
