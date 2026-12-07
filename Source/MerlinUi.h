#pragma once
#include <JuceHeader.h>
#include "MerlinHost.h"
#include "Lang.h"
#include "AppMode.h"
#ifndef TRK
#define TRK(s) juce::String (juce::CharPointer_UTF8 (s))   // texte non traduit (Merlin)
#endif
#include <map>
#include <atomic>

// Axone : pieces de l'interface de Merlin Alpha utilisees par ses modules,
// dans l'espace de noms Merlin (WaveUi d'Axone garde ses propres Col / Neu / Ui).
namespace Merlin
{
namespace Col {
    inline juce::Colour bg      { 0xFF030A0A };
    inline juce::Colour panel   { 0xFF070F0E };
    inline juce::Colour grid    { 0xFF0B3030 };
    inline juce::Colour gridCtr { 0xFF0F4040 };
    inline juce::Colour border  { 0xFF1A3535 };
    inline juce::Colour textHi  { 0xFFC8FFE8 };
    inline juce::Colour textMid { 0xFF7AB8A8 };
    inline juce::Colour accent  { 0xFF00FFB2 };
    inline juce::Colour knobDim { 0xFF0A2828 };
    inline juce::Colour midCol  { 0xFF00FFB2 };
    inline juce::Colour sideCol { 0xFFB266FF };
    // Dégradé du spectrogramme 3D (creux → milieu → pic) — entièrement
    // indépendant de Col::accent (qui reste l'accent général de l'interface).
    inline juce::Colour spectroLow  { 0xFF030A0F };
    inline juce::Colour spectroMid  { 0xFFB0B0B0 };
    inline juce::Colour spectroHigh { 0xFFFFFFFF };

    // Écrans « Papier » (v1.75) : en thème clair, les écrans des modules
    // passent en clair (option lightScreens) et Theme::applyCustom() remplace
    // la palette par sa version encre sur papier. generation change à chaque
    // nouvelle palette : un module qui garde un fond en cache le refait
    // quand elle a bougé.
    inline bool paper      { false };
    inline int  generation { 0 };
    // palette sombre, gardée en écrans Papier : l'oscilloscope reste sombre en
    // thème clair, titre et faders compris
    inline juce::Colour darkAccent  { 0xFF00FFB2 };
    inline juce::Colour darkTextHi  { 0xFFC8FFE8 };
    inline juce::Colour darkTextMid { 0xFF7AB8A8 };
    // couleur vive pensée pour un fond noir → version lisible sur papier
    // (inchangée sur écran sombre)
    juce::Colour ink(juce::Colour c);
    // lumière (blanc) sur écran sombre → encre (texte foncé) sur papier
    inline juce::Colour light(float alpha) { return (paper ? textHi : juce::Colours::white).withAlpha(alpha); }
    // ombre portée sous un texte ou un trait : noire sur écran sombre, halo blanc sur papier
    inline juce::Colour shade(float alpha) { return (paper ? juce::Colours::white : juce::Colours::black).withAlpha(alpha); }
    // couleur propre à chaque fond (fonds, creux, pistes des écrans)
    inline juce::Colour pick(juce::Colour onDark, juce::Colour onPaper) { return paper ? onPaper : onDark; }
    // trace plus forte quand le signal monte : vers le blanc sur écran sombre,
    // vers l'encre sur papier
    // dégradé de niveau des spectrogrammes sur papier (bas pâle → haut rouge,
    // comme le spectre), à la place d'inferno qui part du noir
    juce::Colour paperHeat(float t);
    inline juce::Colour hot(juce::Colour c, float k) { return paper ? c.interpolatedWith(textHi, k*0.45f) : c.interpolatedWith(juce::Colours::white, k); }

    // Options > Graphismes > Saturation des couleurs (v1.81.65, fader 0..100 % ;
    // avant : Actuel / Vif / Très vif = 0 / 50 / 100). Saturation + contraste des
    // seules couleurs (passe GPU, Col::viv en 2D), gris/noir/blanc intacts.
    inline std::atomic<int> vivid { 0 };
    inline void vividParams(int v, float& sat, float& con)
    {
        const float a = (float) juce::jlimit(0, 100, v) * 0.01f;
        sat = 1.f + 0.5f*a;
        con = 1.f + 0.08f*a;
    }
    // couleur / dégradé intensifiés selon vivid (tels quels à 0) : modules 2D
    juce::Colour viv(juce::Colour c);
    juce::ColourGradient viv(juce::ColourGradient g);

