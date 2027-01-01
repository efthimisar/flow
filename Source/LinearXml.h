#pragma once
// Το κομμάτι του Linear μέσα στο set (<Linear>): η εικόνα (νότες, λούπες) ως κείμενο, το MIDI κάθε οργάνου συμπιεσμένο.
#include <memory>
#include <juce_core/juce_core.h>
#include "LinearTake.h"
#include "LinearSound.h"
#include <cstring>

namespace flow
{
inline juce::String linearMidiToText (const std::vector<LinearTake::Midi>& ev)
{
    juce::MemoryOutputStream raw;
    {
        juce::GZIPCompressorOutputStream z (raw);
        for (const auto& m : ev) { z.writeFloat ((float) m.t); z.writeByte ((char) m.b0); z.writeByte ((char) m.b1); z.writeByte ((char) m.b2); }
    }
    return juce::Base64::toBase64 (raw.getData(), raw.getDataSize());
}

inline std::vector<LinearTake::Midi> linearMidiFromText (const juce::String& text)
{
    std::vector<LinearTake::Midi> v;
    juce::MemoryOutputStream raw;
    if (! juce::Base64::convertFromBase64 (raw, text.trim())) return v;
    juce::MemoryInputStream in (raw.getData(), raw.getDataSize(), false);
    juce::GZIPDecompressorInputStream z (in);
    char q[7];
    while (v.size() < LinearTake::kMaxMidi && z.read (q, 7) == 7)
    {
        juce::MemoryInputStream f (q, 4, false);
        const float t = f.readFloat();
        const auto b0 = (uint8_t) q[4];
        if (std::isfinite (t) && t >= 0.0f && b0 >= 0x80 && b0 < 0xf0) v.push_back ({ (double) t, b0, (uint8_t) (q[5] & 127), (uint8_t) (q[6] & 127) });
    }
    return v;
}

// καμπύλη: 16 bit ανά τιμή, συμπιεσμένη
inline juce::String linearLineToText (const LinearCurve::Line& l)
{
    juce::MemoryOutputStream raw;
    { juce::GZIPCompressorOutputStream z (raw); short p = 0; for (const float v : l) { const auto q = (short) juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 32000.0f); z.writeShort ((short) (q - p)); p = q; } }
    return juce::Base64::toBase64 (raw.getData(), raw.getDataSize());
}
inline std::shared_ptr<const LinearCurve::Line> linearLineFromText (const juce::String& text, double length)
{
    juce::MemoryOutputStream raw;
    if (! juce::Base64::convertFromBase64 (raw, text.trim())) return nullptr;
    juce::MemoryInputStream in (raw.getData(), raw.getDataSize(), false); juce::GZIPDecompressorInputStream z (in);
    const size_t n = LinearCurve::count (length); auto l = std::make_shared<LinearCurve::Line>(); l->reserve (n);
    unsigned char q[2]; int p = 0;
    while (l->size() < n && z.read (q, 2) == 2) { p += (short) (q[0] | q[1] << 8); l->push_back (juce::jlimit (0.0f, 1.0f, (float) p / 32000.0f)); }
    if (l->empty()) return nullptr;
    l->resize (n, l->back());
    return l;
}

