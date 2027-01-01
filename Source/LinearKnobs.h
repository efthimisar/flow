#pragma once
// Τα knobs των plugins για το Linear: ακούει ποια παράμετρος κουνήθηκε (από S88, από το παράθυρο του plugin, από AUTO), σε όποιο thread κι αν γίνει.
// Κρατά μόνο γεγονότα σε ουρά. Το message thread τα δίνει στη λήψη, ή, όσο παίζει το κομμάτι, σταματά την καμπύλη του knob που έπιασες.
#include <map>
#include <juce_audio_processors/juce_audio_processors.h>

namespace flow
{
struct LinearKnobs : juce::AudioProcessorListener
{
    struct Ev { juce::AudioProcessor* p; int index; float v; double beat; };
    std::atomic<bool> listen { false };
    std::atomic<double>* beat = nullptr;

    void audioProcessorParameterChanged (juce::AudioProcessor* p, int index, float v) override
    {
        if (! listen.load()) return;
        const juce::SpinLock::ScopedLockType sl (spin);
        if (count < ring.size()) ring[count++] = { p, index, v, beat != nullptr ? beat->load() : 0.0 };
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}

    // message thread. Αν άλλαξαν μαζί πολλές παράμετροι ενός plugin είναι νέο preset, όχι χέρι: δεν γράφεται
    template <typename Fn> void drain (Fn&& fn)
    {
        size_t n = 0;
        { const juce::SpinLock::ScopedLockType sl (spin); n = count; std::copy (ring.begin(), ring.begin() + (long) n, take.begin()); count = 0; }
        if (n == 0) return;
        std::map<juce::AudioProcessor*, std::vector<int>> seen;
        for (size_t i = 0; i < n; ++i) { auto& s = seen[take[i].p]; if (std::find (s.begin(), s.end(), take[i].index) == s.end()) s.push_back (take[i].index); }
        for (size_t i = 0; i < n; ++i) fn (take[i], seen[take[i].p].size() <= 8);
    }
    static juce::String idOf (const juce::AudioProcessorParameter* p)
    {
        if (auto* h = dynamic_cast<const juce::HostedAudioProcessorParameter*> (p)) return h->getParameterID();
        if (auto* w = dynamic_cast<const juce::AudioProcessorParameterWithID*> (p)) return w->paramID;
        return {};
    }
    static juce::AudioProcessorParameter* find (juce::AudioProcessor& pr, int index, const juce::String& id)
    {
        const auto& ps = pr.getParameters();
        auto* p = index >= 0 && index < ps.size() ? ps[index] : nullptr;
        if (id.isEmpty() || (p != nullptr && idOf (p) == id)) return p;
        for (auto* q : ps) if (idOf (q) == id) return q;
        return nullptr;
    }
    static bool stepped (const juce::AudioProcessorParameter& p) { const int n = p.getNumSteps(); return p.isBoolean() || (p.isDiscrete() && n > 1 && n <= 64); }

private:
    juce::SpinLock spin;
    std::vector<Ev> ring = std::vector<Ev> (8192), take = std::vector<Ev> (8192);
    size_t count = 0;
};
}
