#pragma once
#include <JuceHeader.h>
#include "SoftLook.h"
#include "Lang.h"

// Page About (clic sur le logo), meme presentation que celle de 7pack et de Merlin Alpha : en-tete, le duo,
// trois colonnes, signatures. Tout est dessine UNE fois dans une image a la taille reelle de l'ecran ; paint()
// ne fait que la recopier. Rien ne touche au moteur audio : l'ouvrir ne coupe pas le son.
// Se ferme au clic (hors liens) ou avec Echap.
class AboutPage : public juce::Component
{
public:
    std::function<void()> onClose;

    AboutPage()
    {
        setWantsKeyboardFocus (false);
        setOpaque (false);
    }

    void refresh() { cache = {}; repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (Soft::dark ? 0.62f : 0.42f));
        const auto sheet = sheetBounds();
        const float scale = sheet.getWidth() / kW;
        const float px = scale * juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (cache.isNull() || cacheDark != Soft::dark || std::abs (cachePx - px) > 0.001f)
        {
            cache = juce::Image (juce::Image::ARGB, juce::roundToInt (kW * px), juce::roundToInt (kH * px), true);
            cacheDark = Soft::dark;
            cachePx = px;
            juce::Graphics c (cache);
            c.addTransform (juce::AffineTransform::scale (px));
            draw (c);
        }
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (cache, sheet);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (linkAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int link = linkAt (e.position);
        if (link >= 0)
            juce::URL (link == 0 ? "https://sidekeysystem.com" : "https://sidekey.fr").launchInDefaultBrowser();
        else if (onClose)
            onClose();
    }

private:
    static constexpr float kW = 1200.0f, kH = 760.0f;
    juce::Image cache;
    bool cacheDark = false;
    float cachePx = 0.0f;
    juce::Rectangle<float> links[2];   // en coordonnees de la feuille

    juce::Rectangle<float> sheetBounds() const
    {
        const float s = juce::jmin (1.35f, (float) (getWidth() - 24) / kW, (float) (getHeight() - 24) / kH);
        return juce::Rectangle<float> (kW * s, kH * s).withCentre (getLocalBounds().toFloat().getCentre());
    }

    int linkAt (juce::Point<float> p) const
    {
        const auto sheet = sheetBounds();
        const auto local = (p - sheet.getPosition()) * (kW / sheet.getWidth());
        for (int i = 0; i < 2; ++i)
            if (links[i].contains (local))
                return i;
        return -1;
    }

    static juce::Image image (const void* data, int size) { return juce::ImageCache::getFromMemory (data, size); }

    // Image reduite proprement a la taille reelle (les traits fins des signatures crenelent sinon)
    juce::Image scaled (const juce::Image& src, juce::Rectangle<float> r) const
    {
        return src.rescaled (juce::jmax (1, juce::roundToInt (r.getWidth() * cachePx)), juce::jmax (1, juce::roundToInt (r.getHeight() * cachePx)),
                             juce::Graphics::highResamplingQuality);
    }

