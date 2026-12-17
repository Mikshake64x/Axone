#include "FastShadow.h"
#include "Widgets.h"
#include "AnalogFilters.h"
#include "PluginProcessor.h"
#include <complex>

//==============================================================================
void InsetView::drawBackground (juce::Graphics& g)
{
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! bgCache.isValid() || bgCache.getWidth() != juce::roundToInt (getWidth() * scale))
    {
        bgCache = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (getWidth() * scale)),
                               juce::jmax (1, juce::roundToInt (getHeight() * scale)), true);
        juce::Graphics ig (bgCache);
        ig.addTransform (juce::AffineTransform::scale (scale));
        ig.fillAll (Soft::bg);
        Soft::inset (ig, getLocalBounds().toFloat().reduced (1.0f), radius, 5);
    }
    g.drawImage (bgCache, getLocalBounds().toFloat());
}

//==============================================================================
namespace
{
    bool onPitch (const AxoneProcessor& p, int slot)
    {
        static const int tPitch = Params::modTargetIndex ("pitch");
        return slot >= 0 && p.engine.slots[(size_t) slot].target.load() == tPitch;
    }
    // quantite d'une modulation de PITCH en demi-tons ("+12", "-3,50")
    juce::String semitones (float amt)
    {
        const float st = amt * 72.0f, whole = std::round (st);
        const auto t = std::abs (st - whole) < 0.01f ? juce::String ((int) whole) : juce::String (st, 2).replaceCharacter ('.', ',');
        return (st > 0.005f ? "+" : "") + t;
    }
}

namespace
{
    juce::String shownValue (juce::RangedAudioParameter& prm, const juce::String& id)
    {
        auto v = prm.getCurrentValueAsText();
        if (Lang::current() != Lang::French && (id.endsWith ("pan") || id.endsWith ("pan2")))
            v = v.startsWith ("G ") ? "L " + v.substring (2) : v.startsWith ("D ") ? "R " + v.substring (2) : v;
        return TR (v);
    }
}

ModChip::ModChip (AxoneProcessor& p, int s, juce::String t) : slot (s), proc (p), target (std::move (t))
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    updateTip();
}

void ModChip::updateTip()
{
    const auto& sl = proc.engine.slots[(size_t) slot];
    const float a = sl.amt.load();
    const int pc = juce::roundToInt (a * 100.0f);
    juce::String reach;
    if (auto* k = dynamic_cast<ModKnob*> (getParentComponent())) reach = "  " + k->modValueText (slot, true);
    const auto amount = onPitch (proc, slot) ? semitones (a) + TR (" demi-tons") : (pc >= 0 ? "+" : "") + juce::String (pc) + " %";
    setTooltip (Soft::sourceName (sl.src.load()) + U8 (" \xe2\x86\x92 ") + target + " : " + amount
                + reach + TR (U8 ("  (tirer \xe2\x86\x95 : niveau \xc2\xb7 clic droit : r\xc3\xa9glages)")));
}

void ModChip::paint (juce::Graphics& g)
{
    const auto& sl = proc.engine.slots[(size_t) slot];
    const int src = sl.src.load();
    if (src < 0) return;
    // pastille : point de couleur, code de la source et niveau, lisibles (12 px)
    const float a = sl.amt.load();
    const bool bip = sl.bip.load();
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto col = Soft::source (src);
    // 1.1.75 : pastille pleine de la couleur de la source, code en 12,5 px, niveau en bas
    const float rad = r.getHeight() * 0.5f;
    g.setColour (col);
    g.fillRoundedRectangle (r, rad);
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.fillRoundedRectangle (r.getX() + 5.0f, r.getBottom() - 3.5f, r.getWidth() - 10.0f, 2.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.fillRoundedRectangle (r.getX() + 5.0f, r.getBottom() - 3.5f, (r.getWidth() - 10.0f) * std::abs (a), 2.0f, 1.0f);
    g.setColour (Soft::dark ? juce::Colour (0xff15172e) : juce::Colours::white);
    g.setFont (Soft::font (12.5f, true));
    g.drawFittedText (Soft::sourceCode (src), getLocalBounds().withTrimmedBottom (3), juce::Justification::centred, 1, 0.8f);   // meme taille partout ; un code trop long (M10) se resserre seulement
    juce::ignoreUnused (bip);
}

void ModChip::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    startAmt = proc.engine.slots[(size_t) slot].amt.load();
    dragging = true;
    if (auto* k = dynamic_cast<ModKnob*> (getParentComponent())) k->selectArc (slot);
    showOnKnob (true);
}

void ModChip::showOnKnob (bool on)
{
    if (auto* k = dynamic_cast<ModKnob*> (getParentComponent())) k->showModSlot (on ? slot : -1);
}

void ModChip::mouseUp (const juce::MouseEvent& e)
{
    dragging = false;
    showOnKnob (isMouseOver() && ! e.mods.isPopupMenu());
    updateTip();
}

void ModChip::mouseEnter (const juce::MouseEvent&) { showOnKnob (true); }
void ModChip::mouseExit (const juce::MouseEvent&)  { if (! dragging) showOnKnob (false); }

//==============================================================================
// Panneau d'une assignation : niveau, sens (unipolaire / bipolaire), inverser,
// remettre a 30 %, retirer. S'ouvre au clic droit sur une pastille.
namespace
{
    class SensButton : public juce::Button
    {
    public:
        SensButton (bool bipolar) : juce::Button (bipolar ? TR ("Bipolaire") : TR ("Unipolaire")), bip (bipolar) {}
        juce::Colour col;
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            const bool on = getToggleState();
            Soft::choiceFace (g, r, on, over);   // 1.1.36 : choisi = enfonce, les autres en relief
            const auto ink = on ? Soft::ink : Soft::muted;
            // petit schema : la ligne de base, la valeur du bouton, la plage modulee
            auto d = r.removeFromTop (r.getHeight() * 0.48f).reduced (r.getWidth() * 0.16f, 6.0f);
            const float y = d.getBottom() - 3.0f, cx = bip ? d.getCentreX() : d.getX() + d.getWidth() * 0.3f;
            g.setColour (Soft::track);
            g.drawLine (d.getX(), y, d.getRight(), y, 2.0f);
            g.setColour (col);
            g.drawLine (bip ? d.getX() + d.getWidth() * 0.18f : cx, y, d.getX() + d.getWidth() * 0.82f, y, 4.0f);
            g.setColour (ink);
            g.drawLine (cx, y - 7.0f, cx, y + 3.0f, 2.0f);
            g.setFont (Soft::font (13.0f, true));
            g.drawText (getName(), r.removeFromTop (17.0f), juce::Justification::centred);
            g.setColour (ink.withAlpha (0.8f));
            g.setFont (Soft::font (11.0f));
            g.drawText (bip ? TR (U8 ("autour du bouton")) : TR (U8 ("vers le haut")), r.removeFromTop (15.0f), juce::Justification::centred);
        }
    private:
        bool bip;
    };

    class ModPanel : public juce::Component, private juce::Timer
    {
    public:
        ModPanel (AxoneProcessor& p, int s, const juce::String& targetName) : proc (p), slot (s)
        {
            const int src = proc.engine.slots[(size_t) slot].src.load();
            col = Soft::source (src);
            title = Soft::sourceName (src);
            target = targetName;
            level.setSliderStyle (juce::Slider::LinearHorizontal);
            level.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            const bool pitch = onPitch (proc, slot);
            level.setRange (-1.0, 1.0, pitch ? 1.0 / 72.0 : 0.01);
            level.setDoubleClickReturnValue (true, pitch ? 12.0 / 72.0 : 0.3);
            level.getProperties().set ("fader", true);
            level.getProperties().set ("fromColour", (juce::int64) col.getARGB());
            level.getProperties().set ("toColour", (juce::int64) col.getARGB());
            level.onValueChange = [this] { proc.setModAmount (slot, (float) level.getValue()); sync(); };
            addAndMakeVisible (level);
            for (auto* b : { &uni, &bipo })
            {
                b->col = col;
                b->setClickingTogglesState (false);
                addAndMakeVisible (b);
            }
            uni.onClick = [this] { proc.setModBipolar (slot, false); sync(); };
            bipo.onClick = [this] { proc.setModBipolar (slot, true); sync(); };
            flip.onClick = [this] { proc.setModAmount (slot, -proc.engine.slots[(size_t) slot].amt.load()); sync(); };
            reset.onClick = [this] { proc.setModAmount (slot, onPitch (proc, slot) ? 12.0f / 72.0f : 0.3f); sync(); };
            if (pitch) reset.setButtonText (TR (U8 ("Remettre \xc3\xa0 +12")));
            remove.onClick = [this]
            {
                proc.removeMod (slot);
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            };
            // 1.1.35 : le niveau se tape aussi (Entree ou clic ailleurs : valider)
            value.setFont (Soft::mono (15.0f));
            value.setJustification (juce::Justification::centredRight);
            value.setInputRestrictions (8, "0123456789-+.,");
            value.setSelectAllWhenFocused (true);
            value.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            value.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            value.setColour (juce::TextEditor::focusedOutlineColourId, col.withAlpha (0.6f));
            value.setColour (juce::TextEditor::textColourId, col);
            value.setColour (juce::TextEditor::highlightColourId, col.withAlpha (0.25f));
            value.onReturnKey = [this] { commitValue(); };
            value.onFocusLost = [this] { commitValue(); };
            value.onEscapeKey = [this] { sync(); };
            addAndMakeVisible (value);
            remove.setButtonText (TR ("Retirer ") + title);
            remove.setColour (juce::TextButton::textColourOffId, Soft::coral);
            for (auto* b : { &flip, &reset, &remove }) addAndMakeVisible (b);
            sync();
            setSize (340, 300);
            startTimerHz (10);
        }
        ~ModPanel() override { stopTimer(); setLookAndFeel (nullptr); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (Soft::bg);
            auto r = getLocalBounds().reduced (16, 12);
            auto head = r.removeFromTop (26);
            g.setColour (col);
            g.fillEllipse (head.removeFromLeft (14).toFloat().withSizeKeepingCentre (12.0f, 12.0f));
            head.removeFromLeft (8);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (16.0f, true));
            g.drawText (title, head, juce::Justification::centredLeft);
            const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title)) + 8;
            g.setColour (Soft::muted);
            g.setFont (Soft::font (14.0f));
            g.drawFittedText (U8 ("\xe2\x86\x92 ") + target, head.withTrimmedLeft (tw), juce::Justification::centredLeft, 1, 0.7f);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (TR ("NIVEAU"), 16, 48, 120, 16, juce::Justification::centredLeft);
            g.drawText (TR ("SENS"), 16, 112, 120, 16, juce::Justification::centredLeft);
            g.setColour (col);
            g.setFont (Soft::mono (15.0f));
            g.drawText (onPitch (proc, slot) ? "st" : "%", getWidth() - 34, 66, 18, 30, juce::Justification::centredRight);
            Soft::inset (g, juce::Rectangle<float> ((float) getWidth() - 96.0f, 68.0f, 62.0f, 26.0f), 9.0f, 2);   // champ du niveau
            Soft::inset (g, juce::Rectangle<float> (16.0f, 132.0f, (float) getWidth() - 32.0f, 72.0f), 14.0f, 3);
        }
        void resized() override
        {
            level.setBounds (16, 66, getWidth() - 116, 30);
            value.setBounds (getWidth() - 94, 69, 58, 24);
            const int w = (getWidth() - 32 - 8) / 2;
            uni.setBounds (20, 136, w - 2, 64);
            bipo.setBounds (24 + w, 136, w - 2, 64);
            flip.setBounds (16, 214, w, 34);
            reset.setBounds (24 + w, 214, w, 34);
            remove.setBounds (16, 254, getWidth() - 32, 34);
        }
    private:
        void sync()
        {
            const auto& sl = proc.engine.slots[(size_t) slot];
            level.setValue (sl.amt.load(), juce::dontSendNotification);
            if (! value.hasKeyboardFocus (true))
            {
                const float a = sl.amt.load();
                const int pc = juce::roundToInt (a * 100.0f);
                value.setText (onPitch (proc, slot) ? semitones (a) : (pc > 0 ? "+" : "") + juce::String (pc), juce::dontSendNotification);
            }
            uni.setToggleState (! sl.bip.load(), juce::dontSendNotification);
            bipo.setToggleState (sl.bip.load(), juce::dontSendNotification);
            repaint();
        }
        // valeur tapee : en %, signe compris (-25 = inverse), bornee a +-100
        void commitValue()
        {
            auto t = value.getText().trim().replaceCharacter (',', '.');
            if (t.isNotEmpty() && t.containsAnyOf ("0123456789"))
                proc.setModAmount (slot, juce::jlimit (-1.0f, 1.0f, t.getFloatValue() / (onPitch (proc, slot) ? 72.0f : 100.0f)), true);
            sync();
        }
        void timerCallback() override
        {
            if (proc.engine.slots[(size_t) slot].src.load() < 0)
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        }
        AxoneProcessor& proc;
        int slot;
        juce::Colour col;
        juce::String title, target;
        juce::Slider level;
        juce::TextEditor value;
        SensButton uni { false }, bipo { true };
        juce::TextButton flip { TR (U8 ("Inverser \xc2\xb1")) }, reset { TR (U8 ("Remettre \xc3\xa0 30 %")) }, remove;
    };
}

