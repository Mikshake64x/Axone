#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <vector>
#include "GpuModule.h"
#include "WaveUi.h"   // NeuSlider, NeuButton (barre Ultra)

class ReleaseFader;   // PluginEditor.h

//==============================================================================
// GpuOscilloscopeDisplay — oscilloscope rendu par la carte graphique.
//
// Les images sont cadencées par la synchro de l'écran (une sur deux à 30 i/s
// sur un écran 60 Hz) et la capture + le tracé se font sur le thread OpenGL :
// plus d'à-coups quand l'interface est chargée (l'ancien oscilloscope 2D
// dépendait du timer du thread de messages, irrégulier).
//
// Quatre styles (Options > Affichage) : 0 tube cathodique, 1 numérique (DSO),
// 2 vintage à lunette, 3 rempli. Le fond (dégradé, graticule, légendes
// fixes) est dessiné en 2D puis envoyé en texture ; les traces sont des
// rubans anti-aliasés (geometry shader). Rémanence : les deux images
// précédentes, plus pâles. Chaque image se cale sur la forme des précédentes ;
// la fondamentale sert de secours quand il n'y a rien à quoi se comparer
// (voir capture()).
//==============================================================================
class GpuOscilloscopeDisplay : public GpuModuleBase
{
public:
    explicit GpuOscilloscopeDisplay(ScopeHost&);
    ~GpuOscilloscopeDisplay() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    // coup gardé : molette = zoom en temps autour du pointeur, clic gauche = déplacement, double-clic = vue entière
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    // réglages de la barre du bas (TIME / AMP)
    static constexpr int kMaxWindow = 65536;  // fenêtre affichée max, 1,37 s à 48 kHz (le reste de l'anneau sert au déclenchement)
    void setTimeDiv(int samples) { nPts=juce::jlimit(64, kMaxWindow, samples); repaint(); }   // repaint : ms/div
    void setAmplitude(float g)   { ampGain=juce::jlimit(0.25f, 6.f, g); }
    void resetCaptures();        // retour au direct : captures, superposition et zoom effacés
    // style, MONO/ST, rémanence, cadence relus (Options, preset rappelé)
    void syncFromProcessor();
    int  maxFrameRate() const override;   // Options > cadence de l'oscilloscope
    // Faders du module (AMP vertical à gauche, TIME horizontal en bas), seuls
    // réglages de l'oscilloscope : refreshFaders() relit les valeurs du processor
    void refreshFaders();
    std::function<void()> onSplitChanged;   // bouton du module : les Options suivent
    // Wavecheck 1.0.5 : l'écran prend toute la fenêtre ; le bouton Options passe
    // dans l'en-tête (rien ne peut être peint par-dessus la fenêtre GL, seul le
    // calque 2D du module passe devant)
    std::function<void()> onOptions;
    // Axone : ecran seul (pas d'en-tete, ni ULTRA / VOIES / OPTIONS / capture),
    // AMP a gauche et TIME en bas ; coins arrondis peints dans la couleur du
    // panneau autour (fond Soft Lab)
    void setMinimal(bool m, juce::Colour panelColour) { minimal=m; minimalPanel=panelColour; resized(); repaint(); }
    // Axone : ombres du creux autour de l'ecran (theme clair / sombre)
    void setMinimalShades(juce::Colour shadow, juce::Colour light) { minimalShadow=shadow; minimalLight=light; repaint(); }
    void setMinimalPanel(juce::Colour c) { minimalPanel=c; repaint(); }   // Axone : fondu clair <-> sombre
    std::function<void()> onUltraChanged;   // bouton ULTRA de l'en-tête : les Options suivent
    static constexpr float kFaderL = 26.f, kFaderB = 20.f;   // place réservée (gauche, bas)

private:
    static constexpr int MAXN = ScopeHost::SCOPE_SIZE;

    // ── thread GL ──
    void newOpenGLContextCreated() override;
    void renderGL() override;
    void closingGL() override;
    bool capture();              // nouvelle fenêtre déclenchée (false : image gardée)
    void pushHistory();
    void uploadBackground();

