#include "HobbyStyle.h"
#include <array>
#include <map>
#include "BinaryData.h"
#include <cmath>
#include <map>

namespace { enum PadSymbol { symNone = -1 }; }

namespace hobby
{
    float pulse (double phase)
    {
        const double p = phase - std::floor (phase);
        return (float) (0.5 + 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * p));
    }

    juce::Typeface::Ptr loadTypeface()
    {
        return juce::Typeface::createSystemTypefaceFor (BinaryData::CarlitoBold_ttf, (size_t) BinaryData::CarlitoBold_ttfSize);
    }

    juce::Font makeFont (const juce::Typeface::Ptr& t, float h)
    {
        if (t != nullptr) return juce::Font (juce::FontOptions (t).withHeight (h));
        return juce::Font (juce::FontOptions (h, juce::Font::bold));
    }

    void drawBody (juce::Graphics& g, juce::Rectangle<int> b)
    {
        g.setGradientFill (juce::ColourGradient (bodyTop(), 0.0f, (float) b.getY(), bodyBottom(), 0.0f, (float) b.getBottom(), false));
        g.fillRect (b);
    }

    // ανάγλυφο: φως, σκιά και από πάνω το ίδιο το σχήμα
    struct Emboss { float x, y; juce::Colour c; };
    static std::array<Emboss, 3> emboss()
    {
        if (dark) return { { { 0.0f, 1.5f, juce::Colour (0xff1d1a18) }, { 0.0f, -0.8f, juce::Colour (0xff5e564f) }, { 0.0f, 0.0f, juce::Colour (0xffc9beb1) } } };
        return { { { 1.0f, 1.5f, juce::Colours::white.withAlpha (0.9f) }, { -0.8f, -0.8f, juce::Colour (0xffcdc1b4) }, { 0.0f, 0.0f, juce::Colour (0xff968a7e) } } };
    }

    void drawBrandMark (juce::Graphics& g, int windowWidth)
    {
        // γεωμετρία του icon.png: κέντρο 512, ακτίνες 277 (με κενό 14° πάνω), 209, 143, 77 και τελεία
        const float k = 28.0f / 600.0f, cx = (float) windowWidth * 0.5f, cy = kBrandY + 8.0f, pi = juce::MathConstants<float>::pi;
        struct Arc { float r, w, a; }; static const Arc half[3] { { 209.0f, 28.0f, 0.9f }, { 143.0f, 28.0f, 0.7f }, { 77.0f, 28.0f, 0.5f } };
        for (auto& e : emboss())
        {
            const float x = cx + e.x, y = cy + e.y, gap = 0.1225f;
            juce::Path ring; ring.addCentredArc (x, y, 277.0f * k, 277.0f * k, 0.0f, gap, 2.0f * pi - gap, true);
            g.setColour (e.c); g.strokePath (ring, juce::PathStrokeType (46.0f * k));
            for (auto& h : half)
            {
                juce::Path p; p.addCentredArc (x, y, h.r * k, h.r * k, 0.0f, 0.0f, pi, true);
                g.setColour (e.c.withMultipliedAlpha (h.a)); g.strokePath (p, juce::PathStrokeType (h.w * k));
            }
            g.setColour (e.c); g.fillEllipse (x - 18.0f * k, y - 18.0f * k, 36.0f * k, 36.0f * k);
        }
    }

    void drawEmbossedText (juce::Graphics& g, const juce::Typeface::Ptr& typeface, const juce::String& text, float x, bool toRight)
    {
        const auto f = makeFont (typeface, 16.0f).boldened();
        g.setFont (f);
        std::vector<float> w; float total = 0.0f;   // γράμμα-γράμμα, με +1.2 px απόσταση
        for (int i = 0; i < text.length(); ++i) { w.push_back (juce::GlyphArrangement::getStringWidth (f, text.substring (i, i + 1)) + 1.2f); total += w.back(); }
        if (toRight) x -= total - 1.2f;
        for (auto& e : emboss())
        {
            g.setColour (e.c);
            float cx = x + e.x;
            for (int i = 0; i < text.length(); ++i)
            {
                g.drawText (text.substring (i, i + 1), juce::Rectangle<float> (cx, kBrandY + e.y, w[(size_t) i] + 4.0f, 16.0f), juce::Justification::centredLeft, false);
                cx += w[(size_t) i];
            }
        }
    }

    void drawShadowCached (juce::Graphics& g, const juce::DropShadow& ds, const juce::Path& p, int kind)
    {
        const auto b = p.getBounds();
        const int pad = ds.radius + juce::jmax (std::abs (ds.offset.x), std::abs (ds.offset.y)) + 2;
        const int w = (int) std::ceil (b.getWidth()), h = (int) std::ceil (b.getHeight());
        if (w <= 0 || h <= 0) return;
        static std::map<std::array<int, 8>, juce::Image> cache;
        const std::array<int, 8> key { kind, w, h, (int) ds.colour.getARGB(), ds.radius, ds.offset.x, ds.offset.y, 0 };
        auto it = cache.find (key);
        if (it == cache.end())
        {
            if (cache.size() > 200) cache.clear();
            juce::Image img (juce::Image::ARGB, w + 2 * pad, h + 2 * pad, true);
            {
                juce::Graphics ig (img);
                auto q = p;
                q.applyTransform (juce::AffineTransform::translation ((float) pad - b.getX(), (float) pad - b.getY()));
                ds.drawForPath (ig, q);
            }
            it = cache.emplace (key, img).first;
        }
        g.drawImageAt (it->second, (int) std::floor (b.getX()) - pad, (int) std::floor (b.getY()) - pad);
    }

    void drawTileShadow (juce::Graphics& g, juce::Rectangle<float> tile)
    {
        juce::Path tp;
        tp.addRoundedRectangle (tile, 9.0f);
        drawShadowCached (g, juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 4, { 0, 3 }), tp, 1);
    }

    // ανάγλυφο πλαίσιο με βαθουλωμένη οθόνη μέσα του

    void drawGlass (juce::Graphics& g, juce::Rectangle<int> screen)
    {
        if (screen.isEmpty()) return;
        static std::map<std::pair<int, int>, juce::Image> cache;
        auto key = std::make_pair (screen.getWidth(), screen.getHeight());
        auto it = cache.find (key);
        if (it == cache.end())
        {
            const int w = screen.getWidth(), h = screen.getHeight();
            juce::Image img (juce::Image::ARGB, w, h, true);
            juce::Graphics ig (img);
            juce::Path clip;
            clip.addRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h), 12.0f);
            ig.reduceClipRegion (clip);
            // λεπτός κόκκος
            juce::Random rnd (7);
            juce::Image noise (juce::Image::ARGB, 128, 128, true);
            for (int y = 0; y < 128; ++y)
                for (int x = 0; x < 128; ++x)
                {
                    const bool lite = rnd.nextBool();
                    noise.setPixelAt (x, y, (lite ? juce::Colours::white : juce::Colours::black).withAlpha (rnd.nextFloat() * 0.035f));
                }
            ig.setTiledImageFill (noise, 0, 0, 1.0f);
            ig.fillAll();
            // φωτισμός από πίσω: λίγο φωτεινότερο κέντρο, σκούρες γωνίες (vignette)
            {
                const juce::Point<float> mid ((float) w * 0.5f, (float) h * 0.5f);
                const float rad = (float) std::sqrt ((double) w * w + (double) h * h) * 0.5f;
                juce::ColourGradient back (juce::Colours::white.withAlpha (0.05f), mid.x, mid.y,
                                           juce::Colours::black.withAlpha (0.30f), mid.x + rad, mid.y, true);
                back.addColour (0.55, juce::Colours::transparentBlack);
                ig.setGradientFill (back);
                ig.fillAll();
            }
            // διαγώνια ανταύγεια πάνω-αριστερά
            ig.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.11f), 0.0f, 0.0f,
                                                      juce::Colours::transparentWhite, (float) w * 0.55f, (float) h * 0.95f, false));
            ig.fillAll();
            // λεπτές ακμές τζαμιού
            ig.setColour (juce::Colours::white.withAlpha (0.27f));
            ig.drawRoundedRectangle (juce::Rectangle<float> (1.0f, 1.0f, (float) w - 2.0f, (float) h - 2.0f), 11.0f, 1.0f);
            ig.setColour (juce::Colours::black.withAlpha (0.35f));
            ig.drawRoundedRectangle (juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f), 12.0f, 1.0f);
            it = cache.emplace (key, img).first;
        }
        g.drawImageAt (it->second, screen.getX(), screen.getY());
    }

    void drawBezel (juce::Graphics& g, juce::Rectangle<float> bezel, juce::Rectangle<float> screen,
                    juce::Colour screenColour, float innerShadow)
    {
        juce::Path bp;
        bp.addRoundedRectangle (bezel, 17.0f);
        drawShadowCached (g, juce::DropShadow (dark ? juce::Colours::black.withAlpha (0.45f) : juce::Colour (0xff503c28).withAlpha (0.28f), 6, { 0, 3 }), bp, 0);

        g.setGradientFill (juce::ColourGradient (juce::Colour (dark ? 0xff6b635c : 0xfffbf8f3), bezel.getX(), bezel.getY(),
                                                 juce::Colour (dark ? 0xff2c2825 : 0xffcfc3b4), bezel.getRight(), bezel.getBottom(), false));
        g.fillPath (bp);
        g.setColour (juce::Colours::white.withAlpha (dark ? 0.12f : 0.9f));
        g.drawLine (bezel.getX() + 12.0f, bezel.getY() + 0.5f, bezel.getRight() - 12.0f, bezel.getY() + 0.5f, 1.0f);

        // λευκή άκρη κάτω από την οθόνη, μετά η οθόνη και η εσωτερική σκιά της
        g.setColour (juce::Colours::white.withAlpha (dark ? 0.10f : 0.9f));
        g.fillRoundedRectangle (screen.translated (0.0f, 1.0f), 12.0f);
        g.setColour (screenColour);
        g.fillRoundedRectangle (screen, 12.0f);

        juce::Path sp;
        sp.addRoundedRectangle (screen, 12.0f);
        g.saveState();
        g.reduceClipRegion (sp);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.8f), 0.0f, screen.getY(),
                                                 juce::Colours::transparentBlack, 0.0f, screen.getY() + innerShadow, false));
        g.fillRect (screen);
        g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, 0.0f, screen.getBottom() - 6.0f,
                                                 juce::Colours::white.withAlpha (0.08f), 0.0f, screen.getBottom(), false));
        g.fillRect (screen);
        g.restoreState();
    }
}