void ModChip::showMenu()
{
    const auto& sl = proc.engine.slots[(size_t) slot];
    const int src = sl.src.load();
    if (src < 0) return;
    auto panel = std::make_unique<ModPanel> (proc, slot, target);
    panel->setLookAndFeel (&getLookAndFeel());
    juce::CallOutBox::launchAsynchronously (std::move (panel), getScreenBounds(), nullptr);
}

void ModChip::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    const bool fine = e.mods.isShiftDown();
    const float sens = onPitch (proc, slot) ? (fine ? 1500.0f : 360.0f) : (fine ? 600.0f : 150.0f);   // PITCH : 5 px par demi-ton
    proc.setModAmount (slot, startAmt - (float) e.getDistanceFromDragStartY() / sens, fine);
    updateTip();
    repaint();
    if (auto* p = getParentComponent()) p->repaint();
}

void ModChip::mouseDoubleClick (const juce::MouseEvent&) { proc.removeMod (slot); }

//==============================================================================
ModKnob::ModKnob (AxoneProcessor& p, const juce::String& id, const juce::String& lbl, int knobSize, bool horizontalFader)
    : proc (p), pid (id), label (lbl), knob (knobSize), fader (horizontalFader)
{
    target = Params::modTargetIndex (pid);
    pidx = proc.paramIndex (pid);
    param = proc.apvts.getParameter (pid);
    isPitch = pid == "pitch";

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (Soft::kStart, Soft::kEnd, true);
    slider.setMouseDragSensitivity (220);
    if (fader) { slider.setSliderStyle (juce::Slider::LinearHorizontal); slider.getProperties().set ("fader", true); }
    slider.getProperties().set ("bipolar", Params::isBipolar (pid));
    slider.setPopupMenuEnabled (false);
    addAndMakeVisible (slider);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, pid, slider);
    if (auto* prm = proc.apvts.getParameter (pid))
        slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    slider.onValueChange = [this] { repaint(); };
    slider.addMouseListener (this, false);
    refresh();
}

ModKnob::~ModKnob()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (&valueAway);
    slider.removeMouseListener (this);
}

// zone de la valeur : sous le nom (molette), ou a droite de TABLE 2 (fader)
juce::Rectangle<int> ModKnob::valueArea() const
{
    if (fader) return { slider.getRight() + 70, 0, 104, getHeight() };
    return { 0, knob + 3 + 17, getWidth(), 18 };
}

void ModKnob::beginValueEdit()
{
    if (param == nullptr) return;
    if (valueEdit == nullptr)
    {
        valueEdit = std::make_unique<juce::TextEditor>();
        valueEdit->setInputRestrictions (16);
        valueEdit->onReturnKey = [this] { endValueEdit (true); };
        valueEdit->onEscapeKey = [this] { endValueEdit (false); };
        valueEdit->onFocusLost = [this] { endValueEdit (true); };
        valueAway.onDown = [this] (const juce::MouseEvent& e)
        {
            auto* c = e.eventComponent;
            if (valueEdit != nullptr && c != valueEdit.get() && ! valueEdit->isParentOf (c)) endValueEdit (true);
        };
    }
    auto& ed = *valueEdit;
    ed.setFont (Soft::mono (14.0f));
    ed.setJustification (fader ? juce::Justification::centredLeft : juce::Justification::centred);
    ed.setColour (juce::TextEditor::backgroundColourId, Soft::insetBg);
    ed.setColour (juce::TextEditor::textColourId, Soft::ink);
    ed.setColour (juce::TextEditor::outlineColourId, Soft::accent);
    ed.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent);
    ed.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
    const auto a = valueArea();
    ed.setBounds (fader ? a.withSizeKeepingCentre (a.getWidth(), 22) : a.expanded (2, 1).getIntersection (getLocalBounds()));
    ed.setText (param->getCurrentValueAsText(), juce::dontSendNotification);
    editing = true;
    juce::Desktop::getInstance().removeGlobalMouseListener (&valueAway);
    // 1.1.48 : on ecoute les clics ailleurs APRES le clic qui ouvre la case. JUCE passe ce meme
    // clic aux ecouteurs globaux juste apres mouseDown : il comptait comme un clic ailleurs et
    // la case se refermait aussitot (seul l'ouverture directe des tests marchait).
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ModKnob> (this)]
    {
        if (safe != nullptr && safe->editing) juce::Desktop::getInstance().addGlobalMouseListener (&safe->valueAway);
    });
    addAndMakeVisible (ed);
    ed.toFront (true);
    ed.grabKeyboardFocus();
    ed.selectAll();
}

void ModKnob::endValueEdit (bool commit)
{
    if (! editing) return;
    editing = false;
    juce::Desktop::getInstance().removeGlobalMouseListener (&valueAway);
    float plain = 0.0f;
    if (commit && param != nullptr && valueEdit != nullptr && Params::valueFromTyped (*param, pid, valueEdit->getText(), plain))
    {
        const bool own = ! proc.isInGesture();   // Entree : un pas d'annulation a lui ; clic ailleurs : celui du clic
        if (own) proc.beginGesture();
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (plain));
        param->endChangeGesture();
        if (own) proc.endGesture();
    }
    juce::Component::SafePointer<ModKnob> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr && ! safe->editing && safe->valueEdit != nullptr) safe->valueEdit->setVisible (false); });
    repaint();
}

void ModKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    // 1.1.48 : double-clic sur le nom ou sur la valeur -> on tape un nombre
    // (macros : le double-clic sur le nom renomme toujours la macro)
    if (e.eventComponent != this || learn || editing) return;
    const bool onName = ! fader && e.y > knob && e.y < knob + 3 + 17;
    if (onName && onLabelDoubleClick) { onLabelDoubleClick(); return; }
    if (onName || valueArea().contains (e.getPosition())) beginValueEdit();
}

void ModKnob::refresh (bool force)
{
    // Lot 2 (audit) : liste des pastilles voulues ; si elle n'a pas change, on ne detruit et ne
    // recree rien (avant : les 140 molettes refaisaient leurs pastilles a chaque ajout / retrait).
    std::array<int, SynthEngine::kSlots> sig {};
    int n = 0;
    if (target >= 0)
        for (int i = 0; i < SynthEngine::kSlots; ++i)
        {
            const auto& s = proc.engine.slots[(size_t) i];
            const int src = s.src.load();
            if (src >= 0 && s.target.load() == target) sig[(size_t) n++] = i * 256 + src;
        }
    const bool same = n == (int) chipSig.size() && std::equal (sig.begin(), sig.begin() + n, chipSig.begin());
    if (same && ! force)
    {
        if (n > 0) { for (auto* c : chips) c->refreshTip(); repaint(); }   // niveau ou sens ont pu changer
        return;
    }
    chipSig.assign (sig.begin(), sig.begin() + n);
    chips.clear();
    if (target >= 0)
        for (int i = 0; i < SynthEngine::kSlots; ++i)
        {
            const auto& s = proc.engine.slots[(size_t) i];
            if (s.src.load() >= 0 && s.target.load() == target)
                addAndMakeVisible (chips.add (new ModChip (proc, i, Params::displayName (pid))));
        }
    juce::String tip = label;
    if (target >= 0) tip << TR (U8 ("  \xe2\x80\x94 glisse un onglet ENV/LFO ici pour moduler"));
    tip << TR (U8 ("  \xe2\x80\x94 clic droit : MIDI Learn"));
    setTooltip (tip);
    resized();
    repaint();
}

void ModKnob::setLearnMode (bool on)
{
    learn = on;
    slider.setInterceptsMouseClicks (! on, ! on);
    repaint();
}

void ModKnob::resized()
{
    if (fader)
    {
        // [TABLE 1] ----o---- [TABLE 2] [MORPH 40 %] [pastilles]
        const int cw = 22, gap = 3, n = chips.size();
        const int chipsW = n > 0 ? n * (cw + gap) + 4 : 0;
        const int x0 = 70, x1 = getWidth() - 70 - 104 - chipsW;
        slider.setBounds (x0, 0, juce::jmax (40, x1 - x0), getHeight());
        int cx = getWidth() - chipsW + 4;
        for (auto* c : chips) { c->setBounds (cx, (getHeight() - cw) / 2, cw, cw); cx += cw + gap; }
        return;
    }
    const int x = (getWidth() - knob) / 2;
    slider.setBounds (x, 2, knob, knob);
    // 1.1.62 (option C) : codes seuls (E1, L2, M10...), largeur fixe, sur deux lignes au besoin ;
    // la petite barre de chaque pastille montre son niveau
    const int gap = 3, n = chips.size();
    if (n == 0) return;
    int cw = 30;
    int perRow = juce::jmax (1, (getWidth() - 4 + gap) / (cw + gap));
    if (oneRowChips && n <= 3)   // 1.1.85 : filtres et Biband seulement : jusqu'a 3 pastilles sur une ligne (la 3e ne sort plus du cadre)
    {
        perRow = n;
        cw = juce::jlimit (22, 30, (getWidth() - 4 - (n - 1) * gap) / n);
    }
    else if (n > 2 * perRow)   // beaucoup d'assignations : pastilles plus etroites, toujours deux lignes
    {
        perRow = (n + 1) / 2;
        cw = juce::jmax (18, (getWidth() - 4 - (perRow - 1) * gap) / perRow);
    }
    chipRows = (n + perRow - 1) / perRow;
    for (int i = 0; i < n; ++i)
    {
        const int row = i / perRow, inRow = juce::jmin (perRow, n - row * perRow), col = i % perRow;
        const int rowW = inRow * cw + (inRow - 1) * gap;
        chips[i]->setBounds ((getWidth() - rowW) / 2 + col * (cw + gap), knob + kChipY + row * (kChipH + kChipGap), cw, kChipH);
    }
}

