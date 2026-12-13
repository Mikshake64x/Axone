#pragma once
#include <JuceHeader.h>
#include "SoftLook.h"
#include "PluginProcessor.h"

// LINK (1.1.29) : a la place du bouton Importer de chaque oscillateur.
// Clic : lier / delier la table 1 et la table 2. Fleche ou clic droit : panneau
// des reglages lies, meme dessin que le panneau d'une modulation (clic droit sur E1, L1...).
namespace LinkUi
{
    inline juce::Colour table1() { return Soft::accent; }
    inline juce::Colour table2() { return juce::Colour (Soft::dark ? 0xff3fc1b6 : 0xff0e8c83); }

    // deux maillons : lies (entrelaces) ou ouverts
    inline void drawLinkIcon (juce::Graphics& g, juce::Rectangle<float> r, bool on, juce::Colour c)
    {
        const float h = juce::jmin (r.getHeight(), r.getWidth() * 0.55f);
        const float w = h * 1.05f, gap = on ? -h * 0.38f : h * 0.12f;
        const float total = 2.0f * w + gap;
        auto a = juce::Rectangle<float> (r.getCentreX() - total * 0.5f, r.getCentreY() - h * 0.5f, w, h);
        auto b = a.translated (w + gap, 0.0f);
        g.setColour (c);
        g.drawRoundedRectangle (a.reduced (0.8f), h * 0.5f, 1.8f);
        g.drawRoundedRectangle (b.reduced (0.8f), h * 0.5f, 1.8f);
    }

