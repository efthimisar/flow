#pragma once
// Τα waves του Serum 2 στον δίσκο (Serum 2 Presets/Tables και /Noises): λίστα ανά φάκελο και το σχήμα τους για τις οθόνες του S88.
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <vector>

namespace flow
{
struct SerumWaves
{
    struct Entry { juce::String folder, name, path; juce::File file; };   // path = όπως το γράφει το Serum, π.χ. "S2 Tables/Digital/FM Piano.wav"
    struct Shape { juce::int64 samples = 0; int channels = 0, rate = 0, frames = 0; std::vector<std::vector<float>> lines; std::vector<float> peaks; bool ok = false; };
    static constexpr int cycle = 2048, points = 160;

    explicit SerumWaves (juce::String sub) : subFolder (std::move (sub)) {}
    static juce::File defaultRoot()
    {
        using F = juce::File;
        for (const auto& d : { F ("/Library/Audio/Presets/Xfer Records/Serum 2 Presets"),
                               F::getSpecialLocation (F::userHomeDirectory).getChildFile ("Library/Audio/Presets/Xfer Records/Serum 2 Presets"),
                               F::getSpecialLocation (F::userDocumentsDirectory).getChildFile ("Xfer/Serum 2 Presets") })
            if (d.isDirectory()) return d;
        return {};
    }
    void scan (const juce::File& presets)
    {
        list.clear(); shapes.clear();
        root = presets == juce::File() ? juce::File() : presets.getChildFile (subFolder);
        if (! root.isDirectory()) return;
        for (const auto& f : root.findChildFiles (juce::File::findFiles, true, "*.wav"))
        {
            if (f.getFileName().startsWithChar ('.')) continue;
            const auto rel = f.getRelativePathFrom (root).replaceCharacter ('\\', '/');
            list.push_back ({ rel.upToLastOccurrenceOf ("/", false, false) == rel ? juce::String() : rel.upToLastOccurrenceOf ("/", false, false), f.getFileNameWithoutExtension(), rel, f });
        }
        std::sort (list.begin(), list.end(), [] (const Entry& a, const Entry& b)
        {
            const int c = a.folder.compareNatural (b.folder);
            return c != 0 ? c < 0 : a.name.compareNatural (b.name) < 0;
        });
    }
    int indexOf (const juce::String& path) const
    {
        for (size_t i = 0; i < list.size(); ++i) if (list[i].path.equalsIgnoreCase (path)) return (int) i;
        return -1;
    }
    int step (int i, int d) const { const int n = (int) list.size(); return n == 0 ? -1 : i < 0 ? 0 : ((i + d) % n + n) % n; }
    int stepFolder (int i, int d) const   // το πρώτο wave του επόμενου ή του προηγούμενου φακέλου
    {
        const int n = (int) list.size();
        if (n == 0 || i < 0) return n == 0 ? -1 : 0;
        int k = i;
        if (d > 0) { while (k < n && list[(size_t) k].folder == list[(size_t) i].folder) ++k; return k % n; }
        k = first (i);
        return first (k > 0 ? k - 1 : n - 1);
    }
    int first (int i) const { while (i > 0 && list[(size_t) i - 1].folder == list[(size_t) i].folder) --i; return i; }
    int last (int i) const { while (i + 1 < (int) list.size() && list[(size_t) i + 1].folder == list[(size_t) i].folder) ++i; return i; }

    const Shape& shape (const juce::String& path)
    {
        if (const auto it = shapes.find (path); it != shapes.end()) return it->second;
        if (shapes.size() > 48) shapes.clear();
        Shape s;
        const int i = indexOf (path);
        if (i >= 0)
            if (auto in = list[(size_t) i].file.createInputStream())
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (in.release(), true));
                if (r != nullptr && r->lengthInSamples > 0 && r->numChannels > 0)
                {
                    s.samples = r->lengthInSamples; s.channels = (int) r->numChannels; s.rate = juce::roundToInt (r->sampleRate);
                    s.frames = (int) juce::jlimit ((juce::int64) 1, (juce::int64) 256, s.samples / cycle);
                    const int n = (int) juce::jmin (s.samples, (juce::int64) (256 * cycle));
                    juce::AudioBuffer<float> b (1, n);
                    b.clear();
                    r->read (&b, 0, n, 0, true, false);
                    const auto* d = b.getReadPointer (0);
                    for (int f = 0; f < s.frames; ++f)
                    {
                        std::vector<float> line ((size_t) points);
                        for (int p = 0; p < points; ++p) { const int at = f * cycle + p * (cycle - 1) / (points - 1); line[(size_t) p] = at < n ? juce::jlimit (-1.0f, 1.0f, d[at]) : 0.0f; }
                        s.lines.push_back (std::move (line));
                    }
                    for (int p = 0; p < 230; ++p)
                    {
                        float m = 0.0f;
                        const int a = (int) ((juce::int64) p * n / 230), e = juce::jmax (a + 1, (int) ((juce::int64) (p + 1) * n / 230));
                        for (int k = a; k < e && k < n; ++k) m = juce::jmax (m, std::abs (d[k]));
                        s.peaks.push_back (juce::jmin (1.0f, m));
                    }
                    s.ok = true;
                }
            }
        return shapes.emplace (path, std::move (s)).first->second;
    }
    std::vector<Entry> list;
    juce::File root;
private:
    juce::String subFolder;
    std::map<juce::String, Shape> shapes;
};
}