    // Mode daltonien (v1.81.81, Options › Apparence) : 0 off, 1 rouge-vert
    // (teintes remappées : vert → bleu, rouge → orange, jaune gardé), 2
    // deutéranopie, 3 protanopie, 4 tritanopie (filtre de daltonisation : les
    // écarts invisibles pour cet œil sont reportés sur des teintes visibles).
    // Gris, noir et blanc intacts. Appliqué UNE fois par couleur, au moment du
    // dessin (g.setColour / setGradientFill / fillAll enveloppés par Col::cb)
    // pour le 2D, dans la passe couleurs GPU pour les modules OpenGL (leurs
    // images de fond envoyées à la carte ne passent donc PAS par cb).
    enum { kCvdOff=0, kCvdRemap=1, kCvdDeut=2, kCvdProt=3, kCvdTrit=4, kCvdCount=5 };
    inline std::atomic<int> cvd { kCvdOff };
    void cvdMatrix(int mode, float m[9]);          // daltonisation (modes 2..4), ligne par ligne
    juce::Colour cvdApply(int mode, juce::Colour c);
    inline juce::Colour cb(juce::Colour c) { const int m=cvd.load(); return m==kCvdOff ? c : cvdApply(m, c); }
    juce::ColourGradient cb(juce::ColourGradient g);
}


// ── Thème (couleurs) ─────────────────────────────────────────────────────────
namespace Theme {
    // Palettes rapides : accent + grille assortie (le reste — gridCtr/border/
    // panel/textMid/knobDim — est dérivé automatiquement par applyCustom()).
    struct Palette { uint32_t accent; uint32_t grid; const char* name; };
    static constexpr int NUM_PALETTES = 5;
    extern const Palette palettes[NUM_PALETTES];
    // Menu couleurs entièrement personnalisable : un rôle par élément clé,
    // les teintes dérivées (gridCtr/border/panel/textMid/knobDim) sont
    // recalculées à partir d'eux pour garder l'interface cohérente. Les
    // palettes rapides passent aussi par cette même fonction.
    struct CustomColors { uint32_t accent, grid, bg, text, side, spectroLow, spectroMid, spectroHigh; };
    void applyCustom(const CustomColors&);
}

// ── Châssis neumorphique ─────────────────────────────────────────────────────
// Couleurs du "corps" de l'appli (plaque, cartes, barre de titre, barre de
// contrôles) — les écrans des modules gardent les couleurs Col::. Fixées par
// Neu::apply() selon le template (sombre ou clair).
namespace Neu {
    inline bool         light       { false };
    inline bool         highContrast{ false };        // reliefs, contours et textes renforcés
    inline juce::Colour surface     { 0xFF262A30 };   // plaque et cartes
    inline juce::Colour frame       { 0xFF1D2025 };   // pourtour sans décor
    inline juce::Colour well        { 0xFF181B1F };   // creux autour des écrans
    inline juce::Colour bezel       { 0xFF111417 };   // lunette sombre autour des écrans (clair comme sombre)
    inline juce::Colour shadowDark  { 0xA0000000 };
    inline juce::Colour shadowLight { 0x14FFFFFF };
    inline juce::Colour text        { 0xFFD9DFE7 };
    inline juce::Colour textDim     { 0xFF8B95A3 };
    // slate : thème sombre en ardoise (design de Sunny, v1.73), sinon gris d'origine
    // paperScreens : écrans des modules en clair quand le thème est clair (Col::paper)
    void apply(bool lightTint, bool contrast, bool slate=false, bool paperScreens=false);
    juce::Colour accentInk();   // accent lisible sur le châssis (assombri en clair)
    juce::ColourGradient plateFace(juce::Rectangle<float>);   // face de la plaque, en diagonale

