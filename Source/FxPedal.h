#pragma once
#include <JuceHeader.h>
#include "SoftLook.h"
#include "FastShadow.h"
#include "FxDsp.h"   // 1.1.70 : couleurs des nouvelles pedales

// 1.1.68 : habillage "pedale de guitare" du multi-effet (maquettes Design/apercus/pedales).
// Deux styles : A neopunk (motifs francs, vis, nom sur plaque noire) et B soft (formes rondes,
// motifs discrets, mode ecrit en grand). Type d'effet : 0 EQ, 1 Chorus, 2 Delay, 3 Reverb,
// 4 Distorsion, 5 Compresseur.
namespace Pedal
{
    struct Skin { juce::uint32 bright, top, bottom; const char* tag; };
    inline const Skin& skin (int type)
    {
        static const Skin s[] {
            { 0xffffd166, 0xffffae1f, 0xffb86200, "FX-03" },    // EQ
            { 0xff6cf5ae, 0xff22c97c, 0xff0c7448, "FX-04" },    // Chorus
            { 0xff5ee1ff, 0xff14bde0, 0xff0a6a92, "FX-05" },    // Delay
            { 0xffc4b0ff, 0xff8b5cf6, 0xff4a2aae, "FX-06" },    // Reverb
            { 0xffff7a5c, 0xffee2a37, 0xff8f1020, "FX-01" },    // Distorsion
            { 0xffff8fd0, 0xffec4899, 0xff8e1c58, "FX-02" } };  // Compresseur
        if (type < Fx::kFirstMore) return s[juce::jlimit (0, 5, type)];
        static const auto more = []
        {
            static const char* tags[] { "FX-07", "FX-08", "FX-09", "FX-10", "FX-11", "FX-12", "FX-13", "FX-14", "FX-15", "FX-16", "FX-17", "FX-18", "FX-19" };
            std::array<Skin, Fx::kCount - Fx::kFirstMore> a {};
            for (int t = Fx::kFirstMore; t < Fx::kCount; ++t)
            {
                const auto& d = Fx::moreDef (t);
                a[(size_t) (t - Fx::kFirstMore)] = { d.bright, d.top, d.bottom, tags[t - Fx::kFirstMore] };
            }
            return a;
        }();
        return more[(size_t) juce::jlimit (0, (int) more.size() - 1, type - Fx::kFirstMore)];
    }

    // 0 = A, 1 = B. choix (Options > Design > Pedales) : 0 = le choix par effet, 1 = tout A, 2 = tout B
    inline int style (int choice, int type)
    {
        if (choice == 1) return 0;
        if (choice == 2) return 1;
        return type == 0 || type == 4 ? 1 : 0;   // EQ et Distorsion en B, les autres en A
    }

