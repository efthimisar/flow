#pragma once
// Η κατάσταση (state) του Serum 2, όπως τη δίνει ο host JUCE: ό,τι δεν υπάρχει στις παραμέτρους (ποιο wave, τύπος oscillator).
// VC2! XML -> IComponent / IEditController -> "XferJson\0" + u64 μήκος + JSON + u32 μήκος + u32 2 + zstd (CBOR).
// Το CBOR κρατιέται όπως ήρθε (αριθμοί ως bytes, σειρά κλειδιών), ώστε ό,τι δεν αλλάζουμε να ξαναγράφεται ίδιο.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

extern "C" { size_t ZSTD_decompress (void*, size_t, const void*, size_t); unsigned ZSTD_isError (size_t); }

namespace flow
{
struct Cbor
{
    enum Kind { scalar, text, array, map };
    Kind kind = scalar;
    std::string raw;                          // scalar: τα bytes όπως είναι· text: το κείμενο
    std::vector<std::string> keys;            // map
    std::vector<Cbor> items;                  // array / map

    static Cbor str (const juce::String& s) { Cbor c; c.kind = text; c.raw = s.toStdString(); return c; }
    static Cbor integer (juce::uint64 n) { Cbor c; head (c.raw, 0, n); return c; }
    static Cbor emptyMap() { Cbor c; c.kind = map; return c; }
    static Cbor number (double v)
    {
        Cbor c; juce::uint64 b; std::memcpy (&b, &v, 8);
        c.raw.push_back ((char) 0xfb);
        for (int i = 7; i >= 0; --i) c.raw.push_back ((char) ((b >> (8 * i)) & 0xff));
        return c;
    }
    double num (double otherwise) const        // ακέραιος, float 16 / 32 / 64, true / false
    {
        if (kind != scalar || raw.empty()) return otherwise;
        const auto* d = (const juce::uint8*) raw.data();
        const int major = d[0] >> 5, a = d[0] & 31;
        juce::uint64 v = (juce::uint64) a;
        if (a >= 24) { v = 0; for (size_t i = 1; i < raw.size(); ++i) v = (v << 8) | d[i]; }
        if (major == 0) return (double) v;
        if (major == 1) return -1.0 - (double) v;
        if (major != 7) return otherwise;
        if (a == 20 || a == 21) return a == 21 ? 1.0 : 0.0;
        double r = otherwise;
        if (a == 27) std::memcpy (&r, &v, 8);
        else if (a == 26) { float f; const auto w = (juce::uint32) v; std::memcpy (&f, &w, 4); r = f; }
        else if (a == 25)
        {
            const int e = (int) (v >> 10) & 31, m = (int) v & 1023;
            r = e == 0 ? std::ldexp ((double) m, -24) : e == 31 ? otherwise : std::ldexp ((double) (m + 1024), e - 25);
            if ((v & 0x8000) != 0) r = -r;
        }
        return std::isfinite (r) ? r : otherwise;
    }
    Cbor* get (const juce::String& k)
    {
        const auto s = k.toStdString();
        for (size_t i = 0; i < keys.size(); ++i) if (keys[i] == s) return &items[i];
        return nullptr;
    }
    const Cbor* get (const juce::String& k) const { return const_cast<Cbor*> (this)->get (k); }
    void set (const juce::String& k, Cbor v)
    {
        if (auto* p = get (k)) { *p = std::move (v); return; }
        keys.push_back (k.toStdString()); items.push_back (std::move (v));
    }
    void remove (const juce::String& k)
    {
        const auto s = k.toStdString();
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == s) { keys.erase (keys.begin() + (long) i); items.erase (items.begin() + (long) i); return; }
    }
    juce::String string() const { return kind == text ? juce::String::fromUTF8 (raw.data(), (int) raw.size()) : juce::String(); }