    class Button : public juce::TextButton
    {
    public:
        Button() : juce::TextButton ("Link") { setClickingTogglesState (false); }
        std::function<void()> onToggle, onMenu;
        juce::Rectangle<int> arrowArea() const { return getLocalBounds().removeFromRight (28); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            menuClick = e.mods.isPopupMenu() || arrowArea().contains (e.getPosition());
            if (menuClick) { if (onMenu) onMenu(); return; }
            juce::TextButton::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! menuClick) juce::TextButton::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (! menuClick) juce::TextButton::mouseUp (e); menuClick = false; }
        void clicked() override { if (onToggle) onToggle(); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground (g, *this, juce::Colours::transparentBlack, over, down && ! menuClick);
            const bool on = getToggleState();
            const auto ink = on ? Soft::accentDk : Soft::ink;
            auto r = getLocalBounds().reduced (3);
            auto arrow = r.removeFromRight (25).toFloat();
            // separation fine avant la fleche
            g.setColour (Soft::track);
            g.fillRect (arrow.getX(), arrow.getY() + 8.0f, 1.0f, arrow.getHeight() - 16.0f);
            juce::Path tri;
            const float ax = arrow.getCentreX(), ay = arrow.getCentreY();
            tri.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
            g.setColour (Soft::muted);
            g.fillPath (tri);
            // maillons + texte, centres dans le reste
            const auto f = Soft::font (juce::jmin (15.0f, (float) getHeight() * 0.5f), true);
            const float tw = juce::GlyphArrangement::getStringWidth (f, getButtonText());
            const float iw = 20.0f, total = iw + 6.0f + tw;
            auto body = r.toFloat();
            const float x0 = body.getCentreX() - total * 0.5f;
            drawLinkIcon (g, { x0, body.getCentreY() - 6.0f, iw, 12.0f }, on, on ? Soft::accent : Soft::muted);
            g.setColour (ink);
            g.setFont (f);
            g.drawText (getButtonText(), juce::Rectangle<float> (x0 + iw + 6.0f, body.getY(), tw + 4.0f, body.getHeight()), juce::Justification::centredLeft, false);
        }
    private:
        bool menuClick = false;
    };

    // case en relief quand elle est choisie (comme Unipolaire / Bipolaire)
    class Choice : public juce::Button
    {
    public:
        Choice (const juce::String& name, const juce::String& sub, int k) : juce::Button (name), subText (sub), kind (k) { setClickingTogglesState (false); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            const bool on = getToggleState();
            Soft::choiceFace (g, r, on, over);   // 1.1.36 : choisi = enfonce, les autres en relief
            const auto ink = on ? Soft::ink : Soft::muted;
            if (kind >= 0)
            {
                // liaison : table 1 et table 2, attachees ou separees
                auto d = r.removeFromTop (r.getHeight() * 0.46f).reduced (r.getWidth() * 0.2f, 5.0f);
                const float bw = 22.0f, bh = 14.0f, gap = kind == 1 ? 10.0f : 22.0f;
                const float x0 = d.getCentreX() - (2.0f * bw + gap) * 0.5f, y0 = d.getBottom() - bh;
                auto box = [&] (float x, juce::Colour c, const char* t)
                {
                    juce::Rectangle<float> b (x, y0, bw, bh);
                    g.setColour (c.withAlpha (on ? 0.9f : 0.5f));
                    g.drawRoundedRectangle (b, 4.0f, 1.6f);
                    g.setFont (Soft::font (11.0f, true));
                    g.drawText (t, b, juce::Justification::centred, false);
                };
                box (x0, table1(), "1");
                box (x0 + bw + gap, table2(), "2");
                if (kind == 1)
                {
                    g.setColour ((on ? Soft::accent : Soft::muted).withAlpha (on ? 1.0f : 0.6f));
                    g.fillRoundedRectangle (x0 + bw - 1.0f, y0 + bh * 0.5f - 1.5f, gap + 2.0f, 3.0f, 1.5f);
                }
                g.setColour (ink);
                g.setFont (Soft::font (13.0f, true));
                g.drawText (getName(), r.removeFromTop (17.0f), juce::Justification::centred);
                g.setColour (ink.withAlpha (0.8f));
                g.setFont (Soft::font (11.0f));
                g.drawText (subText, r.removeFromTop (15.0f), juce::Justification::centred);
            }
            else
            {
                // un reglage : pastille pleine s'il est lie, anneau sinon
                auto dot = juce::Rectangle<float> (r.getX() + 9.0f, r.getCentreY() - 4.5f, 9.0f, 9.0f);
                g.setColour (on ? Soft::accent : Soft::muted.withAlpha (0.7f));
                if (on) g.fillEllipse (dot); else g.drawEllipse (dot.reduced (0.7f), 1.4f);
                g.setColour (ink);
                g.setFont (Soft::font (12.5f, true));
                g.drawFittedText (getName(), r.withTrimmedLeft (23.0f).withTrimmedRight (4.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
            }
        }
    private:
        juce::String subText;
        int kind;   // 1 liees, 0 independantes, -1 un reglage
    };

    class Panel : public juce::Component, private juce::Timer
    {
    public:
        Panel (AxoneProcessor& p, int oscIndex, std::function<void()> changed) : proc (p), osc (oscIndex), onChanged (std::move (changed))
        {
            linked.onClick = [this] { set (true, mask()); };
            indep.onClick   = [this] { set (false, mask()); };
            for (auto* b : { &linked, &indep }) addAndMakeVisible (b);
            static const char* names[Params::kTableParams] { "POSITION", "BEND", "PHASE", "OCTAVE", "DEMI-TON", "FIN", "PAN", "NIVEAU" };
            for (int i = 0; i < Params::kTableParams; ++i)
            {
                auto* b = items.add (new Choice (TR (names[i]), {}, -1));
                // choisir un reglage allume aussi le LINK (on vient de dire quoi lier)
                b->onClick = [this, i] { set (true, mask() ^ (1 << i)); };
                addAndMakeVisible (b);
            }
            all.onClick  = [this] { set (true, 0xFF); };
            none.onClick = [this] { set (proc.apvts.getRawParameterValue (pre() + "link")->load() > 0.5f, 0); };
            for (auto* b : { &all, &none }) addAndMakeVisible (b);
            sync();
            setSize (440, 330);
            startTimerHz (10);
        }
        ~Panel() override { stopTimer(); setLookAndFeel (nullptr); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Soft::bg);
            auto r = getLocalBounds().reduced (16, 12);
            auto head = r.removeFromTop (26);
            drawLinkIcon (g, head.removeFromLeft (22).toFloat().withSizeKeepingCentre (20.0f, 12.0f), true, Soft::accent);
            head.removeFromLeft (8);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (16.0f, true));
            const juce::String title ("Link");
            g.drawText (title, head, juce::Justification::centredLeft);
            const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title)) + 8;
            g.setColour (Soft::muted);
            g.setFont (Soft::font (14.0f));
            g.drawFittedText ("OSC " + juce::String (osc + 1) + TR (U8 (" \xc2\xb7 Table 1 \xe2\x86\x94 Table 2")), head.withTrimmedLeft (tw), juce::Justification::centredLeft, 1, 0.7f);
            g.setFont (Soft::font (12.0f, true));
            g.drawText ("TABLES", 16, 48, 200, 16, juce::Justification::centredLeft);
            g.drawText (TR (U8 ("R\xc3\x89GLAGES LI\xc3\x89S")), 16, 150, 200, 16, juce::Justification::centredLeft);
            Soft::inset (g, juce::Rectangle<float> (16.0f, 66.0f, (float) getWidth() - 32.0f, 72.0f), 14.0f, 3);
            Soft::inset (g, juce::Rectangle<float> (16.0f, 168.0f, (float) getWidth() - 32.0f, 104.0f), 14.0f, 3);
        }
        void resized() override
        {
            const int w = (getWidth() - 32 - 8) / 2;
            linked.setBounds (20, 70, w - 2, 64);
            indep.setBounds (24 + w, 70, w - 2, 64);
            const int cw = (getWidth() - 40) / 4;
            for (int i = 0; i < items.size(); ++i)
                items[i]->setBounds (20 + (i % 4) * cw, 172 + (i / 4) * 48, cw, 48);
            all.setBounds (16, 284, w, 34);
            none.setBounds (24 + w, 284, w, 34);
        }
    private:
        juce::String pre() const { return "o" + juce::String (osc + 1) + "_"; }
        int mask() const { return juce::roundToInt (proc.apvts.getRawParameterValue (pre() + "lkmask")->load()); }
        void set (bool on, int m)
        {
            proc.setTableLink (osc, on, m);
            sync();
            if (onChanged) onChanged();
        }
        void sync()
        {
            const bool on = proc.apvts.getRawParameterValue (pre() + "link")->load() > 0.5f;
            const int m = mask();
            if (on == shownOn && m == shownMask) return;
            shownOn = on; shownMask = m;
            linked.setToggleState (on, juce::dontSendNotification);
            indep.setToggleState (! on, juce::dontSendNotification);
            for (int i = 0; i < items.size(); ++i)
            {
                items[i]->setToggleState (((m >> i) & 1) != 0, juce::dontSendNotification);
                items[i]->setAlpha (on ? 1.0f : 0.5f);   // delie : les choix restent, en retrait
            }
            repaint();
        }
        void timerCallback() override { sync(); }   // automation, preset, annuler...
        AxoneProcessor& proc;
        int osc;
        std::function<void()> onChanged;
        bool shownOn = false;
        int shownMask = -1;
        Choice linked { TR (U8 ("Li\xc3\xa9" "es")), TR (U8 ("les coch\xc3\xa9s bougent ensemble")), 1 };
        Choice indep { TR (U8 ("Ind\xc3\xa9pendantes")), TR (U8 ("chaque table a les siens")), 0 };
        juce::OwnedArray<Choice> items;
        juce::TextButton all { TR ("Tout lier") }, none { TR ("Aucun") };
    };
}