    // Relief : carte en saillie (deux ombres) ou creux (ombres internes).
    void drawRaised(juce::Graphics&, juce::Rectangle<float>, float radius, float depth);
    void drawInset (juce::Graphics&, juce::Rectangle<float>, float radius, float depth);

    // Écrans des modules « à lunette » (v1.55) : coins de 12 px dans un cadre
    // sombre de 4 px — en mode clair, l'écran noir n'a plus l'air collé sur le gris
    inline constexpr float screenRadius = 12.f;
    inline constexpr float bezelW       = 4.f;
    void drawBezel(juce::Graphics&, juce::Rectangle<float> screen);        // cadre, sous le module
    // darkScreen : écran resté sombre en thème clair (oscilloscope)
    void drawScreenGlass(juce::Graphics&, juce::Rectangle<float> screen, bool darkScreen=false);  // coins + bord de la vitre, au-dessus
}

// Lisibilité : facteur appliqué aux tailles de texte de l'interface
// (interrupteur "Aa" en haut à gauche — lecture à distance).
namespace Ui {
    inline float textScale { 1.0f };
    constexpr float kLargeTextScale = 1.3f;
    // repli de police selon la langue (Lang::withScriptFallback : japonais, chinois, coréen, russe)
    inline juce::Font iceland(float h) { return juce::Font(Lang::withScriptFallback(juce::FontOptions().withName("Iceland").withHeight(h*textScale))); }
    inline juce::Font plain  (float h) { return juce::Font(Lang::withScriptFallback(juce::FontOptions(h*textScale))); }
    // Taille de l'interface : l'éditeur est conçu pour un écran de 1080 lignes
    // (logiques). v1.81.77 : au-delà, tout est agrandi exactement d'autant
    // (1440 : ×1,333, 2160 : ×2, 4320 (8K) : ×4, 8640 (16K) : ×8 ; v1.81.78 :
    // plus de plafond ×3 ; Mac Retina / 5K : hauteur en points, « ressemble à
    // 2560 × 1440 » = 1440 points → ×1,333) — Merlin a le même aspect et les
    // mêmes tailles de slots qu'en 1080p, à toutes les résolutions ; en 1080p
    // (ou moins), ×1 comme avant. Réglage 100..200 : pourcentage de cette
    // taille (avant : pourcentage fixe, 100 % rendait tout petit en 2K / 4K).
    inline float uiScaleFor(int setting, const juce::Displays::Display* d)
    {
        const float screen = d==nullptr ? 1.f
                           : juce::jmax(1.f, (float)d->logicalBounds.getHeight()/1080.f);
        return setting>0 ? screen*(float)setting/100.f : screen;
    }
    // taille déjà mise à l'échelle par l'appelant (ex. texte ajusté à une largeur)
    inline juce::Font icelandAbs(float h) { return juce::Font(Lang::withScriptFallback(juce::FontOptions().withName("Iceland").withHeight(h))); }

    // Bande de titre des modules : un glisser qui y commence détache le module
    // (appli) et ne fait jamais tourner / basculer les vues 3D
    inline float titleStripHeight() { return 22.f*textScale; }
    // Titre d'un module (deux styles à l'essai, Options › Affichage) : 1 filet
    // d'accent qui s'efface vers la droite, 2 bandeau fermé par une ligne. La
    // ligne tient dans la place du titre, les mesures ne bougent pas : à 19 px,
    // sous le texte et au-dessus du contenu (22 px) ; plus bas si un bouton descend.
    inline int titleStyle { 1 };
    inline int logoColour { 0 };   // lettres du logo de Sunny (à l'essai) : 0 gris gravé, 1 vert de Sunny
    inline constexpr float kTitleLineY = 19.f;
    // endX : fin de la ligne si elle doit s'arrêter avant un obstacle (0 = bord)
    // darkScreen : écran resté sombre en thème clair (oscilloscope)
    void drawTitleDecor(juce::Graphics&, float width, float lineY=kTitleLineY, float endX=0.f, bool darkScreen=false);
    // fin de la ligne avant l'anneau d'un vectorscope, s'il monte jusque-là
    float titleEndBeforeRing(float cx, float cy, float r);
    // Corrélation des vectorscopes (à l'essai, Options › Affichage) : 0 barre
    // sous le cercle, 1 curseur sur le demi-cercle bas du cerclage, 2 idem gradué
    inline int corrStyle { 1 };
    void drawCorrRing(juce::Graphics&, float cx, float cy, float r, float corr, float height);