    static void head (std::string& o, int major, juce::uint64 n)
    {
        const int bytes = n < 24 ? 0 : n < 256 ? 1 : n < 65536 ? 2 : n < 4294967296ull ? 4 : 8;
        o.push_back ((char) ((major << 5) | (bytes == 0 ? (int) n : bytes == 1 ? 24 : bytes == 2 ? 25 : bytes == 4 ? 26 : 27)));
        for (int i = bytes - 1; i >= 0; --i) o.push_back ((char) ((n >> (8 * i)) & 0xff));
    }
    static bool parse (const juce::uint8* d, size_t n, size_t& p, Cbor& out, int depth = 0)
    {
        if (p >= n || depth > 64) return false;
        const size_t start = p;
        const int major = d[p] >> 5, a = d[p] & 31;
        ++p;
        if (a > 27) return false;             // ακαθόριστο μήκος: το Serum δεν το γράφει
        const size_t extra = a < 24 ? 0 : (size_t) 1 << (a - 24);
        if (n - p < extra) return false;
        juce::uint64 v = (juce::uint64) a;
        if (extra > 0) { v = 0; for (size_t i = 0; i < extra; ++i) v = (v << 8) | d[p + i]; p += extra; }
        if (major == 0 || major == 1 || major == 7) { out.kind = scalar; out.raw.assign ((const char*) d + start, p - start); return true; }
        if (major == 2 || major == 3)
        {
            if (v > n - p) return false;
            if (major == 3) { out.kind = text; out.raw.assign ((const char*) d + p, (size_t) v); }
            else { out.kind = scalar; out.raw.assign ((const char*) d + start, p - start + (size_t) v); }
            p += (size_t) v;
            return true;
        }
        if (major == 6 || v > n - p) return false;
        out.kind = major == 4 ? array : map;
        out.items.reserve ((size_t) v);
        for (juce::uint64 i = 0; i < v; ++i)
        {
            if (out.kind == map) { Cbor k; if (! parse (d, n, p, k, depth + 1) || k.kind != text) return false; out.keys.push_back (std::move (k.raw)); }
            Cbor c;
            if (! parse (d, n, p, c, depth + 1)) return false;
            out.items.push_back (std::move (c));
        }
        return true;
    }
    void write (std::string& o) const
    {
        if (kind == scalar) { o += raw; return; }
        head (o, kind == text ? 3 : kind == array ? 4 : 5, kind == text ? raw.size() : items.size());
        if (kind == text) { o += raw; return; }
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (kind == map) { head (o, 3, keys[i].size()); o += keys[i]; }
            items[i].write (o);
        }
    }
};

struct SerumState
{
    Cbor root;                 // το κομμάτι του ήχου (processor)
    Cbor view;                 // ό,τι δείχνει το παράθυρο (controller): ονόματα macro, προεπιλογές των effects
    juce::String error;
    bool ok = false, viewOk = false;

    bool read (const juce::MemoryBlock& state)
    {
        ok = viewOk = false; error.clear(); root = {}; view = {}; header.clear(); plain.clear(); viewHeader.clear(); viewPlain.clear();
        xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        if (! unpack ("IComponent", root, header, plain)) return false;
        const auto keep = error;
        viewOk = unpack ("IEditController", view, viewHeader, viewPlain);
        error = keep;
        return ok = true;
    }
    std::string payload() const { std::string s; root.write (s); return s; }
    std::string viewPayload() const { std::string s; view.write (s); return s; }
    bool lossless() const { return ok && payload() == plain && (! viewOk || viewPayload() == viewPlain); }   // αν δεν ξαναγράφεται ίδιο, δεν το αλλάζουμε ποτέ
    size_t stamp() const { return std::hash<std::string>() (plain) ^ (std::hash<std::string>() (viewPlain) << 1); }

    bool write (juce::MemoryBlock& out) const
    {
        if (! ok || xml == nullptr) return false;
        juce::XmlElement copy (*xml);
        if (! pack (copy, "IComponent", payload(), header)) return false;
        if (viewOk) if (const auto v = viewPayload(); v != viewPlain && ! pack (copy, "IEditController", v, viewHeader)) return false;
        juce::AudioProcessor::copyXmlToBinary (copy, out);
        return true;
    }