    // ── calque 2D / fond (thread de messages) ──
    void uiTick() override;
    // écran du tracé (1.0.15 : plus étroit avec un habillage façade / ivoire,
    // pour laisser le chanfrein du plastique autour)
    juce::Rectangle<float> plotAreaFor(int style, float W, float H) const;
    juce::Rectangle<float> tubeAreaFor(float W, float H) const;
    void paintBackground(juce::Graphics&, int style, bool mono, bool split) const;
    void rebuildBackgroundIfNeeded();

    // Boutons du module : une couleur par fonction, repérable de loin ; plein quand il est actif
    class ScopeButton final : public juce::Button
    {
    public:
        ScopeButton(const juce::String& name, juce::uint32 c) : juce::Button(name), colour(c) { setMouseClickGrabsKeyboardFocus(false); }
        void paintButton(juce::Graphics&, bool over, bool down) override;
        void setColour(juce::Colour c) { if(c!=colour){ colour=c; repaint(); } }
        void setLight(bool l) { if(l!=light){ light=l; repaint(); } }   // imprimé sur le plastique blanc (habillage)
        void setLook(int l) { if(l!=look){ look=l; repaint(); } }       // designs 1.0.22 : 1 plat, 2 pilule
    private:
        juce::Colour colour;
        bool light { false };
        int look { 0 };
    };
    static constexpr juce::uint32 kRefColour = 0xFFFFB454;
    // en-tête : réglages de la vue
    ScopeButton voicesBtn { "ST", 0xFF5AA9FF };          // ST, SPLIT, MONO à chaque clic
    ScopeButton precisionBtn { "PRECISION", 0xFFB48CFF };   // fenêtres courtes : calage sur la fondamentale plutôt que sur la forme
    ScopeButton optionsBtn { "OPTIONS", 0xFFB8C4CC };       // Wavecheck : ouvre les Options
    ScopeButton ultraBtn { "ULTRA", 0xFFFFB454 };           // Wavecheck 1.0.19 : mode Ultra précision
    // barre d'outils du mode Ultra (style 3A) : Historique pour commencer
    NeuSlider histSlider;
    NeuButton histLiveBtn { "DIRECT" };
    // 2e ligne (1.0.20) : déclenchement, filtre HD, zone, gabarit, densité
    NeuButton trigBtns[3] { NeuButton { "L" }, NeuButton { "MID" }, NeuButton { "SIDE" } };
    NeuSlider hdSlider;
    NeuButton zoneBtn { "ZONE" }, maskBtn { "GABARIT" }, densBtn { "DENSITE" };
    juce::Rectangle<int> trigLabel, hdLabel, hdValue;
    bool zoneArmed { false }, zoneDragging { false };
    juce::Point<float> zoneDragStart, zoneDragEnd;
    void syncUltraButtons();
    // Designs (1.0.22) : 0 classique, 1 labo graphite, 2 verre dépoli, 3 plein
    // écran flottant, 4 onglets. Commandes toutes en bas, sous l'écran (jamais
    // par-dessus le signal), AMP vertical à gauche, TIME horizontal en bas.
    std::atomic<int> designA { 0 };
    int designTab { 0 };   // design 4 : 0 déclenchement, 1 analyse, 2 historique, 3 capture
    NeuButton tabBtns[4] { NeuButton { "DECLENCHEMENT" }, NeuButton { "ANALYSE" }, NeuButton { "HISTORIQUE" }, NeuButton { "CAPTURE" } };
    bool captureGroupShown { true };
    bool minimal { false };
    juce::Colour minimalPanel { 0xffe3e7ec };
    juce::Colour minimalShadow { 0xffbec4cd }, minimalLight { 0xffffffff };
    struct DesignLabel { juce::Rectangle<float> r; juce::String text; int kind; };   // kind 0 libellé, 1 valeur HD, 2 position historique
    std::vector<DesignLabel> designLabels;
    float designPanelHeight(float W, float H) const;
    bool  designTwoRows(float W) const;
    int   layoutShots { -1 };   // pastilles de capture placées (designs)
    bool  layoutReset { false };
    juce::Rectangle<float> designScreen(float W, float H) const;
    juce::Rectangle<float> designPanel(float W, float H) const;
    void layoutDesign();
    void paintDesign(juce::Graphics&, juce::Rectangle<float> screen);
    juce::String hdText() const;
    std::atomic<float> measPeakDb { -120.f }, measCrestDb { 0.f };   // Crête (dBFS) et Crest factor (dB) de la trace
    int measTick { 0 };
    juce::Rectangle<int> ultraBarArea() const;
    // barre du bas, à côté de TIME : la capture
    ScopeButton captureBtn { "CAPTURE", 0xFFFF5A52 };    // garde le prochain coup à l'écran
    ScopeButton superposeBtn { "SUPERPOSE", kRefColour };   // garde le coup affiché et en attend un autre (4 au plus)
    // captures superposées (v1.81.35 : 4 au lieu de 2), de la plus vieille (1, à
    // gauche) à la plus récente ; légende des couleurs, un clic montre / cache
    static constexpr int kMaxShots = 4;
    ScopeButton chips[kMaxShots] { { "1", kRefColour }, { "2", 0xFF8FF6FF }, { "3", 0xFF8FF6FF }, { "4", 0xFF8FF6FF } };
    static juce::Colour shotColour(int i, int count);   // couleur de la capture i parmi count
    ScopeButton resetChip { "RESET", 0xFFB8C4CC };       // efface les captures, retour au direct
    std::unique_ptr<ReleaseFader> ampFader, timeFader;
    int topDividerX { 0 };
    void layoutBottomRow();
    bool roomyLegends(const juce::Font&, float plotW) const;
    std::pair<juce::Colour, juce::Colour> styleColours(int style) const;   // voies affichées (L / R, L+R, Mid / Side), palette 1.0.26
    static float legendChipsWidth();                                         // pastilles de la barre du bas
    bool barChips { true }, barTime { true };   // module étroit : pastilles / ms/div cachées (layoutBottomRow)

