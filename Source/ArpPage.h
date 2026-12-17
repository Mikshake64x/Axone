#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxUi.h"

//==============================================================================
// 1.1.87 : page ARPEGIATEUR (meme principe que PATCH et STUDIO : elle prend la place de la zone de gauche).
// Les notes tenues au clavier sont rejouees pas a pas, transposees des degres de la gamme choisie.
// Gammes : flecheS < > et pastilles ; grille : une case par pas, les lignes portent le nom des notes de la gamme.
class ArpPage : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onClose;

    explicit ArpPage (AxoneProcessor& p) : proc (p), stepper { Stepper (p, "arp_rate", TR ("VITESSE")), Stepper (p, "arp_dir", TR ("SENS")),
                                                              Stepper (p, "arp_len", TR ("PAS")), Stepper (p, "arp_gate", TR (U8 ("DUR\xc3\x89" "E"))),
                                                              Stepper (p, "arp_swing", "SWING") }
    {
        setOpaque (true);
        closeX.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeX);
        onBtn.getProperties().set ("power", true);
        onBtn.setClickingTogglesState (true);
        onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "arp_on", onBtn);
        addAndMakeVisible (onBtn);
        for (auto& s : stepper) addAndMakeVisible (s);
        for (auto* b : { &scalePrev, &scaleNext, &rootPrev, &rootNext, &tempoMinus, &tempoPlus, &tapBtn }) addAndMakeVisible (b);
        scalePrev.onClick = [this] { stepScale (-1); };
        scaleNext.onClick = [this] { stepScale (1); };
        rootPrev.onClick = [this] { stepRoot (-1); };
        rootNext.onClick = [this] { stepRoot (1); };
        tempoMinus.onClick = [this] { setTempo (raw ("arp_tempo") - 1.0f); };
        tempoPlus.onClick = [this] { setTempo (raw ("arp_tempo") + 1.0f); };
        tapBtn.onClick = [this] { tap(); };
        tapBtn.setTooltip (TR (U8 ("Tape le tempo en rythme (version autonome)")));
        startTimerHz (30);
    }
    ~ArpPage() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        Soft::inset (g, getLocalBounds().toFloat().reduced (2.0f), 22.0f, 5);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (21.0f, true).withExtraKerningFactor (0.1f));
        g.drawText (TR (U8 ("ARP\xc3\x89GIATEUR")), 34, 18, 300, 34, juce::Justification::centredLeft);

        // tempo
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText ("TEMPO", tempoArea.getX(), tempoArea.getY() - 16, 120, 16, juce::Justification::centredLeft);
            Soft::inset (g, tempoVal.toFloat(), 11.0f, 3);
            g.setColour (standalone() ? Soft::ink : Soft::muted);
            g.setFont (Soft::mono (16.0f));
            const int bpm = standalone() ? juce::roundToInt (raw ("arp_tempo")) : juce::roundToInt ((float) proc.hostBpm.load());
            g.drawText (juce::String (bpm) + " BPM", tempoVal, juce::Justification::centred);
            if (! standalone())
            {
                g.setColour (Soft::muted);
                g.setFont (Soft::font (11.0f));
                g.drawText (TR (U8 ("tempo de l'h\xc3\xb4te")), tempoArea.getX(), tempoArea.getBottom() + 1, 230, 15, juce::Justification::centredLeft);
            }
        }

        // note qui joue
        {
            const int note = proc.arp.noteNow.load();
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText ("NOTE", readout.getX(), readout.getY() - 16, 80, 16, juce::Justification::centredLeft);
            Soft::inset (g, readout.toFloat(), 11.0f, 3);
            g.setColour (note >= 0 ? Soft::accent : Soft::muted);
            g.setFont (Soft::mono (16.0f));
            g.drawText (note >= 0 ? noteName (note) + "  " + (proc.arp.offsetNow.load() >= 0 ? "+" : "") + juce::String (proc.arp.offsetNow.load()) + " st" : juce::String (U8 ("\xe2\x80\x94")),
                        readout, juce::Justification::centred);
        }

        // gamme et tonique
        {
            const auto& sc = scaleNow();
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (TR ("GAMME"), scaleBox.getX(), scaleBox.getY() - 16, 120, 16, juce::Justification::centredLeft);
            g.drawText (TR ("TONIQUE"), rootBox.getX(), rootBox.getY() - 16, 120, 16, juce::Justification::centredLeft);
            Soft::inset (g, scaleBox.toFloat(), 12.0f, 3);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (18.0f, true));
            g.drawText (TR (juce::String::fromUTF8 (sc.name)), scaleBox.withTrimmedBottom (14), juce::Justification::centred);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (11.5f));
            juce::String notes;
            for (int d : sc.steps) notes << (notes.isEmpty() ? "" : "  ") << pitchClass (root() + d);
            g.drawFittedText (notes, scaleBox.withTrimmedTop (scaleBox.getHeight() - 20).reduced (8, 0), juce::Justification::centred, 1, 0.8f);
            Soft::inset (g, rootBox.toFloat(), 12.0f, 3);
            g.setColour (Soft::accent);
            g.setFont (Soft::font (22.0f, true));
            g.drawText (pitchClass (root()), rootBox, juce::Justification::centred);

            // toutes les gammes d'un coup
            const int cur = scaleIndex();
            for (int i = 0; i < (int) Params::arpScales().size(); ++i)
            {
                const auto r = chipRect (i).toFloat();
                if (i == cur) { g.setColour (Soft::accent); g.fillRoundedRectangle (r, 9.0f); }
                else Soft::raised (g, r, 9.0f, 3);
                g.setColour (i == cur ? (Soft::dark ? juce::Colour (0xff15172e) : juce::Colours::white) : Soft::ink);
                g.setFont (Soft::font (12.5f, true));
                g.drawFittedText (TR (juce::String::fromUTF8 (Params::arpScales()[(size_t) i].name)), r.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
            }
        }

        // grille des pas
        {
            const int step = proc.arp.stepNow.load(), len = juce::roundToInt (raw ("arp_len"));
            const auto& sc = scaleNow();
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (TR (U8 ("PAS \xc2\xb7 une case par pas, chaque ligne est une note de la gamme (la tonique en couleur)")), gridArea.getX(), gridArea.getY() - 20, gridArea.getWidth(), 16, juce::Justification::centredLeft);
            Soft::inset (g, gridArea.expanded (8.0f, 8.0f).toFloat(), 14.0f, 4);
            const float cw = cellW(), ch = cellH();
            for (int r = 0; r < Params::kArpRows; ++r)
            {
                const float y = gridArea.getY() + (float) (Params::kArpRows - 1 - r) * ch;
                const bool tonic = r % (int) sc.steps.size() == 0;
                g.setColour (tonic ? Soft::accent : Soft::muted);
                g.setFont (Soft::font (13.0f, true));
                g.drawText (noteName (48 + root() + Params::arpSemis (sc, r)), juce::Rectangle<float> (gridArea.getX() - 62.0f, y, 56.0f, ch), juce::Justification::centredRight);
                for (int c = 0; c < Params::kArpSteps; ++c)
                {
                    const auto cell = juce::Rectangle<float> (gridArea.getX() + (float) c * cw, y, cw, ch).reduced (2.0f);
                    const bool on = stepRow (c) == r, active = c < len;
                    g.setColour (on ? Soft::accent : tonic ? Soft::track.withAlpha (0.75f) : Soft::track.withAlpha (0.4f));
                    g.setOpacity (active ? 1.0f : 0.35f);
                    g.fillRoundedRectangle (cell, 5.0f);
                    g.setOpacity (1.0f);
                    if (step == c && active) { g.setColour (Soft::source (0)); g.drawRoundedRectangle (cell.expanded (1.0f), 5.0f, 2.0f); }
                }
            }
            // numeros de pas, vitesse de chaque pas
            g.setFont (Soft::font (11.0f));
            for (int c = 0; c < Params::kArpSteps; ++c)
            {
                g.setColour (c % 4 == 0 ? Soft::ink : Soft::muted);
                g.drawText (juce::String (c + 1), juce::Rectangle<float> (gridArea.getX() + (float) c * cw, gridArea.getBottom() + 2.0f, cw, 14.0f), juce::Justification::centred);
            }
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (TR (U8 ("V\xc3\x89LOCIT\xc3\x89")), velArea.getX(), velArea.getY() - 18, 200, 16, juce::Justification::centredLeft);
            Soft::inset (g, velArea.expanded (8.0f, 6.0f).toFloat(), 12.0f, 3);
            for (int c = 0; c < Params::kArpSteps; ++c)
            {
                const auto col = juce::Rectangle<float> (velArea.getX() + (float) c * cw + 3.0f, velArea.getY(), cw - 6.0f, velArea.getHeight());
                g.setColour (Soft::track.withAlpha (0.55f));
                g.fillRoundedRectangle (col, 5.0f);
                const float v = juce::jlimit (0.0f, 1.0f, raw ("arp_v" + juce::String (c + 1)));
                g.setColour (step == c ? Soft::source (0) : Soft::coral.withAlpha (c < len ? 1.0f : 0.35f));
                g.fillRoundedRectangle (col.withTop (col.getBottom() - col.getHeight() * v), 5.0f);
            }
        }
    }

    void resized() override
    {
        closeX.setBounds (getWidth() - 14 - 38, 12, 38, 38);
        const int x0 = 34;
        // ligne 1 : ON, tempo, reglages
        onBtn.setBounds (x0, 70, 92, 44);
        tempoArea = { x0 + 120, 88, 300, 30 };
        tempoMinus.setBounds (tempoArea.getX(), 84, 36, 36);
        tempoVal = { tempoArea.getX() + 40, 84, 108, 36 };
        tempoPlus.setBounds (tempoVal.getRight() + 4, 84, 36, 36);
        tapBtn.setBounds (tempoPlus.getRight() + 8, 84, 56, 36);
        tempoArea = { tempoArea.getX(), 84, tapBtn.getRight() - tempoArea.getX(), 36 };
        readout = { tapBtn.getRight() + 34, 84, 170, 36 };
        // ligne 2 : cinq reglages
        const int sw = (getWidth() - 2 * x0 - 4 * 10) / 5;
        for (int i = 0; i < 5; ++i) stepper[i].setBounds (x0 + i * (sw + 10), 148, sw, 44);
        // gamme : flèches, nom, tonique
        scalePrev.setBounds (x0, 226, 38, 44);
        scaleBox = { x0 + 44, 226, 330, 44 };
        scaleNext.setBounds (scaleBox.getRight() + 6, 226, 38, 44);
        rootPrev.setBounds (scaleNext.getRight() + 28, 226, 38, 44);
        rootBox = { rootPrev.getRight() + 6, 226, 80, 44 };
        rootNext.setBounds (rootBox.getRight() + 6, 226, 38, 44);
        chipsArea = { x0, 292, getWidth() - 2 * x0, 4 * 34 };
        // grille
        gridArea = { 34.0f + 64.0f, 292.0f + 4.0f * 34.0f + 56.0f, (float) getWidth() - 2.0f * 34.0f - 64.0f - 8.0f, 0.0f };
        gridArea.setHeight (juce::jmax (120.0f, (float) getHeight() - gridArea.getY() - 180.0f));
        velArea = { gridArea.getX(), gridArea.getBottom() + 44.0f, gridArea.getWidth(), juce::jmax (50.0f, (float) getHeight() - gridArea.getBottom() - 44.0f - 40.0f) };
    }

    void mouseDown (const juce::MouseEvent& e) override { dragging = 0; hit (e, true); }
    void mouseDrag (const juce::MouseEvent& e) override { hit (e, false); }
    void mouseUp (const juce::MouseEvent&) override { dragging = 0; }

