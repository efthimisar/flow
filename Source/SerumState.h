#pragma once
// Η κατάσταση (state) του Serum 2, όπως τη δίνει ο host JUCE: ό,τι δεν υπάρχει στις παραμέτρους (ποιο wave, τύπος oscillator).
// VC2! XML -> IComponent / IEditController -> "XferJson\0" + u64 μήκος + JSON + u32 μήκος + u32 2 + zstd (CBOR).
// Το CBOR κρατιέται όπως ήρθε (αριθμοί ως bytes, σειρά κλειδιών), ώστε ό,τι δεν αλλάζουμε να ξαναγράφεται ίδιο.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_cryptography/juce_cryptography.h>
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
    juce::String error;
    bool ok = false;

    bool read (const juce::MemoryBlock& state)
    {
        ok = false; error.clear(); root = {}; header.clear();
        xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        auto* e = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
        if (e == nullptr) return fail ("no IComponent");
        juce::MemoryBlock b;
        if (! b.fromBase64Encoding (e->getAllSubText())) return fail ("base64");
        const auto* d = (const juce::uint8*) b.getData();
        const size_t n = b.getSize();
        if (n < 25 || std::memcmp (d, "XferJson", 9) != 0) return fail ("not XferJson");
        const auto len = juce::ByteOrder::littleEndianInt64 (d + 9);
        if (len > n - 25) return fail ("header length");
        header.assign ((const char*) d + 17, (size_t) len);
        const size_t body = 17 + (size_t) len;
        const auto size = juce::ByteOrder::littleEndianInt (d + body), kind = juce::ByteOrder::littleEndianInt (d + body + 4);
        if (kind != 2 || size > 256u * 1024u * 1024u) return fail ("payload kind " + juce::String (kind));
        std::vector<juce::uint8> o ((size_t) size + 1);
        const auto got = ZSTD_decompress (o.data(), o.size(), d + body + 8, n - body - 8);
        if (ZSTD_isError (got) != 0 || got != size) return fail ("zstd");
        size_t p = 0;
        if (! Cbor::parse (o.data(), got, p, root) || p != got || root.kind != Cbor::map) return fail ("cbor");
        plain.assign ((const char*) o.data(), got);
        return ok = true;
    }
    std::string payload() const { std::string s; root.write (s); return s; }
    bool lossless() const { return ok && payload() == plain; }   // αν δεν ξαναγράφεται ίδιο, δεν το αλλάζουμε ποτέ

    bool write (juce::MemoryBlock& out) const
    {
        auto* e = ok ? xml->getChildByName ("IComponent") : nullptr;
        if (e == nullptr) return false;
        const auto body = payload();
        const auto z = frame (body);
        auto head = header;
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
        juce::XmlElement copy (*xml);
        auto* c = copy.getChildByName ("IComponent");
        c->deleteAllTextElements();
        c->addTextElement (m.getMemoryBlock().toBase64Encoding());
        juce::AudioProcessor::copyXmlToBinary (copy, out);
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
    std::unique_ptr<juce::XmlElement> xml;
    std::string header, plain;
};
}