    // motif peint sur le corps ; k = echelle (1 = grande pedale)
    inline void pattern (juce::Graphics& g, juce::Rectangle<float> a, int type, float alpha, float k)
    {
        const auto c = a.getCentre();
        const float w = a.getWidth(), D = a.getWidth() + a.getHeight();
        struct Band { float x, w; juce::uint32 col; };
        // bandes inclinees ; period = 0 : un seul jeu, centre
        auto stripes = [&] (float deg, float period, std::initializer_list<Band> bands)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.addTransform (juce::AffineTransform::rotation (juce::degreesToRadians (deg), c.x, c.y));
            for (float x = period > 0.0f ? c.x - D : c.x; x < c.x + D; x += period > 0.0f ? period : 3.0f * D)
                for (auto& b : bands)
                {
                    g.setColour (juce::Colour (b.col).withMultipliedAlpha (alpha));
                    g.fillRect (x + b.x, c.y - D, b.w, 2.0f * D);
                }
        };
        // les nouvelles pedales reprennent un des six motifs
        static const int shared[] { 4, 5, 2, 1, 2, 5, 3, 3, 0, 5, 4, 2, 5 };
        if (type >= Fx::kFirstMore) type = shared[juce::jlimit (0, 12, type - Fx::kFirstMore)];
        switch (type)
        {
            case 4: stripes (22.0f, 0.0f, { { -w * 0.20f, w * 0.045f, 0xfffdfdfd }, { -w * 0.125f, w * 0.13f, 0xff0b0b10 }, { w * 0.035f, w * 0.035f, 0xfffdfdfd } }); break;
            case 2: stripes (10.0f, 0.0f, { { -w * 0.34f, w * 0.045f, 0xfffdfdfd }, { -w * 0.23f, w * 0.03f, 0xb3ffffff }, { -w * 0.12f, w * 0.028f, 0x73ffffff }, { w * 0.13f, w * 0.085f, 0xff052a36 } }); break;
            case 1: stripes (-18.0f, 146.0f * k, { { 56.0f * k, 4.0f * k, 0xfffdfdfd }, { 68.0f * k, 4.0f * k, 0xff04261a }, { 80.0f * k, 4.0f * k, 0xfffdfdfd } }); break;
            case 5: stripes (0.0f, 150.0f * k, { { 70.0f * k, 4.0f * k, 0xfffdfdfd }, { 84.0f * k, 24.0f * k, 0xff3d0722 } }); break;
            case 0: stripes (45.0f, 140.0f * k, { { 60.0f * k, 5.0f * k, 0xfffdfdfd }, { 74.0f * k, 16.0f * k, 0xff4a2500 } }); break;
            default:   // reverb : anneaux
            {
                const juce::Point<float> o (a.getX() + w * 0.86f, a.getY() + a.getHeight() * 0.06f);
                for (float r = 22.0f * k; r < D; r += 88.0f * k)
                {
                    g.setColour (juce::Colours::white.withAlpha (alpha));
                    g.drawEllipse (o.x - r, o.y - r, 2.0f * r, 2.0f * r, 4.5f * k);
                    const float r2 = r + 34.0f * k;
                    g.setColour (juce::Colour (0xff1b0f4d).withAlpha (alpha));
                    g.drawEllipse (o.x - r2, o.y - r2, 2.0f * r2, 2.0f * r2, 12.0f * k);
                }
                break;
            }
        }
    }

    inline void body (juce::Graphics& g, juce::Rectangle<float> r, int type, int st, float radius, float k, bool off = false)
    {
        const auto& s = skin (type);
        auto top = juce::Colour (s.top), bot = juce::Colour (s.bottom);
        if (off) { top = juce::Colour (0xff8d919b); bot = juce::Colour (0xff565a63); }
        juce::Path p; p.addRoundedRectangle (r, radius);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (p);
            g.setGradientFill (juce::ColourGradient (top, r.getX() + r.getWidth() * 0.2f, r.getY(), bot, r.getRight() - r.getWidth() * 0.2f, r.getBottom(), false));
            g.fillRect (r);
            pattern (g, r, type, (st == 0 ? 0.92f : 0.5f) * (off ? 0.35f : 1.0f), k);
        }
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawRoundedRectangle (r.reduced (1.0f), radius - 1.0f, 1.4f);
    }

    inline void screw (juce::Graphics& g, juce::Point<float> c, float d)
    {
        const juce::Rectangle<float> e (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (e.translated (1.0f, 1.8f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe9ecf2), e.getX(), e.getY(), juce::Colour (0xff8a909c), e.getRight(), e.getBottom(), false));
        g.fillEllipse (e);
        g.setColour (juce::Colour (0xff4a4f59));
        g.drawLine (c.x - d * 0.3f, c.y - d * 0.2f, c.x + d * 0.3f, c.y + d * 0.2f, 2.0f);
    }

    // creux pose sur le corps : couleur du theme (les knobs et leurs textes y restent lisibles)
    inline void well (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        Soft::inset (g, r, radius, 5, Soft::bg);
    }

    inline void plate (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, int type, int st, float fontH)
    {
        g.setColour (st == 0 ? juce::Colour (0xff12141a) : Soft::bg);
        g.fillRoundedRectangle (r, st == 0 ? 14.0f : 22.0f);
        g.setColour (st == 0 ? juce::Colour (skin (type).bright) : Soft::ink);
        g.setFont (Soft::font (fontH, true).withExtraKerningFactor (st == 0 ? 0.14f : 0.07f));
        g.drawFittedText (text.toUpperCase(), r.reduced (12.0f, 2.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
    }

    inline void tag (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text)
    {
        g.setColour (juce::Colour (0xff12141a));
        g.fillRoundedRectangle (r, r.getHeight() * 0.42f);
        g.setColour (juce::Colours::white);
        g.setFont (Soft::font (12.5f, true).italicised().withExtraKerningFactor (0.14f));
        g.drawFittedText (text, r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

    inline void led (juce::Graphics& g, juce::Point<float> c, float d, juce::Colour col, bool on)
    {
        if (on)
        {
            g.setColour (col.withAlpha (0.35f));
            g.fillEllipse (c.x - d, c.y - d, 2.0f * d, 2.0f * d);
        }
        g.setColour (juce::Colour (0xff12141a));
        g.fillEllipse (c.x - d * 0.65f, c.y - d * 0.65f, d * 1.3f, d * 1.3f);
        g.setColour (on ? col : juce::Colour (0xff555b66));
        g.fillEllipse (c.x - d * 0.42f, c.y - d * 0.42f, d * 0.84f, d * 0.84f);
    }

    inline void foot (juce::Graphics& g, juce::Rectangle<float> r, bool over, bool down)
    {
        const float d = juce::jmin (r.getWidth(), r.getHeight()) - 6.0f;
        auto e = juce::Rectangle<float> (d, d).withCentre (r.getCentre());
        if (down) e = e.translated (0.0f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (down ? 0.25f : 0.40f));
        g.fillEllipse (e.translated (2.0f, down ? 2.0f : 5.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xffeef1f6 : 0xffdde1e9), e.getX(), e.getY(), juce::Colour (0xff737a88), e.getRight(), e.getBottom(), false));
        g.fillEllipse (e);
        const auto in = e.reduced (d * 0.16f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff878d9a), in.getX(), in.getY(), juce::Colour (0xffe4e8ee), in.getRight(), in.getBottom(), false));
        g.fillEllipse (in);
    }
}