    // Portrait noir et blanc, recadre pour remplir la carte, legende nom + role
    void portrait (juce::Graphics& g, juce::Rectangle<float> card, juce::Image photo, const juce::String& name, const juce::String& role) const
    {
        Soft::raised (g, card, 10.0f, 8);
        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (card, 10.0f);
            g.reduceClipRegion (clip);
            if (photo.isValid())
            {
                const float s = juce::jmax (card.getWidth() / (float) photo.getWidth(), card.getHeight() / (float) photo.getHeight());
                const juce::Rectangle<float> r (card.getCentreX() - photo.getWidth() * s * 0.5f,
                                                card.getY() + (card.getHeight() - photo.getHeight() * s) * 0.3f,
                                                photo.getWidth() * s, photo.getHeight() * s);
                auto grey = scaled (photo, r).createCopy();
                grey.desaturate();
                g.drawImage (grey, r);
            }
            const auto cap = card.withTrimmedTop (card.getHeight() - 72.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, 0.0f, cap.getY(),
                                                     juce::Colours::black.withAlpha (0.78f), 0.0f, cap.getBottom(), false));
            g.fillRect (cap);
            auto t = card.reduced (14.0f, 12.0f);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.setFont (Soft::font (12.0f, true).withExtraKerningFactor (0.12f));
            g.drawText (role, t.removeFromBottom (15.0f), juce::Justification::bottomLeft, false);
            g.setColour (juce::Colours::white);
            g.setFont (Soft::font (19.0f, true).withExtraKerningFactor (0.14f));
            g.drawText (name, t.removeFromBottom (24.0f), juce::Justification::bottomLeft, false);
        }
    }

    // Une colonne : titres en violet, paragraphes, puces. Renvoie rien : le texte tient dans la hauteur.
    struct Column
    {
        juce::Graphics& g;
        juce::Rectangle<float> area;

        void text (const juce::String& s, const juce::Font& font, juce::Colour colour, float indent, float after)
        {
            juce::AttributedString a;
            a.append (s, font, colour);
            a.setLineSpacing (2.0f);
            juce::TextLayout layout;
            layout.createLayout (a, area.getWidth() - indent);
            const float h = layout.getHeight();
            layout.draw (g, area.withTrimmedLeft (indent).withHeight (h));
            area.removeFromTop (h + after);
        }
        void head (const juce::String& s)
        {
            if (area.getY() > 330.0f) area.removeFromTop (6.0f);
            text (s, Soft::font (14.0f, true), Soft::accent, 0.0f, 6.0f);
        }
        void para (const juce::String& s) { text (s, Soft::font (12.5f), Soft::muted, 0.0f, 7.0f); }
        void bullet (const juce::String& s)
        {
            g.setColour (Soft::accent);
            g.fillEllipse (area.getX(), area.getY() + 6.0f, 4.5f, 4.5f);
            text (s, Soft::font (12.5f), Soft::muted, 12.0f, 1.0f);
        }
    };

    void draw (juce::Graphics& g)
    {
        const juce::Rectangle<float> sheet (0.0f, 0.0f, kW, kH);
        g.setColour (Soft::bg);
        g.fillRoundedRectangle (sheet, 18.0f);
        auto r = sheet.reduced (26.0f, 18.0f);

        // ---- en-tete
        auto header = r.removeFromTop (38.0f);
        {
            const auto mono = image (BinaryData::about_sidekey_monogram_png, BinaryData::about_sidekey_monogram_pngSize);
            if (mono.isValid())
            {
                const juce::Rectangle<float> m (header.getX(), header.getY() + 3.0f, 28.0f * mono.getWidth() / mono.getHeight(), 28.0f);
                const auto img = scaled (mono, m);
                g.setColour (Soft::ink);
                g.drawImage (img, m, juce::RectanglePlacement::stretchToFit, ! Soft::dark);   // clair : silhouette sombre
                header.removeFromLeft (m.getWidth() + 10.0f);
            }
            juce::AttributedString a;
            a.append (TR ("ABOUT  "), Soft::font (22.0f, true).withExtraKerningFactor (0.11f), Soft::ink);
            a.append ("AXONE", Soft::font (25.0f, true).withExtraKerningFactor (0.22f), Soft::accent);
            a.append (TR ("    Make noise. Make it smart."), Soft::font (14.0f).italicised().withExtraKerningFactor (0.08f), Soft::ink);
            a.setJustification (juce::Justification::centredLeft);
            a.setWordWrap (juce::AttributedString::none);
            a.draw (g, header.withHeight (34.0f));
            g.setColour (Soft::ink);
            g.setFont (Soft::font (11.0f, true));
            g.drawText ("v" + juce::String (ProjectInfo::versionString), header.withHeight (34.0f), juce::Justification::centredRight, false);
        }
        g.setColour (Soft::accent);
        g.fillRect (r.getX(), r.getY() + 2.0f, r.getWidth(), 2.0f);
        r.removeFromTop (18.0f);

        // ---- le duo
        auto team = r.removeFromTop (232.0f);
        portrait (g, team.removeFromLeft (186.0f), image (BinaryData::about_mikshake_about_crop_jpg, BinaryData::about_mikshake_about_crop_jpgSize),
                  "MIKSHAKE", TR ("DEVELOPMENT"));
        team.removeFromLeft (16.0f);
        portrait (g, team.removeFromLeft (186.0f), image (BinaryData::about_sunny_crop_jpg, BinaryData::about_sunny_crop_jpgSize),
                  "SUNNY", TR ("DESIGN"));
        team.removeFromLeft (30.0f);
        {
            const auto card = team.withSizeKeepingCentre (team.getWidth(), 126.0f).withWidth (640.0f);
            Soft::raised (g, card, 14.0f, 9);
            Column c { g, card.reduced (22.0f, 18.0f) };
            c.text (TR ("One synthesizer. A few obsessions. Far too many ideas."), Soft::font (15.5f, true), Soft::accent, 0.0f, 8.0f);
            c.text (TR ("AXONE is made by two people: Mikshake writes the code, Sunny designs everything you see."),
                    Soft::font (13.0f), Soft::muted, 0.0f, 12.0f);
            c.text (TR ("At first, we just wanted to import a few wavetables. And here we are."),
                    juce::Font (juce::FontOptions ("Georgia", 17.0f, juce::Font::italic)), Soft::ink, 0.0f, 0.0f);
        }
        r.removeFromTop (16.0f);

        // ---- pied de page
        auto footer = r.removeFromBottom (66.0f);
        g.setColour (Soft::track);
        g.fillRect (footer.getX(), footer.getY(), footer.getWidth(), 1.0f);
        footer.removeFromTop (10.0f);
        {
            const void* data[2] = { BinaryData::about_signature_mikshake_png, BinaryData::about_signature_sunny_png };
            const int size[2] = { BinaryData::about_signature_mikshake_pngSize, BinaryData::about_signature_sunny_pngSize };
            const float height[2] = { 46.0f, 36.0f };
            for (int i = 0; i < 2; ++i)
            {
                const auto sig = image (data[i], size[i]);
                if (! sig.isValid()) continue;
                const juce::Rectangle<float> s (footer.getX(), footer.getCentreY() - height[i] * 0.5f,
                                                height[i] * sig.getWidth() / sig.getHeight(), height[i]);
                g.setColour (Soft::ink);
                g.drawImage (scaled (sig, s), s, juce::RectanglePlacement::stretchToFit, true);   // encre teintee au theme
                footer.removeFromLeft (s.getWidth() + 14.0f);
            }
            const auto font = Soft::font (12.5f, true);
            float x = footer.getX();
            const char* names[2] = { "sidekeysystem.com", "Side Key Hub" };
            for (int i = 0; i < 2; ++i)
            {
                const float w = juce::GlyphArrangement::getStringWidth (font, names[i]) + 2.0f;
                links[i] = { x, footer.getY() + 8.0f, w, 18.0f };
                g.setColour (Soft::accent);
                g.setFont (font);
                g.drawText (names[i], links[i], juce::Justification::centredLeft, false);
                x += w + 18.0f;
            }
            g.setColour (Soft::muted);
            g.setFont (Soft::font (10.0f));
            g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc2\xa9 2026 Side Key System. ")) + TR ("All rights reserved.") + juce::String (juce::CharPointer_UTF8 ("   \xe2\x80\xa2   ")) + TR ("Made in France"),
                        juce::Rectangle<float> (footer.getX(), footer.getY() + 28.0f, footer.getWidth(), 14.0f), juce::Justification::centredLeft, false);
        }

        // ---- trois colonnes
        r.removeFromBottom (8.0f);
        const float colW = (r.getWidth() - 52.0f) / 3.0f;
        Column a { g, r.withWidth (colW) };
        Column b { g, r.withWidth (colW).translated (colW + 26.0f, 0.0f) };
        Column c { g, r.withWidth (colW).translated (2.0f * (colW + 26.0f), 0.0f) };

        a.head (TR ("It Started With One Wavetable"));
        a.para (TR ("The plan was simple: a wavetable synth where you could import your own tables. Simple, efficient, no complications. "
                "Well, that was the plan."));
        a.para (TR ("Then we added morphing between two tables, classic analog waveforms and a built in wavetable generator. "
                "The brief got slightly exceeded. It happens."));
        a.head (TR ("Unison, With a Bit of Sense"));
        a.para (TR ("You build a huge, wide unison sound and the low end decides to run its own phase experiment. So we designed a two band "
                "unison with an adjustable crossover: the bottom stays solid, the top takes the voices, detune and width."));
        a.para (TR ("A huge sound is nice. A huge sound that also works in mono is better."));

        b.head (TR ("A Scope Inside a Synth? Of Course."));
        b.para (TR ("One plugin to synthesize, another to look, a third to check: at that point you might as well open an engineering office. "
                "AXONE carries its own measurement tools, born from Merlin Alpha: oscilloscope, spectrogram, vectorscope, spectrum "
                "analyzer, multiband correlation and phase view."));
        b.head (TR ("4,000 Presets? No Thanks."));
        b.para (TR ("Our presets are made by a small team. We prefer a short selection of sounds with a personality and a reason to exist, "
                "rather than 4,000 presets of which 3,700 are supersaws on steroids."));
        b.head (TR ("What Comes Next"));
        b.para (TR ("AXONE keeps evolving, Patch mode included. The idea was never to build the synth with the most buttons, "
                "but the instrument we had wanted for a long time."));

        c.head (TR ("Features"));
        for (auto* f : { "2 oscillators, 2 wavetables each, with morphing", "Link / Unlink of the two tables", "Classic analog waveforms",
                         "Built in wavetable generator", "Two band unison with adjustable crossover", "4 envelopes, 4 LFOs, 10 macros",
                         "Flexible modulation and Patch mode", "2 filters, several models inspired by classic synths",
                         "Soft clipper and output level control", "Preset browser with your own sections" })
            c.bullet (TR (f));
        c.area.removeFromTop (6.0f);
        c.head (TR ("The Side Key System Philosophy"));
        c.para (TR ("Calibration is not a final adjustment. It is part of the engineering process itself. "
                "Our tools are built to behave like precision instruments."));
    }
};

// Zone cliquable transparente posee sur le logo.
class LogoHit : public juce::Component
{
public:
    std::function<void()> onClick;
    LogoHit() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick && ! e.mods.isPopupMenu() && getLocalBounds().contains (e.getPosition()))
            onClick();
    }
};
