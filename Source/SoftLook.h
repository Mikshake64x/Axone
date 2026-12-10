#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "Params.h"

// Style "Soft Lab" : neumorphisme clair ou sombre (bouton en haut).
// Les couleurs sont des variables : setDark() les change pour tout le monde.
namespace Soft
{
    inline juce::Colour bg       { 0xffe3e7ec };
    inline juce::Colour insetBg  { 0xffdde2e8 };
    inline juce::Colour shadow   { 0xffbec4cd };
    inline juce::Colour light    { 0xffffffff };
    inline juce::Colour ink      { 0xff2d3340 };
    inline juce::Colour muted    { 0xff5e6573 };
    inline juce::Colour track    { 0xffc7cdd6 };
    inline juce::Colour accent   { 0xff4f46e5 };
    inline juce::Colour accentDk { 0xff4338ca };
    inline juce::Colour coral    { 0xffd6456a };
    inline bool dark = false;

    inline void setDark (bool d)
    {
        dark = d;
        bg       = juce::Colour (d ? 0xff1f232b : 0xffe3e7ec);
        insetBg  = juce::Colour (d ? 0xff181b21 : 0xffdde2e8);
        shadow   = juce::Colour (d ? 0xff121418 : 0xffbec4cd);
        light    = juce::Colour (d ? 0xff2b313b : 0xffffffff);
        ink      = juce::Colour (d ? 0xffe6e9ef : 0xff2d3340);
        muted    = juce::Colour (d ? 0xffaeb6c4 : 0xff4b5260);   // lisibilite : contraste > 6:1 sur le fond
        track    = juce::Colour (d ? 0xff3a414e : 0xffc7cdd6);
        accent   = juce::Colour (d ? 0xff8b8fff : 0xff4f46e5);
        accentDk = juce::Colour (d ? 0xffb4b8ff : 0xff4338ca);
        coral    = juce::Colour (d ? 0xffff6f96 : 0xffd6456a);
    }

    // sources de modulation : 0..2 ENV, 3..5 LFO, 6..13 macros
    // 1.1.46 : code couleur par famille (choix C) : ENV orange, LFO bleu, macros violet ;
    // le numero (E2, L3, M1) distingue les sources d'une meme famille
    inline juce::Colour source (int s)
    {
        const auto col = s < Params::kNumEnvs ? juce::Colour (0xffe8590c)
                       : s < Params::kNumEnvs + Params::kNumLfos ? juce::Colour (0xff1c7ed6)
                       : juce::Colour (0xff7048e8);
        return dark ? col.interpolatedWith (juce::Colours::white, 0.35f) : col;   // lisibilite sur fond sombre
    }
    inline juce::String sourceName (int s)
    {
        if (s < Params::kNumEnvs) return "ENV " + juce::String (s + 1);
        if (s < Params::kNumEnvs + Params::kNumLfos) return "LFO " + juce::String (s - Params::kNumEnvs + 1);
        return "MACRO " + juce::String (s - Params::kNumEnvs - Params::kNumLfos + 1);
    }
    inline juce::String sourceCode (int s)
    {
        if (s < Params::kNumEnvs) return "E" + juce::String (s + 1);
        if (s < Params::kNumEnvs + Params::kNumLfos) return "L" + juce::String (s - Params::kNumEnvs + 1);
        return "M" + juce::String (s - Params::kNumEnvs - Params::kNumLfos + 1);
    }