    // ---- κοινά: module και plainParams ----
    const Cbor* field (const juce::String& module, const juce::String& key) const
    {
        auto* m = ok ? root.get (module) : nullptr;
        auto* pp = m != nullptr ? m->get ("plainParams") : nullptr;
        return pp != nullptr ? pp->get (key) : nullptr;
    }
    double num (const juce::String& module, const juce::String& key, double otherwise) const { auto* f = field (module, key); return f != nullptr ? f->num (otherwise) : otherwise; }
    juce::String str (const juce::String& module, const juce::String& key) const { auto* f = field (module, key); return f != nullptr ? f->string() : juce::String(); }
    static Cbor* params (Cbor* m)
    {
        if (m == nullptr || m->kind != Cbor::map) return nullptr;
        if (m->get ("plainParams") == nullptr) m->set ("plainParams", Cbor::emptyMap());
        auto* pp = m->get ("plainParams");
        if (pp->kind != Cbor::map) *pp = Cbor::emptyMap();   // "default"
        return pp;
    }
    bool put (const juce::String& module, const juce::String& key, const Cbor* v)   // nullptr = η προεπιλογή του Serum (λείπει από την κατάσταση)
    {
        auto* pp = ok ? params (root.get (module)) : nullptr;
        if (pp == nullptr) return false;
        if (v != nullptr) pp->set (key, *v); else pp->remove (key);
        return true;
    }

    // ---- modulation: ποια πηγή κουνάει τι ----
    struct Mod { int slot = -1, source = 0, module = 0, param = -1; juce::String type, name; };
    std::vector<Mod> mods() const
    {
        std::vector<Mod> v;
        for (int i = 0; i < 64; ++i)
        {
            auto* m = ok ? root.get ("ModSlot" + juce::String (i)) : nullptr;
            auto* t = m != nullptr ? m->get ("destModuleTypeString") : nullptr;
            auto* src = m != nullptr ? m->get ("source") : nullptr;
            if (t == nullptr || src == nullptr || src->items.empty()) continue;
            Mod d; d.slot = i; d.source = (int) src->items[0].num (0); d.type = t->string();
            if (auto* q = m->get ("destModuleID")) d.module = (int) q->num (0);
            if (auto* q = m->get ("destModuleParamID")) d.param = (int) q->num (-1);
            if (auto* q = m->get ("destModuleParamName")) d.name = q->string();
            if (d.source > 0 && d.type.isNotEmpty()) v.push_back (d);
        }
        return v;
    }
    bool link (const Mod& d, double amount)   // στην πρώτη άδεια θέση
    {
        for (int i = 0; i < 64; ++i)
        {
            auto* m = ok ? root.get ("ModSlot" + juce::String (i)) : nullptr;
            if (m == nullptr || m->kind != Cbor::map || m->get ("destModuleTypeString") != nullptr || m->get ("source") != nullptr) continue;
            Cbor src; src.kind = Cbor::array; src.items = { Cbor::integer ((juce::uint64) d.source), Cbor::integer (0) };
            m->set ("destModuleID", Cbor::integer ((juce::uint64) d.module));
            m->set ("destModuleParamID", Cbor::integer ((juce::uint64) d.param));
            m->set ("destModuleParamName", Cbor::str (d.name));
            m->set ("destModuleTypeString", Cbor::str (d.type));
            m->set ("source", src);
            params (m)->set ("kParamAmount", Cbor::number (amount));
            return true;
        }
        return false;
    }
    juce::String macroName (int i) const
    {
        auto* m = viewOk ? view.get ("Macro" + juce::String (i)) : nullptr;
        auto* n = m != nullptr ? m->get ("name") : nullptr;
        return n != nullptr ? n->string() : juce::String();
    }

