#pragma once
#include <JuceHeader.h>
#include "FxUi.h"

//==============================================================================
// 1.1.70 : PAD X/Y (facon surface tactile de DJ). Un grand carre : le doigt (la souris)
// pilote deux reglages d'effet au choix, X de gauche a droite, Y de bas en haut.
// RETOUR : au relacher, les reglages reviennent ou ils etaient.
// Le choix des deux reglages est enregistre avec le son.
//==============================================================================
class PadPage : public juce::Component, private juce::Timer
{
public:
    explicit PadPage (AxoneProcessor& p) : proc (p)
    {
        setOpaque (true);
        setBufferedToImage (true);   // 1.1.71 : sinon repeint a chaque animation de l'ecran cache derriere
        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close);
        for (int a = 0; a < 2; ++a)
        {
            box[a].onChange = [this, a]
            {
                const int i = box[a].getSelectedId() - 1;
                if (i >= 0 && i < ids.size()) { (a == 0 ? proc.padX : proc.padY) = ids[i]; repaint(); }
            };
            addAndMakeVisible (box[a]);
        }
        back.setButtonText (TR ("RETOUR"));
        back.setClickingTogglesState (true);
        back.onClick = [this] { proc.padReturn = back.getToggleState(); };
        addAndMakeVisible (back);
    }
    std::function<void()> onClose;

    void open() { fill(); trail.clear(); startTimerHz (30); }
    void shut() { stopTimer(); release(); }

    void resized() override
    {
        const int w = getWidth(), h = getHeight();
        const int side = juce::jmin (h - 40, w - 360);
        area = juce::Rectangle<int> (24, (h - side) / 2, w - 360, side).toFloat();
        const int x = w - 312;
        close.setBounds (w - 56, 20, 36, 36);
        box[0].setBounds (x, 110, 284, 36);
        box[1].setBounds (x, 200, 284, 36);
        back.setBounds (x, 270, 284, 44);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        const int x = getWidth() - 312;
        g.setColour (Soft::ink);
        g.setFont (Soft::font (22.0f, true).withExtraKerningFactor (0.1f));
        g.drawText ("PAD X/Y", x, 22, 200, 32, juce::Justification::centredLeft);
        g.setFont (Soft::font (12.0f, true));
        g.setColour (colX());
        g.drawText (TR (U8 ("X  \xe2\x80\x94  de gauche \xc3\xa0 droite")), x, 88, 284, 18, juce::Justification::centredLeft);
        g.setColour (colY());
        g.drawText (TR (U8 ("Y  \xe2\x80\x94  de bas en haut")), x, 178, 284, 18, juce::Justification::centredLeft);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f));
        g.drawFittedText (ids.isEmpty() ? TR (U8 ("Ajoute un effet avec le + du Multi-effet : ses r\xc3\xa9glages appara\xc3\xaetront ici."))
                                        : TR (U8 ("Clique et glisse dans le carr\xc3\xa9. RETOUR allum\xc3\xa9 : au rel\xc3\xa2" "cher, les r\xc3\xa9glages reviennent o\xc3\xb9 ils \xc3\xa9taient.")),
                          x, 330, 284, 60, juce::Justification::topLeft, 3);
        int y = 410;
        for (int a = 0; a < 2; ++a)
            if (auto* q = param (a))
            {
                g.setColour (Soft::muted);
                g.setFont (Soft::font (12.0f, true));
                g.drawText (a == 0 ? "X" : "Y", x, y, 20, 40, juce::Justification::centredLeft);
                g.setColour (a == 0 ? colX() : colY());
                g.setFont (Soft::mono (28.0f));
                g.drawText (TR (q->getCurrentValueAsText()), x + 28, y, 256, 40, juce::Justification::centredLeft);
                y += 46;
            }

        Soft::inset (g, area, 26.0f, 7);
        const auto r = area.reduced (14.0f);
        g.setColour (Soft::track.withAlpha (0.45f));
        for (int i = 1; i < 8; ++i)
        {
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) i / 8.0f), r.getY(), r.getBottom());
            g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) i / 8.0f), r.getX(), r.getRight());
        }
        for (size_t i = 0; i < trail.size(); ++i)
        {
            const float a = (float) (i + 1) / (float) trail.size();
            g.setColour (colX().interpolatedWith (colY(), 0.5f).withAlpha (a * 0.35f));
            g.fillEllipse (juce::Rectangle<float> (8.0f + 18.0f * a, 8.0f + 18.0f * a).withCentre (trail[i]));
        }
        const auto dot = position();
        g.setColour (colX().withAlpha (0.8f));
        g.drawVerticalLine ((int) dot.x, r.getY(), r.getBottom());
        g.setColour (colY().withAlpha (0.8f));
        g.drawHorizontalLine ((int) dot.y, r.getX(), r.getRight());
        const float d = down ? 46.0f : 34.0f;
        g.setColour (colX().interpolatedWith (colY(), 0.5f).withAlpha (0.28f));
        g.fillEllipse (juce::Rectangle<float> (d * 1.8f, d * 1.8f).withCentre (dot));
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (d * 0.55f, d * 0.55f).withCentre (dot));
        g.setColour (colX().interpolatedWith (colY(), 0.5f));
        g.drawEllipse (juce::Rectangle<float> (d, d).withCentre (dot), 3.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! area.contains (e.position)) return;
        down = true;
        for (int a = 0; a < 2; ++a)
            if (auto* q = param (a)) { held[a] = q; start[a] = q->getValue(); q->beginChangeGesture(); }
        move (e.position);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (down) move (e.position); }
    void mouseUp (const juce::MouseEvent&) override { release(); repaint(); }