// 1.1.85 : zone vraiment utilisee par la molette (potard, nom, valeur, rangees de pastilles), bornee
// par le parent : le cadre pointillé / surlignage ne deborde plus sur la fonction voisine.
juce::Rectangle<int> ModKnob::frameBounds() const
{
    auto r = getLocalBounds();
    if (fader) return r;
    const int rows = chips.isEmpty() ? 0 : juce::jmax (1, chipRows);
    const int h = knob + kChipY + (rows > 0 ? rows * kChipH + (rows - 1) * kChipGap + 3 : 3);
    r = r.withHeight (juce::jmin (r.getHeight(), h));
    if (auto* par = getParentComponent())
        r = r.getIntersection (par->getLocalBounds().translated (-getX(), -getY()));
    return r;
}

bool ModKnob::hitTest (int x, int y)
{
    if (fader || y < knob + kChipY) return true;
    for (auto* c : chips) if (c->getBounds().contains (x, y)) return true;
    return false;
}

void ModKnob::paint (juce::Graphics& g)
{
    if (fader)
    {
        const auto sb = slider.getBounds();
        g.setFont (Soft::font (12.5f, true));
        g.setColour (leftColour);
        g.drawText ("TABLE 1", 0, 0, sb.getX() - 6, getHeight(), juce::Justification::centredLeft);
        g.setColour (rightColour);
        g.drawText ("TABLE 2", sb.getRight() + 6, 0, 64, getHeight(), juce::Justification::centredLeft);
        juce::String val;
        if (auto* prm = proc.apvts.getParameter (pid)) val = label + " " + shownValue (*prm, pid);
        juce::Colour col = Soft::coral;
        const int ms = shownSlot;
        const int src = ms >= 0 ? proc.engine.slots[(size_t) ms].src.load() : -1;
        if (src >= 0 && proc.engine.slots[(size_t) ms].target.load() == target) { val = Soft::sourceCode (src) + U8 (" \xe2\x86\x92 ") + modValueText (ms, false); col = Soft::source (src); }
        g.setColour (col);
        g.setFont (Soft::mono (13.0f));
        g.drawFittedText (val, sb.getRight() + 70, 0, 104, getHeight(), juce::Justification::centredLeft, 1, 0.7f);
        return;
    }
    const int y = knob + 3;
    juce::String val;
    if (auto* prm = proc.apvts.getParameter (pid)) val = shownValue (*prm, pid);
    juce::String top = label;
    juce::Colour topCol = Soft::muted, valCol = Soft::ink;
    const int ms = shownSlot;
    const int src = ms >= 0 ? proc.engine.slots[(size_t) ms].src.load() : -1;
    if (src >= 0 && proc.engine.slots[(size_t) ms].target.load() == target)
    {
        // valeur atteinte par la modulation, dans la couleur de la source
        top = Soft::sourceCode (src) + U8 (" \xe2\x86\x92");
        topCol = valCol = Soft::source (src);
        val = modValueText (ms, false);
    }
    g.setColour (topCol);
    g.setFont (Soft::font (labelSize, true));
    g.drawFittedText (top, 0, y, getWidth(), 17, juce::Justification::centred, 1, 0.72f);
    g.setColour (valCol);
    g.setFont (Soft::mono (14.0f));
    g.drawFittedText (val, 0, y + 17, getWidth(), 18, juce::Justification::centred, 1, 0.7f);
}

// Valeur du parametre quand la source est au maximum (ENV, macro : 0 -> 1)
// ou aux deux extremes (LFO : -1 -> +1), avec le texte du parametre (ct, st, Hz...).
void ModKnob::tickLive (const float* mods)
{
    float v = -1.0f;
    // isPitch : la molette de pitch du clavier pilote le pitch general : on la voit ici
    if (target >= 0 && (! chips.isEmpty() || isPitch) && isShowing())
        if (auto* prm = param)
        {
            // 1.1.88 : la bille suit l'assignation choisie (pastille cliquee, sinon la plus recente), seule, dans sa course ;
            // avant : la somme de toutes, dans la couleur de la premiere
            const int sl = arcSlotNow();
            const float base = sl >= 0 ? proc.engine.previewSlot (sl)
                                       : mods != nullptr ? proc.engine.previewFrom (target, mods) : proc.engine.previewValue (target);
            const float plain = base + (isPitch ? proc.engine.wheelDisp.load() : 0.0f);
            v = juce::jlimit (0.0f, 1.0f, prm->convertTo0to1 (plain));
            if (std::abs (v - prm->getValue()) < 0.004f) v = -1.0f;   // rien ne module (ENV seules, macro a 0)
        }
    if ((v < 0.0f) != (liveShown < 0.0f) || std::abs (v - liveShown) > 0.003f) { liveShown = v; repaint(); }
}

int ModKnob::arcSlotNow() const
{
    for (auto* ch : chips) if (ch->slot == arcSlot) return arcSlot;
    return chips.isEmpty() ? -1 : chips.getLast()->slot;
}

juce::String ModKnob::modValueText (int s, bool full) const
{
    auto* prm = proc.apvts.getParameter (pid);
    if (prm == nullptr || s < 0) return {};
    const auto& sl = proc.engine.slots[(size_t) s];
    const int src = sl.src.load();
    const float base = prm->getValue(), a = sl.amt.load();
    auto txt = [prm] (float v) { return prm->getText (juce::jlimit (0.0f, 1.0f, v), 0).trim(); };
    juce::ignoreUnused (src);
    const bool bip = sl.bip.load();
    if (bip) return (full ? TR (U8 ("de ")) : juce::String()) + txt (base - a) + (full ? U8 (" \xc3\xa0 ") : juce::String (" / ")) + txt (base + a);
    return (full ? TR (U8 ("jusqu'\xc3\xa0 ")) : juce::String()) + txt (base + a);
}