    // Gros texte (Aa) : une ligne dont la police rétrécit juste assez pour tenir
    // dans sa largeur — jamais de « … », les mesures restent entières
    inline juce::Font fitFont(juce::Font f, const juce::String& t, float maxW, float minH=6.f)
    {
        const float w=juce::GlyphArrangement::getStringWidth(f, t);
        return (w>maxW && w>0.f) ? f.withHeight(juce::jmax(minH, f.getHeight()*maxW/w)) : f;
    }
    inline void drawFit(juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Font f)
    {
        g.setFont(fitFont(f, t, r.getWidth()));
        g.drawText(t, r, j, false);
    }
    // titre de module à côté de boutons : s'il devait trop rétrécir, le premier
    // mot ("SPECTROGRAM") saute — "GPU - SURFACE" plutôt qu'un titre minuscule
    inline void drawTitleFit(juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Font f)
    {
        juce::String s=t;
        if(fitFont(f, s, r.getWidth()).getHeight()<f.getHeight()*0.8f && t.containsChar(' '))
            s=t.fromFirstOccurrenceOf(" ", false, false);
        drawFit(g, s, r, juce::Justification::left, f);
    }
    // libellés d'axe centrés sur x, sur une rangée, sans chevauchement : les
    // prioritaires d'abord (100, 1k, 10k…), les autres là où il reste de la place
    struct AxisLabel { float x; juce::String text; bool priority; };
    void drawAxisLabels(juce::Graphics&, const std::vector<AxisLabel>&, float y, float h, juce::Range<float> clipX, float gap=4.f);
}

// Lecture au survol des spectrogrammes : bulle fréquence / amplitude / instant
// placée près du point survolé, sans sortir de la zone.
namespace SpectroReadout {
    void draw(juce::Graphics&, juce::Rectangle<float> area, juce::Point<float> at,
              float hz, float db, float ageSec);
    // même bulle, trois lignes libres (deux grandes, une petite)
    void drawLines(juce::Graphics&, juce::Rectangle<float> area, juce::Point<float> at,
                   const juce::String& line1, const juce::String& line2, const juce::String& line3);
    juce::String formatHz(float hz);
    // la bulle de draw() rendue dans une image (scale : pixels par point) ; box :
    // sa place dans area. Sert aux modules GPU : la bulle est collée par le thread
    // de rendu, sans repeindre le calque 2D (v1.81.57)
    juce::Image renderBubble(juce::Rectangle<float> area, juce::Point<float> at,
                             float hz, float db, float ageSec, float scale, juce::Rectangle<float>& box);
    // même bulle, première ligne libre (Stereogram : position stéréo au lieu des Hz)
    juce::Image renderBubbleText(juce::Rectangle<float> area, juce::Point<float> at, const juce::String& line1,
                                 float db, float ageSec, float scale, juce::Rectangle<float>& box);

