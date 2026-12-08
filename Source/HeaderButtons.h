#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "SoftLook.h"

//==============================================================================
// Boutons de l'en-tete repris de Merlin Alpha (eux-memes portes de Sevenpack
// Alpha) :
//  - MoonToggle : pilule clair / sombre (PillToggle Icon::Moon). Jour = ambre
//    avec un soleil, nuit = bleu avec une lune ; pastille blanche qui glisse
//    avec un leger rebond ;
//  - KebabButton : trois points verticaux (menu d'options), a l'accent avec
//    halo, plus vif au survol.
//==============================================================================
class MoonToggle : public juce::Button, private juce::Timer
{
public:
    MoonToggle() : juce::Button ("theme") { setClickingTogglesState (true); }
    ~MoonToggle() override { stopTimer(); }

    void paintButton (juce::Graphics& g, bool, bool down) override
    {
        sync (down);
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        r = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 30.0f));
        const float rad = r.getHeight() * 0.5f;
        const float k = r.getHeight() / 88.0f;

        const juce::Colour blue (0xff3da0ec), amber (0xfff0a93a);
        const auto bg = amber.interpolatedWith (blue, colourMix);
        g.setColour (bg);
        g.fillRoundedRectangle (r, rad);
        juce::ColourGradient inner (juce::Colours::black.withAlpha (0.22f), r.getX(), r.getY(),
                                    juce::Colours::transparentBlack, r.getX(), r.getY() + r.getHeight() * 0.45f, false);
        g.setGradientFill (inner);
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() * 0.55f).reduced (rad * 0.5f, 0.0f), rad * 0.4f);

        const float iconW = r.getHeight() * (112.0f / 88.0f);
        const auto leftZone  = juce::Rectangle<float> (r.getX(), r.getY(), iconW, r.getHeight());
        const auto rightZone = juce::Rectangle<float> (r.getRight() - iconW, r.getY(), iconW, r.getHeight());
        const float iconSize = r.getHeight() * 0.55f;

        // nuit (allume) : lune a gauche = disque "efface" par le fond
        glyph (g, leftZone.getCentre(), iconSize, iconProgress, -30.0f * k, -120.0f, [bg] (juce::Graphics& gg, juce::Rectangle<float> a)
        {
            auto disc = a.reduced (a.getWidth() * 0.08f);
            gg.setColour (juce::Colours::white); gg.fillEllipse (disc);
            gg.setColour (bg); gg.fillEllipse (disc.translated (disc.getWidth() * 0.34f, -disc.getHeight() * 0.22f));
        });
        // jour (eteint) : soleil a droite
        glyph (g, rightZone.getCentre(), iconSize, 1.0f - iconProgress, 30.0f * k, 120.0f, [] (juce::Graphics& gg, juce::Rectangle<float> a)
        {
            gg.setColour (juce::Colours::white);
            const auto c = a.getCentre();
            const float rr = a.getWidth() * 0.22f;
            gg.fillEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c));
            const float sw = juce::jmax (1.2f, a.getWidth() * 0.09f);
            for (int i = 0; i < 8; ++i)
            {
                const float ang = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
                const float r0 = rr * 1.5f, r1 = a.getWidth() * 0.5f;
                gg.drawLine (c.x + std::sin (ang) * r0, c.y - std::cos (ang) * r0, c.x + std::sin (ang) * r1, c.y - std::cos (ang) * r1, sw);
            }
        });

        // pastille (s'elargit pendant l'appui)
        const float d = r.getHeight() - 2.0f;
        const float knobW = d * (1.0f + 0.19f * pressT);
        const float travel = r.getWidth() - 2.0f - knobW;
        const auto knob = juce::Rectangle<float> (r.getX() + 1.0f + knobPos * travel, r.getY() + 1.0f, knobW, d);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (knob.translated (0.0f, 1.2f), d * 0.5f);
        juce::ColourGradient kg (juce::Colours::white, knob.getX() + d * 0.35f, knob.getY() + d * 0.3f,
                                 juce::Colour (0xffe4e8ec), knob.getRight(), knob.getBottom(), true);
        g.setGradientFill (kg);
        g.fillRoundedRectangle (knob, d * 0.5f);
    }