    // ---- effects (FXRack0 = MAIN) ----
    static juce::String fxKey (int type)
    {
        static const char* n[] = { "Distortion", "Flanger", "Phaser", "Chorus", "Delay", "Comp", "Reverb", "EQ", "Filter", "HyperD", "Bode", "Conv", "Utils" };
        return type >= 0 && type < 13 ? "FX" + juce::String (n[type]) : juce::String();
    }
    const Cbor* fxList() const { auto* r = ok ? root.get ("FXRack0") : nullptr; auto* l = r != nullptr ? r->get ("FX") : nullptr; return l != nullptr && l->kind == Cbor::array ? l : nullptr; }
    int fxCount() const { auto* l = fxList(); return l != nullptr ? (int) l->items.size() : 0; }
    int fxType (int i) const { auto* l = fxList(); if (l == nullptr || i < 0 || i >= (int) l->items.size()) return -1; auto* t = l->items[(size_t) i].get ("type"); return t != nullptr ? (int) t->num (-1) : -1; }
    double fxNum (int i, const juce::String& key) const   // NaN = ούτε στην κατάσταση ούτε στις προεπιλογές
    {
        const double none = std::numeric_limits<double>::quiet_NaN();
        const int t = fxType (i);
        if (t < 0) return none;
        auto* m = fxList()->items[(size_t) i].get (fxKey (t));
        auto* pp = m != nullptr ? m->get ("plainParams") : nullptr;
        if (auto* v = pp != nullptr ? pp->get (key) : nullptr) return v->num (none);
        auto* r = viewOk ? view.get ("FXRack0") : nullptr;
        auto* l = r != nullptr ? r->get ("FX") : nullptr;
        if (l == nullptr || (size_t) i >= l->items.size()) return none;
        auto* d = l->items[(size_t) i].get ("defaultPlainValues");
        auto* v = d != nullptr ? d->get (key) : nullptr;
        return v != nullptr ? v->num (none) : none;
    }
    bool fxPut (int i, int type, const juce::String& key, double value)
    {
        if (fxType (i) != type || fxKey (type).isEmpty()) return false;   // άλλαξε η σειρά στο μεταξύ: δεν γράφουμε σε λάθος effect
        auto& e = const_cast<Cbor*> (fxList())->items[(size_t) i];
        if (e.get (fxKey (type)) == nullptr) e.set (fxKey (type), Cbor::emptyMap());
        auto* pp = params (e.get (fxKey (type)));
        if (pp == nullptr) return false;
        pp->set (key, Cbor::number (value));
        return true;
    }
    bool fxAdd (int type)   // στο τέλος της σειράς, και στα δύο κομμάτια της κατάστασης
    {
        if (fxKey (type).isEmpty() || fxList() == nullptr || ! viewOk) return false;
        auto* r = view.get ("FXRack0");
        if (r == nullptr || r->kind != Cbor::map) return false;
        auto* l = r->get ("FX");
        if (l != nullptr && (l->kind != Cbor::array || (int) l->items.size() != fxCount())) return false;
        if (l == nullptr)
        {
            if (fxCount() != 0) return false;
            Cbor a; a.kind = Cbor::array; r->set ("FX", a); l = r->get ("FX");
        }
        Cbor e = Cbor::emptyMap(), m = Cbor::emptyMap(), v = Cbor::emptyMap();
        m.set ("plainParams", Cbor::emptyMap());
        e.set (fxKey (type), m); e.set ("kUIParamMixOrGain", Cbor::number (0.0)); e.set ("type", Cbor::integer ((juce::uint64) type));
        v.set ("defaultPlainValues", Cbor::emptyMap()); v.set ("kUIParamMixOrGain", Cbor::number (0.0));
        const_cast<Cbor*> (fxList())->items.push_back (e);
        l->items.push_back (v);
        return true;
    }

    // ---- oscillators: 0-2 = A, B, C, 3 = NOISE ----
    Cbor* osc (int i) { return ok ? root.get ("Oscillator" + juce::String (i)) : nullptr; }
    Cbor* waveModule (int i)
    {
        auto* o = osc (i);
        return o != nullptr ? o->get ((i == 3 ? "NoiseOsc" : "WTOsc") + juce::String (i)) : nullptr;
    }
    static juce::String pathKey (int i) { return i == 3 ? "relativePathToNoiseSample" : "relativePathToWT"; }
    juce::String wave (int i)
    {
        auto* m = waveModule (i);
        auto* p = m != nullptr ? m->get (pathKey (i)) : nullptr;
        return p != nullptr ? p->string() : juce::String();
    }
    bool setWave (int i, const juce::String& path, juce::int64 samples, int channels, int rate)
    {
        auto* m = waveModule (i);
        if (m == nullptr || m->kind != Cbor::map || m->get (pathKey (i)) == nullptr) return false;   // δεν μαντεύουμε δομή που δεν είδαμε
        m->set (pathKey (i), Cbor::str (path));
        m->set ("numFrames", Cbor::integer ((juce::uint64) samples));
        m->set ("numChannels", Cbor::integer ((juce::uint64) channels));
        m->set ("sampleRate", Cbor::integer ((juce::uint64) rate));
        if (i != 3) { Cbor empty; empty.kind = Cbor::map; if (m->get ("flex") != nullptr) m->set ("flex", empty); }
        return true;
    }
    static juce::StringArray typeKeys() { return { "kOsc_WT", "kOsc_MultiSample", "kOsc_Sample", "kOsc_Granular", "kOsc_Spectral" }; }
    int type (int i)   // θέση στο typeKeys· χωρίς τιμή = wavetable, -1 = άγνωστος
    {
        auto* o = osc (i);
        auto* pp = o != nullptr ? o->get ("plainParams") : nullptr;
        auto* t = pp != nullptr ? pp->get ("kParamType") : nullptr;
        return o == nullptr ? -1 : t == nullptr ? 0 : typeKeys().indexOf (t->string());
    }
    bool setType (int i, int t)
    {
        auto* o = osc (i);
        auto* pp = o != nullptr ? o->get ("plainParams") : nullptr;
        if (pp == nullptr || t < 0 || t >= typeKeys().size()) return false;
        if (pp->kind != Cbor::map) { *pp = {}; pp->kind = Cbor::map; }   // "default"
        if (t == 0) pp->remove ("kParamType"); else pp->set ("kParamType", Cbor::str (typeKeys()[t]));
        return true;
    }

