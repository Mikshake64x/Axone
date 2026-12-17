#pragma once
#include <JuceHeader.h>
#include "SoftLook.h"
#include "Params.h"
#include "Lang.h"

class AxoneProcessor;

// Vue avec fond en creux mis en cache (pour ce qui se redessine souvent).
class InsetView : public juce::Component
{
public:
    InsetView() { setOpaque (true); }
    void resized() override { bgCache = {}; }
    void invalidateBackground() { bgCache = {}; repaint(); }
protected:
    void drawBackground (juce::Graphics& g);
    float radius = 16.0f;
private:
    juce::Image bgCache;
};

//==============================================================================
// Petit carre de modulation sous une molette : on le tire vers le haut ou le bas
// pour le niveau, double-clic pour le retirer.
class ModChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    ModChip (AxoneProcessor& p, int slotIndex, juce::String targetName);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    int slot;
    void refreshTip() { updateTip(); }
private:
    void updateTip();
    void showMenu();
    void showOnKnob (bool on);
    AxoneProcessor& proc;
    juce::String target;
    float startAmt = 0.0f;
    bool dragging = false;
};

//==============================================================================
// Molette avec nom, valeur, badge CC, anneaux et carres de modulation.
class ModKnob : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
{
public:
    ModKnob (AxoneProcessor& p, const juce::String& paramId, const juce::String& label, int knobSize = 56, bool horizontalFader = false);
    ~ModKnob() override;

    // force = false (Lot 2, audit) : les pastilles ne sont refaites que si leur liste change
    void refresh (bool force = true);
    bool hasChips() const { return ! chips.isEmpty(); }
    void setLearnMode (bool on);
    int preferredWidth() const  { return juce::jmax (66, knob + 10); }
    // 1.1.62 : pastilles sur deux lignes (codes seuls) : 16 px de plus vers le bas ; cette zone ne
    // prend la souris que sur les pastilles (hitTest), les commandes du dessous restent cliquables
    static constexpr int kChipH = 16, kChipGap = 1, kChipY = 37;   // 1.1.75 : 14 -> 16 px
    int preferredHeight() const { return fader ? 30 : knob + kChipY + 2 * kChipH + kChipGap + 2; }
    int layoutHeight() const    { return fader ? 30 : knob + 58; }   // hauteur visible sans 2e ligne (centrage)
    bool hitTest (int x, int y) override;
    void setLabel (const juce::String& l) { if (l != label) { label = l; repaint(); } }
    float labelSize = 12.5f;   // macros : 13,5 (1.1.31)
    int knobSize() const { return knob; }
    std::function<void()> onLabelDoubleClick;   // double-clic sur le nom (macros : renommer)
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool isFader() const { return fader; }
    juce::Colour leftColour, rightColour;   // fader : TABLE 1 / TABLE 2
    const juce::String& paramId() const { return pid; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { hover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { hover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

    juce::Slider slider;
    // pastille de modulation touchee / survolee : la valeur affichee sous la
    // molette devient la valeur atteinte par la modulation (-1 : valeur du bouton)
    void showModSlot (int s) { if (s != shownSlot) { shownSlot = s; repaint(); } }
    int shownSlot = -1;
    // 1.1.85 : arc de modulation affiche autour du potard = celui de la pastille cliquee en dernier (il reste apres le relachement)
    int arcSlot = -1;
    void selectArc (int slot) { if (slot != arcSlot) { arcSlot = slot; liveShown = -2.0f; repaint(); } }
    int arcSlotNow() const;   // 1.1.88 : assignation montree (arc et bille) : la pastille cliquee, sinon la plus recente
    bool oneRowChips = false;   // filtres et Biband : jusqu'a 3 pastilles sur une seule ligne
    juce::String modValueText (int slot, bool full) const;
    void tickLive (const float* mods = nullptr);   // repere de la valeur modulee (macros, LFO) : repeint s'il bouge
    // 1.1.48 : double-clic sur le nom ou la valeur -> on tape un nombre (Entree / clic ailleurs : valider, Echap : annuler)
    void beginValueEdit();
    void endValueEdit (bool commit);
    bool isEditingValue() const { return editing; }
    // tests (AXONE_CLICKS) : centre de la ligne de la valeur / du nom
    juce::Point<float> valuePoint() const { return valueArea().getCentre().toFloat(); }
    juce::Point<float> namePoint() const  { return { getWidth() * 0.5f, (float) knob + 3.0f + 8.5f }; }

private:
    void showMenu();
    AxoneProcessor& proc;
    juce::String pid, label;
    int knob, target, pidx;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    juce::OwnedArray<ModChip> chips;
    std::vector<int> chipSig;                        // pastilles affichees : case * 256 + source
    juce::RangedAudioParameter* param = nullptr;     // Lot 2 : plus de recherche par nom a chaque tic
    bool isPitch = false;
    juce::Rectangle<int> valueArea() const;
    juce::Rectangle<int> frameBounds() const;
    int chipRows = 0;
    std::unique_ptr<juce::TextEditor> valueEdit;
    bool editing = false;
    struct ClickAway : public juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onDown;
        void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (e); }
    } valueAway;
    bool hover = false, learn = false, fader = false;
    float liveShown = -1.0f;   // valeur modulee affichee (0..1), -1 : aucune
};

//==============================================================================
// Affichage 3D de la table d'onde d'un oscillateur ; accepte un .wav glisse.
class WaveView : public InsetView, public juce::FileDragAndDropTarget
{
public:
    WaveView (AxoneProcessor& p, int osc);
    void paint (juce::Graphics&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;
    bool needsRepaint();
    std::function<void (const juce::File&)> onFileDropped;
private:
    AxoneProcessor& proc;
    int osc;
    bool dropHover = false;
    float lastPos = -1.0f, lastBend = -9.0f;
    const void* lastTable = nullptr;
};

// Unisson bibande : zone mono sous la coupure, une trace par voix au-dessus.
class UniView : public InsetView
{
public:
    explicit UniView (AxoneProcessor& p) : proc (p) {}
    ~UniView() override;
    void paint (juce::Graphics&) override;
    bool needsRepaint();
    // 1.1.48 : la coupure des graves mono se glisse sur le graphique (poignee ronde),
    // double-clic dessus : on tape la frequence
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Point<float> handlePoint() const { return { cutX(), getHeight() * 0.5f }; }   // tests (AXONE_CLICKS)
    bool isEditing() const { return editing; }
private:
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (8.0f); }
    bool monoOn() const;
    float cutX() const;                    // position de la coupure (pixels)
    float cutFromX (float x) const;        // pixels -> Hz (30..600)
    juce::Rectangle<float> pillArea (float x) const;
    bool nearHandle (juce::Point<float> p) const;
    void setHot (bool h) { if (h != hot) { hot = h; setMouseCursor (h ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); repaint(); } }
    void beginEdit();
    void endEdit (bool commit);
    AxoneProcessor& proc;
    bool hot = false, dragging = false, editing = false;
    std::unique_ptr<juce::TextEditor> edit;
    struct ClickAway : public juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onDown;
        void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (e); }
    } away;
    // Lot 2 (audit) : comparaison de nombres (au millieme, comme avant) au lieu d'un texte par tic
    std::array<std::atomic<float>*, 7> raw {};
    std::array<juce::int64, 7> key { std::numeric_limits<juce::int64>::min() };
};