    // Repères des spectrogrammes (CPU et GPU)
    // échelle de temps : pas lisible selon la durée affichée, libellé "0 s" / "-1.5 s"
    float timeTickStep(float spanSec);
    juce::String formatTimeTick(float sec, float step);
    // fréquences sous le relief, sans chevauchement : les décades (100, 1k,
    // 10k…) d'abord, les autres seulement s'il reste de la place.
    // posAt(hz, at) donne le haut-centre du libellé (false = hors champ).
    void drawFreqMarks(juce::Graphics&, float topHz, std::function<bool(float, juce::Point<float>&)> posAt,
                       float labelH, juce::Rectangle<float> clip);
    // texte lisible sur un relief clair ou sombre (ombre portée discrète)
    void drawShadowedText(juce::Graphics&, const juce::String&, juce::Rectangle<float>, juce::Justification, juce::Colour);
}

//==============================================================================
// Spec3D — style "Blocks 3D" du module Spectrum (interrupteur cube en haut à
// gauche) : chaque bande devient un bloc 3D — face avant, flanc, dessus — en
// gardant le dégradé de couleur calé sur l'échelle des dB (comme le Classic).
//==============================================================================
namespace Spec3D {
    float depthFor(float slotW);   // profondeur du bloc selon la largeur de bande
    // dégradé de niveau (rouge en haut -> turquoise en bas), calé sur le tracé
    juce::ColourGradient levelGradient(float plotTop, float plotBottom);
    // dalle au pied d'une bande
    void drawSocle(juce::Graphics&, juce::Rectangle<float> slot);
    // bloc d'une bande : slot = colonne entière, top = y du niveau ; front et
    // side = dégradé de niveau (side décalé de la profondeur) ; peakY < 0 si
    // pas de crête
    void drawBlock(juce::Graphics&, juce::Rectangle<float> slot, float top, juce::Colour topCol,
                   const juce::ColourGradient& front, const juce::ColourGradient& side,
                   float peakY, juce::Colour peakCol);
}

//==============================================================================
// NeuAnimButton — bouton neumorphique animé de la barre de contrôles :
// passage en relief / enfoncé avec un petit rebond, onde à l'endroit du clic,
// lueur d'accent et barre lumineuse qui s'ouvre sous le texte quand il est actif.
//==============================================================================
class NeuAnimButton : public juce::TextButton, private juce::Timer
{
public:
    using juce::TextButton::TextButton;
    ~NeuAnimButton() override { stopTimer(); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void mouseDown(const juce::MouseEvent&) override;
    // flèche (1 = haut, -1 = bas) dessinée à la place du texte ; marge de relief
    // réduite pour les petits boutons empilés
    void setArrow(int dir) { arrowDir=dir; repaint(); }
    // marge plus large pour un bouton isolé : tout le relief tient dans les bounds
    // (sinon l'ombre est coupée en carré), seul le bouton lui-même reste cliquable
    void setReliefMargin(float m) { reliefMargin=m; repaint(); }
    // symbole marche/arrêt à la place du texte (accent en marche, rouge à l'arrêt)
    void setPowerIcon() { arrowDir=2; repaint(); }
    bool hitTest(int x, int y) override { return reliefMargin<0.f || getLocalBounds().toFloat().reduced(reliefMargin).contains((float)x, (float)y); }
    // v1.81.89 : sans infobulle posée, HOLD en reçoit une d'office (tous les modules)
    juce::String getTooltip() override;
private:
    int   arrowDir { 0 };
    float reliefMargin { -1.f };   // < 0 : marge standard
    void timerCallback() override;
    void kick() { if(!isTimerRunning()) startTimerHz(60); }
    float press { 0.f }, pressVel { 0.f };   // 0 = en relief, 1 = enfoncé (ressort)
    float hover { 0.f }, glow { 0.f };       // survol, état actif
    float ripple { -1.f };                   // progression de l'onde (-1 = aucune)
    juce::Point<float> ripplePos;
    bool  initialised { false };
};

// pilote le RELEASE (temps de lissage/décroissance) local à CE module,
// indépendamment des autres — remplace l'ancien RELEASE global de la barre
// de contrôles.
//==============================================================================
constexpr float kReleaseFaderW = 26.f;

class ReleaseFader : public juce::Component, public juce::SettableTooltipClient
{
public:
    ReleaseFader() { range.setSkewForCentre(1.0f); }
    // v1.81.89 : infobulle posée, sinon une d'office selon l'étiquette (REL, TIME, AMP)
    juce::String getTooltip() override;
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp   (const juce::MouseEvent&) override { dragging=false; repaint(); }
    void mouseEnter(const juce::MouseEvent&) override { hovered=true;   repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovered=false;  repaint(); }
    void mouseDoubleClick(const juce::MouseEvent&) override { setValue(getDefault ? getDefault() : defaultValue); }
    std::function<float()> getDefault;   // valeur du double-clic calculée à la volée (ex. 25 ms au taux courant)
    void setValue(float v, juce::NotificationType nt = juce::sendNotification)
    {
        v = range.snapToLegalValue(v);
        if(std::abs(v-value)<0.0001f) return;
        value=v; repaint();
        if(nt!=juce::dontSendNotification && onValueChange) onValueChange(value);
    }
    float getValue() const { return value; }
    std::function<void(float)> onValueChange;
    std::function<juce::String(float)> formatValue;   // affichage de la valeur (défaut : secondes, "1.0s")
    void setHorizontal(bool h) { horizontal=h; repaint(); }   // rail horizontal : étiquette à gauche, valeur à droite
    void setDarkScreen(bool d) { darkScreen=d; repaint(); }   // posé sur un écran resté sombre en thème clair
    // autre usage que le RELEASE (ex. TIME des spectrogrammes) : étiquette,
    // plage (milieu de course = centre), valeur du double-clic
    void configure(const juce::String& newLabel, float lo, float hi, float centre, float def)
    {
        label=newLabel;
        range=juce::NormalisableRange<float>(lo, hi);
        range.setSkewForCentre(centre);
        defaultValue=def;
        value=range.snapToLegalValue(value);
        repaint();
    }
private:
    void setFromPos(juce::Point<int> p);
    juce::String valueText() const { return formatValue ? formatValue(value) : juce::String(value,1)+"s"; }
    juce::NormalisableRange<float> range { 0.1f, 5.0f };
    float value        { 0.4f };
    float defaultValue { 0.4f };
    juce::String label { "REL" };
    bool  hovered { false }, dragging { false }, horizontal { false }, darkScreen { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ReleaseFader)
};


//==============================================================================
// SpectrumDisplayLeak
//==============================================================================
class SpectrumDisplayLeak : public juce::Component, private juce::Timer
{
public:
    explicit SpectrumDisplayLeak(MerlinHost&);
    ~SpectrumDisplayLeak() override;
    void paint  (juce::Graphics&) override;
    void resized() override;

