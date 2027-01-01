#pragma once
// Αποθήκευση και φόρτωση των πλακιδίων του Loop view στο set (<Slots>), μαζί με τη μετατροπή παλιών sets, όπου οι λούπες των σκηνών 2-3 ζούσαν στο <Scene>.
#include "Engine.h"

namespace flow
{
inline juce::String loopToText (const std::vector<LoopEvent>& ev)
{
    juce::StringArray tokens;
    for (auto& e : ev)
        tokens.add (e.isRaw ? juce::String (e.phase, 6) + ":2:" + juce::String (e.note) + ":" + juce::String (e.vel) + ":" + juce::String (e.d2)
                            : juce::String (e.phase, 6) + ":" + juce::String (e.on ? 1 : 0) + ":" + juce::String (e.note) + ":" + juce::String (e.vel) + (e.on && e.src >= 0 ? ":" + juce::String (e.src) : juce::String()));
    return tokens.joinIntoString (" ");
}

inline int srcFromText (int v) { return v >= 0 && (v & 15) < 12 && (v >> 4) < 3 ? v : -1; }

inline std::vector<LoopEvent> loopFromText (const juce::String& text)
{
    std::vector<LoopEvent> ev;
    juce::StringArray tokens;
    tokens.addTokens (text, " ", "");
    for (auto& t : tokens)
    {
        juce::StringArray f;
        f.addTokens (t, ":", "");
        if (f.size() == 5 && f[1].getIntValue() == 2)
            ev.push_back ({ f[0].getDoubleValue(), true, juce::jlimit (0, 255, f[2].getIntValue()), juce::jlimit (0, 127, f[3].getIntValue()), true, juce::jlimit (0, 127, f[4].getIntValue()) });
        else if (f.size() == 4 || f.size() == 5)   // 5ο πεδίο: η συγχορδία πάνω στην οποία γράφτηκε (Follow)
            ev.push_back ({ f[0].getDoubleValue(), f[1].getIntValue() != 0, juce::jlimit (0, 127, f[2].getIntValue()), juce::jlimit (0, 127, f[3].getIntValue()), false, 0, f.size() == 5 ? srcFromText (f[4].getIntValue()) : -1 });
    }
    return ev;
}

inline bool slotFromXml (const juce::XmlElement& l, LoopSlot& x)
{
    x.clear();
    x.beats = l.getDoubleAttribute ("beats", 0.0);
    x.mute = (unsigned) l.getIntAttribute ("mute", 0);
    juce::StringArray lb, lm;
    lb.addTokens (l.getStringAttribute ("layerBeats"), " ", ""); lb.removeEmptyStrings();
    lm.addTokens (l.getStringAttribute ("layerMode"), " ", ""); lm.removeEmptyStrings();
    int n = 0;
    for (auto* layer : l.getChildWithTagNameIterator ("Layer"))
    {
        if (n >= maxLayers) break;
        x.layers[(size_t) n] = loopFromText (layer->getAllSubText());
        const double v = n < lb.size() ? lb[n].getDoubleValue() : 0.0;
        x.lbeats[(size_t) n] = v > 0.0 ? v : x.beats;
        x.lmode[(size_t) n] = n < lm.size() ? juce::jlimit (0, 2, lm[n].getIntValue()) : 0;
        ++n;
    }
    x.nLayers = n;
    if (x.empty()) x.clear();
    return ! x.empty();
}

// Η ζωντανή λούπα κάθε block γράφεται στο δικό του <Block>. Εδώ: ποια γραμμή παίζει κάθε block και οι λούπες που περιμένουν
inline void slotsToXml (Engine& e, juce::XmlElement& root, bool withLoops)
{
    auto* sx = root.createNewChildElement ("Slots");
    juce::StringArray rows;
    for (int b = 0; b < numBlocks; ++b) rows.add (juce::String (e.liveRow[(size_t) b].load()));
    sx->setAttribute ("live", rows.joinIntoString (" "));
    if (! withLoops) return;
    LoopSlot x;
    for (int b = 0; b < numBlocks; ++b)
        for (int r = 0; r < numRows; ++r)
        {
            if (! e.getSlot (b, r, x)) continue;
            auto* l = sx->createNewChildElement ("Slot");
            l->setAttribute ("b", b);
            l->setAttribute ("row", r);
            l->setAttribute ("beats", x.beats);
            juce::StringArray lb, lm;
            for (int k = 0; k < x.nLayers; ++k) { lb.add (juce::String (x.lbeats[(size_t) k], 4)); lm.add (juce::String (x.lmode[(size_t) k])); }
            l->setAttribute ("layerBeats", lb.joinIntoString (" "));
            l->setAttribute ("layerMode", lm.joinIntoString (" "));
            l->setAttribute ("mute", (int) x.mute);
            for (int k = 0; k < x.nLayers; ++k)
                l->createNewChildElement ("Layer")->addTextElement (loopToText (x.layers[(size_t) k]));
        }
}

// mapSlot: παλιά θέση block → νέα (-1 = δεν χωρά). Χωρίς <Slots> (σετ πριν την 0.90.75) όλα τα blocks παίζουν τη γραμμή της τωρινής σκηνής
// και οι λούπες των άλλων σκηνών γίνονται πλακίδια στη γραμμή τους.
template <typename MapFn>
inline void slotsFromXml (Engine& e, const juce::XmlElement& root, int currentScene, MapFn&& mapSlot)
{
    for (int b = 0; b < numBlocks; ++b) { e.clearSlots (b); e.liveRow[(size_t) b] = juce::jlimit (0, numRows - 1, currentScene); }
    LoopSlot x;
    if (auto* sx = root.getChildByName ("Slots"))
    {
        juce::StringArray rows;
        rows.addTokens (sx->getStringAttribute ("live"), " ", ""); rows.removeEmptyStrings();
        for (int i = 0; i < rows.size(); ++i)
        {
            const int b = mapSlot (i);
            if (b >= 0 && b < numBlocks) e.liveRow[(size_t) b] = juce::jlimit (0, numRows - 1, rows[i].getIntValue());
        }
        for (auto* l : sx->getChildWithTagNameIterator ("Slot"))
        {
            const int b = mapSlot (l->getIntAttribute ("b", -1)), r = l->getIntAttribute ("row", -1);
            if (b < 0 || b >= numBlocks || r < 0 || r >= numRows || r == e.liveRow[(size_t) b].load()) continue;
            if (slotFromXml (*l, x)) e.setSlot (b, r, x);
        }
        return;
    }
    if (auto* sc = root.getChildByName ("Scenes"))
        for (auto* si : sc->getChildWithTagNameIterator ("Scene"))
        {
            const int r = si->getIntAttribute ("idx", -1);
            if (r < 0 || r >= numRows || r == currentScene) continue;
            for (auto* be : si->getChildWithTagNameIterator ("B"))
            {
                const int b = mapSlot (be->getIntAttribute ("s", -1));
                auto* l = be->getChildByName ("Loop");
                if (b >= 0 && b < numBlocks && l != nullptr && slotFromXml (*l, x)) e.setSlot (b, r, x);
            }
        }
}
}
