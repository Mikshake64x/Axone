#pragma once
#include <JuceHeader.h>
#include "AboutPage.h"
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "Widgets.h"
#include "GpuOscilloscope.h"
#include "AxoneOptions.h"
#include "GpuWaveView.h"
#include "PresetBrowser.h"
#include "ComputerKeys.h"
#include "HubSendUi.h"
#include "ArpPage.h"
#include "PatchView.h"
#include "HeaderButtons.h"
#include "UniScope.h"
#include "GpuSpectrogram.h"
#include "GpuSurface.h"
#include "GpuVectorscope.h"
#include "MerlinUi.h"
#include "FxUi.h"
#include "PadXY.h"
#include "LinkUi.h"
#include "LoadSplash.h"
#include "TableStudio.h"

// kW : fenetre entiere ; kInner : le synthe (en-tete, panneaux), decale de kOx a droite
// pour laisser la colonne des macros a gauche (1.1.13)
// 1.1.31 : colonne des macros 124 (molette 60, poignee a droite) -> kOx 142
namespace UiSize { constexpr int kW = 1902, kH = 1100, kInner = 1760, kOx = 142; }

// Fondu clair <-> sombre : image de l'ancien aspect et image du nouveau, melangees
// par-dessus le panneau (opaque : rien ne se redessine dessous pendant le fondu).
// Les ecrans OpenGL restent au-dessus et font le meme fondu de leur cote (onStep).
class ThemeFade : public juce::Component, private juce::Timer
{
public:
    // 1.1.59 : l'interface dessous est deja dans son nouvel etat (ecrans OpenGL en direct compris) ;
    // seule l'image d'avant s'efface par-dessus. "to" ne sert plus.
    ThemeFade() { setOpaque (false); setInterceptsMouseClicks (false, false); }
    juce::Image from, to;
    std::function<void (float)> onStep;
    std::function<void()> onDone;
    void start (double ms) { duration = ms; t0 = 0.0; ticks = 0; mix = 0.0f; startTimerHz (60); }
    void finish() { stopTimer(); mix = 1.0f; if (onStep) onStep (1.0f); if (auto d = onDone) { onDone = nullptr; d(); } }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float p = g.getInternalContext().getPhysicalPixelScaleFactor();
        const bool exact = std::abs ((float) from.getWidth() - b.getWidth() * p) < 2.0f;
        if (mix < 1.0f && from.isValid())
        {
            g.setOpacity (1.0f - mix);
            if (exact)
            {
                // pixel pour pixel : pas de reechantillonnage, les textes restent nets
                g.addTransform (juce::AffineTransform::scale (1.0f / p));
                g.drawImageAt (from, 0, 0);
            }
            else
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (from, b);
            }
        }
        // les ecrans OpenGL suivent ce qui est vraiment affiche (sinon ils arrivent avant le reste)
        if (onStep && mix != shownMix) { shownMix = mix; onStep (mix); }
    }
private:
    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (++ticks < 2) return;          // laisse passer l'affichage de la premiere image
        if (t0 <= 0.0) t0 = now;
        const float p = (float) juce::jlimit (0.0, 1.0, (now - t0) / duration);
        mix = p * p * (3.0f - 2.0f * p);  // depart et arrivee en douceur
        repaint();
        if (p >= 1.0f) finish();
    }
    double duration = 320.0, t0 = 0.0;
    int ticks = 0;
    float mix = 0.0f, shownMix = -1.0f;
};