    // Lisibilite (1.1.19) : polices d'ecran de Windows (Segoe UI, Consolas : nettes en ClearType
    // meme quand la fenetre est reduite en taille Auto) et jamais en dessous de 15 px (fenetre a ~85 % sur un ecran 1080p a 125 %).
    inline float legible (float h) { return h < 11.5f ? h * 1.2f : juce::jmax (15.0f, h * 1.12f); }   // pastilles minuscules : +20 %
    inline juce::Font font (float h, bool bold = false)
    {
       #if JUCE_WINDOWS
        return juce::Font (juce::FontOptions ("Segoe UI", legible (h), bold ? juce::Font::bold : juce::Font::plain));
       #else
        return juce::Font (juce::FontOptions (legible (h), bold ? juce::Font::bold : juce::Font::plain));
       #endif
    }
    inline juce::Font mono (float h)
    {
       #if JUCE_WINDOWS
        return juce::Font (juce::FontOptions ("Consolas", legible (h), juce::Font::plain));
       #else
        return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), legible (h), juce::Font::plain));
       #endif
    }

    inline void raised (juce::Graphics& g, juce::Rectangle<float> r, float rad, int d = 8)
    {
        juce::Path p;
        p.addRoundedRectangle (r, rad);
        FastShadow::draw (g, juce::DropShadow (shadow, d * 2, { d, d }), p);
        FastShadow::draw (g, juce::DropShadow (light, d * 2, { -d, -d }), p);
        g.setColour (bg);
        g.fillPath (p);
    }

    inline void inset (juce::Graphics& g, juce::Rectangle<float> r, float rad, int d = 5, juce::Colour fill = juce::Colours::transparentBlack)
    {
        juce::Path p;
        p.addRoundedRectangle (r, rad);
        g.setColour (fill.isTransparent() ? insetBg : fill);
        g.fillPath (p);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (p);
        juce::Path ring;
        ring.addRectangle (r.expanded (40.0f));
        ring.addRoundedRectangle (r, rad);
        ring.setUsingNonZeroWinding (false);
        FastShadow::draw (g, juce::DropShadow (shadow, d * 2, { d, d }), ring);
        FastShadow::draw (g, juce::DropShadow (light, d * 2, { -d, -d }), ring);
    }

    // case de choix (Unipolaire / Bipolaire, Liees, themes...) : la choisie est ENFONCEE
    // comme les boutons allumes d'Axone, les autres en relief (1.1.36)
    inline void choiceFace (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool over)
    {
        if (on) { inset (g, r, 11.0f, 3); return; }
        juce::Path p; p.addRoundedRectangle (r, 11.0f);
        FastShadow::draw (g, juce::DropShadow (shadow, 6, { 2, 2 }), p);
        FastShadow::draw (g, juce::DropShadow (light, 6, { -2, -2 }), p);
        g.setColour (over ? bg.brighter (0.03f) : bg);
        g.fillPath (p);
    }

    inline juce::Path arcPath (juce::Point<float> c, float r, float a0, float a1)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (a0, a1), juce::jmax (a0, a1), true);
        return p;
    }

    // Texte pose sur un graphe : petite plaque derriere pour ne pas toucher les traits
    inline void plateText (juce::Graphics& g, const juce::String& t, juce::Rectangle<int> area, juce::Justification j, juce::Colour col)
    {
        const auto f = g.getCurrentFont();
        const int w = juce::jmin (area.getWidth(), juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, t)) + 12);
        const int h = juce::roundToInt (f.getHeight()) + 6;
        auto r = juce::Rectangle<int> (w, h);
        r.setX (j.testFlags (juce::Justification::right) ? area.getRight() - w : area.getX());
        r.setY (j.testFlags (juce::Justification::bottom) ? area.getBottom() - h : area.getY());
        g.setColour (insetBg.withAlpha (0.88f));
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (col);
        g.drawText (t, r, juce::Justification::centred, true);
    }

    constexpr float kStart = juce::MathConstants<float>::pi * 1.25f;
    constexpr float kEnd   = juce::MathConstants<float>::pi * 2.75f;

    // Knob "Alpha" (facon Sevenpack) : disque neumorphique en relief, couronne
    // de traits qui s'allument jusqu'a la valeur, point lumineux.
    inline void alphaKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, bool bipolar, bool enabled, juce::Colour lit)
    {
        const float size = juce::jmin (area.getWidth(), area.getHeight());
        const auto c = area.getCentre();
        const float R = size * 0.5f / 1.28f;              // disque
        const float r0 = R * 1.09f, r1 = R * 1.24f;      // couronne
        const float from = bipolar ? 0.5f : 0.0f;
        const float lo = juce::jmin (from, pos), hi = juce::jmax (from, pos);
        const int n = 48;
        juce::Path on, off;
        const int nearest = juce::roundToInt (pos * (float) n);
        for (int i = 0; i <= n; ++i)
        {
            const float u = (float) i / (float) n;
            const float a = kStart + u * (kEnd - kStart);
            const bool isOn = (u >= lo - 0.0001f && u <= hi + 0.0001f) || i == nearest;
            auto& p = isOn ? on : off;
            p.startNewSubPath (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0);
            p.lineTo (c.x + std::sin (a) * r1, c.y - std::cos (a) * r1);
        }
        const float tw = juce::jmax (1.2f, R * 0.055f);
        g.setColour (track);
        g.strokePath (off, juce::PathStrokeType (tw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto lc = enabled ? lit : muted;
        g.setColour (lc.withAlpha (0.28f));
        g.strokePath (on, juce::PathStrokeType (tw * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (lc);
        g.strokePath (on, juce::PathStrokeType (tw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // ombres du disque (relief) : sombre en bas a droite, claire en haut a gauche
        for (int i = 4; i >= 1; --i)
        {
            const float e = (float) i * R * 0.045f;
            g.setColour (shadow.withAlpha (dark ? 0.32f : 0.20f));
            g.fillEllipse (c.x - R + e, c.y - R + e, R * 2.0f, R * 2.0f);
            g.setColour (light.withAlpha (dark ? 0.16f : 0.30f));
            g.fillEllipse (c.x - R - e * 0.8f, c.y - R - e * 0.8f, R * 2.0f, R * 2.0f);
        }
        juce::ColourGradient body (bg.brighter (dark ? 0.10f : 0.06f), c.x - R, c.y - R, bg.darker (dark ? 0.25f : 0.07f), c.x + R, c.y + R, false);
        g.setGradientFill (body);
        g.fillEllipse (c.x - R, c.y - R, R * 2.0f, R * 2.0f);
        g.setColour (light.withAlpha (dark ? 0.25f : 0.8f));
        g.drawEllipse (c.x - R + 0.5f, c.y - R + 0.5f, R * 2.0f - 1.0f, R * 2.0f - 1.0f, 1.0f);

        // point lumineux
        const float ang = kStart + pos * (kEnd - kStart);
        const float dr = R * 0.66f, ds = juce::jmax (3.0f, R * 0.17f);
        const float px = c.x + std::sin (ang) * dr, py = c.y - std::cos (ang) * dr;
        g.setColour (lc.withAlpha (0.25f));
        g.fillEllipse (px - ds, py - ds, ds * 2.0f, ds * 2.0f);
        g.setColour (lc);
        g.fillEllipse (px - ds * 0.5f, py - ds * 0.5f, ds, ds);
    }


    //==========================================================================
    // Knobs realistes (1.1.38, Options > Design > Knobs) : 0 Soft (alphaKnob), 1 Aluminium
    // brosse (A du canevas), 2 caoutchouc soft-touch (D), 3 chrome poli (C, 1.1.39). Le corps (ombre, matiere, reflets)
    // ne tourne pas, comme un vrai bouton sous une lampe : il est mis en image une fois par
    // taille ; seul le repere est dessine a chaque fois.
    inline int knobStyle = 0;

    // degrade "conique" (reflets en eventail de l'aluminium) : parts de camembert
    inline void conicFill (juce::Graphics& g, juce::Rectangle<float> r, std::initializer_list<juce::uint32> stops, float rot)
    {
        std::vector<juce::Colour> cs;
        for (auto c : stops) cs.push_back (juce::Colour (c));
        const int n = 120, k = (int) cs.size();
        for (int i = 0; i < n; ++i)
        {
            const float u = (float) i / (float) n;
            const float f = u * (float) k;
            const int i0 = (int) f % k, i1 = (i0 + 1) % k;
            g.setColour (cs[(size_t) i0].interpolatedWith (cs[(size_t) i1], f - std::floor (f)));
            juce::Path p;
            const float a0 = rot + u * juce::MathConstants<float>::twoPi, a1 = a0 + juce::MathConstants<float>::twoPi / (float) n + 0.004f;
            p.addPieSegment (r, a0, a1, 0.0f);
            g.fillPath (p);
        }
    }

    inline juce::Image knobBody (int style, float diam, float ps)
    {
        const int px = juce::jmax (8, juce::roundToInt (diam * 1.6f * ps));   // marge pour l'ombre portee
        const juce::int64 key = ((juce::int64) style << 40) ^ ((juce::int64) px << 8) ^ (dark ? 1 : 0);
        static std::map<juce::int64, juce::Image> cache;
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale ((float) px / (diam * 1.6f)));
        const float R = diam * 0.5f;
        const juce::Point<float> c (diam * 0.8f, diam * 0.8f);
        auto circle = [&] (float r) { return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c); };
        juce::Path disc; disc.addEllipse (circle (R));
        // ombre portee : large et douce, plus une ombre de contact
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (dark ? 0.55f : 0.40f), juce::jmax (2, juce::roundToInt (R * 0.45f)), { 0, juce::roundToInt (R * 0.24f) }), disc);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (0.35f), juce::jmax (1, juce::roundToInt (R * 0.10f)), { 0, juce::roundToInt (R * 0.07f) }), disc);
        if (style == 1)
        {
            // jupe noire moletee
            juce::ColourGradient sk (juce::Colour (0xff43474e), c.x, c.y - R * 0.15f, juce::Colour (0xff121316), c.x, c.y + R, true);
            sk.addColour (0.62, juce::Colour (0xff2a2d33));
            g.setGradientFill (sk);
            g.fillPath (disc);
            const int ribs = 96;
            for (int i = 0; i < ribs; ++i)
            {
                const float a = (float) i / (float) ribs * juce::MathConstants<float>::twoPi;
                g.setColour (i % 2 == 0 ? juce::Colours::white.withAlpha (0.13f) : juce::Colours::black.withAlpha (0.35f));
                g.drawLine (c.x + std::sin (a) * R * 0.72f, c.y - std::cos (a) * R * 0.72f, c.x + std::sin (a) * R * 0.985f, c.y - std::cos (a) * R * 0.985f, juce::jmax (0.6f, R * 0.025f));
            }
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.drawEllipse (circle (R - 0.5f), 1.0f);
            // capuchon alu : ombre sur la jupe, reflets en eventail, stries circulaires, biseau
            juce::Path cap; cap.addEllipse (circle (R * 0.70f));
            FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (0.55f), juce::jmax (1, juce::roundToInt (R * 0.10f)), { 0, juce::roundToInt (R * 0.06f) }), cap);
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (cap);
                conicFill (g, circle (R * 0.70f), { 0xffdfe2e6, 0xff8b9199, 0xfff6f7f8, 0xff979ea6, 0xffe6e8eb, 0xff848a92, 0xfff3f4f6, 0xff9ea4ac }, 0.26f);
                for (float rr = R * 0.70f; rr > 1.0f; rr -= juce::jmax (0.6f, R * 0.022f))
                {
                    g.setColour (((int) (rr * 7.0f) % 2) == 0 ? juce::Colours::white.withAlpha (0.07f) : juce::Colours::black.withAlpha (0.05f));
                    g.drawEllipse (circle (rr), juce::jmax (0.5f, R * 0.012f));
                }
                juce::ColourGradient sh (juce::Colours::transparentBlack, c.x, c.y - R * 0.2f, juce::Colours::black.withAlpha (0.28f), c.x, c.y + R * 0.7f, false);
                g.setGradientFill (sh);
                g.fillPath (cap);
            }
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawEllipse (circle (R * 0.70f - 0.6f).translated (0.0f, -0.4f), 1.1f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.drawEllipse (circle (R * 0.70f).translated (0.0f, 0.6f), 0.9f);
        }
        else if (style == 3)
        {
            // chrome poli : reflets francs en eventail, biseau lumineux, eclat
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (disc);
                conicFill (g, circle (R), { 0xffffffff, 0xff5b6068, 0xffe9ecef, 0xff2f3237, 0xfff7f8fa, 0xff6b7179, 0xffdfe2e6, 0xff3a3e44 }, 3.49f);
            }
            g.setColour (juce::Colours::black.withAlpha (0.30f));
            g.drawEllipse (circle (R - 0.4f), 0.9f);
            juce::Path bev; bev.addEllipse (circle (R * 0.82f));
            FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (0.35f), juce::jmax (1, juce::roundToInt (R * 0.08f)), { 0, juce::roundToInt (R * 0.05f) }), bev);
            juce::ColourGradient bg2 (juce::Colour (0xfffbfcfd), c.x, c.y - R * 0.55f, juce::Colour (0xff8d939b), c.x, c.y + R * 0.82f, false);
            bg2.addColour (0.45, juce::Colour (0xffc9cdd3));
            g.setGradientFill (bg2);
            g.fillPath (bev);
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (bev);
                juce::ColourGradient lo (juce::Colours::transparentBlack, c.x, c.y, juce::Colours::black.withAlpha (0.30f), c.x, c.y + R * 0.82f, false);
                g.setGradientFill (lo);
                g.fillPath (bev);
                // eclat en haut a gauche
                juce::ColourGradient sh (juce::Colours::white.withAlpha (0.95f), c.x - R * 0.12f, c.y - R * 0.40f, juce::Colours::white.withAlpha (0.0f), c.x - R * 0.12f + R * 0.42f, c.y - R * 0.40f, true);
                g.setGradientFill (sh);
                g.fillEllipse (juce::Rectangle<float> (R * 0.9f, R * 0.62f).withCentre ({ c.x - R * 0.10f, c.y - R * 0.38f }));
            }
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawEllipse (circle (R * 0.82f - 0.6f).translated (0.0f, -0.5f), 1.1f);
        }
        else
        {
            // caoutchouc mat
            juce::ColourGradient body (juce::Colour (0xff4d515a), c.x - R * 0.2f, c.y - R * 0.4f, juce::Colour (0xff1c1e22), c.x + R * 0.4f, c.y + R, true);
            body.addColour (0.55, juce::Colour (0xff2b2e34));
            g.setGradientFill (body);
            g.fillPath (disc);
            const int notches = 36;
            for (int i = 0; i < notches; ++i)
            {
                const float a = (float) i / (float) notches * juce::MathConstants<float>::twoPi;
                g.setColour (juce::Colours::black.withAlpha (0.30f));
                g.drawLine (c.x + std::sin (a) * R * 0.82f, c.y - std::cos (a) * R * 0.82f, c.x + std::sin (a) * R * 0.99f, c.y - std::cos (a) * R * 0.99f, juce::jmax (0.8f, R * 0.06f));
            }
            g.setColour (juce::Colours::white.withAlpha (0.16f));
            g.drawEllipse (circle (R - 0.6f).translated (0.0f, -0.4f), 1.0f);
            // centre creuse
            juce::Path dish; dish.addEllipse (circle (R * 0.64f));
            juce::ColourGradient dg (juce::Colour (0xff22252a), c.x, c.y + R * 0.1f, juce::Colour (0xff3d414a), c.x, c.y + R * 0.64f, true);
            g.setGradientFill (dg);
            g.fillPath (dish);
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (dish);
                juce::Path ring; ring.addEllipse (circle (R * 1.2f)); ring.addEllipse (circle (R * 0.64f)); ring.setUsingNonZeroWinding (false);
                FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (0.6f), juce::jmax (1, juce::roundToInt (R * 0.12f)), { 0, juce::roundToInt (R * 0.06f) }), ring);
            }
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawEllipse (circle (R * 0.64f).translated (0.0f, 0.6f), 0.9f);
        }
        cache[key] = img;
        return img;
    }

    inline void realKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, bool bipolar, bool enabled, juce::Colour lit, int style)
    {
        const float size = juce::jmin (area.getWidth(), area.getHeight());
        const auto c = area.getCentre();
        const float R = size * 0.5f / 1.28f;   // meme encombrement que les knobs Soft (couronne autour)
        const float r0 = R * 1.09f, r1 = R * 1.24f;
        const auto lc = enabled ? lit : muted;
        if (style == 1 || style == 3)
        {
            // graduations imprimees sur le panneau
            g.setColour (muted.withAlpha (0.75f));
            for (int i = 0; i <= 10; ++i)
            {
                const float a = kStart + (float) i / 10.0f * (kEnd - kStart);
                const float rr = i % 5 == 0 ? r1 : r0 + (r1 - r0) * 0.6f;
                g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * rr, c.y - std::cos (a) * rr, juce::jmax (1.0f, R * 0.045f));
            }
        }
        else
        {
            // anneau de valeur (couleur du reglage)
            const float rm = (r0 + r1) * 0.5f, tw = juce::jmax (1.6f, R * 0.075f);
            g.setColour (track);
            g.strokePath (arcPath (c, rm, kStart, kEnd), juce::PathStrokeType (tw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const float from = bipolar ? 0.5f : 0.0f;
            const float a0 = kStart + juce::jmin (from, pos) * (kEnd - kStart), a1 = kStart + juce::jmax (from, pos) * (kEnd - kStart);
            if (a1 - a0 > 0.01f)
            {
                g.setColour (lc.withAlpha (0.25f));
                g.strokePath (arcPath (c, rm, a0, a1), juce::PathStrokeType (tw * 2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (lc);
                g.strokePath (arcPath (c, rm, a0, a1), juce::PathStrokeType (tw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        // corps (en cache), a la resolution reelle de l'ecran
        const float ps = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto body = knobBody (style, R * 2.0f, ps);
        g.drawImage (body, juce::Rectangle<float> (R * 3.2f, R * 3.2f).withCentre (c));
        // repere (seul il tourne)
        const float ang = kStart + pos * (kEnd - kStart);
        auto pt = [&] (float rr) { return juce::Point<float> (c.x + std::sin (ang) * rr, c.y - std::cos (ang) * rr); };
        if (style == 1)
        {
            // rainure dans le capuchon + trait blanc sur la jupe
            const float w = juce::jmax (1.4f, R * 0.07f);
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.drawLine (juce::Line<float> (pt (R * 0.64f), pt (R * 0.20f)).withShortenedStart (0.0f), w);
            g.setColour (juce::Colour (0xff30343a));
            const auto off = juce::Point<float> (0.0f, -0.6f);
            g.drawLine (juce::Line<float> (pt (R * 0.64f) + off, pt (R * 0.20f) + off), w);
            g.setColour (enabled ? juce::Colour (0xfff4f4f4) : juce::Colour (0xffa0a4aa));
            g.drawLine (juce::Line<float> (pt (R * 0.96f), pt (R * 0.74f)), w);
        }
        else if (style == 3)
        {
            // point colore qui brille comme une petite LED (couleur du reglage)
            const auto p = pt (R * 0.60f);
            const float d = juce::jmax (3.0f, R * 0.20f);
            g.setColour (lc.withAlpha (0.35f));
            g.fillEllipse (juce::Rectangle<float> (d * 2.0f, d * 2.0f).withCentre (p));
            juce::ColourGradient led (lc.brighter (0.6f), p.x - d * 0.2f, p.y - d * 0.25f, lc.darker (0.35f), p.x + d * 0.5f, p.y + d * 0.5f, true);
            g.setGradientFill (led);
            g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (p));
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.fillEllipse (juce::Rectangle<float> (d * 0.3f, d * 0.3f).withCentre (p.translated (-d * 0.15f, -d * 0.18f)));
        }
        else
        {
            const float w = juce::jmax (1.6f, R * 0.08f);
            const auto lineCol = lc.brighter (0.35f);
            g.setColour (lineCol.withAlpha (0.30f));
            g.drawLine (juce::Line<float> (pt (R * 0.90f), pt (R * 0.34f)), w * 2.6f);
            g.setColour (lineCol);
            g.drawLine (juce::Line<float> (pt (R * 0.90f), pt (R * 0.34f)), w);
        }
    }

    //==========================================================================
    // Cadre incruste commun a tous les ecrans (tables, oscilloscope, modules de
    // Merlin, unisson) : exactement le creux du graphe du LFO (Soft::inset sur
    // le cadre reduit d'1 px, rayon 16, profondeur 5). Pose PAR-DESSUS l'ecran
    // (dernier enfant), il ne prend pas la souris. Pour les ecrans OpenGL il est
    // dessine dans leur calque 2D. fadeTo + setMix : fondu clair <-> sombre.
    class InsetFrame : public juce::Component
    {
    public:
        InsetFrame() { setInterceptsMouseClicks (false, false); }

        void setColours (juce::Colour p, juce::Colour s, juce::Colour l)
        {
            oldCache = {}; mix = 1.0f;
            if (p == panel && s == shadow && l == light) { repaint(); return; }
            panel = p; shadow = s; light = l; cache = {};
            repaint();
        }
        void useTheme() { setColours (bg, Soft::shadow, Soft::light); }
        // fondu : l'ancien cadre reste en image et s'efface de 1 a 0 (setMix)
        void fadeTo (juce::Colour p, juce::Colour s, juce::Colour l)
        {
            oldCache = cache; oldPanel = panel;
            panel = p; shadow = s; light = l; cache = {};
            mix = 0.0f;
            repaint();
        }
        void setMix (float m)
        {
            mix = juce::jlimit (0.0f, 1.0f, m);
            if (mix >= 1.0f) oldCache = {};
            repaint();
        }
        void resized() override { cache = {}; oldCache = {}; }

        void paint (juce::Graphics& g) override
        {
            const auto b = getLocalBounds().toFloat();
            const float sc = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
            const int w = juce::jmax (1, juce::roundToInt (b.getWidth() * sc)), h = juce::jmax (1, juce::roundToInt (b.getHeight() * sc));
            if (! cache.isValid() || cache.getWidth() != w || cache.getHeight() != h)
                cache = render (w, h, sc, panel, shadow, light);
            // bord exterieur toujours plein (pas de pixel a moitie transparent au bord de l'ecran)
            juce::Path edge; edge.addRectangle (b.expanded (2.0f)); edge.addRectangle (b.reduced (1.5f));
            edge.setUsingNonZeroWinding (false);
            g.setColour (oldCache.isValid() ? oldPanel.interpolatedWith (panel, mix) : panel);
            g.fillPath (edge);
            g.drawImage (cache, b);
            if (oldCache.isValid() && mix < 1.0f)
            {
                g.setOpacity (1.0f - mix);
                g.drawImage (oldCache, b);
            }
        }

    private:
        juce::Image render (int w, int h, float sc, juce::Colour p, juce::Colour s, juce::Colour l) const
        {
            juce::Image im (juce::Image::ARGB, w, h, true);
            juce::Graphics ig (im);
            ig.addTransform (juce::AffineTransform::scale (sc));
            const auto b = getLocalBounds().toFloat();
            const auto r = b.reduced (1.0f);
            const float rad = 16.0f; const int d = 5;
            juce::Path outside; outside.addRectangle (b.expanded (2.0f)); outside.addRoundedRectangle (r, rad);
            outside.setUsingNonZeroWinding (false);
            ig.setColour (p);
            ig.fillPath (outside);
            juce::Path inner; inner.addRoundedRectangle (r, rad);
            juce::Path ring; ring.addRectangle (r.expanded (40.0f)); ring.addRoundedRectangle (r, rad);
            ring.setUsingNonZeroWinding (false);
            ig.reduceClipRegion (inner);
            FastShadow::draw (ig, juce::DropShadow (s, d * 2, { d, d }), ring);
            FastShadow::draw (ig, juce::DropShadow (l, d * 2, { -d, -d }), ring);
            return im;
        }
        juce::Colour panel { bg }, shadow { Soft::shadow }, light { Soft::light }, oldPanel { bg };
        juce::Image cache, oldCache;
        float mix = 1.0f;
    };

    // 1.1.75 : boutons de l'en-tete. role 1 : bouton (texte et contour violets), 2 : Enregistrer (rouge plein)
    inline juce::Colour saveRed() { return juce::Colour (dark ? 0xffe5484d : 0xffd93a40); }
    inline juce::Colour hdrInk (const juce::Component& b, int role)
    {
        if (! b.isEnabled()) return muted.withAlpha (0.45f);
        if (role == 2) return juce::Colours::white;
        const juce::var keep = b.getProperties()["hdrInk"];   // couleur imposee (theme filtre, Supprimer)
        if (! keep.isVoid()) return juce::Colour ((juce::uint32) (juce::int64) keep);
        return dark ? accentDk : accent;
    }
    inline void hdrBackground (juce::Graphics& g, const juce::Button& b, juce::Rectangle<float> r, float rad, int role, bool over, bool down)
    {
        juce::Path p; p.addRoundedRectangle (r, rad);
        if (role == 2)
        {
            const auto c = saveRed(), top = c.brighter (0.12f), bot = c.darker (0.18f);
            FastShadow::draw (g, juce::DropShadow (top.withAlpha (dark ? 0.45f : 0.35f), 8, { 0, 2 }), p);
            const auto rr = down ? r.translated (0.0f, 1.0f) : r;
            g.setGradientFill (juce::ColourGradient (over ? top.brighter (0.10f) : top, rr.getX(), rr.getY(), over ? bot.brighter (0.10f) : bot, rr.getX(), rr.getBottom(), false));
            g.fillRoundedRectangle (rr, rad);
            g.setColour (juce::Colours::white.withAlpha (0.16f));
            g.drawRoundedRectangle (rr.reduced (0.75f), rad - 0.75f, 1.0f);
            return;
        }
        if (b.getToggleState() || down) inset (g, r, rad, 3);
        else
        {
            FastShadow::draw (g, juce::DropShadow (shadow, 7, { 3, 3 }), p);
            FastShadow::draw (g, juce::DropShadow (light, 7, { -3, -3 }), p);
            g.setColour (over ? bg.brighter (0.03f) : bg);
            g.fillPath (p);
        }
        g.setColour (accent.withAlpha (dark ? 0.40f : 0.30f));
        g.drawRoundedRectangle (r.reduced (0.75f), rad - 0.75f, 1.0f);
    }
    // majuscules avec accents (toUpperCase laisse les lettres accentuees en minuscule)
    inline juce::String upper (const juce::String& s)
    {
        return s.toUpperCase().replace (juce::CharPointer_UTF8 ("\xc3\xa9"), juce::CharPointer_UTF8 ("\xc3\x89"))
                              .replace (juce::CharPointer_UTF8 ("\xc3\xa8"), juce::CharPointer_UTF8 ("\xc3\x88"))
                              .replace (juce::CharPointer_UTF8 ("\xc3\xaa"), juce::CharPointer_UTF8 ("\xc3\x8a"))
                              .replace (juce::CharPointer_UTF8 ("\xc3\xa0"), juce::CharPointer_UTF8 ("\xc3\x80"))
                              .replace (juce::CharPointer_UTF8 ("\xc3\xa7"), juce::CharPointer_UTF8 ("\xc3\x87"));
    }
}

class SoftLook : public juce::LookAndFeel_V4
{
public:
    SoftLook() { refresh(); }

    void refresh()
    {
        setColour (juce::PopupMenu::backgroundColourId, Soft::bg.withAlpha (0.0f));   // fenetre transparente : coins arrondis + ombre
        setColour (juce::PopupMenu::textColourId, Soft::ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Soft::accent);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::PopupMenu::headerTextColourId, Soft::muted);
        setColour (juce::ComboBox::textColourId, Soft::ink);
        setColour (juce::ComboBox::arrowColourId, Soft::muted);
        setColour (juce::TooltipWindow::backgroundColourId, Soft::ink);
        setColour (juce::TooltipWindow::textColourId, Soft::bg);
        setColour (juce::TooltipWindow::outlineColourId, Soft::ink);
        setColour (juce::TextButton::textColourOffId, Soft::ink);
        setColour (juce::TextButton::textColourOnId, Soft::accentDk);
        setColour (juce::Label::textColourId, Soft::muted);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s) override
    {
        const bool bip = (bool) s.getProperties().getWithDefault ("bipolar", false);
        const juce::var c = s.getProperties().getWithDefault ("litColour", juce::var());
        const auto lit = c.isVoid() ? Soft::accent : juce::Colour ((juce::uint32) (juce::int64) c);
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        if (Soft::knobStyle >= 1 && Soft::knobStyle <= 3) Soft::realKnob (g, r, pos, bip, s.isEnabled(), lit, Soft::knobStyle);
        else Soft::alphaKnob (g, r, pos, bip, s.isEnabled(), lit);
    }

    // curseurs d'envoi (-> F1 / -> F2) : creux + barre de couleur
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& s) override
    {
        if ((bool) s.getProperties().getWithDefault ("fader", false))
        {
            // fader MORPH : rail creuse, remplissage degrade table 1 -> table 2, bouton rond en relief
            auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).withSizeKeepingCentre ((float) w, 12.0f);
            Soft::inset (g, r, 6.0f, 3);
            const juce::var c1 = s.getProperties().getWithDefault ("fromColour", juce::var()), c2 = s.getProperties().getWithDefault ("toColour", juce::var());
            const auto a = c1.isVoid() ? Soft::accent : juce::Colour ((juce::uint32) (juce::int64) c1);
            const auto b = c2.isVoid() ? Soft::coral : juce::Colour ((juce::uint32) (juce::int64) c2);
            if (sliderPos > r.getX() + 1.0f)
            {
                g.setGradientFill (juce::ColourGradient (a, r.getX(), 0.0f, b, r.getRight(), 0.0f, false));
                g.fillRoundedRectangle (r.withRight (sliderPos), 6.0f);
            }
            const float d = juce::jmin (24.0f, (float) h - 4.0f);
            auto th = juce::Rectangle<float> (d, d).withCentre ({ sliderPos, r.getCentreY() });
            juce::Path p; p.addEllipse (th);
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 6, { 2, 2 }), p);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 6, { -2, -2 }), p);
            g.setColour (Soft::bg.brighter (Soft::dark ? 0.08f : 0.25f));
            g.fillEllipse (th);
            g.setColour (Soft::coral);
            g.fillEllipse (th.withSizeKeepingCentre (7.0f, 7.0f));
            return;
        }
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).withSizeKeepingCentre ((float) w, 8.0f);
        Soft::inset (g, r, 4.0f, 2);
        const juce::var c = s.getProperties().getWithDefault ("litColour", juce::var());
        const auto col = c.isVoid() ? Soft::accent : juce::Colour ((juce::uint32) (juce::int64) c);
        g.setColour (col);
        g.fillRoundedRectangle (r.withRight (juce::jmax (r.getX() + 1.0f, sliderPos)), 4.0f);
    }

    // 1.1.66 : interrupteurs de section (propriete "power") : ON en violet plein, OFF gris
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        if (b.getProperties().contains ("foot")) return;
        if (b.getProperties().contains ("hdr"))
        {
            g.setColour (Soft::hdrInk (b, (int) b.getProperties()["hdr"]));
            g.setFont (getTextButtonFont (b, b.getHeight()));
            g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2).translated (0, down ? 1 : 0), juce::Justification::centred, 1, 0.8f);
            return;
        }
        if (! b.getProperties().contains ("power")) { juce::LookAndFeel_V4::drawButtonText (g, b, over, down); return; }
        const bool on = b.getToggleState();
        g.setColour (on ? (Soft::dark ? juce::Colour (0xff15172e) : juce::Colours::white)
                        : (Soft::dark ? juce::Colour (0xff969cab) : juce::Colour (0xff606673)));
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.drawText (on ? "ON" : "OFF", b.getLocalBounds(), juce::Justification::centred, false);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (3.0f);
        const float rad = juce::jmin (12.0f, r.getHeight() * 0.5f);
        if (b.getProperties().contains ("foot"))   // 1.1.68 : footswitch des pedales (metal)
        {
            const float d = (float) juce::jmin (b.getWidth(), b.getHeight()) - 6.0f;
            auto e = juce::Rectangle<float> (d, d).withCentre (b.getLocalBounds().toFloat().getCentre());
            if (down) e = e.translated (0.0f, 2.0f);
            g.setColour (juce::Colours::black.withAlpha (down ? 0.25f : 0.40f));
            g.fillEllipse (e.translated (1.0f, down ? 1.5f : 3.5f));
            g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xffeef1f6 : 0xffdde1e9), e.getX(), e.getY(), juce::Colour (0xff737a88), e.getRight(), e.getBottom(), false));
            g.fillEllipse (e);
            const auto in = e.reduced (d * 0.16f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff878d9a), in.getX(), in.getY(), juce::Colour (0xffe4e8ee), in.getRight(), in.getBottom(), false));
            g.fillEllipse (in);
            return;
        }
        if (b.getProperties().contains ("hdr"))
        {
            Soft::hdrBackground (g, b, r, rad, (int) b.getProperties()["hdr"], over, down);
            return;
        }
        if (b.getProperties().contains ("power"))
        {
            auto c = b.getToggleState() ? Soft::accent : (Soft::dark ? juce::Colour (0xff343944) : juce::Colour (0xffc8ccd4));
            g.setColour (over ? c.brighter (0.08f) : c);
            g.fillRoundedRectangle (r.reduced (1.0f), rad - 1.0f);
            return;
        }
        const bool on = b.getToggleState() || down;
        if (on) Soft::inset (g, r, rad, 3);
        else
        {
            juce::Path p; p.addRoundedRectangle (r, rad);
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 7, { 3, 3 }), p);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 7, { -3, -3 }), p);
            g.setColour (over ? Soft::bg.brighter (0.03f) : Soft::bg);
            g.fillPath (p);
        }
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return Soft::font (juce::jmin (15.0f, (float) h * 0.5f), true); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        Soft::inset (g, juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f), (float) h * 0.45f, 3);
        juce::Path arrow;
        const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (Soft::muted);
        g.fillPath (arrow);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return Soft::font (14.5f, true); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (10, 0, box.getWidth() - 30, box.getHeight());
        label.setFont (getComboBoxFont (box));
        label.setColour (juce::Label::textColourId, Soft::ink);
    }
    // panneau d'assignation (bulle) : fond du theme, ombre douce
    void drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image&) override
    {
        juce::ignoreUnused (box);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.55f : 0.25f), 18, { 0, 6 }), path);
        g.setColour (Soft::bg);
        g.fillPath (path);
        g.setColour (Soft::track);
        g.strokePath (path, juce::PathStrokeType (1.0f));
    }
    juce::Font getPopupMenuFont() override { return Soft::font (15.0f); }

    // ---- menus (1.1.36) : meme dessin que les panneaux d'Axone (bulle, ombre douce,
    // titres en petites capitales, ligne survolee en relief, choix actif marque d'un point)
    int getPopupMenuBorderSize() override { return 12; }
    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (3.0f);
        juce::Path p; p.addRoundedRectangle (r, 14.0f);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.55f : 0.22f), 8, { 0, 2 }), p);
        g.setColour (Soft::bg);
        g.fillPath (p);
        g.setColour (Soft::track);
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& text) override
    {
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true).withExtraKerningFactor (0.06f));
        g.drawFittedText (Soft::upper (text), area.withTrimmedLeft (20).withTrimmedRight (10), juce::Justification::bottomLeft, 1, 0.8f);
    }
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int, int& w, int& h) override
    {
        if (isSeparator) { w = 50; h = 12; return; }
        h = 32;
        w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (Soft::font (15.0f, true), text)) + 80;
    }
    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColour) override
    {
        juce::ignoreUnused (shortcutKeyText, icon);
        if (textColour != nullptr && ! isSeparator)   // 1.1.75 : effets en couleur
        {
            const auto col = *textColour;
            auto r = area.toFloat().reduced (10.0f, 2.0f);
            if (isHighlighted && isActive)
            {
                g.setColour (col.withAlpha (Soft::dark ? 0.26f : 0.16f));
                g.fillRoundedRectangle (r, 10.0f);
                g.setColour (col.withAlpha (0.8f));
                g.drawRoundedRectangle (r.reduced (0.6f), 9.4f, 1.2f);
            }
            // petite pedale : boitier arrondi, degrade, bouton blanc
            auto sw = juce::Rectangle<float> (r.getX() + 8.0f, r.getCentreY() - 8.0f, 14.0f, 16.0f);
            g.setGradientFill (juce::ColourGradient (col.brighter (0.15f), sw.getX(), sw.getY(), col.darker (0.25f), sw.getX(), sw.getBottom(), false));
            g.fillRoundedRectangle (sw, 3.5f);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.fillEllipse (sw.getCentreX() - 2.5f, sw.getBottom() - 7.0f, 5.0f, 5.0f);
            g.setColour (isHighlighted ? (Soft::dark ? col.brighter (0.25f) : col.darker (0.2f)) : (Soft::dark ? col.brighter (0.1f) : col.darker (0.1f)));
            g.setFont (Soft::font (15.0f, true));
            g.drawFittedText (text, r.withTrimmedLeft (32.0f).withTrimmedRight (8.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            return;
        }
        if (isSeparator)
        {
            g.setColour (Soft::track);
            g.fillRect (area.withSizeKeepingCentre (area.getWidth() - 40, 1));
            return;
        }
        auto r = area.toFloat().reduced (10.0f, 2.0f);   // dans la bulle, loin du bord
        if (isHighlighted && isActive)
        {
            juce::Path p; p.addRoundedRectangle (r, 10.0f);
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 5, { 2, 2 }), p);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 5, { -2, -2 }), p);
            g.setColour (Soft::bg.brighter (Soft::dark ? 0.06f : 0.2f));
            g.fillPath (p);
        }
        if (isTicked)
        {
            g.setColour (Soft::accent);
            g.fillEllipse (r.getX() + 10.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        }
        g.setColour (! isActive ? Soft::muted.withAlpha (0.55f) : isTicked ? Soft::accentDk : Soft::ink);
        g.setFont (Soft::font (15.0f, isTicked || isHighlighted));
        g.drawFittedText (text, r.withTrimmedLeft (28.0f).withTrimmedRight (hasSubMenu ? 22.0f : 8.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        if (hasSubMenu)
        {
            const float ax = r.getRight() - 12.0f, ay = r.getCentreY();
            juce::Path a;
            a.startNewSubPath (ax - 3.0f, ay - 5.0f); a.lineTo (ax + 2.0f, ay); a.lineTo (ax - 3.0f, ay + 5.0f);
            g.setColour (Soft::muted);
            g.strokePath (a, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
};