    void setPeakHoldEnabled(bool b)  { peakOn=b; if(!b)resetPeaks(); }
    void setPeakHoldSec    (float s) { peakHoldSec=s; }
    void setReleaseSec     (float s);
    // Recharge le fader RELEASE local depuis l'état persisté du processor
    // (appelé après ouverture d'un projet/preset).
    void syncReleaseFromProcessor() { relFader.setValue(processor.spectrumReleaseSec,juce::dontSendNotification); setReleaseSec(processor.spectrumReleaseSec); }
    void setDbRange        (float r) { dbRange=r; resetPeaks(); invalidateCache(); }
    void setActiveBands    (int n);
    void setAnalysisMode   (MerlinHost::AnalysisMode m){ analysisMode=m; resetPeaks(); }
    void resetAll();
    void setFrameRateHz(int hz) { if(hz<=0){ stopTimer(); return; } currentHz=hz; startTimerHz(hz); setReleaseSec(releaseSec); }
    int  getActiveBands()   const { return activeBands; }
    bool isGlobalClipping() const { return globalClipLatch; }
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp  (const juce::MouseEvent&) override;
    // Efface la sélection de bandes locale (appelé quand un AUTRE module
    // efface celle des autres — un seul module sélectionné à la fois).
    void clearBandSelection() { multiSelectMask=0; soloBand=-1; lastDragBand=-1; repaint(); }   // comme Merlin MTR : ne touche pas à l'écoute
    // Notifié quand CE module vient de modifier sa propre sélection (clic/glisser) —
    // câblé par LeakEditor pour effacer la sélection des autres modules.
    std::function<void()> onSelectionChanged;
    // Style Blocks 3D (interrupteur cube) — false = Classic
    void set3D(bool b) { if(b!=blocks3D){ blocks3D=b; repaint(); } }
    // CREST (v1.81.68, aperçu « B ») : RMS en barre, écart jusqu'à la crête coloré et chiffré
    void setCrestMode(bool b) { if(b!=crestMode){ crestMode=b; forceTipRefresh=true; repaint(); } }

private:
    bool  crestMode { false };
    float crestRms[MerlinHost::N_BANDS] {}, crestPk[MerlinHost::N_BANDS] {};
    float prevCrest[MerlinHost::N_BANDS] {};
    static constexpr int NMAX = MerlinHost::N_BANDS;
    static const char* BAND_LABELS_15[MerlinHost::N_BANDS_15+MerlinHost::N_EXTRA_15];
    static const char* BAND_LABELS_31[MerlinHost::N_BANDS_31+MerlinHost::N_EXTRA_31];
    static const char* BAND_LABELS_62[MerlinHost::N_BANDS_62+MerlinHost::N_EXTRA_62];