    static std::string frame (const std::string& s)   // έγκυρο zstd με ασυμπίεστα blocks
    {
        std::string o ("\x28\xb5\x2f\xfd\xa0", 5);
        auto le = [&o] (size_t v, int n) { for (int i = 0; i < n; ++i) o.push_back ((char) ((v >> (8 * i)) & 0xff)); };
        le (s.size(), 4);
        size_t p = 0;
        do
        {
            const size_t n = juce::jmin (s.size() - p, (size_t) 65536);
            le ((n << 3) | (p + n == s.size() ? 1u : 0u), 3);
            o.append (s, p, n);
            p += n;
        }
        while (p < s.size());
        return o;
    }

private:
    bool fail (const juce::String& e) { error = e; return false; }
    bool unpack (const char* tag, Cbor& into, std::string& head, std::string& raw)
    {
        auto* e = xml != nullptr ? xml->getChildByName (tag) : nullptr;
        if (e == nullptr) return fail (juce::String ("no ") + tag);
        juce::MemoryBlock b;
        if (! b.fromBase64Encoding (e->getAllSubText())) return fail ("base64");
        const auto* d = (const juce::uint8*) b.getData();
        const size_t n = b.getSize();
        if (n < 25 || std::memcmp (d, "XferJson", 9) != 0) return fail ("not XferJson");
        const auto len = juce::ByteOrder::littleEndianInt64 (d + 9);
        if (len > n - 25) return fail ("header length");
        head.assign ((const char*) d + 17, (size_t) len);
        const size_t body = 17 + (size_t) len;
        const auto size = juce::ByteOrder::littleEndianInt (d + body), kind = juce::ByteOrder::littleEndianInt (d + body + 4);
        if (kind != 2 || size > 256u * 1024u * 1024u) return fail ("payload kind " + juce::String (kind));
        std::vector<juce::uint8> o ((size_t) size + 1);
        const auto got = ZSTD_decompress (o.data(), o.size(), d + body + 8, n - body - 8);
        if (ZSTD_isError (got) != 0 || got != size) return fail ("zstd");
        size_t p = 0;
        if (! Cbor::parse (o.data(), got, p, into) || p != got || into.kind != Cbor::map) return fail ("cbor");
        raw.assign ((const char*) o.data(), got);
        return true;
    }
    static bool pack (juce::XmlElement& x, const char* tag, const std::string& body, std::string head)
    {
        auto* c = x.getChildByName (tag);
        if (c == nullptr) return false;
        const auto z = frame (body);
        const auto at = head.find ("\"hash\":\"");
        if (at != std::string::npos && head.size() >= at + 40)
            head.replace (at + 8, 32, juce::MD5 (z.data(), z.size()).toHexString().toStdString());
        juce::MemoryOutputStream m;
        m.write ("XferJson", 9);
        m.writeInt64 ((juce::int64) head.size());
        m.write (head.data(), head.size());
        m.writeInt ((int) body.size());
        m.writeInt (2);
        m.write (z.data(), z.size());
        c->deleteAllTextElements();
        c->addTextElement (m.getMemoryBlock().toBase64Encoding());
        return true;
    }
    std::unique_ptr<juce::XmlElement> xml;
    std::string header, plain, viewHeader, viewPlain;
};
}