// cache: το έτοιμο στοιχείο, ξαναγράφεται μόνο όταν αλλάζει η λήψη (η αυτόματη αποθήκευση περνά συχνά από εδώ)
struct LinearXmlCache { int rev = -1; std::unique_ptr<juce::XmlElement> xml; };
inline void linearToXml (const LinearTake& take, juce::XmlElement& root, LinearXmlCache* cache = nullptr)
{
    if (take.length() <= 0.0) return;
    if (cache != nullptr && cache->xml != nullptr && ! take.isOn() && cache->rev == take.revision()) { root.addChildElement (new juce::XmlElement (*cache->xml)); return; }
    const auto d = take.snapshot();
    auto* x = root.createNewChildElement ("Linear");
    x->setAttribute ("beats", d.length);
    juce::StringArray tm;
    for (const auto& q : d.tempo) tm.add (juce::String (q.t, 4) + ":" + juce::String (q.bpm, 4));
    x->setAttribute ("tempo", tm.joinIntoString (" "));
    x->setAttribute ("clock", d.clock);
    if (d.bar >= 0.0) x->setAttribute ("bar", d.bar);
    tm.clear(); for (const auto& q : d.runs) tm.add (juce::String (q.t, 4) + ":" + (q.on ? "1" : "0"));
    x->setAttribute ("run", tm.joinIntoString (" "));
    tm.clear(); for (const double q : d.marks) tm.add (juce::String (q, 4));
    if (! tm.isEmpty()) x->setAttribute ("marks", tm.joinIntoString (" "));
    if (! d.soundName.empty()) x->setAttribute ("audio", juce::String::fromUTF8 (d.soundName.c_str()));   // ο ήχος είναι σε δικό του αρχείο
    for (int b = 0; b < LinearTake::kLanes; ++b)
    {
        const auto& l = d.lanes[(size_t) b];
        if (l.notes.empty() && l.segs.empty() && l.midi.empty() && l.cuts.empty() && l.curves.empty() && l.clips.empty()) continue;
        auto* lx = x->createNewChildElement ("Lane");
        lx->setAttribute ("b", b);
        juce::StringArray t;
        for (const double q : l.cuts) t.add (juce::String (q, 4));
        if (! t.isEmpty()) lx->setAttribute ("cuts", t.joinIntoString (" "));
        for (const auto& k : l.clips)
        {
            auto* cx = lx->createNewChildElement ("Sound");
            cx->setAttribute ("from", k.s); cx->setAttribute ("to", k.e); cx->setAttribute ("at", k.from); if (k.in > 0.0) cx->setAttribute ("in", k.in);
        }
        t.clear();
        for (const auto& n : l.notes) t.add (juce::String (n.t, 3) + ":" + juce::String (n.e - n.t, 3) + ":" + juce::String (n.note));
        if (! t.isEmpty()) lx->createNewChildElement ("Notes")->addTextElement (t.joinIntoString (" "));
        for (const auto& s : l.segs)
        {
            auto* sx = lx->createNewChildElement ("Loop");
            sx->setAttribute ("from", s.s); sx->setAttribute ("to", s.e); sx->setAttribute ("anchor", s.a); sx->setAttribute ("beats", s.L);
            if (s.first) sx->setAttribute ("first", 1);
            t.clear();
            for (const auto& n : s.notes) t.add (juce::String (n.t, 3) + ":" + juce::String (n.d, 3) + ":" + juce::String (n.note));
            sx->addTextElement (t.joinIntoString (" "));
        }
        for (const auto& c : l.curves)
        {
            auto* cx = lx->createNewChildElement ("Curve");
            cx->setAttribute ("slot", c.slot); cx->setAttribute ("index", c.index); cx->setAttribute ("id", juce::String::fromUTF8 (c.id.c_str())); cx->setAttribute ("name", juce::String::fromUTF8 (c.name.c_str()));
            if (! c.owner.empty()) cx->setAttribute ("plugin", juce::String::fromUTF8 (c.owner.c_str()));
            if (c.stepped) cx->setAttribute ("steps", 1);
            cx->createNewChildElement ("Played")->addTextElement (linearLineToText (*c.played));
            if (c.edited()) cx->createNewChildElement ("Now")->addTextElement (linearLineToText (*c.now));
        }
        if (! l.midi.empty()) lx->createNewChildElement ("Midi")->addTextElement (linearMidiToText (l.midi));
    }
    if (cache != nullptr && ! take.isOn()) { cache->xml = std::make_unique<juce::XmlElement> (*x); cache->rev = take.revision(); }
}