    void timerCallback() override;
    void resetPeaks();
    void invalidateCache();
    void rebuildCache();

    float padL() const { return cachedPadL; }
    float padR() const { return 4.f; }
    float padT() const { return 22.f; }
    float padB() const { return cachedPadB; }   // étiquettes de fréquence (2 rangées), calculée dans rebuildCache
    float cachedPadB { 34.f };
    float freqToX(float f) const;
    float dbToY  (float db) const;
    int   xToBand(float px) const;

    ReleaseFader relFader;

    struct BandCache { float x{0},bw{0},labelX{0},labelY{0}; bool showLabel{false}; };
    BandCache barCache[NMAX];
    bool  cacheValid    { false };
    int   cacheGen      { -1 };   // Col::generation du cache (palette écrans Papier / sombres)
    bool  gridImageValid{ false };
    float cachedPadL{ 38.f }, cachedGW{ 600.f }, cachedGH{ 250.f };
    float cachedLogMin{ 1.30103f }, cachedLogMax{ 4.30103f };   // axe log (bords des bandes extrêmes)
    juce::Image gridImage;
    juce::Image barGradImage;
    juce::Font  labelFont { juce::FontOptions().withName("Iceland").withHeight(8.f) };
    float       labelFontSize { 0.f };

    MerlinHost& processor;
    int  activeBands { 31 };
    int  cacheMode   { 31 };   // résolution (15/31/62) du dernier rebuildCache : étiquettes
    MerlinHost::AnalysisMode analysisMode { MerlinHost::AnalysisMode::Stereo };

    float levels    [NMAX] {};
    float sideLevel [NMAX] {};
    float peaks     [NMAX] {};
    float sidePeaks [NMAX] {};
    float prevPeaks    [NMAX] {};  // dernière valeur repeinte — référence du dirty-check
    float prevSidePeaks[NMAX] {};
    float peakTimers    [NMAX] {};
    float sidePeakTimers[NMAX] {};
    bool  clipLatch [NMAX] {};
    int   clipHoldF [NMAX] {};
    bool  globalClipLatch { false };
    float bandBuf[NMAX] {}, sideBuf[NMAX] {};
    float prevLevels[NMAX] {}, prevSideLevel[NMAX] {};

    bool  peakOn { true };
    int   currentHz { 60 };   // fréquence réelle du timer — pilote le dt des lissages
    float peakHoldSec{2.f}, releaseSec{1.f}, dbRange{50.f};
    double lastTickMs { 0.0 };   // instant de l'image précédente (pas réel des lissages / du hold)

    int          hoveredBand    { -1 };
    int          soloBand       { -1 };
    // ── Sélection multi-bandes (Ctrl+clic / Ctrl+glisser) ──
    uint64_t     multiSelectMask{ 0 };
    int          lastDragBand   { -1 };
    float        hoverPixX      { 0.f };
    int          lastHoveredBand{ -1 };
    juce::String cachedTipStr;
    float        cachedTipW     { 0.f };
    // Rafraîchissement périodique du tooltip (les dB doivent bouger même
    // si le curseur reste immobile sur la même bande)
    int          hoverRefreshCounter { 0 };
    bool         forceTipRefresh    { false };
    static constexpr int HOVER_REFRESH_FRAMES = 30; // ~0.5s à 60Hz

    juce::RectangleList<float> barRects[5], peakRects[5];
    juce::RectangleList<float> sideRects, refRects, clipOn, clipOff;