    // réglages lus par le thread GL
    std::atomic<int>   nPts { 512 };
    std::atomic<float> ampGain { 1.f };
    std::atomic<bool>  triggerMode { true };
    std::atomic<int>   styleA { 0 };
    std::atomic<bool>  monoA { false }, persistA { true };
    // Wavecheck : rémanence réglable (Options), rendu phosphore seul depuis
    // la 1.0.12 (fondu continu dans une image gardée sur la carte)
    std::atomic<float> persistMsA { 200.f };   // durée de la traînée
    // 1.0.15 : habillage (Skin::None..Ivory) et passages à 0 dBFS en rouge
    std::atomic<int>   skinA { 0 };
    // Mode Ultra (1.0.19). Historique : traces gardées en continu sur le fil GL
    // (uh*), histViewA < 0 = on regarde la trace -k (l'historique se fige)
    std::atomic<bool>  ultraA { false };
    std::atomic<int>   histViewA { 0 }, histCountA { 0 };
    std::vector<float> uhL, uhR;
    int uhCap { 0 }, uhHead { 0 }, uhCount { 0 }, uhN { 0 };
    void pushUltraHistory(int n);
    bool loadUltraHistory(int age, int n);
    int  shownHistCount { -1 };   // thread de messages : course du fader Historique
    // Ultra 1.0.20 — lus par le fil GL
    std::atomic<int>   trigSrcA { 0 }, hdA { 0 };
    std::atomic<bool>  densA { false };
    std::atomic<int>   densLookA { 0 };   // 1.0.32 : 0 lumineux, 1 phosphore, 2 thermique, 3 réactif
    std::atomic<bool>  zoneOnA { false }, maskOnA { false }, maskGrabA { false };
    std::atomic<float> zoneX0 { 0.f }, zoneX1 { 0.f }, zoneY0 { 0.f }, zoneY1 { 0.f };   // dans l'écran, 0..1
    // fil GL : trace gardée par la zone, trace filtrée (HD), gabarit, densité
    std::vector<float> zoneL, zoneR, zoneM, hdL, hdR, hdM, maskV;
    int zoneN { 0 }, maskN { 0 }, lastTrigSrc { 0 };
    unsigned int densFbo { 0 }, densTex { 0 };
    int densW { 0 }, densH { 0 }, densKey { 0 };
    double densLastMs { 0.0 };
    std::unique_ptr<juce::OpenGLShaderProgram> densShader;
    bool ensureDens(int w, int h);
    void releaseDens();
    std::atomic<bool>  clipRedA { true };
    std::atomic<bool>  splitA { false };   // en stéréo : L et R l'une au-dessus de l'autre
    std::atomic<bool>  msA { false };      // 1.0.26 : voies Mid / Side
    // couleurs du style courant (1.0.26) : 0 fond, 1 grille, 2 L, 3 R, 4 Mid, 5 Side, 6 MONO (1.0.27)
    std::atomic<juce::uint32> palA[7] { {0xFF02121A}, {0x295ADCFF}, {0xFF8FF6FF}, {0xFF4AA3FF}, {0xFF8FF6FF}, {0xFFFFB454}, {0xFF8FF6FF} };
    std::atomic<int>   palHashA { 0 };
    juce::Colour pal(int i) const { return juce::Colour(palA[i].load()); }
public:
    juce::Colour placeholderColour() const override { return pal(0); }   // Axone : fond de l'ecran
    // Lot 4 (audit) : une image n'est sautee que si elle serait identique a la precedente :
    // signal exactement nul depuis assez longtemps pour que trace, echos et remanence soient
    // eteints, aucun reglage change, ni capture, ni Ultra, ni ecran tout juste cree. Des qu'il y
    // a du signal ou un changement, la cadence reste entiere.
    bool wantsFrame() override;
private:
    juce::int64 stateSig() const;                      // tout ce que le thread GL lit des reglages
    std::atomic<juce::int64> drawnSig { -1 };          // etat de la derniere image dessinee
    std::atomic<juce::uint32> lastFrameMs { 0 };
    std::atomic<double> lastSoundMs { 0.0 }, glCreatedMs { 0.0 };
    std::atomic<bool> skipped { false };               // des images ont ete sautees depuis la derniere
    juce::uint64 soundCursor { 0 };
    std::vector<float> msMid, msSide, msRefMid, msRefSide;
    std::atomic<bool>  precisionA { false };
    enum { kCapLive, kCapArmed, kCapHeld };          // direct, attente du coup, coup gardé
    std::atomic<int>   captureA { kCapLive };        // le thread GL passe d'attente à gardé
    std::atomic<bool>  superposeA { false }, capValidA { false };   // capValidA : un coup est dans capL/capR
    std::atomic<int>   refCountA { 0 };              // captures gardées sous le dernier coup (0..kMaxShots-1)
    std::atomic<int>   showMaskA { 0xF };            // bit i : capture i+1 affichée
    std::atomic<bool>  pushRefA { false };           // SUPERPOSE : le coup gardé rejoint les captures (thread GL)
    static constexpr int kMinView = 32;              // zoom maximal, en échantillons
    std::atomic<int>   viewStartA { 0 }, viewLenA { 0 };   // portion du coup affichée, viewLenA 0 = fenêtre entière
    int  dragStartView { 0 };
    bool handCursor { false };
    std::atomic<float> widthMulA { 1.f };      // Options : épaisseur du trait
    std::atomic<bool>  classicTraceA { false }; // Options : tracé classique (enveloppe dès 2 échantillons / pixel)
    std::atomic<int>   viewW { 1 }, viewH { 1 };
    // Wavecheck : rafraîchissement de la trace (Hz, 0 = à chaque image). Le rendu
    // garde sa cadence (rémanence, faders fluides) ; seule la fenêtre capturée
    // attend son tour. Fenêtres courtes en direct seulement : la capture et le
    // balayage des fenêtres longues restent à chaque image.
    std::atomic<int>   refreshHzA { 0 };
    double lastCaptureMs { 0.0 };   // thread GL
    // calage sur la fondamentale, stabilisé d'une capture à l'autre
    double fbPeriod { 0.0 }, fbCandMs { 0.0 }, fbLastMs { 0.0 }, fbLastStart { 0.0 };
    bool   fbPhaseOk { false };