// mapSlot: όπως στα πλακίδια, παλιά θέση block → νέα (-1 = δεν χωρά). Set χωρίς <Linear>: άδεια γραμμή
template <typename MapFn>
inline void linearFromXml (LinearTake& take, const juce::XmlElement& root, MapFn&& mapSlot)
{
    LinearTake::Data d;
    auto triples = [] (const juce::String& text, size_t most, auto&& add)
    {
        juce::StringArray tokens; tokens.addTokens (text, " \n\r\t", ""); tokens.removeEmptyStrings();
        size_t n = 0;
        for (const auto& t : tokens)
        {
            juce::StringArray f; f.addTokens (t, ":", "");
            if (f.size() == 3 && n++ < most) add (f[0].getDoubleValue(), juce::jmax (0.0, f[1].getDoubleValue()), juce::jlimit (0, 127, f[2].getIntValue()));
        }
    };
    if (auto* x = root.getChildByName ("Linear"))
    {
        d.length = juce::jlimit (0.0, 100000.0, x->getDoubleAttribute ("beats", 0.0));
        juce::StringArray tm; tm.addTokens (x->getStringAttribute ("tempo"), " ", ""); tm.removeEmptyStrings();
        for (const auto& q : tm) d.tempo.push_back ({ q.upToFirstOccurrenceOf (":", false, false).getDoubleValue(), juce::jlimit (20.0, 999.0, q.fromFirstOccurrenceOf (":", false, false).getDoubleValue()) });
        if (const auto a = x->getStringAttribute ("audio"); LinearSound::isOurs (a)) d.soundName = a.toStdString();
        d.clock = x->getDoubleAttribute ("clock", 0.0); if (! std::isfinite (d.clock)) d.clock = 0.0;
        d.bar = x->getDoubleAttribute ("bar", -1.0); if (! (d.bar < 4.0)) d.bar = -1.0;
        tm.clear(); tm.addTokens (x->getStringAttribute ("run"), " ", ""); tm.removeEmptyStrings();
        for (const auto& q : tm) d.runs.push_back ({ q.upToFirstOccurrenceOf (":", false, false).getDoubleValue(), q.fromFirstOccurrenceOf (":", false, false).getIntValue() != 0 });
        tm.clear(); tm.addTokens (x->getStringAttribute ("marks"), " ", ""); tm.removeEmptyStrings();
        for (const auto& q : tm) if (const double v = q.getDoubleValue(); v >= 0.0 && v <= d.length && d.marks.size() < LinearTake::kMaxMarks) d.marks.push_back (v);
        std::sort (d.marks.begin(), d.marks.end());
        for (auto* lx : x->getChildWithTagNameIterator ("Lane"))
        {
            const int was = lx->getIntAttribute ("b", -1), b = was == LinearTake::audio ? was : mapSlot (was);
            if (b < 0 || b >= LinearTake::kLanes) continue;
            auto& l = d.lanes[(size_t) b];
            for (auto* cx : lx->getChildWithTagNameIterator ("Sound"))
            {
                const LinearTake::Clip k { cx->getDoubleAttribute ("from"), juce::jmin (d.length, cx->getDoubleAttribute ("to")), cx->getDoubleAttribute ("at"), juce::jlimit (0.0, 16.0, cx->getDoubleAttribute ("in")) };
                if (b == LinearTake::audio && k.s >= 0.0 && k.e > k.s && k.from >= 0.0 && (l.clips.empty() || k.s >= l.clips.back().e - 0.001) && l.clips.size() < 10000) l.clips.push_back (k);
            }
            juce::StringArray ct; ct.addTokens (lx->getStringAttribute ("cuts"), " ", ""); ct.removeEmptyStrings();
            for (const auto& q : ct) if (const double v = q.getDoubleValue(); v >= 0.0 && v <= d.length && l.cuts.size() < 10000) l.cuts.push_back (v);
            std::sort (l.cuts.begin(), l.cuts.end());
            if (auto* n = lx->getChildByName ("Notes")) triples (n->getAllSubText(), LinearTake::kMaxNotes, [&] (double t, double len, int note) { l.notes.push_back ({ t, t + len, note, false }); });
            for (auto* sx : lx->getChildWithTagNameIterator ("Loop"))
            {
                LinearTake::Seg s;
                s.s = sx->getDoubleAttribute ("from"); s.e = juce::jmin (d.length, sx->getDoubleAttribute ("to")); s.a = sx->getDoubleAttribute ("anchor"); s.L = sx->getDoubleAttribute ("beats");
                s.first = sx->getIntAttribute ("first", 0) != 0; s.open = false;
                if (! (s.L > 0.01) || ! (s.e > s.s) || ! std::isfinite (s.a)) continue;
                triples (sx->getAllSubText(), 512, [&] (double t, double len, int note) { s.notes.push_back ({ (float) t, (float) len, note }); });
                l.segs.push_back (std::move (s));
            }
            for (auto* cx : lx->getChildWithTagNameIterator ("Curve"))
            {
                LinearCurve c; c.slot = cx->getIntAttribute ("slot", -1); c.index = cx->getIntAttribute ("index"); c.id = cx->getStringAttribute ("id").toStdString(); c.name = cx->getStringAttribute ("name").toStdString();
                c.owner = cx->getStringAttribute ("plugin").toStdString();
                c.stepped = cx->getIntAttribute ("steps", 0) != 0;
                if (auto* q = cx->getChildByName ("Played")) c.played = linearLineFromText (q->getAllSubText(), d.length);
                c.now = c.played; if (auto* q = cx->getChildByName ("Now")) if (auto z = linearLineFromText (q->getAllSubText(), d.length)) c.now = z;
                if (c.now != nullptr && c.played != nullptr && l.curves.size() < 24 && (c.slot >= 0 || l.curves.empty())) l.curves.push_back (std::move (c));
            }
            if (auto* m = lx->getChildByName ("Midi")) l.midi = linearMidiFromText (m->getAllSubText());
        }
    }
    take.restore (std::move (d));
}
}
