#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "SoftLook.h"

//==============================================================================
// Vue UNISSON de l'oscilloscope : une ligne par voix d'unisson de la derniere
// note jouee (oscillateur central en haut, puis V1..Vn), declenchees ensemble
// sur la montee de l'oscillateur central. Le nombre de lignes suit le
// reglage VOIX en direct. Dessin JUCE (pas d'OpenGL) : rien a suspendre.
//==============================================================================
class UniScope : public juce::Component, private juce::Timer
{
public:
    explicit UniScope (AxoneProcessor& p) : proc (p) { setOpaque (true); }

    void setActive (bool on, int fps)
    {
        proc.engine.uniScope.store (on);
        if (on) startTimerHz (fps); else stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Colour screen (0xff0d1220), grid (0x33304060), cyan (0xff5fd3e6), pink (0xffff7aa8);
        g.fillAll (Soft::bg);
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (screen);
        g.fillRoundedRectangle (area, 12.0f);

        auto& e = proc.engine;
        const int n = e.uniCount.load();
        auto inner = area.reduced (12.0f, 10.0f);
        if (n <= 0)
        {
            g.setColour (juce::Colour (0xff7b88a8));
            g.setFont (Soft::font (15.0f, true));
            g.drawFittedText (TR (U8 ("Joue une note pour voir les voix de l'unisson")), inner.toNearestInt(), juce::Justification::centred, 2);
            return;
        }

        // copie de l'anneau (fenetre ~ 3 periodes, declenchee sur l'oscillateur central)
        const int K = SynthEngine::kMaxUni, R = SynthEngine::kUniRing;
        const auto w = e.uniW.load (std::memory_order_acquire);
        const float* ring = e.uniRing.data();
        auto at = [&] (int line, juce::uint32 idx) { return ring[(size_t) line * (size_t) R + (size_t) (idx & (juce::uint32) (R - 1))]; };
        const int win = 1024;
        // dernier passage montant par zero de la voix centrale, au moins win echantillons avant la fin
        juce::uint32 start = w - (juce::uint32) win - 64;
        for (int back = win + 64; back < R - 64; ++back)
        {
            const juce::uint32 i = w - (juce::uint32) back;
            if (at (K, i - 1) < 0.0f && at (K, i) >= 0.0f) { start = i; break; }
        }

        const int lines = n + 1;   // centre + voix
        const float laneH = inner.getHeight() / (float) lines;
        const float labelW = 46.0f;
        const auto plotX = inner.getX() + labelW, plotW = inner.getWidth() - labelW;
        g.setFont (Soft::font (12.0f, true));
        for (int L = 0; L < lines; ++L)
        {
            const int src = L == 0 ? K : L - 1;
            const auto lane = juce::Rectangle<float> (inner.getX(), inner.getY() + laneH * (float) L, inner.getWidth(), laneH);
            const float cy = lane.getCentreY(), amp = laneH * 0.42f;
            g.setColour (grid);
            g.drawHorizontalLine (juce::roundToInt (cy), plotX, plotX + plotW);
            const float tcol = n <= 1 ? 0.0f : (float) (L - 1) / (float) (n - 1);
            const auto col = L == 0 ? juce::Colours::white.withAlpha (0.9f) : cyan.interpolatedWith (pink, tcol);
            g.setColour (col.withAlpha (0.85f));
            if (laneH >= 11.0f)
                g.drawText (L == 0 ? juce::String ("Mono") : "V" + juce::String (L), lane.withWidth (labelW - 6.0f), juce::Justification::centredLeft);
            juce::Path p;
            const int pts = juce::jmin (win, juce::roundToInt (plotW * 2.0f));
            for (int k = 0; k <= pts; ++k)
            {
                const float u = (float) k / (float) pts;
                const float v = juce::jlimit (-1.2f, 1.2f, at (src, start + (juce::uint32) juce::roundToInt (u * (float) (win - 1))));
                const float x = plotX + u * plotW, y = cy - v * amp;
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (col.withAlpha (0.18f));
            g.strokePath (p, juce::PathStrokeType (juce::jmin (5.0f, laneH * 0.25f)));
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (L == 0 ? 1.8f : 1.4f));
        }
        g.setColour (juce::Colour (0xff7b88a8));
        g.setFont (Soft::font (12.0f, true));
        g.drawText (U8 ("\xc3\x97 ") + juce::String (n) + (n > 1 ? juce::String (TR (" voix")) : TR (U8 (" voix (unisson coup\xc3\xa9)"))) + U8 (" \xc2\xb7 OSC ") + juce::String (e.uniOsc.load() + 1),
                    area.reduced (14.0f, 6.0f).removeFromBottom (16.0f), juce::Justification::centredRight);
    }

private:
    void timerCallback() override { repaint(); }
    AxoneProcessor& proc;
};