// Courbe de reponse du filtre.
class FilterView : public InsetView
{
public:
    FilterView (AxoneProcessor& p, juce::String prefix) : proc (p), pre (std::move (prefix)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    bool needsRepaint (const float* mods);   // 1.1.82 : mods = modulations du tic (macros, LFO, ENV) : la courbe les suit
    // point de coupure : gauche/droite = coupure, haut/bas = resonance
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (12.0f, 10.0f); }
    bool isOn() const;
    bool dragging = false;
    AxoneProcessor& proc;
    juce::String pre;   // "f_" (filtre 1) ou "f2_" (filtre 2)
    std::array<std::atomic<float>*, 6> raw {};
    std::array<juce::int64, 9> key { std::numeric_limits<juce::int64>::min() };
    int tCut = -1, tRes = -1, tVow = -1;   // cibles de modulation
    float cutM = 0.0f, resM = 0.0f, vowM = 0.0f;   // valeurs modulees (= reglage si rien n'est assigne)
};

// Oscilloscope de sortie.
class ScopeView : public InsetView
{
public:
    explicit ScopeView (AxoneProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
private:
    AxoneProcessor& proc;
    std::vector<float> buf = std::vector<float> (8192);
};

// Courbe de la source selectionnee (enveloppe ou LFO).
class SourceView : public InsetView
{
public:
    explicit SourceView (AxoneProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void setSource (int s) { src = s; repaint(); }
    bool needsRepaint (const float* mods = nullptr);   // mods : modulations du tic (Lot 2)
    // enveloppe : poignees a tirer (attaque, declin/maintien, fin du maintien, relache)
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverHandle = -1; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    // la courbe commence sous l'etiquette (ENV 1 - amplitude) : rien ne se chevauche
    juce::Rectangle<float> envArea() const { return getLocalBounds().toFloat().reduced (14.0f, 12.0f).withTrimmedTop (30.0f); }
    std::array<juce::Point<float>, 4> envPoints (float a, float d, float s, float r) const;
    int handleAt (juce::Point<float> p) const;
    juce::String envId (const char* k) const { return "e" + juce::String (src + 1) + "_" + k; }
    AxoneProcessor& proc;
    int src = 3;
    int hoverHandle = -1, dragHandle = -1;
    juce::Point<float> dotPos;
    // Lot 2 (audit) : reglages de la source affichee, retrouves une fois par source
    // (avant : chaines de texte et recherche par nom a chaque tic)
    static constexpr int kIds = 10;
    int cacheSrc = -1;
    std::array<std::atomic<float>*, kIds> raw {};
    std::array<int, kIds> tgt {};
    std::array<juce::int64, kIds + 1> key { std::numeric_limits<juce::int64>::min() };
    float cachedLive (int i) const;   // == liveVal (prefixe + ids[i]), cache valide
    float lastDisp = -1.0f;
    juce::Point<float> lfoDot() const;   // position de la bille (meme calcul que le dessin)
    // valeur jouee : avec les macros et les LFO (une macro sur l'AMPLITUDE se voit sur la courbe)
    float liveVal (const juce::String& id) const;
};

//==============================================================================
// Onglet de la bande de modulation : clic = affiche, glisser = assigne.
class ModTab : public juce::Component, public juce::SettableTooltipClient
{
public:
    ModTab (AxoneProcessor& p, int source);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void (int)> onSelect;
    bool selected = false;
    int count = 0;
    int src;
private:
    AxoneProcessor& proc;
    bool dragging = false;
};

// Poignee d'une macro : glisser sur une molette = assigner la macro.
class MacroGrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MacroGrip (int source);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }
    int src, count = 0;
private:
    bool dragging = false;
};