private:
    struct Tween
    {
        float from = 0.0f, to = 0.0f;
        double startMs = 0.0, durMs = 1.0;
        float valueAt (double now, bool backEase) const noexcept
        {
            const float t = (float) juce::jlimit (0.0, 1.0, (now - startMs) / durMs);
            float e;
            if (backEase)
            {
                constexpr float c1 = 1.70158f, c3 = c1 + 1.0f;
                e = 1.0f + c3 * std::pow (t - 1.0f, 3.0f) + c1 * std::pow (t - 1.0f, 2.0f);
            }
            else e = t * t * (3.0f - 2.0f * t);
            return from + (to - from) * e;
        }
        bool done (double now) const noexcept { return now - startMs >= durMs; }
    };

    template <typename DrawFn>
    static void glyph (juce::Graphics& g, juce::Point<float> centre, float size, float progress, float dx, float rotDeg, DrawFn&& draw)
    {
        const float opacity = juce::jlimit (0.0f, 1.0f, progress);
        if (opacity <= 0.01f) return;
        const float inv = 1.0f - progress;
        g.saveState();
        g.setOpacity (opacity);
        g.addTransform (juce::AffineTransform::rotation (juce::degreesToRadians (rotDeg * inv), centre.x, centre.y).translated (dx * inv, 0.0f));
        draw (g, juce::Rectangle<float> (size, size).withCentre (centre));
        g.restoreState();
    }

    void sync (bool down)
    {
        const bool on = getToggleState();
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (! initialised)
        {
            initialised = true;
            animatedOn = on;
            knobPos = colourMix = iconProgress = on ? 1.0f : 0.0f;
            knobTween = colourTween = iconTween = { knobPos, knobPos, now, 1.0 };
        }
        if (on != animatedOn)
        {
            animatedOn = on;
            const float target = on ? 1.0f : 0.0f;
            knobTween   = { knobPos,      target, now, 380.0 };
            colourTween = { colourMix,    target, now, 350.0 };
            iconTween   = { iconProgress, target, now, 400.0 };
            startTimerHz (60);
        }
        if (down != pressedTarget) { pressedTarget = down; startTimerHz (60); }
    }

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        knobPos      = knobTween.valueAt (now, true);
        colourMix    = juce::jlimit (0.0f, 1.0f, colourTween.valueAt (now, false));
        iconProgress = iconTween.valueAt (now, true);
        pressT += ((pressedTarget ? 1.0f : 0.0f) - pressT) * 0.35f;
        const bool settled = std::abs (pressT - (pressedTarget ? 1.0f : 0.0f)) < 0.01f;
        if (knobTween.done (now) && colourTween.done (now) && iconTween.done (now) && settled)
        {
            pressT = pressedTarget ? 1.0f : 0.0f;
            stopTimer();
        }
        repaint();
    }

    bool initialised = false, animatedOn = false, pressedTarget = false;
    float knobPos = 0.0f, colourMix = 0.0f, iconProgress = 0.0f, pressT = 0.0f;
    Tween knobTween, colourTween, iconTween;
};

class KebabButton : public juce::Button
{
public:
    KebabButton() : juce::Button ("Options") {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float h = (float) getHeight();
        const float ds = juce::jlimit (4.0f, 7.0f, h * 0.2f), step = ds * 1.45f;
        const auto acc = getToggleState() ? Soft::coral : Soft::accent;
        for (int i = -1; i <= 1; ++i)
        {
            const auto dot = juce::Rectangle<float> (ds, ds).withCentre ({ c.x, c.y + (float) i * step + (down ? 1.0f : 0.0f) });
            juce::Path p; p.addEllipse (dot);
            FastShadow::draw (g, juce::DropShadow (acc.withAlpha (over ? 0.8f : 0.5f), 4, {}), p);
            g.setColour (acc);
            g.fillEllipse (dot);
        }
    }
};