private:
    AxoneProcessor& proc;
    FxUi::CloseCross close;
    juce::ComboBox box[2];
    juce::TextButton back;
    juce::StringArray ids;
    juce::Rectangle<float> area;
    juce::RangedAudioParameter* held[2] {};
    float start[2] {};
    bool down = false;
    std::vector<juce::Point<float>> trail;
    juce::String sig;

    static juce::Colour colX() { return juce::Colour (Soft::dark ? 0xff5ee1ff : 0xff0b7f9e); }
    static juce::Colour colY() { return juce::Colour (Soft::dark ? 0xffff8fd0 : 0xffc02577); }

    juce::RangedAudioParameter* param (int a) const
    {
        const auto& id = a == 0 ? proc.padX : proc.padY;
        return id.isEmpty() ? nullptr : proc.apvts.getParameter (id);
    }
    juce::Point<float> position() const
    {
        const auto r = area.reduced (14.0f);
        auto* x = param (0);
        auto* y = param (1);
        return { r.getX() + r.getWidth() * (x != nullptr ? x->getValue() : 0.5f), r.getBottom() - r.getHeight() * (y != nullptr ? y->getValue() : 0.5f) };
    }
    void move (juce::Point<float> p)
    {
        const auto r = area.reduced (14.0f);
        const float v[2] { juce::jlimit (0.0f, 1.0f, (p.x - r.getX()) / r.getWidth()), juce::jlimit (0.0f, 1.0f, (r.getBottom() - p.y) / r.getHeight()) };
        for (int a = 0; a < 2; ++a) if (held[a] != nullptr) held[a]->setValueNotifyingHost (v[a]);
        trail.push_back (position());
        if (trail.size() > 24) trail.erase (trail.begin());
        repaint();
    }
    void release()
    {
        if (! down) return;
        down = false;
        for (int a = 0; a < 2; ++a)
            if (held[a] != nullptr)
            {
                if (proc.padReturn) held[a]->setValueNotifyingHost (start[a]);
                held[a]->endChangeGesture();
                held[a] = nullptr;
            }
    }
    // la liste : tous les reglages tournants des effets presents dans le Multi-effet
    void fill()
    {
        ids.clear();
        for (auto& b : box) b.clear (juce::dontSendNotification);
        const int shown = juce::jlimit (0, (int) Fx::kSlots, proc.fxShown.load());
        for (int s = 0; s < shown; ++s)
        {
            const int id = proc.fxAt (s);
            const auto prefix = Fx::onPid (id).dropLastCharacters (2);   // "dl_" ou "dl2_"
            for (auto& b : box) b.addSectionHeading (FxUi::name (id));
            for (auto& t : Params::modTargets())
                if (t.startsWith (prefix))
                    if (auto* q = proc.apvts.getParameter (t))
                    {
                        ids.add (t);
                        for (auto& b : box) b.addItem (q->getName (64), ids.size());
                    }
        }
        if (! ids.isEmpty())
        {
            if (! ids.contains (proc.padX)) proc.padX = ids[0];
            if (! ids.contains (proc.padY)) proc.padY = ids[juce::jmin (1, ids.size() - 1)];
        }
        box[0].setSelectedId (ids.indexOf (proc.padX) + 1, juce::dontSendNotification);
        box[1].setSelectedId (ids.indexOf (proc.padY) + 1, juce::dontSendNotification);
        back.setToggleState (proc.padReturn, juce::dontSendNotification);
        sig = state();
        repaint();
    }
    juce::String state() const
    {
        juce::String s;
        s << (juce::int64) proc.fx.orderPacked.load() << "/" << proc.fxShown.load() << "/" << proc.presetVersion.load();
        return s;
    }
    void timerCallback() override
    {
        if (! down && state() != sig) fill();
        bool moved = false;
        if (! down && ! trail.empty()) { trail.erase (trail.begin()); moved = true; }
        // 1.1.71 : repeint seulement si quelque chose a bouge (avant : toute la page 30 fois par seconde)
        const auto at = position();
        juce::String now;
        now << at.x << "," << at.y << (Soft::dark ? "d" : "l") << proc.padX << proc.padY;
        if (moved || now != shown) { shown = now; repaint(); }
    }
    juce::String shown;
};