void ModKnob::paintOverChildren (juce::Graphics& g)
{
    if (fader)
    {
        // plage de modulation : un trait par source au-dessus du rail
        const auto sb = slider.getBounds().toFloat().reduced (12.0f, 0.0f);
        const float pos = (float) slider.valueToProportionOfLength (slider.getValue());
        int k = 0;
        for (auto* chip : chips)
        {
            const auto& s = proc.engine.slots[(size_t) chip->slot];
            const int src = s.src.load();
            if (src < 0) continue;
            const float a = s.amt.load();
            const bool bip = s.bip.load();
            const float lo = juce::jlimit (0.0f, 1.0f, bip ? pos - std::abs (a) : juce::jmin (pos, pos + a));
            const float hi = juce::jlimit (0.0f, 1.0f, bip ? pos + std::abs (a) : juce::jmax (pos, pos + a));
            const float y = sb.getY() + 3.0f + 3.0f * (float) k;
            g.setColour (Soft::source (src));
            g.fillRoundedRectangle (sb.getX() + lo * sb.getWidth(), y, juce::jmax (2.0f, (hi - lo) * sb.getWidth()), 2.2f, 1.1f);
            ++k;
        }
        if (liveShown >= 0.0f)
        {
            const float x = sb.getX() + liveShown * sb.getWidth();
            g.setColour (Soft::ink.withAlpha (0.8f));
            g.fillRoundedRectangle (x - 1.5f, sb.getCentreY() - 9.0f, 3.0f, 18.0f, 1.5f);
        }
        if (hover)
        {
            g.setColour (Soft::accent.withAlpha (0.15f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        }
        return;
    }
    const auto c = slider.getBounds().toFloat().getCentre();
    // 1.1.85 : un seul arc, celui de la source touchee ou survolee, a un rayon qui tient dans le
    // cadre du composant (avant : jusqu'a 3 anneaux empiles, coupes en haut et sur les cotes)
    const float r0 = (float) knob * 0.5f + 0.5f;
    const float pos = (float) slider.valueToProportionOfLength (slider.getValue());
    const int arc = arcSlotNow();   // la source choisie d'un clic (sinon la plus recente) : son arc reste affiche
    if (arc >= 0)
    {
        const auto& s = proc.engine.slots[(size_t) arc];
        const int src = s.src.load();
        if (src >= 0 && s.target.load() == target)
        {
            const float a = s.amt.load();
            // bipolaire : l'arc part des deux cotes de la valeur du bouton
            const float p0 = s.bip.load() ? juce::jlimit (0.0f, 1.0f, pos - std::abs (a)) : pos;
            const float p1 = juce::jlimit (0.0f, 1.0f, s.bip.load() ? pos + std::abs (a) : pos + a);
            const float a0 = Soft::kStart + p0 * (Soft::kEnd - Soft::kStart);
            const float a1 = Soft::kStart + p1 * (Soft::kEnd - Soft::kStart);
            if (std::abs (a1 - a0) > 0.01f)
            {
                g.setColour (Soft::source (src));
                g.strokePath (Soft::arcPath (c, r0, a0, a1),
                              juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
    }

    {   // pastille d'une macro survolee : les molettes qu'elle pilote sont surlignees (1.1.36)
        const int hs = proc.uiHighlightSrc.load();
        bool mine = false;
        if (hs >= 0) for (auto* ch : chips) mine |= proc.engine.slots[(size_t) ch->slot].src.load() == hs;
        if (mine)
        {
            const auto hc = Soft::source (hs);
            g.setColour (hc.withAlpha (0.10f));
            g.fillRoundedRectangle (frameBounds().toFloat().reduced (1.0f), 12.0f);
            g.setColour (hc);
            g.drawRoundedRectangle (frameBounds().toFloat().reduced (1.5f), 12.0f, 2.0f);
        }
    }
    if (liveShown >= 0.0f)
    {
        // valeur jouee en ce moment (macros, LFO) : une bille sur la couronne
        const float a = Soft::kStart + liveShown * (Soft::kEnd - Soft::kStart);
        const juce::Point<float> p (c.x + std::sin (a) * (r0 - 3.0f), c.y - std::cos (a) * (r0 - 3.0f));   // 1.1.85 : la bille reste dans le cadre
        const int sl = arcSlotNow();
        const int src0 = sl < 0 ? -1 : proc.engine.slots[(size_t) sl].src.load();
        g.setColour (src0 >= 0 ? Soft::source (src0) : Soft::accent);
        g.fillEllipse (p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f);
        g.setColour (Soft::bg);
        g.fillEllipse (p.x - 1.8f, p.y - 1.8f, 3.6f, 3.6f);
    }

    const int cc = proc.ccFor (pidx);
    if (cc >= 0)
    {
        auto b = juce::Rectangle<float> ((float) getWidth() - 34.0f, 0.0f, 32.0f, 13.0f);
        g.setColour (Soft::ink);
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (juce::Colours::white);
        g.setFont (Soft::font (10.5f, true));
        g.drawText ("CC " + juce::String (cc), b, juce::Justification::centred);
    }

    if (hover || learn)
    {
        const bool waiting = learn && proc.learnParam.load() == pidx;
        g.setColour (hover ? Soft::muted : waiting ? Soft::source (3) : Soft::source (3).withAlpha (0.45f));
        const float dash[] { 4.0f, 3.0f };
        const auto fb = frameBounds().toFloat().reduced (1.0f);   // 1.1.85 : le cadre reste dans la zone du parametre
        juce::Path p;
        p.addRoundedRectangle (fb, 12.0f);
        juce::Path d;
        juce::PathStrokeType (waiting ? 2.0f : 1.3f).createDashedStroke (d, p, dash, 2);
        g.fillPath (d);
        if (waiting)
        {
            g.setColour (Soft::source (3).withAlpha (0.08f));
            g.fillRoundedRectangle (fb, 12.0f);
        }
    }
}

void ModKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    if (learn && e.eventComponent == this)
    {
        proc.learnParam.store (proc.learnParam.load() == pidx ? -1 : pidx);
        if (auto* p = getParentComponent()) p->repaint();
        repaint();
        return;
    }
    // 1.1.48 : plus de simple clic sur la valeur (genant) : la saisie s'ouvre au double-clic
}

void ModKnob::showMenu()
{
    juce::PopupMenu m;
    const int cc = proc.ccFor (pidx);
    m.addSectionHeader (label);
    m.addItem (1, "MIDI Learn");
    m.addItem (2, cc >= 0 ? TR ("Oublier le CC ") + juce::String (cc) : juce::String (TR ("Aucun CC")), cc >= 0);
    if (target >= 0 && ! chips.isEmpty())
    {
        m.addSeparator();
        for (auto* c : chips)
        {
            const int src = proc.engine.slots[(size_t) c->slot].src.load();
            if (src >= 0) m.addItem (100 + c->slot, TR ("Retirer ") + Soft::sourceName (src));
        }
        if (chips.size() > 1) m.addItem (3, TR ("Retirer toutes les modulations"));
    }
    juce::Component::SafePointer<ModKnob> safe (this);
    auto& p = proc;
    m.setLookAndFeel (&getLookAndFeel());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, &p] (int r)
    {
        if (r >= 100) { p.removeMod (r - 100); return; }
        if (safe == nullptr) return;
        if (r == 1) { p.learnParam.store (safe->pidx); safe->learn = true; safe->repaint(); }
        if (r == 2) p.clearCc (safe->pidx);
        if (r == 3) p.clearModsFor (safe->target);
    });
}

bool ModKnob::isInterestedInDragSource (const SourceDetails& d)
{
    return target >= 0 && d.description.toString().startsWith ("mod:");
}

void ModKnob::itemDropped (const SourceDetails& d)
{
    hover = false;
    const int src = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue();
    static const int tPitch = Params::modTargetIndex ("pitch");
    proc.addMod (src, target, target == tPitch ? 12.0f / 72.0f : 0.3f, 0);   // PITCH : une octave   // nouvelle assignation : unipolaire (choix de l'utilisateur)
    arcSlot = -1;   // 1.1.85 : la nouvelle assignation (la plus recente) montre son arc
    repaint();
}

//==============================================================================
WaveView::WaveView (AxoneProcessor& p, int o) : proc (p), osc (o) { radius = 16.0f; }

bool WaveView::needsRepaint()
{
    const auto* t = proc.getTable (osc);
    const bool live = proc.engine.activeVoices.load() > 0;
    const float pos = live ? proc.engine.dispPos[osc].load() : proc.apvts.getRawParameterValue (osc == 0 ? "o1_pos" : "o2_pos")->load();
    const float bend = live ? proc.engine.dispBend[osc].load() : proc.apvts.getRawParameterValue (osc == 0 ? "o1_bend" : "o2_bend")->load();
    if (t == lastTable && std::abs (pos - lastPos) < 0.002f && std::abs (bend - lastBend) < 0.002f) return false;
    lastTable = t; lastPos = pos; lastBend = bend;
    return true;
}

void WaveView::paint (juce::Graphics& g)
{
    drawBackground (g);
    const auto* t = proc.getTable (osc);
    if (t == nullptr) return;
    const float W = (float) getWidth(), H = (float) getHeight();
    const int nf = t->numFrames;
    const int shown = juce::jmin (nf, 22);
    const float pos = juce::jlimit (0.0f, 1.0f, lastPos < 0 ? 0.0f : lastPos);
    const float bend = juce::jlimit (-1.0f, 1.0f, lastBend < -2 ? 0.0f : lastBend);
    const float k = std::exp (-bend * 3.0f);
    const int pts = 110;

    auto frameY = [&] (int f, float x) -> float
    {
        const float* d = t->rawFrame (f);
        const float idx = x * (float) Wavetable::N;
        const int i0 = juce::jlimit (0, Wavetable::N - 1, (int) idx);
        const float fr = idx - (float) i0;
        return d[i0] + fr * (d[(i0 + 1) % Wavetable::N] - d[i0]);
    };

    const float x0 = W * 0.05f, wLen = W * 0.58f, dx = W * 0.32f, y0 = H * 0.80f, dy = H * 0.52f, amp = H * 0.12f;
    for (int s = shown - 1; s >= 0; --s)
    {
        const int f = shown == 1 ? 0 : juce::roundToInt ((float) s * (float) (nf - 1) / (float) (shown - 1));
        const float depth = shown == 1 ? 0.0f : (float) s / (float) (shown - 1);
        juce::Path p;
        for (int i = 0; i <= pts; ++i)
        {
            const float x = (float) i / (float) pts;
            const float px = x0 + depth * dx + x * wLen, py = y0 - depth * dy - frameY (f, juce::jmin (x, 0.9999f)) * amp;
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (juce::Colour (0xff8a91a6).withAlpha (0.25f + 0.45f * (1.0f - depth)));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    // frame courante (interpolee) avec le bend
    {
        const float fp = pos * (float) (nf - 1);
        const int f0 = (int) fp, f1 = juce::jmin (nf - 1, f0 + 1);
        const float ff = fp - (float) f0;
        juce::Path p;
        for (int i = 0; i <= pts * 2; ++i)
        {
            float x = (float) i / (float) (pts * 2);
            x = juce::jmin (x, 0.9999f);
            const float xb = k != 1.0f ? x / (x + k * (1.0f - x)) : x;
            const float v = frameY (f0, xb) + ff * (frameY (f1, xb) - frameY (f0, xb));
            const float px = x0 + pos * dx + x * wLen, py = y0 - pos * dy - v * amp;
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour ((osc == 0 ? Soft::accent : Soft::coral).withAlpha (0.18f));
        g.strokePath (p, juce::PathStrokeType (6.0f));
        g.setColour (osc == 0 ? Soft::accent : Soft::coral);
        g.strokePath (p, juce::PathStrokeType (2.2f));
    }

    g.setColour (Soft::muted);
    g.setFont (Soft::mono (12.0f));
    g.setFont (Soft::font (12.0f));
    auto hint = juce::Rectangle<float> (W - 150.0f, H - 24.0f, 138.0f, 17.0f);
    g.setColour (dropHover ? Soft::accent : Soft::muted.withAlpha (0.8f));
    const float dash[] { 3.0f, 3.0f };
    juce::Path hp; hp.addRoundedRectangle (hint, 8.0f);
    juce::Path dp; juce::PathStrokeType (1.0f).createDashedStroke (dp, hp, dash, 2);
    g.fillPath (dp);
    g.drawText (dropHover ? TR (U8 ("l\xc3\xa2" "che le .wav")) : TR (U8 ("ou glisse un .wav ici")), hint, juce::Justification::centred);
    if (dropHover)
    {
        g.setColour (Soft::accent.withAlpha (0.08f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), radius);
    }
}

bool WaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files) if (f.endsWithIgnoreCase (".wav")) return true;
    return false;
}

void WaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".wav"))
        {
            if (onFileDropped) onFileDropped (juce::File (f));
            break;
        }
    repaint();
}

//==============================================================================
bool UniView::needsRepaint()
{
    static const char* ids[] { "u_voices", "u_detune", "u_width", "u_cut", "u_mix", "u_mono", "u_phase" };
    if (raw[0] == nullptr)
        for (size_t i = 0; i < raw.size(); ++i) raw[i] = proc.apvts.getRawParameterValue (ids[i]);
    std::array<juce::int64, 7> k;
    for (size_t i = 0; i < raw.size(); ++i) k[i] = std::llround ((double) raw[i]->load() * 1000.0);
    if (k == key) return false;
    key = k;
    return true;
}

void UniView::paint (juce::Graphics& g)
{
    drawBackground (g);
    auto rv = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const int n = juce::jlimit (1, 16, (int) rv ("u_voices"));
    const float det = rv ("u_detune"), width = rv ("u_width"), cut = rv ("u_cut"), mix = rv ("u_mix"), spread = rv ("u_phase");
    const bool mono = rv ("u_mono") > 0.5f;
    auto area = getLocalBounds().toFloat().reduced (8.0f);
    const float H = area.getHeight(), cy = area.getCentreY(), W = area.getWidth();
    const float cycles = 4.0f;      // cycles sur toute la largeur
    const float amp = H * 0.26f;
    auto X = [&] (float u) { return area.getX() + u * W; };

    float xsN = 0.0f;   // position de la coupure (0..1)
    if (mono)
    {
        const float t = std::log (cut / 30.0f) / std::log (600.0f / 30.0f);
        xsN = 0.16f + 0.26f * t;
        // zone mono : aplat clair en theme clair, voile teinte en theme sombre
        g.setColour (Soft::dark ? Soft::accent.withAlpha (0.16f) : juce::Colour (0xffd2d7e8));
        g.fillRoundedRectangle (area.withRight (X (xsN)), 10.0f);
        if (Soft::dark)
        {
            g.setColour (Soft::accent.withAlpha (0.35f));
            g.drawRoundedRectangle (area.withRight (X (xsN)).reduced (0.5f), 10.0f, 1.0f);
        }
        juce::Path m;
        for (int i = 0; i <= 80; ++i)
        {
            const float u = xsN * (float) i / 80.0f;
            const float py = cy - std::sin (juce::MathConstants<float>::twoPi * u * cycles) * amp;
            if (i == 0) m.startNewSubPath (X (u), py); else m.lineTo (X (u), py);
        }
        g.setColour (Soft::ink);
        g.strokePath (m, juce::PathStrokeType (2.0f));
        // 1.1.48 : plus de trait rouge pointille, la poignee est dessinee par-dessus les voix
    }

    // Une trace par voix : elles partent toutes de la phase de la trace mono a
    // la coupure (raccord), puis s'ecartent avec le desaccord et la largeur.
    juce::Random rnd (1234);
    for (int j = 0; j < n; ++j)
    {
        const float sp = n == 1 ? 0.0f : (float) j / (float) (n - 1) * 2.0f - 1.0f;
        const float rate = cycles * (1.0f + sp * det / 100.0f * 0.35f);
        const float off = spread * rnd.nextFloat();
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float u = xsN + (1.0f - xsN) * (float) i / 120.0f;
            const float d = (u - xsN) / juce::jmax (0.001f, 1.0f - xsN);
            const float phase = xsN * cycles + (u - xsN) * rate + off;
            const float yo = sp * width * H * 0.16f * d;
            const float py = cy + yo - std::sin (juce::MathConstants<float>::twoPi * phase) * amp;
            if (i == 0) p.startNewSubPath (X (u), py); else p.lineTo (X (u), py);
        }
        const float alpha = n == 1 ? 0.95f : juce::jmap (mix, 0.25f, 0.75f);
        g.setColour ((n == 1 ? Soft::ink : Soft::accent).withAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (n == 1 ? 2.0f : 1.2f));
    }

    g.setFont (Soft::font (12.0f, true));
    g.setColour (Soft::ink);
    if (mono) g.drawText ("Mono", (int) area.getX() + 8, (int) area.getBottom() - 19, 70, 16, juce::Justification::left);   // en bas : pas sur la courbe
    const juce::String vtxt = n == 1 ? juce::String (TR ("1 voix")) : U8 ("\xc3\x97 ") + juce::String (n) + TR (" voix");
    g.drawText (vtxt, (int) area.getRight() - 110, (int) area.getY() + 3, 104, 16, juce::Justification::right);
    if (mono)
    {
        // 1.1.48 (poignee A) : trait fin violet, poignee ronde au milieu (halo au survol),
        // frequence dans une bulle en bas qui suit la poignee ("Mono" reste en bas a gauche)
        const float x = X (xsN);
        const bool active = hot || dragging;
        g.setColour (Soft::accent.withAlpha (0.9f));
        g.drawLine (x, area.getY() + 2.0f, x, area.getBottom() - 2.0f, active ? 2.2f : 1.5f);
        if (active)
        {
            g.setColour (Soft::accent.withAlpha (0.18f));
            g.fillEllipse (x - 9.0f, cy - 9.0f, 18.0f, 18.0f);
        }
        g.setColour (Soft::dark ? juce::Colour (0xff2b313b) : juce::Colour (0xfff4f6f9));
        g.fillEllipse (x - 5.5f, cy - 5.5f, 11.0f, 11.0f);
        g.setColour (Soft::accent);
        g.drawEllipse (x - 5.5f, cy - 5.5f, 11.0f, 11.0f, 2.0f);
        g.fillEllipse (x - 1.8f, cy - 1.8f, 3.6f, 3.6f);
        if (! editing)
        {
            const auto pill = pillArea (x);
            g.setColour (Soft::dark ? Soft::accent.darker (0.45f) : Soft::accent);   // sombre : texte blanc lisible
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (juce::Colours::white);
            g.setFont (Soft::mono (12.0f).boldened());
            g.drawText (juce::String (juce::roundToInt (cut)) + " Hz", pill, juce::Justification::centred);
        }
    }
}