// Contenu de la fenetre, dessine a taille fixe (kW x kH) puis mis a
// l'echelle par AxoneEditor (fenetre redimensionnable, proportions gardees).
class AxonePanel : public juce::Component,
                   public juce::DragAndDropContainer,
                   private juce::Timer
{
public:
    explicit AxonePanel (AxoneProcessor&);
    ~AxonePanel() override;

    int panelWidth() const { return UiSize::kW; }
    std::function<void()> onWidthChanged;
    std::function<void (float)> onScaleRequest;   // Options > Taille (<= 0 : auto)
    std::function<void()> onWoodChanged;
    std::function<void()> onLanguageChanged;
    void showLanguageOptions();   // apres un changement de langue : revient sur la page Language  // cadre bois change (l'editeur se redispose)

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    // 1.1.56 : liste dont l'ordre d'affichage differe de l'index du parametre (id d'item = index + 1)
    struct ChoiceIdAttachment
    {
        ChoiceIdAttachment (juce::RangedAudioParameter& p, juce::ComboBox& b)
            : box (b), att (p, [this] (float v) { box.setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification); })
        {
            box.onChange = [this] { const int id = box.getSelectedId(); if (id > 0) att.setValueAsCompleteGesture ((float) (id - 1)); };
            att.sendInitialUpdate();
        }
        ~ChoiceIdAttachment() { box.onChange = nullptr; }
        juce::ComboBox& box;
        juce::ParameterAttachment att;
    };

    void timerCallback() override;
    // y d'une molette de taille knob pour que disque + nom + valeur soient centres entre top et bottom
    static int centreKnobY (int top, int bottom, int knob) { return top + juce::jmax (0, (bottom - top - (knob + 36)) / 2); }
    ModKnob* addKnob (const juce::String& id, const juce::String& label, int size = 56, bool fader = false);
    void addToggle (juce::TextButton& b, const juce::String& paramId);
    // 1.1.66 : une section eteinte est grisee par un voile (les knobs realistes restent en couleur)
    struct Dimmer : public juce::Component
    {
        std::function<void (juce::Graphics&)> onPaint;
        Dimmer() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
    };
    Dimmer dimmer;
    juce::int64 dimSig = -1;
    void paintDimmed (juce::Graphics&);
    void updateDimmer();
    void selectSource (int s);
    void updateSourcePanel();
    void fillTableBox (int osc);
    void setOscTab (int osc, int tab);
    void updateTableKnobs (int osc);   // molettes de l'onglet ouvert : table 1, table 2 ou liees
    void showLinkPanel (int osc);
    int slotOf (int o) const { return o + 2 * proc.oscTab[o]; }
    void importWav (int osc, const juce::File& f);
    void chooseWav (int osc);
    void drawBackground (juce::Graphics& g);
    void drawMain (juce::Graphics& g);
    juce::Rectangle<int> macroCol;
    void applyTheme (bool dark);          // anime : le bouton glisse, puis tout passe en fondu
    void applyThemeNow (bool dark);       // dessin logiciel seulement (appele par le fondu)
    void startThemeFade (bool dark);
    void fadePatch (bool on);             // PATCH ouvert / ferme en fondu (comme clair / sombre)
    void fadeStudio (bool on);            // 1.1.60 : Studio de tables, meme fondu que le PATCH
    void setStudioMode (bool on);
    bool studioOpen() const { return studio != nullptr && studio->isVisible(); }
    void fadeArp (bool on);               // 1.1.87 : page Arpegiateur, meme fondu
    void setArpMode (bool on);
    bool arpOpen() const { return arpPage != nullptr && arpPage->isVisible(); }
    bool coverOpen() const;               // une vue couvre la zone de gauche (patch, effet, presets, studio)
    std::unique_ptr<ThemeFade> themeFade;
    Soft::InsetFrame scopeFrame, uniFrame, merlinFrame;   // creux du LFO sur l'oscilloscope, l'unisson et les modules
    void layoutFrames();
    // Lot 1 (audit) : un composant place ici l'est directement a sa position finale (decalage
    // kOx compris) et n'est plus bouge par l'aller-retour de resized(). Ecrans OpenGL : une
    // fenetre Windows a part, chaque deplacement se voyait (clignotement).
    void placeFixed (juce::Component* c, juce::Rectangle<int> r);
    void layoutSourcePanel();   // le panneau ENV / LFO seul (clic sur un onglet)
    void applyWaveStyles();
    void applyGraphics();
    AxoneOptions::State optionsState() const;
    void openOptions();
    void closeOptions();
    void setLearn (bool on);
    void initSound();
    void stepPreset (int dir);
    void showCategoryMenu();
    void showSaveDialog (juce::Component* anchor = nullptr);
    void showHubSend (juce::Component* anchor);   // 1.1.72
    std::unique_ptr<HubSendPanel> hubTest;        // captures et essais (AXONE_HUBSEND)
    void openBrowser();
    void closeBrowser();
    void updatePresetLabels();
    void renameMacro (int m);
    void updateMacroLabels();
    int lastMacroNameV = -1;
    juce::TextEditor macroEdit;   // renommage sur place
    int editingMacro = -1;
    void endMacroEdit (bool commit);
    // Annuler / Retablir : le geste commence au clic et se termine au relachement, partout dans Axone
    struct GestureWatch : public juce::MouseListener
    {
        std::function<void()> onDown, onUp;
        void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
        void mouseUp (const juce::MouseEvent&) override { if (onUp) onUp(); }
    } gestureWatch;
    struct ArrowButton : public juce::TextButton
    {
        explicit ArrowButton (bool isRedo) : redo (isRedo) {}
        bool redo;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground (g, *this, juce::Colours::transparentBlack, over, down);
            const auto c = getLocalBounds().toFloat().getCentre();
            const float r = 7.0f, s = redo ? -1.0f : 1.0f;
            juce::Path arc;
            arc.addCentredArc (c.x, c.y + 1.5f, r, r, 0.0f, s * 2.1f, s * -1.35f, true);
            const juce::Colour col = Soft::hdrInk (*this, 1);   // 1.1.75 : violet de l'en-tete
            g.setColour (col);
            g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const float a = s * -1.35f;
            const juce::Point<float> tip (c.x + r * std::sin (a), c.y + 1.5f - r * std::cos (a));
            juce::Path head;
            head.addTriangle (tip.x - s * 4.5f, tip.y - 3.0f, tip.x + s * 1.5f, tip.y - 4.5f, tip.x - s * 0.5f, tip.y + 2.5f);
            g.fillPath (head);
        }
    };
    ArrowButton undoBtn { false }, redoBtn { true };
    bool keyPressed (const juce::KeyPress&) override;
    void doUndo (bool redo);
    // clic n'importe ou pendant le renommage : on valide (comportement classique)
    struct ClickAway : public juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onDown;
        void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (e); }
    } clickAway;
    void setPatchMode (bool on);
    // multi-effet : cases du panneau et fenetre d'un effet (sur la zone de gauche)
    std::unique_ptr<FxUi::Slots> fxSlots;
    std::unique_ptr<FxUi::Window> fxWin;
    // 1.1.62 : toutes les molettes, celles de la fenetre d'effet comprises
    template <typename F> void forEachKnob (F&& f)
    {
        for (auto* k : allKnobs) f (k);
        if (fxWin != nullptr) for (auto* k : fxWin->modKnobs()) f (k);
        if (arpPage != nullptr) for (auto* k : arpPage->modKnobs()) f (k);   // 1.1.90 : DUREE et SWING de l'arpegiateur
    }
    void openFx (int id);
    void closeFx();
    bool fxOpen() const { return fxWin != nullptr && fxWin->isVisible(); }
    // 1.1.70 : PAD X/Y (a la place de la fenetre d'effet), ouvert par son bouton du panneau Multi-effet
    std::unique_ptr<PadPage> xyPage;
    juce::TextButton xyBtn { "PAD X/Y" };
    bool padOpen() const { return xyPage != nullptr && xyPage->isVisible(); }
    void openPad();
    void closePad();
    // 1.1.58 : ecrans OpenGL des tables ecartes hors de la fenetre (patch, effet, presets) au lieu d'etre
    // caches : leur fenetre native garde sa derniere image, plus de cadre blanc quand ils reviennent
    static constexpr int kPark = 30000;
    bool tablesParked = false;
    void parkTables (bool park);
    // 1.1.59 : image du panneau pour un fondu, avec la derniere image de chaque ecran OpenGL a sa place
    juce::Image fadeSnapshot (float scale);
    void applyRoute (int item);
    void syncRoute();
    bool patchOpen() const { return patch != nullptr && patch->isVisible(); }

    AxoneProcessor& proc;
    SoftLook look;
    // pas d'infobulles (1.1.24) : sans TooltipWindow, rien ne s'affiche au survol
    juce::Image bgCache;
    bool standalone = false, learnMode = false;
    std::vector<std::unique_ptr<ButtonAtt>> btnAtts;

    // en-tete
    juce::TextButton audioBtn { "Audio / MIDI" };
    juce::ComboBox sizeBox;   // taille de la fenetre (1.1.29) : 200 a 50 % (1.1.49), pas de poignee
    KebabButton optionsBtn;   // trois points (Merlin Alpha)
    MoonToggle themeBtn;      // clair / sombre (Merlin Alpha)
    std::unique_ptr<TempoLed> tempo;
    juce::TextButton prevBtn { "<" }, nextBtn { ">" }, catBtn, nameBtn, saveBtn { TR ("Enregistrer") };
    std::unique_ptr<PresetInfoButton> infoBtn;   // 1.1.48 : "i" a cote du nom : note, auteur, site
    void showPresetInfo();
    // tests (AXONE_CLICKS) : clics envoyes par le meme chemin qu'une vraie souris (fenetre native -> JUCE)
    void testMouse (juce::Component& c, juce::Point<float> local, int clicks, float dragDx = 0.0f);
    void runClickTest (juce::StringArray steps, juce::String log);
    juce::String lastHit;
    int lastPresetV = -1;
    std::unique_ptr<StarBar> stars;   // note du preset charge

    struct OscUi
    {
        juce::TextButton on { "ON" }, viewBtn, tab1 { "Table 1" }, tab2 { "Table 2" };
        LinkUi::Button link;        // 1.1.29 : a la place d'Importer (import : menu des tables, glisser un .wav)
        ModKnob* pos2 = nullptr;    // POSITION de la table 2 (= knobs2[0])
        std::vector<ModKnob*> knobs2;   // reglages de la table 2 (onglet 2, quand LINK ne les lie pas)
        int shownLink = -1;             // etat LINK affiche (lien + masque)
        ModKnob* morph = nullptr;   // fader MORPH table 1 -> table 2
        juce::ComboBox table;
        std::unique_ptr<GpuWaveView> view;
        std::vector<ModKnob*> knobs;
        juce::Slider send[2];
        std::unique_ptr<SliderAtt> sendAtt[2];
        std::vector<juce::File> userFiles;
    };
    OscUi osc[2];

    juce::TextButton subOn { "ON" };
    juce::OwnedArray<ShapeButton> subShape;   // sinus, triangle, scie, carre (dessines)
    int lastFiltType[2] { -1, -1 };
    std::vector<ModKnob*> subKnobs;

    struct FiltUi
    {
        juce::TextButton on { "ON" };
        juce::ComboBox type;
        std::unique_ptr<ChoiceIdAttachment> typeAtt;   // 1.1.56 : menu trie (id = index du type + 1)
        std::unique_ptr<FilterView> view;
        std::vector<ModKnob*> knobs;
    };
    FiltUi filt[2];
    juce::ComboBox route;

    juce::TextButton noiseOn { "ON" };
    std::vector<ModKnob*> noiseKnobs, macroKnobs;
    juce::OwnedArray<MacroGrip> grips;
    juce::OwnedArray<MacroBadge> badges;
    std::unique_ptr<LoadSplash> splash;   // ecran d'ouverture (logo + barre)
    // audit (verification seulement, rien sans variable d'environnement) :
    // AXONE_RENDERER=0|1 (rendu logiciel / Direct2D), AXONE_WIGGLE=1 (LFO 1 tourne comme a la main)
    bool auditRendererDone = false;
    int auditTick = 0;
    void startSplash (bool quick = false, std::function<void()> onFrozen = {});   // quick : changement de taille (fige, sans page blanche)
    // liste des assignations d'une macro (survol de sa pastille) ; fenetre a part pour passer
    // au-dessus des ecrans OpenGL, ne prend ni clic ni clavier
    struct AssignList : public juce::Component
    {
        juce::StringArray lines;
        juce::Colour col;
        juce::String title;
        float scale = 1.0f;   // echelle d'Axone (fenetre a part : pas de transformation possible)
        void paint (juce::Graphics& g) override
        {
            g.addTransform (juce::AffineTransform::scale (scale));
            auto r = juce::Rectangle<float> ((float) getWidth() / scale, (float) getHeight() / scale).reduced (8.0f);
            juce::Path p; p.addRoundedRectangle (r, 12.0f);
            FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.5f : 0.22f), 10, { 0, 3 }), p);
            g.setColour (Soft::bg); g.fillPath (p);
            g.setColour (Soft::track); g.strokePath (p, juce::PathStrokeType (1.0f));
            auto in = r.reduced (14.0f, 10.0f);
            g.setColour (col);
            g.fillEllipse (in.getX(), in.getY() + 6.0f, 10.0f, 10.0f);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (14.5f, true));
            g.drawText (title, in.removeFromTop (22.0f).withTrimmedLeft (18.0f), juce::Justification::centredLeft, false);
            in.removeFromTop (4.0f);
            g.setFont (Soft::font (13.5f));
            for (auto& l : lines)
            {
                auto row = in.removeFromTop (20.0f);
                g.setColour (col);
                g.fillRoundedRectangle (row.getX() + 3.0f, row.getCentreY() - 2.0f, 4.0f, 4.0f, 2.0f);
                g.setColour (Soft::ink);
                g.drawText (l, row.withTrimmedLeft (16.0f), juce::Justification::centredLeft, false);
            }
        }
    };
    std::unique_ptr<AssignList> assignList;
    void showAssignments (int src, juce::Component* badge);   // badge nul : on cache   // nombre d'assignations, a gauche de la molette

    std::unique_ptr<UniView> uni;
    std::vector<ModKnob*> uKnobs;
    juce::TextButton uniOn { "ON" }, uniO1 { "OSC 1" }, uniO2 { "OSC 2" }, monoBtn { TR ("Graves mono") }, uniRetrig { "Retrig" };

    std::unique_ptr<GpuOscilloscopeDisplay> scope;
    juce::TextButton scopeMono { "MONO" }, scopeStereo, scopeUni { TR ("UNISSON") };
    std::unique_ptr<UniScope> uniScope;
    std::unique_ptr<juce::Component> merlinView;   // module de Merlin Alpha a la place de l'oscilloscope
    int merlinShown = -1;
    void showScopeMenu();
    void setScopeModule (int m);
    GpuModuleBase* merlinGpu() const { return dynamic_cast<GpuModuleBase*> (merlinView.get()); }
    void mouseDown (const juce::MouseEvent& e) override;
    void applyScopeMode();

    juce::TextButton glideOn { "ON" }, legatoBtn { "Legato" }, softClipBtn { "SOFT CLIP" }, monoModeBtn { "MONO" }, polyModeBtn { "POLY" };
    ModKnob* glideKnob = nullptr;
    ModKnob* master = nullptr;
    ModKnob* pitchKnob = nullptr;
    ModKnob* vibratoKnob = nullptr;   // 1.1.35 : molette Vibrato (bouton seul, pas encore branche)
    std::unique_ptr<MasterMeter> meter;

    juce::OwnedArray<ModTab> tabs;
    std::unique_ptr<SourceView> srcView;
    juce::OpenGLContext srcGl;   // graphe ENV / LFO dessine par la carte graphique
    void updateSrcGl();
    juce::OwnedArray<ShapeButton> shapes;
    juce::TextButton syncBtn { "Sync tempo" }, retrigBtn { "Retrig" }, lfoOnBtn { "ON" };
    std::unique_ptr<ButtonAtt> syncAtt, retrigAtt, lfoOnAtt;
    std::unique_ptr<TargetList> targets;
    std::vector<ModKnob*> srcKnobs[Params::kNumEnvs + Params::kNumLfos];
    juce::Label srcLabel;
    int selSrc = Params::kNumEnvs;   // LFO 1

    juce::OwnedArray<ModKnob> allKnobs;
    std::unique_ptr<juce::FileChooser> chooser;
    int lastModV = -1, lastAmtV = -1, lastCcV = -1, lastLearn = -2, lastPoly = -1, tick = 0;
    bool lastSync[Params::kNumLfos] {};
    // Lot 2 (audit) : reglages lus a chaque tic, retrouves une seule fois (avant : texte + recherche)
    void cacheTickParams();
    std::atomic<float>* rawLink[2] {}, * rawLkMask[2] {}, * rawSync[Params::kNumLfos] {}, * rawFType[2] {};
    std::atomic<float>* rawSShape = nullptr, * rawMono = nullptr;
    float liveMods[SynthEngine::kMaxTargets] {};   // modulations d'apercu du tic (une fois pour toutes les molettes)

    juce::Rectangle<int> oscPanel[2], subPanel, filterPanel, noisePanel, macroPanel, fxPanel, srcPanel, scopePanel, uniPanel, outPanel;

    juce::TextButton patchBtn { "PATCH" };
    std::unique_ptr<PatchView> patch;
    juce::TextButton studioBtn { "STUDIO" };   // 1.1.60 : Studio de tables
    std::unique_ptr<TableStudio> studio;
    juce::TextButton arpBtn { "ARP" };   // 1.1.87 : arpegiateur
    std::unique_ptr<ArpPage> arpPage;
    AxoneOptions options;   // tiroir Options, par-dessus tout
    AboutPage about;   // clic sur le logo : par-dessus tout
    LogoHit logoHit;
    void openAbout();
    void closeAbout();
    std::unique_ptr<PresetBrowser> browser;
    std::unique_ptr<ComputerKeys> compKeys;   // 1.1.84 : clavier d'ordinateur (appli autonome)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AxonePanel)
};

class AxoneEditor : public juce::AudioProcessorEditor, public GlCompositor::Owner
{
public:
    explicit AxoneEditor (AxoneProcessor&);
    ~AxoneEditor() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
private:
    // cadre bois (Sevenpack Alpha) : le synthe pose dessus, un peu plus petit, coins arrondis
    juce::Image woodImage, woodCache;
    juce::Rectangle<float> panelArea;
    void loadWood();
    static constexpr int kWood = 14;   // bois visible autour du synthe (unites de kW)
    int totalW() const;
    int totalH() const;
    float autoScale() const;
    float fixedScale() const;   // Options > Taille
    AxoneProcessor& proc;
    SoftLook look;
    // 1.1.59 : une seule surface OpenGL pour toute la fenetre (declaree avant le panneau :
    // detruite apres lui, ses ecrans s'en detachent d'abord)
    std::unique_ptr<GlCompositor> glComp;
    GlCompositor* glCompositor() override { return glComp.get(); }
    std::unique_ptr<AxonePanel> panel;
    void buildPanel();
    void rebuildForLanguage();
    void applySize (float scale);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AxoneEditor)
};