private:
    //----------------------------------------------------------------------------
    // reglage a fleches : < valeur >
    class Stepper : public juce::Component
    {
    public:
        Stepper (AxoneProcessor& p, const juce::String& paramId, const juce::String& title) : proc (p), id (paramId), label (title)
        {
            prev.setButtonText ("<"); next.setButtonText (">");
            addAndMakeVisible (prev); addAndMakeVisible (next);
            prev.onClick = [this] { nudge (-1); };
            next.onClick = [this] { nudge (1); };
        }
        void resized() override { prev.setBounds (0, 16, 34, getHeight() - 16); next.setBounds (getWidth() - 34, 16, 34, getHeight() - 16); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (label, 0, 0, getWidth(), 15, juce::Justification::centredLeft);
            const auto r = juce::Rectangle<float> (38.0f, 16.0f, (float) getWidth() - 76.0f, (float) getHeight() - 16.0f);
            Soft::inset (g, r, 11.0f, 3);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (15.5f, true));
            if (auto* q = proc.apvts.getParameter (id)) g.drawFittedText (TR (q->getCurrentValueAsText()), r.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
        }
    private:
        void nudge (int d)
        {
            auto* q = proc.apvts.getParameter (id);
            if (q == nullptr) return;
            const auto& range = q->getNormalisableRange();
            const bool choice = dynamic_cast<juce::AudioParameterChoice*> (q) != nullptr, integer = dynamic_cast<juce::AudioParameterInt*> (q) != nullptr;
            float v = q->convertFrom0to1 (q->getValue());
            if (choice) { const int n = (int) range.end + 1; v = (float) (((int) std::lround (v) + d + n) % n); }
            else if (integer) v = juce::jlimit (range.start, range.end, std::round (v) + (float) d);
            else v = juce::jlimit (range.start, range.end, v + 0.05f * (float) d);
            q->beginChangeGesture();
            q->setValueNotifyingHost (q->convertTo0to1 (v));
            q->endChangeGesture();
            repaint();
        }
        AxoneProcessor& proc;
        juce::String id, label;
        juce::TextButton prev, next;
    };

    //----------------------------------------------------------------------------
    AxoneProcessor& proc;
    Stepper stepper[5];
    juce::TextButton onBtn { "ON" }, scalePrev { "<" }, scaleNext { ">" }, rootPrev { "<" }, rootNext { ">" }, tempoMinus { "-" }, tempoPlus { "+" }, tapBtn { "Tap" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    FxUi::CloseCross closeX;
    juce::Rectangle<int> tempoArea, tempoVal, readout, scaleBox, rootBox, chipsArea;
    juce::Rectangle<float> gridArea, velArea;
    int lastStep = -2, lastSig = 0, dragging = 0;
    juce::Array<juce::int64> taps;

    bool standalone() const { return proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone; }
    float raw (const juce::String& id) const { auto* a = proc.apvts.getRawParameterValue (id); return a != nullptr ? a->load() : 0.0f; }
    void setParam (const juce::String& id, float v)
    {
        if (auto* q = proc.apvts.getParameter (id))
        {
            const float nv = q->convertTo0to1 (v);
            if (std::abs (q->getValue() - nv) < 1.0e-6f) return;
            q->beginChangeGesture(); q->setValueNotifyingHost (nv); q->endChangeGesture();
        }
    }
    int scaleIndex() const { return juce::jlimit (0, (int) Params::arpScales().size() - 1, juce::roundToInt (raw ("arp_scale"))); }
    const Params::ArpScale& scaleNow() const { return Params::arpScales()[(size_t) scaleIndex()]; }
    int root() const { return juce::jlimit (0, 11, juce::roundToInt (raw ("arp_root"))); }
    int stepRow (int c) const { return juce::roundToInt (raw ("arp_s" + juce::String (c + 1))); }
    void stepScale (int d) { const int n = (int) Params::arpScales().size(); setParam ("arp_scale", (float) ((scaleIndex() + d + n) % n)); repaint(); }
    void stepRoot (int d) { setParam ("arp_root", (float) ((root() + d + 12) % 12)); repaint(); }
    void setTempo (float v) { if (standalone()) { setParam ("arp_tempo", juce::jlimit (40.0f, 240.0f, v)); repaint(); } }
    void tap()
    {
        if (! standalone()) return;
        const auto now = juce::Time::currentTimeMillis();
        while (! taps.isEmpty() && now - taps.getFirst() > 2500) taps.remove (0);
        taps.add (now);
        if (taps.size() > 1)
        {
            const double d = (double) (taps.getLast() - taps.getFirst()) / (double) (taps.size() - 1);
            setTempo ((float) juce::jlimit (40.0, 240.0, 60000.0 / juce::jmax (1.0, d)));
        }
    }
    static juce::String pitchClass (int n)
    {
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((n % 12) + 12) % 12];
    }
    static juce::String noteName (int midi) { return pitchClass (midi) + juce::String (midi / 12 - 2); }   // 60 = C3

    float cellW() const { return gridArea.getWidth() / (float) Params::kArpSteps; }
    float cellH() const { return gridArea.getHeight() / (float) Params::kArpRows; }
    juce::Rectangle<int> chipRect (int i) const
    {
        const int cols = 6, w = (chipsArea.getWidth() - (cols - 1) * 8) / cols;
        return { chipsArea.getX() + (i % cols) * (w + 8), chipsArea.getY() + (i / cols) * 34, w, 28 };
    }

    void hit (const juce::MouseEvent& e, bool down)
    {
        const auto p = e.position;
        if (down)
            for (int i = 0; i < (int) Params::arpScales().size(); ++i)
                if (chipRect (i).toFloat().contains (p)) { setParam ("arp_scale", (float) i); repaint(); return; }
        const float cw = cellW(), ch = cellH();
        if (gridArea.expanded (0.0f, 2.0f).contains (p) && (down || dragging == 1))
        {
            dragging = 1;
            const int c = juce::jlimit (0, Params::kArpSteps - 1, (int) ((p.x - gridArea.getX()) / cw));
            const int r = juce::jlimit (0, Params::kArpRows - 1, Params::kArpRows - 1 - (int) ((p.y - gridArea.getY()) / ch));
            const bool same = stepRow (c) == r;
            setParam ("arp_s" + juce::String (c + 1), same && down ? -1.0f : (float) r);   // clic sur la case allumee : silence
            repaint();
        }
        else if (velArea.expanded (0.0f, 6.0f).contains (p) && (down || dragging == 2))
        {
            dragging = 2;
            const int c = juce::jlimit (0, Params::kArpSteps - 1, (int) ((p.x - velArea.getX()) / cw));
            setParam ("arp_v" + juce::String (c + 1), juce::jlimit (0.05f, 1.0f, 1.0f - (p.y - velArea.getY()) / velArea.getHeight()));
            repaint();
        }
    }

    void timerCallback() override
    {
        if (! isShowing()) return;
        const int step = proc.arp.stepNow.load();
        int sig = juce::roundToInt (raw ("arp_on")) + 3 * juce::roundToInt (raw ("arp_scale")) + 97 * root() + 31 * juce::roundToInt (raw ("arp_len"));
        for (int c = 0; c < Params::kArpSteps; ++c) sig = sig * 31 + stepRow (c) + juce::roundToInt (raw ("arp_v" + juce::String (c + 1)) * 100.0f);
        sig += juce::roundToInt (raw ("arp_tempo")) + juce::roundToInt (raw ("arp_rate")) * 7 + juce::roundToInt (raw ("arp_dir")) * 13
             + juce::roundToInt (raw ("arp_gate") * 100.0f) + juce::roundToInt (raw ("arp_swing") * 100.0f) + (int) proc.hostBpm.load();
        if (step != lastStep || sig != lastSig)
        {
            lastStep = step; lastSig = sig;
            for (auto& s : stepper) s.repaint();
            repaint();
        }
    }
};