// Nombre d'assignations d'une macro (a gauche de sa molette), rien si aucune.
class MacroBadge : public juce::Component
{
public:
    explicit MacroBadge (int source) : src (source) {}
    std::function<void (bool)> onHover;   // survol : surligner les assignations (1.1.36)
    void mouseEnter (const juce::MouseEvent&) override { if (count > 0 && onHover) onHover (true); }
    void mouseExit (const juce::MouseEvent&) override { if (onHover) onHover (false); }
    void paint (juce::Graphics& g) override
    {
        if (count <= 0) return;
        auto b = getLocalBounds().toFloat().withSizeKeepingCentre (17.0f, 17.0f);
        g.setColour (Soft::source (src));
        g.fillEllipse (b);
        g.setColour (juce::Colours::white);
        g.setFont (Soft::font (11.0f, true));
        g.drawText (juce::String (count), b, juce::Justification::centred);
    }
    int src, count = 0;
};

// Diode qui clignote avec le tempo (hote, sinon 120 BPM).
class TempoLed : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TempoLed (AxoneProcessor& p) : proc (p) { setTooltip ("Tempo"); }
    void paint (juce::Graphics&) override;
    void tick();
private:
    AxoneProcessor& proc;
    bool lit = false;
    double freePhase = 0.0, lastMs = 0.0;
    int shownBpm = -1;
    juce::String bpmText;
};

// VU-metres du master (L, R) avec diodes de saturation (clic = effacer).
class MasterMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MasterMeter (AxoneProcessor& p) : proc (p) { setTooltip (TR (U8 ("Niveaux de sortie \xc2\xb7 diodes rouges : saturation (clic pour effacer)"))); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { clipMs[0] = clipMs[1] = 0.0; repaint(); }
    void tick();
private:
    AxoneProcessor& proc;
    float level[2] {}, hold[2] {};
    double clipMs[2] {};
    std::array<juce::int64, 5> drawnKey { -1 };
};

// Bouton de forme de LFO (icone).
class ShapeButton : public juce::Button
{
public:
    explicit ShapeButton (int shape, bool withName = true) : juce::Button ("shape"), shape (shape), named (withName) { setClickingTogglesState (false); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    int shape;
    bool named = true;   // false : seulement la forme, centree
};

// Liste des cibles de la source selectionnee.
class TargetList : public juce::Component
{
public:
    explicit TargetList (AxoneProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    int src = 3;
private:
    AxoneProcessor& proc;
};