UniView::~UniView()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (&away);
}

bool UniView::monoOn() const { return proc.apvts.getRawParameterValue ("u_mono")->load() > 0.5f; }

float UniView::cutX() const
{
    const auto a = plotArea();
    const float cut = proc.apvts.getRawParameterValue ("u_cut")->load();
    const float t = juce::jlimit (0.0f, 1.0f, std::log (cut / 30.0f) / std::log (600.0f / 30.0f));
    return a.getX() + (0.16f + 0.26f * t) * a.getWidth();   // meme repere que paint()
}

float UniView::cutFromX (float x) const
{
    const auto a = plotArea();
    const float u = (x - a.getX()) / juce::jmax (1.0f, a.getWidth());
    const float t = juce::jlimit (0.0f, 1.0f, (u - 0.16f) / 0.26f);
    return 30.0f * std::pow (20.0f, t);
}

juce::Rectangle<float> UniView::pillArea (float x) const
{
    const auto a = plotArea();
    const float w = 58.0f, h = 16.0f;
    // jamais sur "Mono" (en bas a gauche), toujours dans le cadre
    const float monoRight = a.getX() + 8.0f + juce::GlyphArrangement::getStringWidth (Soft::font (12.0f, true), "Mono") + 6.0f;
    const float left = juce::jlimit (monoRight, a.getRight() - w - 2.0f, x - w * 0.5f);
    return { left, a.getBottom() - h - 2.0f, w, h };
}

bool UniView::nearHandle (juce::Point<float> p) const
{
    if (! monoOn()) return false;
    const float x = cutX();
    return std::abs (p.x - x) <= 9.0f || pillArea (x).expanded (2.0f).contains (p);
}

void UniView::mouseMove (const juce::MouseEvent& e) { if (! dragging) setHot (nearHandle (e.position)); }
void UniView::mouseExit (const juce::MouseEvent&)  { if (! dragging) setHot (false); }

void UniView::mouseDown (const juce::MouseEvent& e)
{
    if (editing || ! nearHandle (e.position)) return;
    dragging = true;
    if (auto* p = proc.apvts.getParameter ("u_cut")) p->beginChangeGesture();
    repaint();
}

void UniView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    if (auto* p = proc.apvts.getParameter ("u_cut")) p->setValueNotifyingHost (p->convertTo0to1 (cutFromX (e.position.x)));
    repaint();
}

void UniView::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging) return;
    dragging = false;
    if (auto* p = proc.apvts.getParameter ("u_cut")) p->endChangeGesture();
    setHot (nearHandle (e.position));
    repaint();
}

void UniView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (nearHandle (e.position)) beginEdit();
}

void UniView::beginEdit()
{
    auto* param = proc.apvts.getParameter ("u_cut");
    if (param == nullptr || editing) return;
    if (dragging) param->endChangeGesture();   // le 2e clic du double-clic avait commence un glisser
    if (edit == nullptr)
    {
        edit = std::make_unique<juce::TextEditor>();
        edit->setInputRestrictions (12);
        edit->onReturnKey = [this] { endEdit (true); };
        edit->onEscapeKey = [this] { endEdit (false); };
        edit->onFocusLost = [this] { endEdit (true); };
        away.onDown = [this] (const juce::MouseEvent& e)
        {
            auto* c = e.eventComponent;
            if (edit != nullptr && c != edit.get() && ! edit->isParentOf (c)) endEdit (true);
        };
    }
    auto& ed = *edit;
    ed.setFont (Soft::mono (13.0f));
    ed.setJustification (juce::Justification::centred);
    ed.setColour (juce::TextEditor::backgroundColourId, Soft::insetBg);
    ed.setColour (juce::TextEditor::textColourId, Soft::ink);
    ed.setColour (juce::TextEditor::outlineColourId, Soft::accent);
    ed.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent);
    ed.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
    ed.setBounds (pillArea (cutX()).expanded (6.0f, 3.0f).getSmallestIntegerContainer().getIntersection (getLocalBounds()));
    ed.setText (juce::String (juce::roundToInt (proc.apvts.getRawParameterValue ("u_cut")->load())), juce::dontSendNotification);
    editing = true;
    dragging = false;
    juce::Desktop::getInstance().removeGlobalMouseListener (&away);
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<UniView> (this)]   // apres le clic qui ouvre
    {
        if (safe != nullptr && safe->editing) juce::Desktop::getInstance().addGlobalMouseListener (&safe->away);
    });
    addAndMakeVisible (ed);
    ed.grabKeyboardFocus();
    ed.selectAll();
    repaint();
}

void UniView::endEdit (bool commit)
{
    if (! editing) return;
    editing = false;
    juce::Desktop::getInstance().removeGlobalMouseListener (&away);
    float plain = 0.0f;
    if (auto* param = proc.apvts.getParameter ("u_cut"))
        if (commit && edit != nullptr && Params::valueFromTyped (*param, "u_cut", edit->getText(), plain))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (plain));
            param->endChangeGesture();
        }
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<UniView> (this)]
    {
        if (safe != nullptr && ! safe->editing && safe->edit != nullptr) safe->edit->setVisible (false);
    });
    repaint();
}

//==============================================================================
bool FilterView::needsRepaint (const float* mods)
{
    static const char* ids[] { "on", "type", "cut", "res", "drive", "vowel" };
    if (raw[0] == nullptr)
    {
        for (size_t i = 0; i < raw.size(); ++i) raw[i] = proc.apvts.getRawParameterValue (pre + ids[i]);
        tCut = Params::modTargetIndex (pre + "cut"); tRes = Params::modTargetIndex (pre + "res"); tVow = Params::modTargetIndex (pre + "vowel");
    }
    setMouseCursor (raw[0]->load() > 0.5f ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);   // == isOn()
    // 1.1.82 : valeurs modulees (LFO, macros, ENV de la derniere note) : la courbe bouge avec elles
    cutM = tCut >= 0 ? proc.engine.previewFrom (tCut, mods) : raw[2]->load();
    resM = tRes >= 0 ? proc.engine.previewFrom (tRes, mods) : raw[3]->load();
    vowM = tVow >= 0 ? proc.engine.previewFrom (tVow, mods) : raw[5]->load();
    std::array<juce::int64, 9> k;
    for (size_t i = 0; i < raw.size(); ++i) k[i] = std::llround ((double) raw[i]->load() * 1000.0);
    k[6] = std::llround ((double) std::log2 (juce::jmax (1.0f, cutM)) * 400.0);   // 1/400 d'octave : le deplacement se voit
    k[7] = std::llround ((double) resM * 1000.0);
    k[8] = std::llround ((double) vowM * 1000.0);
    if (k == key) return false;
    key = k;
    return true;
}