    bool  blocks3D { false };   // style Blocks 3D (sinon Classic)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayLeak)
};

//==============================================================================
// MultibandCorrDisplay — corrélation L/R par bande fréquentielle
// Barres : cyan = en phase (+1), rouge = en opposition (-1)
//==============================================================================
class MultibandCorrDisplay : public juce::Component, private juce::Timer
{
public:
    explicit MultibandCorrDisplay(MerlinHost&);
    ~MultibandCorrDisplay() override { stopTimer(); }
    void paint  (juce::Graphics&) override;
    void resized() override;
    void setReleaseSec(float s);
    void syncReleaseFromProcessor() { relFader.setValue(processor.corrReleaseSec,juce::dontSendNotification); setReleaseSec(processor.corrReleaseSec); }
    void setFrameRateHz(int hz) { if(hz<=0){ stopTimer(); return; } currentHz=hz; startTimerHz(hz); setReleaseSec(releaseSec); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp  (const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void clearBandSelection() { multiSelectMask=0; soloBand=-1; lastDragBand=-1; repaint(); }   // comme Merlin MTR : ne touche pas à l'écoute
    std::function<void()> onSelectionChanged;
private:
    void timerCallback() override;
    int  xToBand(float px) const;
    MerlinHost& processor;
    ReleaseFader relFader;
    int   currentHz { 60 };   // fréquence réelle du timer — pilote le dt du lissage
    static constexpr int NMAX = MerlinHost::N_BANDS;
    float rawCorr[NMAX] {};   // valeur brute lue depuis le processor
    float corr[NMAX] {};      // valeur lissée affichée (pilotée par RELEASE)
    float prevCorr[NMAX] {};  // dernière valeur repeinte — référence du dirty-check
    float releaseSec { 0.4f };
    int   soloBand    { -1 };
    // ── Sélection multi-bandes (Ctrl+clic / Ctrl+glisser) ──
    uint64_t multiSelectMask { 0 };
    int      lastDragBand    { -1 };
    int   hoveredBand { -1 };
    float hoverPixX   { 0.f };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultibandCorrDisplay)
};

//==============================================================================
// PanoramaLedDisplay — "Panorama LED" (design D validé sur preview) : une
// colonne de LED par bande, de L (haut) à R (bas). La LED de la position
// stéréo s'allume, ses voisines selon la largeur (1 - corrélation) ; l'éclat
// suit le niveau. Couleur de chaque LED selon sa place, comme le Panorama :
// turquoise au centre -> vert -> jaune -> orange -> rouge aux bords.
// Même cadre que le Panorama (rail REL, L/C/R, échelle %), même release.
//==============================================================================
class PanoramaLedDisplay : public juce::Component, private juce::Timer
{
public:
    explicit PanoramaLedDisplay(MerlinHost&);
    ~PanoramaLedDisplay() override { stopTimer(); }
    void paint  (juce::Graphics&) override;
    void resized() override;
    void setFrameRateHz(int hz) { if(hz<=0){ stopTimer(); return; } currentHz=hz; startTimerHz(hz); }
    void syncReleaseFromProcessor() { relFader.setValue(processor.panoReleaseSec,juce::dontSendNotification); }
    void mouseMove(const juce::MouseEvent& e) override { hoverX=e.position.x; hovering=true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override   { hovering=false; repaint(); }
private:
    void timerCallback() override;
    static juce::Colour ledColour(float dev);   // dev -1..+1 (écart au centre)
    MerlinHost& processor;
    ReleaseFader relFader;
    int   currentHz { 60 };
    static constexpr int NMAX = MerlinHost::N_BANDS;
    float inPan[NMAX] {}, inDb[NMAX] {}, inCorr[NMAX] {};
    float panS[NMAX] {}, levS[NMAX] {}, widS[NMAX] {}, dbS[NMAX] {};
    int   nBands { 0 };
    bool  wasActive { false };      // au moins une LED allumée à la dernière image
    juce::Image offGrid;            // LED éteintes (mise en cache par taille / résolution)
    int   offKey { 0 };
    float hoverX { 0.f };
    bool  hovering { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PanoramaLedDisplay)
};
} // namespace Merlin