    // fond : image (résolution physique) envoyée en texture
    juce::SpinLock   bgLock;
    juce::Image      bgImage;
    std::atomic<int> bgVersion { 0 };
    int bgKey { 0 }, bgUploaded { -1 };
    unsigned int bgTex { 0 };
    int bgTexW { 0 }, bgTexH { 0 };

    // données (thread GL)
    std::vector<float> rawL, rawR, trigSig, bufL, bufR, bufM, tmpM;
    static constexpr int kHist = 6;   // échos (Merlin : 2 images pâles)
    std::vector<float> histL[kHist], histR[kHist];
    double histTime[kHist] {};        // heure de chaque écho (ms, horloge des images)
    int   histHead { 0 }, histCount { 0 }, histN { 0 };
    int   curN { 0 };            // fenêtre de l'image courante
    // calage sur la phase de la fondamentale (indices absolus dans le flux de l'oscilloscope)
    double period { 0.0 };       // période de la fondamentale (échantillons), 0 = inconnue
    static constexpr int kAcMax = 1024;
    float acBuf[kAcMax] {}, nsdfBuf[kAcMax] {};
    double estimatePeriod(int fetch, int warm, double sr);
    // calage sur la forme : moyenne glissante des dernières fenêtres affichées
    struct ShapeMatch { int start { -1 }; int repeat { 0 }; };   // début dans rawL, écart avec la répétition d'avant
    ShapeMatch matchShape(int n, int search, double sr);
    std::vector<float> lockSig, lockRef, lockDec, lockRefDec, lockScore;
    int  lockN { 0 };            // fenêtre de la référence, 0 = pas de référence
    int  lockMiss { 0 };         // images de suite sans ressemblance (Merlin, inutilisé ici)
    // Wavecheck 1.0.2 : suivi de la référence et « nouvelle note » comptés en
    // temps (Merlin : par image, réglé pour 60 i/s). Au rafraîchissement de la
    // trace à 15/s, 6 images sans ressemblance duraient 400 ms au lieu de 100 :
    // le calage alternait forme / fondamentale et la forme sautait.
    double lockMissMs { 0.0 }, lastLockMs { 0.0 };
    // analyse longue : balayage continu (voir capture())
    static bool isRollView(int n, double sr) { return (double)n>=sr*0.25; }
    double rollEnd { 0.0 }, rollMs { 0.0 };   // fin de fenêtre (échantillons absolus), horloge de la dernière image
    int    plotCols { 1 };                    // colonnes du tracé : le balayage avance d'une colonne à la fois
    bool lockMono { false };
    // CAPTURE : coup copié ici, avec 5 ms avant lui (indices absolus ; capHit 0 = pas encore de coup)
    static constexpr int kCapLen = kMaxWindow;
    bool watchForHit(int fetch, juce::uint64 endAbs, int n, double sr);
    void readHit(juce::uint64 start, std::vector<float>& l, std::vector<float>& r, bool& pending);
    std::vector<float> capL, capR;
    juce::uint64 capSeen { 0 }, capHit { 0 }, capStart { 0 };
    // SUPERPOSE : coups gardés sous le dernier, du plus vieux au plus récent
    struct HeldShot { std::vector<float> l, r; juce::uint64 start { 0 }; bool pending { false }; };
    HeldShot refs[kMaxShots-1];
    int refCount { 0 };
    float capFloor { 0.f };      // niveau de fond
    bool  capWatching { false }, capFresh { false };
    bool  capPending { false };  // gardé dès que la fenêtre affichée est pleine, le reste arrive ensuite
    int   heldStart { 0 };       // début de la portion affichée, dans capL et les coups gardés

    // mesures (style numérique), affichées par le calque
    std::atomic<float> measVpp { 0.f }, measHz { 0.f };
    juce::String shownMeas;

    // objets GL
    std::unique_ptr<juce::OpenGLShaderProgram> bgShader, lineShader, fillShader;
    // phosphore : image de rémanence (flottante, 16 bits : un fondu lent ne
    // reste pas bloqué sur un palier comme en 8 bits)
    std::unique_ptr<juce::OpenGLShaderProgram> accShader, decayShader;
    unsigned int accFbo { 0 }, accTex { 0 };
    int accW { 0 }, accH { 0 }, accKey { 0 };
    double accLastMs { 0.0 };
    bool ensureAccum(int w, int h);
    void releaseAccum();
    unsigned int vaoQuad { 0 }, vaoLines { 0 }, vboLines { 0 }, vaoFill { 0 }, vboFill { 0 };
    std::vector<float> verts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GpuOscilloscopeDisplay)
};