void FilterView::paint (juce::Graphics& g)
{
    drawBackground (g);
    auto rv = [this] (const char* id) { return proc.apvts.getRawParameterValue (pre + id)->load(); };
    const bool on = rv ("on") > 0.5f;
    const int type = (int) rv ("type");
    const float cutSet = rv ("cut"), resSet = rv ("res");
    const float cut = cutM > 0.0f ? cutM : cutSet, res = tRes >= 0 ? resM : resSet;   // 1.1.82 : valeurs modulees
    const bool moved = on && (std::abs (std::log2 (cut / cutSet)) > 0.01f || std::abs (res - resSet) > 0.004f);
    auto area = getLocalBounds().toFloat().reduced (12.0f, 10.0f);

    g.setColour (juce::Colour (0xffcfd5dd));
    for (float f : { 100.0f, 1000.0f, 10000.0f })
    {
        const float x = area.getX() + area.getWidth() * std::log (f / 20.0f) / std::log (1000.0f);
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
    }
    const float dbTop = 18.0f, dbBot = -36.0f;
    auto yOf = [&] (float db) { return juce::jmap (juce::jlimit (dbBot, dbTop, db), dbTop, dbBot, area.getY(), area.getBottom()); };
    g.drawHorizontalLine ((int) yOf (0.0f), area.getX(), area.getRight());

    const float k2 = 2.0f - 1.96f * res, k1 = type == 0 ? 1.41f : k2;
    juce::Path p, fill;
    for (int i = 0; i <= 200; ++i)
    {
        const float f = 20.0f * std::pow (1000.0f, (float) i / 200.0f);
        const std::complex<float> s (0.0f, f / cut);
        auto stage = [&] (float k) -> std::complex<float>
        {
            const auto den = s * s + k * s + 1.0f;
            switch (type)
            {
                case 0: case 1: return 1.0f / den;
                case 2:  return s * s / den;
                case 3:  return k * s / den;
                default: return (s * s + 1.0f) / den;
            }
        };
        std::complex<float> hval;
        if (AFilt::isModel (type))   // 1.1.55 : modeles analogiques (reponse en petits signaux)
            hval = AFilt::response (type, s, res);
        else if (type == 5)   // MOG : 4 poles avec contre-reaction
        {
            const float kf = res * 3.9f;
            const auto one = std::complex<float> (1.0f, 0.0f) + s;
            hval = (1.0f + kf * 0.35f) / (one * one * one * one + kf);
        }
        else if (type == 6)   // formants
        {
            static const float V[5][3] { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
            const float vx = juce::jlimit (0.0f, 3.999f, (tVow >= 0 ? vowM : rv ("vowel")) * 4.0f);
            const int vi = (int) vx;
            const float vf = vx - (float) vi, shift = Params::formantShift (cut);
            const float kq = 1.0f / (4.0f + res * 20.0f), gains[] { 1.0f, 0.55f, 0.3f };
            hval = {};
            for (int b = 0; b < 3; ++b)
            {
                const float F = (V[vi][b] + (V[vi + 1][b] - V[vi][b]) * vf) * shift;
                const std::complex<float> sb (0.0f, f / F);
                hval += gains[b] * 2.0f * kq * sb / (sb * sb + kq * sb + 1.0f);
            }
        }
        else
        {
            hval = stage (k2);
            if (type == 0) hval *= stage (k1);
        }
        const float db = on ? juce::Decibels::gainToDecibels (std::abs (hval), -80.0f) : 0.0f;
        const float x = area.getX() + area.getWidth() * (float) i / 200.0f, y = yOf (db);
        if (i == 0) { p.startNewSubPath (x, y); fill.startNewSubPath (x, area.getBottom()); }
        else p.lineTo (x, y);
        fill.lineTo (x, y);
    }
    fill.lineTo (area.getRight(), area.getBottom());
    fill.closeSubPath();
    const auto col = on ? Soft::accent : Soft::muted;
    g.setColour (col.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (2.2f));
    if (on)
    {
        const float xc = area.getX() + area.getWidth() * std::log (cut / 20.0f) / std::log (1000.0f);
        if (moved)   // 1.1.82 : le reglage de la molette reste en repere pale, le trait vif suit la modulation
        {
            const float xs = area.getX() + area.getWidth() * std::log (cutSet / 20.0f) / std::log (1000.0f);
            g.setColour (Soft::muted.withAlpha (0.55f));
            g.drawVerticalLine ((int) xs, area.getY(), area.getBottom());
        }
        g.setColour (Soft::coral);
        const float dash[] { 3.0f, 3.0f };
        g.drawDashedLine (juce::Line<float> (xc, area.getY(), xc, area.getBottom()), dash, 2, 1.2f);
        // poignee : coupure (x) et resonance (y)
        const float y0 = yOf (0.0f), yTop = area.getY() + 4.0f;
        const float yh = y0 - res * (y0 - yTop);
        const float rr = dragging ? 7.0f : 5.5f;
        g.setColour (juce::Colours::white);
        g.fillEllipse (xc - rr, yh - rr, rr * 2.0f, rr * 2.0f);
        g.setColour (Soft::accent);
        g.drawEllipse (xc - rr, yh - rr, rr * 2.0f, rr * 2.0f, 2.0f);
    }
    // 1.1.84 : le type et la coupure sont deja au-dessus et sous le bouton : seul OFF reste ecrit
    if (! on)
    {
        g.setFont (Soft::mono (12.0f));
        Soft::plateText (g, juce::String ("OFF"), getLocalBounds().reduced (6, 5), juce::Justification::topRight, Soft::muted);
    }
}

//==============================================================================
void ScopeView::paint (juce::Graphics& g)
{
    drawBackground (g);
    auto area = getLocalBounds().toFloat().reduced (8.0f);
    g.setColour (juce::Colour (0xffcfd5dd));
    for (int i = 1; i < 4; ++i) g.drawHorizontalLine ((int) (area.getY() + area.getHeight() * (float) i / 4.0f), area.getX(), area.getRight());
    for (int i = 1; i < 10; ++i) g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) i / 10.0f), area.getY(), area.getBottom());

    const double sr = proc.currentRate();
    const int win = juce::jlimit (64, 4000, (int) (sr * 0.020));   // 20 ms
    const int got = proc.readScope (buf.data(), (int) buf.size());
    // declenchement : dernier passage par zero montant laissant une fenetre complete
    int start = got - win;
    for (int i = got - win - 1; i > got - win - 3000 && i > 1; --i)
        if (buf[(size_t) i - 1] < 0.0f && buf[(size_t) i] >= 0.0f) { start = i; break; }
    start = juce::jmax (0, start);

    float peak = 0.0f;
    juce::Path p;
    for (int i = 0; i < win; ++i)
    {
        const float v = buf[(size_t) (start + i)];
        peak = juce::jmax (peak, std::abs (v));
        const float px = area.getX() + area.getWidth() * (float) i / (float) (win - 1);
        const float py = area.getCentreY() - juce::jlimit (-1.2f, 1.2f, v) * area.getHeight() * 0.45f;
        if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    g.setColour (Soft::accent.withAlpha (0.18f));
    g.strokePath (p, juce::PathStrokeType (5.0f));
    g.setColour (Soft::accent);
    g.strokePath (p, juce::PathStrokeType (1.7f));

    g.setColour (peak >= 0.999f ? Soft::coral : Soft::muted);
    g.setFont (Soft::mono (12.0f));
    const juce::String pk = peak > 0.0001f ? juce::String (juce::Decibels::gainToDecibels (peak), 1).replaceCharacter ('.', ',') + " dBFS" : U8 ("\xe2\x88\x92\xe2\x88\x9e dBFS");
    Soft::plateText (g, TR (U8 ("cr\xc3\xaa" "te ")) + pk, getLocalBounds().reduced (10, 6), juce::Justification::topRight, peak >= 0.999f ? Soft::coral : Soft::muted);
}

//==============================================================================
bool SourceView::needsRepaint (const float* mods)
{
    if (cacheSrc != src)
    {
        cacheSrc = src;
        const juce::String p = src < Params::kNumEnvs ? "e" + juce::String (src + 1) + "_" : "l" + juce::String (src - Params::kNumEnvs + 1) + "_";
        static const char* ids[kIds] { "a", "d", "s", "r", "shape", "phase", "smooth", "depth", "rate", "div" };
        for (int i = 0; i < kIds; ++i)
        {
            raw[(size_t) i] = proc.apvts.getRawParameterValue (p + ids[i]);
            tgt[(size_t) i] = raw[(size_t) i] != nullptr ? Params::modTargetIndex (p + ids[i]) : -1;
        }
    }
    std::array<juce::int64, kIds + 1> k;
    k[0] = src;
    for (int i = 0; i < kIds; ++i)
    {
        auto* r = raw[(size_t) i];
        const int t = tgt[(size_t) i];
        float v = 0.0f;
        if (r != nullptr)
            v = t >= 0 && src >= Params::kNumEnvs ? (mods != nullptr ? proc.engine.previewFrom (t, mods) : proc.engine.previewValue (t)) : r->load();
        k[(size_t) i + 1] = r == nullptr ? std::numeric_limits<juce::int64>::min() : std::llround ((double) v * 1000.0);
    }
    if (k == key)
    {
        // seule la bille bouge : on ne repeint que l'endroit qu'elle quitte et celui ou elle va
        if (src >= Params::kNumEnvs)
        {
            const float d = proc.engine.lfoDisp[src - Params::kNumEnvs].load();
            if (std::abs (d - lastDisp) > 0.0005f)
            {
                lastDisp = d;
                const auto np = lfoDot();
                const auto r0 = juce::Rectangle<float> (dotPos.x - 11.0f, dotPos.y - 11.0f, 22.0f, 22.0f);
                const auto r1 = juce::Rectangle<float> (np.x - 11.0f, np.y - 11.0f, 22.0f, 22.0f);
                repaint (r0.getUnion (r1).getSmallestIntegerContainer().expanded (2));
            }
        }
        return false;
    }
    key = k;
    return true;
}

float SourceView::cachedLive (int i) const
{
    const int t = tgt[(size_t) i];
    if (t >= 0 && src >= Params::kNumEnvs) return proc.engine.previewValue (t);
    auto* v = raw[(size_t) i];
    return v != nullptr ? v->load() : 0.0f;
}

float SourceView::liveVal (const juce::String& id) const
{
    const int t = Params::modTargetIndex (id);
    if (t >= 0 && src >= Params::kNumEnvs) return proc.engine.previewValue (t);   // LFO : macros et autres LFO compris
    auto* v = proc.apvts.getRawParameterValue (id);
    return v != nullptr ? v->load() : 0.0f;
}

juce::Point<float> SourceView::lfoDot() const
{
    const auto area = getLocalBounds().toFloat().reduced (14.0f, 12.0f).withTrimmedTop (26.0f);
    int shape;
    float phase, depth;
    if (cacheSrc == src && raw[4] != nullptr)
    {
        // Lot 2 (audit) : memes reglages, sans texte ni recherche par nom (la bille bouge a chaque tic)
        shape = (int) raw[4]->load();
        phase = cachedLive (5);
        depth = cachedLive (7);
    }
    else
    {
        const juce::String pre = "l" + juce::String (src - Params::kNumEnvs + 1) + "_";
        shape = (int) proc.apvts.getRawParameterValue (pre + "shape")->load();
        phase = liveVal (pre + "phase");
        depth = liveVal (pre + "depth");
    }
    static const float held[] { 0.6f, -0.3f, 0.9f, -0.8f, 0.2f, -0.5f, 0.7f, -0.1f };
    const float u = juce::jlimit (0.0f, 1.0f, proc.engine.lfoDisp[src - Params::kNumEnvs].load() / 2.0f);
    float x = u * 2.0f + phase;
    x -= std::floor (x);
    float v;
    switch (shape)
    {
        case 0: v = std::sin (juce::MathConstants<float>::twoPi * x); break;
        case 1: v = 1.0f - 4.0f * std::abs (x + 0.25f - std::floor (x + 0.25f) - 0.5f); break;
        case 2: v = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f; break;
        case 3: v = x < 0.5f ? 1.0f : -1.0f; break;
        default: v = held[juce::jlimit (0, 7, (int) (u * 8.0f))]; break;
    }
    return { area.getX() + area.getWidth() * u, area.getCentreY() - v * depth * area.getHeight() * 0.45f };
}