#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#endif
void hobby::darkTitleBar (void* nativeView, bool on)
{
   #if JUCE_MAC
    if (nativeView == nullptr) return;
    auto call  = reinterpret_cast<id (*) (id, SEL)> (objc_msgSend);
    auto call1 = reinterpret_cast<id (*) (id, SEL, id)> (objc_msgSend);
    auto str   = reinterpret_cast<id (*) (id, SEL, const char*)> (objc_msgSend);
    const id window = call ((id) nativeView, sel_registerName ("window"));
    if (window == nullptr) return;
    const id name = str ((id) objc_getClass ("NSString"), sel_registerName ("stringWithUTF8String:"), on ? "NSAppearanceNameDarkAqua" : "NSAppearanceNameAqua");
    const id look = call1 ((id) objc_getClass ("NSAppearance"), sel_registerName ("appearanceNamed:"), name);
    if (look != nullptr) reinterpret_cast<void (*) (id, SEL, id)> (objc_msgSend) (window, sel_registerName ("setAppearance:"), look);
   #else
    juce::ignoreUnused (nativeView, on);
   #endif
}

// ---------------------------------------------------------------- σύμβολα
void drawSymbol (juce::Graphics& g, Symbol sym, juce::Point<float> c, float size, juce::Colour col)
{
    const float k = size / 22.0f;
    const auto tf = juce::AffineTransform::scale (k).translated (c.x, c.y);

    auto stroke = [&] (juce::Path p, float w, const juce::AffineTransform& extra = {})
    {
        p.applyTransform (extra);
        p.applyTransform (tf);
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (w * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    auto fill = [&] (juce::Path p, juce::Colour colour)
    {
        p.applyTransform (tf);
        g.setColour (colour);
        g.fillPath (p);
    };
    auto line = [] (float x1, float y1, float x2, float y2) { juce::Path p; p.startNewSubPath (x1, y1); p.lineTo (x2, y2); return p; };

    switch (sym)
    {
        case Symbol::PadRecord:
        {
            juce::Path p; p.addEllipse (-8.0f, -8.0f, 16.0f, 16.0f);
            fill (p, col);
            break;
        }
        case Symbol::PadOverdub:
        {
            juce::Path ring; ring.addEllipse (-9.0f, -9.0f, 18.0f, 18.0f);
            stroke (ring, 2.4f);
            juce::Path dot; dot.addEllipse (-4.2f, -4.2f, 8.4f, 8.4f);
            fill (dot, col);
            break;
        }
        case Symbol::Play:
        {
            juce::Path p; p.addTriangle (-6.0f, -8.0f, -6.0f, 8.0f, 8.0f, 0.0f);
            fill (p, col);
            break;
        }
        case Symbol::Stop:
        {
            juce::Path p; p.addRoundedRectangle (-8.0f, -8.0f, 16.0f, 16.0f, 2.5f);
            fill (p, col);
            break;
        }
        case Symbol::Tape:   // κασέτα: σώμα, δύο τροχοί και η λωρίδα κάτω
        {
            juce::Path body; body.addRoundedRectangle (-10.0f, -7.5f, 20.0f, 15.0f, 2.5f);
            stroke (body, 1.8f);
            juce::Path r1; r1.addEllipse (-6.4f, -3.4f, 5.2f, 5.2f);
            juce::Path r2; r2.addEllipse (1.2f, -3.4f, 5.2f, 5.2f);
            stroke (r1, 1.5f); stroke (r2, 1.5f);
            stroke (line (-5.5f, 4.6f, 5.5f, 4.6f), 1.5f);
            break;
        }
        case Symbol::Orb:   // Rec motion: δαχτυλίδι με τελεία στο κέντρο
        {
            juce::Path ring; ring.addEllipse (-9.0f, -9.0f, 18.0f, 18.0f);
            stroke (ring, 1.8f);
            juce::Path dot; dot.addEllipse (-3.6f, -3.6f, 7.2f, 7.2f);
            fill (dot, col);
            break;
        }
        case Symbol::Cancel:
        {
            juce::Path p;
            p.startNewSubPath (-7.0f, -7.0f); p.lineTo (7.0f, 7.0f);
            p.startNewSubPath (-7.0f, 7.0f);  p.lineTo (7.0f, -7.0f);
            stroke (p, 2.4f);
            break;
        }
        case Symbol::Undo:
        {
            const float h = 11.0f, r = h * 0.8f, a0 = 0.9f, a1 = 5.6f;   // γωνίες από τις 12 η ώρα, δεξιόστροφα
            juce::Path arc;
            arc.addCentredArc (0.0f, 0.0f, r, r, 0.0f, a0, a1, true);
            const juce::Point<float> e (r * std::sin (a1), -r * std::cos (a1));
            const juce::Point<float> d (std::cos (a1), std::sin (a1));
            const juce::Point<float> n (-d.y, d.x);
            juce::Path head;
            head.addTriangle (e + d * (h * 0.75f), e + n * (h * 0.55f), e - n * (h * 0.55f));
            const auto mirror = juce::AffineTransform::scale (-1.0f, 1.0f);
            head.applyTransform (mirror);
            stroke (arc, 2.2f, mirror);
            fill (head, col);
            break;
        }
        case Symbol::StartQ:
        {
            stroke (line (-8.0f, -7.0f, -8.0f, 7.0f), 1.7f);
            juce::Path p; p.addTriangle (-3.0f, -6.0f, -3.0f, 6.0f, 8.0f, 0.0f);
            fill (p, col);
            break;
        }
        case Symbol::LengthQ:
        {
            juce::Path p;
            p.startNewSubPath (-9.0f, -6.0f); p.lineTo (-9.0f, 6.0f);
            p.startNewSubPath (9.0f, -6.0f);  p.lineTo (9.0f, 6.0f);
            p.startNewSubPath (-6.0f, 0.0f);  p.lineTo (6.0f, 0.0f);
            p.startNewSubPath (-3.0f, -3.0f); p.lineTo (-6.0f, 0.0f); p.lineTo (-3.0f, 3.0f);
            p.startNewSubPath (3.0f, -3.0f);  p.lineTo (6.0f, 0.0f);  p.lineTo (3.0f, 3.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Snap:
        {
            juce::Path p;
            p.startNewSubPath (-9.0f, -3.0f); p.lineTo (9.0f, -3.0f);
            p.startNewSubPath (-9.0f, 3.0f);  p.lineTo (9.0f, 3.0f);
            p.startNewSubPath (-3.0f, -9.0f); p.lineTo (-3.0f, 9.0f);
            p.startNewSubPath (3.0f, -9.0f);  p.lineTo (3.0f, 9.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Loop:
        {
            juce::Path p;
            p.addCentredArc (0.0f, 0.0f, 7.0f, 7.0f, 0.0f, 1.816f, 7.449f, true);
            p.startNewSubPath (8.0f, -9.0f); p.lineTo (8.0f, -3.0f); p.lineTo (2.0f, -3.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Sync:
        {
            juce::Path p;
            p.addRoundedRectangle (-10.0f, -4.0f, 11.0f, 8.0f, 4.0f);
            p.addRoundedRectangle (-1.0f, -4.0f, 11.0f, 8.0f, 4.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Tempo:
        {
            juce::Path p;
            p.startNewSubPath (-5.0f, 9.0f); p.lineTo (-3.0f, -8.0f); p.lineTo (3.0f, -8.0f); p.lineTo (5.0f, 9.0f); p.closeSubPath();
            p.startNewSubPath (0.0f, 4.0f);  p.lineTo (5.0f, -6.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Block:   // ένα απλό τετράγωνο (περίγραμμα)
        {
            juce::Path p;
            p.addRoundedRectangle (-8.0f, -8.0f, 16.0f, 16.0f, 3.0f);
            stroke (p, 1.9f);
            break;
        }
        case Symbol::Learn:
        {
            juce::Path ring; ring.addEllipse (-5.5f, -5.5f, 11.0f, 11.0f);
            stroke (ring, 1.7f);
            juce::Path dot; dot.addEllipse (-1.6f, -1.6f, 3.2f, 3.2f);
            fill (dot, col);
            juce::Path ticks;
            ticks.startNewSubPath (0.0f, -10.0f); ticks.lineTo (0.0f, -7.0f);
            ticks.startNewSubPath (0.0f, 7.0f);   ticks.lineTo (0.0f, 10.0f);
            ticks.startNewSubPath (-10.0f, 0.0f); ticks.lineTo (-7.0f, 0.0f);
            ticks.startNewSubPath (7.0f, 0.0f);   ticks.lineTo (10.0f, 0.0f);
            stroke (ticks, 1.7f);
            break;
        }
        case Symbol::Vst:
        {
            juce::Path p;   // κουμπί synthesizer: κύκλος με μία γραμμή (δείκτης)
            p.addEllipse (-9.0f, -9.0f, 18.0f, 18.0f);
            p.startNewSubPath (0.0f, 0.0f); p.lineTo (4.5f, -6.5f);
            stroke (p, 1.8f);
            break;
        }
        case Symbol::Window:
        {
            juce::Path p;
            p.addRoundedRectangle (-9.0f, -7.0f, 18.0f, 14.0f, 2.5f);
            p.startNewSubPath (-9.0f, -3.0f); p.lineTo (9.0f, -3.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Hold:
        {
            juce::Path a; a.addRoundedRectangle (-6.0f, -7.0f, 4.0f, 14.0f, 1.0f);
            juce::Path b; b.addRoundedRectangle (2.0f, -7.0f, 4.0f, 14.0f, 1.0f);
            fill (a, col);
            fill (b, col);
            break;
        }
        case Symbol::Arp:
        {
            juce::Path p;
            p.startNewSubPath (-9.0f, 8.0f);
            p.lineTo (-9.0f, 3.0f); p.lineTo (-3.0f, 3.0f); p.lineTo (-3.0f, -2.0f);
            p.lineTo (3.0f, -2.0f); p.lineTo (3.0f, -7.0f); p.lineTo (9.0f, -7.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Folder:
        {
            juce::Path p;
            p.startNewSubPath (-9.0f, -6.0f); p.lineTo (-2.0f, -6.0f); p.lineTo (1.0f, -3.0f); p.lineTo (9.0f, -3.0f);
            p.lineTo (9.0f, 7.0f); p.lineTo (-9.0f, 7.0f); p.closeSubPath();
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Menu:   // τρεις γραμμές: ρυθμίσεις
        {
            juce::Path p;
            for (float y : { -7.0f, 0.0f, 7.0f }) { p.startNewSubPath (-9.0f, y); p.lineTo (9.0f, y); }
            stroke (p, 2.0f);
            break;
        }
        case Symbol::Thru:   // MIDI FX: αλυσίδα, τρεις κουκκίδες ενωμένες με τόξα
        {
            juce::Path p;
            for (float x : { -9.0f, 0.0f, 9.0f }) p.addEllipse (x - 1.8f, 3.2f, 3.6f, 3.6f);
            p.startNewSubPath (-9.0f, 2.0f); p.quadraticTo (-4.5f, -9.0f, -0.8f, 1.2f);
            p.startNewSubPath (-3.2f, 0.6f); p.lineTo (-0.8f, 1.2f); p.lineTo (-1.6f, -1.4f);
            p.startNewSubPath (0.0f, 2.0f);  p.quadraticTo (4.5f, -9.0f, 8.2f, 1.2f);
            p.startNewSubPath (5.8f, 0.6f);  p.lineTo (8.2f, 1.2f);  p.lineTo (7.4f, -1.4f);
            stroke (p, 1.6f);
            break;
        }
        case Symbol::Chord:
        {
            juce::Path p;
            for (float y : { -6.0f, 0.0f, 6.0f })
                p.addEllipse (-4.5f, y - 2.5f, 7.0f, 5.0f);
            p.startNewSubPath (2.5f, -8.0f); p.lineTo (2.5f, 6.0f);
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Mute:
        {
            juce::Path p;
            p.addRectangle (-9.0f, -3.5f, 5.0f, 7.0f);
            p.startNewSubPath (-4.0f, -3.5f); p.lineTo (2.0f, -8.0f); p.lineTo (2.0f, 8.0f); p.lineTo (-4.0f, 3.5f); p.closeSubPath();
            fill (p, col);
            juce::Path s;
            s.startNewSubPath (-9.0f, 9.0f); s.lineTo (10.0f, -9.0f);
            stroke (s, 2.2f);
            break;
        }
        case Symbol::Rings:   // Smart master: τρεις ομόκεντροι δακτύλιοι
        {
            juce::Path p;
            const float r[3] { 10.0f, 6.5f, 3.2f }, sweep[3] { 250.0f, 200.0f, 150.0f };
            for (int i = 0; i < 3; ++i)
                p.addCentredArc (0.0f, 0.0f, r[i], r[i], 0.0f, juce::degreesToRadians (-135.0f),
                                 juce::degreesToRadians (-135.0f + sweep[i]), true);
            stroke (p, 1.8f);
            break;
        }
        case Symbol::Follow:   // Follow: τρεις νότες που ανεβαίνουν, ενωμένες
        {
            juce::Path p;
            p.startNewSubPath (-9.0f, 6.0f); p.lineTo (0.0f, 0.0f); p.lineTo (9.0f, -7.0f);
            stroke (p, 1.6f);
            juce::Path d1, d2, d3;
            d1.addEllipse (-12.0f, 3.0f, 6.0f, 6.0f); d2.addEllipse (-3.0f, -3.0f, 6.0f, 6.0f); d3.addEllipse (6.0f, -10.0f, 6.0f, 6.0f);
            fill (d1, col); fill (d2, col); fill (d3, col);
            break;
        }
        case Symbol::Sliders:   // ρυθμιστικά (ρυθμίσεις)
        {
            juce::Path p;
            const float ys[3] { -7.0f, 0.0f, 7.0f }, ks[3] { -3.0f, 4.0f, -1.0f };
            for (int i = 1; i < 2; ++i)   // μόνο η κεντρική γραμμή με τον κύκλο
            {
                p.startNewSubPath (-10.0f, ys[i]); p.lineTo (ks[i] - 3.4f, ys[i]);
                p.startNewSubPath (ks[i] + 3.4f, ys[i]); p.lineTo (10.0f, ys[i]);
                p.addEllipse (ks[i] - 3.0f, ys[i] - 3.0f, 6.0f, 6.0f);
            }
            stroke (p, 1.7f);
            break;
        }
        case Symbol::Speaker:   // ηχείο με κύματα
        {
            juce::Path p;
            p.addRectangle (-9.0f, -3.5f, 5.0f, 7.0f);
            p.startNewSubPath (-4.0f, -3.5f); p.lineTo (2.0f, -8.0f); p.lineTo (2.0f, 8.0f); p.lineTo (-4.0f, 3.5f); p.closeSubPath();
            fill (p, col);
            for (float r : { 5.0f, 9.0f })
            {
                juce::Path w;
                w.addCentredArc (3.0f, 0.0f, r, r, 0.0f, 0.75f, 2.4f, true);
                stroke (w, 1.8f);
            }
            break;
        }
        case Symbol::Fx:
        {
            juce::Path p;
            p.startNewSubPath (-10.0f, 0.0f);
            p.cubicTo (-6.0f, -11.0f, -2.0f, -11.0f, 0.0f, 0.0f);
            p.cubicTo (2.0f, 11.0f, 6.0f, 11.0f, 10.0f, 0.0f);
            stroke (p, 1.9f);
            break;
        }
    }
}

// ---------------------------------------------------------------- εμφάνιση
HobbyLookAndFeel::HobbyLookAndFeel()
{
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff38322e));
    setColour (juce::TooltipWindow::textColourId, hobby::kText);
    setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff50473f));
}

void HobbyLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                                              bool isHighlighted, bool isDown)
{
    if (button.getComponentID() != "footswitch")
    {
        LookAndFeel_V4::drawButtonBackground (g, button, colour, isHighlighted, isDown);
        return;
    }

    // επίπεδο πετάλι: φωτεινός δακτύλιος 92 px και λευκό πρόσωπο 80 px, χωρίς σκιές
    const auto centre = button.getLocalBounds().toFloat().getCentre();
    const auto ringArgb = (juce::uint32) (int) button.getProperties().getWithDefault ("ring", (int) hobby::kRingOff.getARGB());

    g.setColour (juce::Colour (ringArgb));
    g.fillEllipse (juce::Rectangle<float> (92.0f, 92.0f).withCentre (centre));
    g.setColour (juce::Colour (isDown ? 0xfff1ece5 : 0xfffbf9f5));
    g.fillEllipse (juce::Rectangle<float> (80.0f, 80.0f).withCentre (centre));
}

void HobbyLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool isHighlighted, bool isDown)
{
    if (button.getComponentID() != "footswitch")
    {
        LookAndFeel_V4::drawButtonText (g, button, isHighlighted, isDown);
        return;
    }

    const int sym = (int) button.getProperties().getWithDefault ("symbol", (int) symNone);
    if (sym == symNone) return;
    drawSymbol (g, (Symbol) sym, button.getLocalBounds().toFloat().getCentre(), 21.0f, hobby::kInk);
}

// ---------------------------------------------------------- κουμπί ORB + REC

// ---------------------------------------------------------- τετράγωνο κουμπί τιμής
void ValueTile::paintButton (juce::Graphics& g, bool, bool isDown)
{
    const float dy = isDown ? 1.0f : 0.0f;
    const auto r = getLocalBounds().toFloat().reduced (0.5f);

    g.setGradientFill (juce::ColourGradient (juce::Colour (hobby::dark ? (isDown ? 0xff2c2825 : 0xff35302c) : isDown ? 0xff3d3733 : 0xff46403b), 0.0f, r.getY(),
                                             juce::Colour (hobby::dark ? (isDown ? 0xff1c1917 : 0xff231f1d) : isDown ? 0xff24211f : 0xff2a2623), 0.0f, r.getBottom(), false));
    const float corner = round ? r.getWidth() * 0.5f : 9.0f;
    g.fillRoundedRectangle (r, corner);
    g.setColour (juce::Colours::white.withAlpha (isDown ? 0.08f : 0.18f));
    g.drawLine (r.getX() + (round ? 14.0f : 7.0f), r.getY() + 1.5f, r.getRight() - (round ? 14.0f : 7.0f), r.getY() + 1.5f, 1.0f);

    if (hobby::dark) { g.setColour (juce::Colours::white.withAlpha (0.12f)); g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f); }

    juce::Colour iconColour = hobby::kIconGrey;
    if (isOnOff) iconColour = index == 1 ? hobby::kOn : hobby::kOff;
    if (hasOverride) iconColour = iconOverride;
    const float cy = dots > 0 ? 19.0f : 25.5f;
    if (number > 0)
    {
        const juce::Point<float> ctr (r.getCentreX(), 25.5f + dy);
        const juce::Rectangle<float> disc (ctr.x - 13.0f, ctr.y - 13.0f, 26.0f, 26.0f);
        g.setColour (iconColour);
        if (numberFilled) g.fillEllipse (disc); else g.drawEllipse (disc.reduced (1.0f), 2.2f);
        g.setColour (numberFilled ? juce::Colour (0xff262220) : iconColour);
        g.setFont (hobby::makeFont (typeface, 17.0f));
        g.drawText (juce::String (number), disc, juce::Justification::centred, false);
    }
    else
        drawSymbol (g, symbol, { r.getCentreX(), cy + dy }, 22.0f, iconColour);

    if (dots > 0)
    {
        const float total = (float) dots * 5.0f + (float) (dots - 1) * 4.0f;
        float x = r.getCentreX() - total * 0.5f;
        g.setColour (juce::Colour (0xffeceef2));
        for (int i = 0; i < dots; ++i)
        {
            g.fillEllipse (x, 38.0f + dy, 5.0f, 5.0f);
            x += 9.0f;
        }
    }
}
