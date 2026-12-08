#pragma once
#include <JuceHeader.h>

// Axone 1.1.61 : ombres floues rapides a toutes les tailles.
// juce::DropShadow::drawForPath floute son image en pixels "logiques" puis la pose avec la
// transformation du dessin. Des que la taille d'affichage n'est pas exactement 100 % (fenetre a
// 83 %, Windows a 125 %...), cette pose passe par le reechantillonnage pixel par pixel : environ
// 20 fois plus lent (une ombre de bouton : 4 ms au lieu de 0,2 ms ; le Studio de tables ramait).
// Ici l'ombre est calculee directement en pixels de l'ecran (meme etalement : le nombre de passes
// du flou suit l'echelle au carre), puis posee telle quelle : simple copie.
// A 100 % : exactement l'appel de JUCE.
namespace FastShadow
{
    inline void draw (juce::Graphics& g, const juce::DropShadow& s, const juce::Path& path)
    {
        const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        if (std::abs (sc - 1.0f) < 0.001f || sc <= 0.0f || s.radius <= 0)
        {
            s.drawForPath (g, path);
            return;
        }

        const auto toDevice = juce::AffineTransform::scale (sc);
        const juce::Point<float> off ((float) s.offset.x * sc, (float) s.offset.y * sc);
        const int rad = juce::jmax (1, juce::roundToInt ((float) s.radius * sc * sc));   // meme ecart-type qu'en logique
        const auto clip = g.getClipBounds().toFloat().transformedBy (toDevice).getSmallestIntegerContainer();
        const auto area = (path.getBoundsTransformed (toDevice).translated (off.x, off.y).getSmallestIntegerContainer())
                              .expanded (rad + 1)
                              .getIntersection (clip.expanded (rad + 1));
        if (area.getWidth() <= 2 || area.getHeight() <= 2)
            return;

        juce::Image img (juce::Image::SingleChannel, area.getWidth(), area.getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g2 (img);
            g2.setColour (juce::Colours::white);
            g2.fillPath (path, toDevice.translated (off.x - (float) area.getX(), off.y - (float) area.getY()));
        }
        img.getPixelData()->applySingleChannelBoxBlurEffect (rad);

        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (1.0f / sc));   // retour en pixels de l'ecran
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);   // copie au pixel pres, meme si l'origine tombe entre deux pixels
        g.setColour (s.colour);
        g.drawImageAt (img, area.getX(), area.getY(), true);
    }
}