void SourceView::paint (juce::Graphics& g)
{
    drawBackground (g);
    auto area = getLocalBounds().toFloat().reduced (14.0f, 12.0f).withTrimmedTop (26.0f);   // sous l'etiquette
    const auto col = Soft::source (src);
    juce::Path p;
    g.setFont (Soft::mono (12.0f));
    if (src < Params::kNumEnvs)
    {
        const juce::String pre = "e" + juce::String (src + 1) + "_";
        auto rv = [&] (const char* id) { return proc.apvts.getRawParameterValue (pre + id)->load(); };
        const float a = rv ("a"), d = rv ("d"), s = rv ("s"), r = rv ("r");
        const auto pts = envPoints (a, d, s, r);
        const float yb = envArea().getBottom();
        p.startNewSubPath (envArea().getX(), yb);
        p.lineTo (pts[0]);
        p.quadraticTo (pts[0].x + (pts[1].x - pts[0].x) * 0.15f, pts[1].y, pts[1].x, pts[1].y);
        p.lineTo (pts[2]);
        p.quadraticTo (pts[2].x + (pts[3].x - pts[2].x) * 0.12f, yb, pts[3].x, pts[3].y);
        juce::Path f (p);
        f.lineTo (envArea().getX(), yb);
        f.closeSubPath();
        g.setColour (col.withAlpha (0.13f));
        g.fillPath (f);
        Soft::plateText (g, Soft::sourceName (src) + (src == 0 ? U8 (" \xc2\xb7 amplitude") : U8 (" \xc2\xb7 modulation")), getLocalBounds().reduced (10, 6), juce::Justification::topLeft, Soft::muted);
    }
    else
    {
        const juce::String pre = "l" + juce::String (src - Params::kNumEnvs + 1) + "_";
        auto rv = [&] (const char* id) { return proc.apvts.getRawParameterValue (pre + id)->load(); };
        const int shape = (int) rv ("shape");
        const float phase = liveVal (pre + "phase"), depth = liveVal (pre + "depth");
        static const float held[] { 0.6f, -0.3f, 0.9f, -0.8f, 0.2f, -0.5f, 0.7f, -0.1f };
        for (int i = 0; i <= 300; ++i)
        {
            float x = (float) i / 300.0f * 2.0f + phase;
            x -= std::floor (x);
            float v;
            switch (shape)
            {
                case 0: v = std::sin (juce::MathConstants<float>::twoPi * x); break;
                case 1: v = 1.0f - 4.0f * std::abs (x + 0.25f - std::floor (x + 0.25f) - 0.5f); break;
                case 2: v = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f; break;
                case 3: v = x < 0.5f ? 1.0f : -1.0f; break;
                default: v = held[juce::jlimit (0, 7, (int) ((float) i / 300.0f * 8.0f))]; break;
            }
            const float px = area.getX() + area.getWidth() * (float) i / 300.0f;
            const float py = area.getCentreY() - v * depth * area.getHeight() * 0.45f;
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        // le point suit la courbe, a la vitesse reelle du LFO
        dotPos = lfoDot();
        g.setColour (Soft::muted);
        const bool sync = proc.apvts.getRawParameterValue (pre + "sync")->load() > 0.5f;
        juce::String sp;
        if (sync) sp = "sync " + Params::lfoDivNames()[juce::jlimit (0, 12, juce::roundToInt (liveVal (pre + "div")))];
        else if (auto* rp = proc.apvts.getParameter (pre + "rate")) sp = rp->getText (rp->convertTo0to1 (liveVal (pre + "rate")), 0);
        Soft::plateText (g, Soft::sourceName (src) + U8 (" \xc2\xb7 ") + sp, getLocalBounds().reduced (10, 6), juce::Justification::topLeft, Soft::muted);
    }
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (2.2f));
    if (src >= Params::kNumEnvs)
    {
        g.setColour (col.withAlpha (0.25f));
        g.fillEllipse (dotPos.x - 9.0f, dotPos.y - 9.0f, 18.0f, 18.0f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (dotPos.x - 5.5f, dotPos.y - 5.5f, 11.0f, 11.0f);
        g.setColour (col);
        g.drawEllipse (dotPos.x - 5.5f, dotPos.y - 5.5f, 11.0f, 11.0f, 2.2f);
    }
    if (src < Params::kNumEnvs)
    {
        auto rv = [&] (const char* k) { return proc.apvts.getRawParameterValue (envId (k))->load(); };
        const auto pts = envPoints (rv ("a"), rv ("d"), rv ("s"), rv ("r"));
        // poignees (a tirer a la souris)
        for (int h = 0; h < 4; ++h)
        {
            const bool hot = h == hoverHandle || h == dragHandle;
            const float rr = hot ? 6.5f : 5.0f;
            g.setColour (juce::Colours::white);
            g.fillEllipse (pts[(size_t) h].x - rr, pts[(size_t) h].y - rr, rr * 2.0f, rr * 2.0f);
            g.setColour (col);
            g.drawEllipse (pts[(size_t) h].x - rr, pts[(size_t) h].y - rr, rr * 2.0f, rr * 2.0f, 2.0f);
        }
    }
}

//==============================================================================
ModTab::ModTab (AxoneProcessor& p, int s) : src (s), proc (p)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTooltip (TR (U8 ("Clic : afficher \xc2\xb7 glisser sur une molette : assigner")));
}

void ModTab::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (5.0f);
    if (selected) Soft::inset (g, r, 14.0f, 4);
    else
    {
        juce::Path p; p.addRoundedRectangle (r, 14.0f);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 10, { 4, 4 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 10, { -4, -4 }), p);
        g.setColour (Soft::bg);
        g.fillPath (p);
    }
    // 1.1.82 : 10 onglets (4 ENV + 6 LFO) : mise en page calculee sur la largeur, rien ne se chevauche ni ne sort
    // poignee
    g.setColour (juce::Colour (0xff8a91a0));
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j)
            g.fillEllipse (r.getX() + 6.0f + (float) j * 5.0f, r.getCentreY() - 6.0f + (float) i * 5.0f, 2.6f, 2.6f);
    const auto col = Soft::source (src);
    g.setColour (col);
    g.fillEllipse (r.getX() + 19.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
    g.setColour (Soft::ink);
    const auto font = Soft::font (14.0f, true);
    g.setFont (font);
    const juce::String nm = Soft::sourceName (src);
    const float nx = r.getX() + 31.0f, nw = juce::GlyphArrangement::getStringWidth (font, nm) + 2.0f;
    g.drawText (nm, juce::Rectangle<float> (nx, r.getY(), nw, r.getHeight()), juce::Justification::centredLeft);

    // mini courbe : entre le nom et le bord droit de l'onglet
    juce::Path p;
    const float mx = nx + nw + 5.0f, my = r.getCentreY();
    const float mw = juce::jlimit (12.0f, 26.0f, r.getRight() - 6.0f - mx);
    if (src < Params::kNumEnvs)
    {
        p.startNewSubPath (mx, my + 7); p.lineTo (mx + mw * 0.15f, my - 7); p.lineTo (mx + mw * 0.4f, my); p.lineTo (mx + mw * 0.7f, my); p.lineTo (mx + mw, my + 7);
    }
    else
    {
        const int shape = (int) proc.apvts.getRawParameterValue ("l" + juce::String (src - Params::kNumEnvs + 1) + "_shape")->load();
        for (int i = 0; i <= 40; ++i)
        {
            const float x = (float) i / 40.0f * 2.0f, fx = x - std::floor (x);
            float v = shape == 0 ? std::sin (juce::MathConstants<float>::twoPi * fx)
                    : shape == 1 ? 1.0f - 4.0f * std::abs (fx + 0.25f - std::floor (fx + 0.25f) - 0.5f)
                    : shape == 2 ? (fx < 0.5f ? 2.0f * fx : 2.0f * fx - 2.0f)
                    : shape == 3 ? (fx < 0.5f ? 1.0f : -1.0f)
                    : (float) ((int) (x * 4.0f) % 3 - 1) * 0.8f;
            const float px = mx + (float) i * mw / 40.0f;
            if (i == 0) p.startNewSubPath (px, my - v * 7.0f); else p.lineTo (px, my - v * 7.0f);
        }
    }
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.5f));

    if (count > 0)
    {
        auto b = juce::Rectangle<float> (r.getRight() - 13.0f, r.getY() - 4.0f, 17.0f, 17.0f);   // pastille posee sur le coin
        g.setColour (Soft::bg);
        g.fillEllipse (b.expanded (1.5f));
        g.setColour (col);
        g.fillRoundedRectangle (b, 8.5f);
        g.setColour (juce::Colours::white);
        g.setFont (Soft::font (11.5f, true));
        g.drawText (juce::String (count), b, juce::Justification::centred);
    }
}

void ModTab::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 5) return;
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragging = true;
        c->startDragging ("mod:" + juce::String (src), this);
    }
}

void ModTab::mouseUp (const juce::MouseEvent&)
{
    if (! dragging && onSelect) onSelect (src);
    dragging = false;
}

//==============================================================================
void ShapeButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    const bool on = getToggleState() || down;
    if (on) Soft::inset (g, r, 10.0f, 3);
    else
    {
        juce::Path p; p.addRoundedRectangle (r, 10.0f);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 6, { 3, 3 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 6, { -3, -3 }), p);
        g.setColour (over ? Soft::bg.brighter (0.03f) : Soft::bg);
        g.fillPath (p);
    }
    const auto col = on ? Soft::accentDk : Soft::muted;
    juce::Path p;
    const float x0 = r.getX() + 7.0f, w = r.getWidth() - 14.0f;
    const float cy = named ? r.getY() + r.getHeight() * 0.40f : r.getCentreY(), a = r.getHeight() * (named ? 0.18f : 0.26f);
    static const float held[] { 0.6f, -0.3f, 0.9f, -0.8f };
    for (int i = 0; i <= 30; ++i)
    {
        const float x = (float) i / 30.0f;
        float v;
        switch (shape)
        {
            case 0: v = std::sin (juce::MathConstants<float>::twoPi * x); break;
            case 1: v = 1.0f - 4.0f * std::abs (x + 0.25f - std::floor (x + 0.25f) - 0.5f); break;
            case 2: v = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f; break;
            case 3: v = x < 0.5f ? 1.0f : -1.0f; break;
            default: v = held[juce::jlimit (0, 3, (int) (x * 4.0f))]; break;
        }
        if (i == 0) p.startNewSubPath (x0 + x * w, cy - v * a); else p.lineTo (x0 + x * w, cy - v * a);
    }
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.6f));
    if (! named) return;
    static const char* names[] { "SIN", "TRI", "SAW", "SQR", "S&H" };
    g.setFont (Soft::font (10.5f, true));
    g.drawText (names[shape], r.withTop (r.getBottom() - 17.0f), juce::Justification::centred);
}

//==============================================================================
void TargetList::paint (juce::Graphics& g)
{
    int x = 0, y = 0;
    g.setFont (Soft::mono (12.0f));
    bool any = false;
    for (auto& s : proc.engine.slots)
    {
        if (s.src.load() != src || s.target.load() < 0) continue;
        any = true;
        const int pc = juce::roundToInt (s.amt.load() * 100.0f);
        const juce::String t = Params::displayName (Params::modTargets()[s.target.load()]) + " "
                              + (Params::modTargets()[s.target.load()] == "pitch" ? semitones (s.amt.load()) + " st" : (pc >= 0 ? "+" : "") + juce::String (pc) + " %");
        const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), t)) + 16;
        if (x + w > getWidth()) { x = 0; y += 26; }
        if (y + 23 > getHeight()) break;
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, 23.0f);
        g.setColour (Soft::insetBg);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Soft::source (src));
        g.fillRoundedRectangle (r.withWidth (4.0f), 2.0f);
        g.setColour (Soft::ink);
        g.drawText (t, r.withTrimmedLeft (8.0f), juce::Justification::centredLeft);
        x += w + 6;
    }
    juce::ignoreUnused (any);   // pas de texte quand rien n'est assigne (1.1.25)
}

//==============================================================================
namespace
{
    void setParamReal (AxoneProcessor& proc, const juce::String& id, float v)
    {
        if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
    }
    void gesture (AxoneProcessor& proc, std::initializer_list<juce::String> ids, bool begin)
    {
        for (auto& id : ids)
            if (auto* p = proc.apvts.getParameter (id)) { if (begin) p->beginChangeGesture(); else p->endChangeGesture(); }
    }
    // echelle de temps de l'enveloppe : racine (temps courts et longs lisibles)
    constexpr float kSegA = 0.27f, kSegD = 0.27f, kSegS = 0.16f, kSegR = 0.27f;
    float segOf (float ms)  { return std::sqrt (juce::jlimit (0.0f, 10000.0f, ms) / 10000.0f); }
    float msOf (float frac) { frac = juce::jlimit (0.0f, 1.0f, frac); return frac * frac * 10000.0f; }
}

std::array<juce::Point<float>, 4> SourceView::envPoints (float a, float d, float s, float r) const
{
    const auto ar = envArea();
    const float W = ar.getWidth(), yb = ar.getBottom(), yt = ar.getY(), ys = yb - s * (yb - yt);
    const float xa = ar.getX() + segOf (a) * kSegA * W;
    const float xd = xa + segOf (d) * kSegD * W;
    const float xs = xd + kSegS * W;
    const float xr = xs + segOf (r) * kSegR * W;
    return { juce::Point<float> (xa, yt), { xd, ys }, { xs, ys }, { xr, yb } };
}

int SourceView::handleAt (juce::Point<float> p) const
{
    if (src >= Params::kNumEnvs) return -1;
    auto rv = [&] (const char* k) { return proc.apvts.getRawParameterValue (envId (k))->load(); };
    const auto pts = envPoints (rv ("a"), rv ("d"), rv ("s"), rv ("r"));
    int best = -1;
    float bd = 14.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float dd = pts[(size_t) i].getDistanceFrom (p);
        if (dd < bd) { bd = dd; best = i; }
    }
    return best;
}

void SourceView::mouseMove (const juce::MouseEvent& e)
{
    const int h = handleAt (e.position);
    setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    if (h != hoverHandle) { hoverHandle = h; repaint(); }
}

void SourceView::mouseDown (const juce::MouseEvent& e)
{
    dragHandle = handleAt (e.position);
    if (dragHandle >= 0) gesture (proc, { envId ("a"), envId ("d"), envId ("s"), envId ("r") }, true);
}

void SourceView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragHandle < 0 || src >= Params::kNumEnvs) return;
    auto rv = [&] (const char* k) { return proc.apvts.getRawParameterValue (envId (k))->load(); };
    const auto ar = envArea();
    const float W = ar.getWidth();
    const auto pts = envPoints (rv ("a"), rv ("d"), rv ("s"), rv ("r"));
    const float sus = juce::jlimit (0.0f, 1.0f, (ar.getBottom() - e.position.y) / ar.getHeight());
    switch (dragHandle)
    {
        case 0: setParamReal (proc, envId ("a"), msOf ((e.position.x - ar.getX()) / (kSegA * W))); break;
        case 1: setParamReal (proc, envId ("d"), juce::jmax (1.0f, msOf ((e.position.x - pts[0].x) / (kSegD * W))));
                setParamReal (proc, envId ("s"), sus); break;
        case 2: setParamReal (proc, envId ("s"), sus); break;
        default: setParamReal (proc, envId ("r"), juce::jmax (1.0f, msOf ((e.position.x - pts[2].x) / (kSegR * W)))); break;
    }
    repaint();
}

void SourceView::mouseUp (const juce::MouseEvent&)
{
    if (dragHandle >= 0) gesture (proc, { envId ("a"), envId ("d"), envId ("s"), envId ("r") }, false);
    dragHandle = -1;
    repaint();
}

bool FilterView::isOn() const { return proc.apvts.getRawParameterValue (pre + "on")->load() > 0.5f; }

//==============================================================================
void FilterView::mouseDown (const juce::MouseEvent& e)
{
    if (! isOn()) return;   // filtre coupe : le graphe ne se regle pas
    dragging = true;
    gesture (proc, { pre + "cut", pre + "res" }, true);
    mouseDrag (e);
}

void FilterView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const auto a = plotArea();
    const float fx = juce::jlimit (0.0f, 1.0f, (e.position.x - a.getX()) / a.getWidth());
    setParamReal (proc, pre + "cut", 20.0f * std::pow (1000.0f, fx));
    // haut = resonance forte ; la ligne 0 dB = resonance nulle
    const float y0 = juce::jmap (0.0f, 18.0f, -36.0f, a.getY(), a.getBottom());
    const float yTop = a.getY() + 4.0f;
    setParamReal (proc, pre + "res", juce::jlimit (0.0f, 1.0f, (y0 - e.position.y) / (y0 - yTop)));
}

void FilterView::mouseUp (const juce::MouseEvent&)
{
    if (dragging) gesture (proc, { pre + "cut", pre + "res" }, false);
    dragging = false;
}

void FilterView::mouseDoubleClick (const juce::MouseEvent&)
{
    if (! isOn()) return;
    for (auto* id : { "cut", "res" })
        if (auto* p = proc.apvts.getParameter (pre + id)) p->setValueNotifyingHost (p->getDefaultValue());
}

//==============================================================================
MacroGrip::MacroGrip (int s) : src (s)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTooltip (TR (U8 ("Glisse sur une molette pour la piloter avec cette macro")));
}

void MacroGrip::paint (juce::Graphics& g)
{
    // 1.1.31 : petit carre en relief a 9 points (3 x 3) et le code (M1..M10) dessous
    const auto col = Soft::source (src);
    auto sq = juce::Rectangle<float> (22.0f, 22.0f).withCentre ({ (float) getWidth() * 0.5f, 13.0f });
    juce::Path p;
    p.addRoundedRectangle (sq, 7.0f);
    FastShadow::draw (g, juce::DropShadow (Soft::shadow, 5, { 2, 2 }), p);
    FastShadow::draw (g, juce::DropShadow (Soft::light, 5, { -2, -2 }), p);
    g.setColour (Soft::bg);
    g.fillPath (p);
    g.setColour (col);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            g.fillEllipse (sq.getCentreX() - 4.5f + (float) j * 4.5f - 1.3f, sq.getCentreY() - 4.5f + (float) i * 4.5f - 1.3f, 2.6f, 2.6f);
    g.setFont (Soft::font (11.5f, true));
    g.drawText (Soft::sourceCode (src), juce::Rectangle<float> (0.0f, sq.getBottom() + 2.0f, (float) getWidth(), 13.0f), juce::Justification::centred, false);
}

void MacroGrip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 4) return;
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragging = true;
        c->startDragging ("mod:" + juce::String (src), this);
    }
}

//==============================================================================
void TempoLed::tick()
{
    const double bpm = juce::jlimit (20.0, 400.0, proc.hostBpm.load());
    double phase;
    if (proc.hostPlaying.load()) phase = proc.hostPpq.load();
    else
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (lastMs > 0.0) freePhase += (now - lastMs) * 0.001 * bpm / 60.0;
        lastMs = now;
        phase = freePhase;
    }
    const bool on = phase - std::floor (phase) < 0.18;
    const int b = juce::roundToInt (bpm);   // Lot 2 : le texte n'est refait que si le tempo change
    if (on != lit || b != shownBpm)
    {
        lit = on;
        if (b != shownBpm) { shownBpm = b; bpmText = juce::String (b) + " BPM"; }
        repaint();
    }
}

void TempoLed::paint (juce::Graphics& g)
{
    const float d = 12.0f, cy = (float) getHeight() * 0.5f;
    const juce::Colour c (0xffff9f0a);
    if (lit)
    {
        g.setColour (c.withAlpha (0.30f));
        g.fillEllipse (1.0f, cy - d, d * 2.0f, d * 2.0f);
    }
    g.setColour (lit ? c : Soft::track);
    g.fillEllipse (1.0f + d * 0.5f, cy - d * 0.5f, d, d);
    g.setColour (Soft::muted);
    g.setFont (Soft::mono (13.0f));
    g.drawText (bpmText, 30, 0, getWidth() - 30, getHeight(), juce::Justification::centredLeft);
}

//==============================================================================
void MasterMeter::tick()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int ch = 0; ch < 2; ++ch)
    {
        const float pk = proc.vuPeak[ch].exchange (0.0f);
        const float db = juce::Decibels::gainToDecibels (pk, -60.0f);
        const float v = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 63.0f);
        level[ch] = v > level[ch] ? v : level[ch] * 0.86f;
        hold[ch] = juce::jmax (level[ch], hold[ch] - 0.008f);
        if (pk >= 0.999f) clipMs[ch] = now;
    }
    // repeint seulement si quelque chose bouge (silence : rien a faire)
    const bool clipLit = now - clipMs[0] < 1500.0 || now - clipMs[1] < 1500.0;
    const std::array<juce::int64, 5> k { std::llround ((double) level[0] * 1000.0), std::llround ((double) level[1] * 1000.0),
                                         std::llround ((double) hold[0] * 1000.0), std::llround ((double) hold[1] * 1000.0), clipLit ? 1 : 0 };
    if (k != drawnKey) { drawnKey = k; repaint(); }
}

// 1.1.82 : paliers francs, tardifs : vert jusqu'a -6 dB, jaune -6, orange -3, orange fonce -2, rouge des -1 dB
static juce::Colour vuColour (float db)
{
    if (db >= -1.0f) return juce::Colour (0xffe5484d);
    if (db >= -2.0f) return juce::Colour (0xfff0602a);
    if (db >= -3.0f) return juce::Colour (0xfff08a24);
    if (db >= -6.0f) return juce::Colour (0xffe8c547);
    return juce::Colour (0xff2fbf71);
}

void MasterMeter::paint (juce::Graphics& g)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float bw = 16.0f, gap = 10.0f;
    const float x0 = ((float) getWidth() - (bw * 2.0f + gap)) * 0.5f;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float x = x0 + (float) ch * (bw + gap);
        const bool clip = clipMs[ch] > 0.0 && now - clipMs[ch] < 2500.0;
        const auto led = juce::Rectangle<float> (x + 2.0f, 0.0f, bw - 4.0f, bw - 4.0f);
        if (clip) { g.setColour (juce::Colour (0x55e5484d)); g.fillEllipse (led.expanded (4.0f)); }
        g.setColour (clip ? juce::Colour (0xffe5484d) : Soft::track);
        g.fillEllipse (led);
        auto bar = juce::Rectangle<float> (x, bw + 4.0f, bw, (float) getHeight() - bw - 22.0f);
        Soft::inset (g, bar, 7.0f, 2);
        auto in = bar.reduced (3.0f);
        const float hgt = in.getHeight() * level[ch];
        // 1.1.82 : une seule couleur par barre, qui vire du vert au rouge a l'approche de 0 dB
        g.setColour (vuColour (level[ch] * 63.0f - 60.0f));
        g.fillRoundedRectangle (in.withTop (in.getBottom() - hgt), 4.0f);
        g.setColour (vuColour (hold[ch] * 63.0f - 60.0f));
        const float hy = in.getBottom() - in.getHeight() * hold[ch];
        g.fillRect (in.getX(), hy, in.getWidth(), 2.5f);
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (12.0f));
        g.drawText (ch == 0 ? "L" : "R", juce::Rectangle<float> (x, (float) getHeight() - 16.0f, bw, 14.0f), juce::Justification::centred);
    }
}
