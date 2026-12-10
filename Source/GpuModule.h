#pragma once
#include <JuceHeader.h>
#include <atomic>
#include "ScopeHost.h"
#include "Lang.h"

struct GpuFramePacer;   // GpuModule.cpp : horloge d'images commune (fil dédié)
class GpuModuleBase;

//==============================================================================
// Axone 1.1.59 : UNE seule surface OpenGL pour toute la fenetre (attachee a l'editeur).
// Avant, chaque ecran (tables, oscilloscope, modules, ecrans des effets) avait son propre
// contexte, donc sa propre petite fenetre Windows posee par-dessus Axone : rien ne pouvait
// passer devant, chaque panneau (patch, effet, presets) la faisait detruire puis recreer
// (clignotements) et, avec une mise a l'echelle (125 %, 150 %...), un liseret d'un pixel
// restait non peint (blanc). Maintenant :
//  - chaque ecran dessine son image dans une texture hors ecran, exactement comme avant
//    (il voit cette texture comme sa fenetre : meme taille, meme viewport) ;
//  - le compositeur pose ces textures a leur place, puis JUCE compose toute l'interface
//    par-dessus ; les composants qui peignent sous un ecran y laissent un trou
//    (excludeHoles), son calque 2D (titres, cadre) reste peint normalement ;
//  - un panneau qui passe devant est simplement peint par-dessus ; le fondu montre le rendu
//    en direct dessous.
//==============================================================================
class GlCompositor : private juce::OpenGLRenderer
{
public:
    // l'editeur qui porte la surface (les ecrans la trouvent en remontant leurs parents)
    struct Owner { virtual ~Owner() = default; virtual GlCompositor* glCompositor() = 0; };
    explicit GlCompositor (juce::Component& ownerComponent);
    ~GlCompositor() override;
    void attach();
    void detach();
    void add (GpuModuleBase*);
    void remove (GpuModuleBase*);            // libere ses objets GL (sur le fil GL, en attendant)
    void requestFrame();                     // une image (tout fil)
    bool isAttached() const { return context.isAttached(); }
    std::atomic<juce::uint32> background { 0xff1f232b };   // sous les ecrans (avant leur 1re image)
    static GlCompositor* find (juce::Component*);
    // a appeler au debut du paint() d'un composant qui peint sous des ecrans (trous)
    static void excludeHoles (juce::Graphics&, juce::Component& painter);
    // image d'un composant avec, dans ses trous, la derniere image de chaque ecran (fondus)
    static void fillHoles (juce::Image& img, juce::Component& painter, float scale);
    juce::OpenGLContext& getContext() { return context; }

private:
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    juce::Image grab (GpuModuleBase*);       // fil de messages : derniere image d'un ecran

    juce::Component& owner;
    juce::OpenGLContext context;
    juce::CriticalSection lock;
    juce::Array<GpuModuleBase*> modules;
    std::unique_ptr<juce::OpenGLShaderProgram> blitProg;   // fil GL
    unsigned int blitVao { 0 };
};

//==============================================================================
// GpuModuleBase — socle des modules rendus par la carte graphique (OpenGL 3.2
// core) : contexte attaché au composant, réglages d'Options > Image
// (anticrénelage, V-Sync, images/s), suspension quand un panneau de l'éditeur
// doit passer devant, cadre de l'écran et message d'erreur.
//
// Contraintes Windows : la zone OpenGL est une fenêtre native, rien ne peut
// être peint par-dessus. Le calque 2D (titre, repères, coins arrondis, bord
// du verre) est donc peint par paint() et composé par JUCE au-dessus du rendu
// GL, et l'éditeur suspend le rendu quand About / Settings est ouvert.
//
// IMPORTANT : chaque classe dérivée doit appeler detachGL() dans son
// destructeur (le thread GL ne doit plus appeler ses fonctions virtuelles une
// fois sa destruction commencée).
//==============================================================================
class GpuModuleBase : public juce::Component, protected juce::OpenGLRenderer, protected juce::Timer
{
    friend class GlCompositor;
public:
    explicit GpuModuleBase(ScopeHost&);
    ~GpuModuleBase() override;

    // caché : le fil de cadence s'arrête AVANT que JUCE ne libère la fenêtre GL
    void visibilityChanged() override      { if(!isVisible()) quiescePacer(); updateAttachment(); updateUiTimer(); updateGlArea(); }
    void parentHierarchyChanged() override { updateAttachment(); updateRenderActive(); updateGlArea(); }
    void moved() override                  { updateGlArea(); }
    // 1.1.59 : place de l'ecran dans la surface commune (fil de messages ; aussi relue ~30 fois/s)
    void updateGlArea();
    // 1.1.59 : ecran pose sur d'autres commandes (fenetres d'effets) : son rendu est une image
    // que son paint() peint a sa place (paintGlImage), au lieu d'un trou dans l'interface
    // 1.1.64 : opaque, pour qu'une nouvelle image ne fasse pas repeindre la fenetre derriere
    void setCompositeAsImage (bool b) { asImage = b; setOpaque (b); }

    // Options > Image : anticrénelage (0/2/4/8), synchro verticale, images/s
    // (>= 60 : calé sur l'écran, sinon cadence fixe)
    void setGraphics(int msaaSamples, bool vsync, int fps);
    // réapplique la cadence (un module qui la plafonne a changé de plafond)
    void refreshFrameRate() { setGraphics(msaa, vsyncWanted.load(), requestedFps); }
    // plafond propre au module (ex. oscilloscope : Options > cadence)
    virtual int maxFrameRate() const { return 1000; }
    // Axone : faux = rien n'a change, pas d'image (economise la carte graphique et le processeur)
    virtual bool wantsFrame() { return true; }
    // Axone : couleur du fond de l'ecran (sans ses traces), pour le figer pendant un changement de taille
    virtual juce::Colour placeholderColour() const { return juce::Colour (0xff0b0e14); }
    // carte graphique + version OpenGL du dernier contexte créé (vide avant)
    static juce::String getRendererInfo();

    // vrai quand un panneau de l'éditeur doit passer devant le rendu GL
    void setSuspended(bool shouldSuspend) { if(shouldSuspend!=suspended){ suspended=shouldSuspend; updateAttachment(); if(!suspended) requestFrame(); } }
    bool isSuspendedNow() const { return suspended; }
    // Axone (ouverture) : pas de fenetre OpenGL tant que c'est vrai ; independant de setSuspended
    // (le navigateur, le PATCH ou les Options gardent leur propre suspension)
    void setLoadDeferred (bool d) { if (d != loadDeferred) { loadDeferred = d; updateAttachment(); } }

protected:
    // Heure de l'image (ms) : celle du rafraîchissement d'écran qui l'a déclenchée.
    // Une image en plus dans la même période (repeint du calque 2D quand on
    // touche un réglage) montre alors le même instant : plus d'à-coups (v1.81.57).
    double frameClockMs() const
    {
        const double now=juce::Time::getMillisecondCounterHiRes(), t=frameTickMs.load();
        return (t>0.0 && now-t>=0.0 && now-t<40.0) ? t : now;
    }
    std::atomic<double> frameTickMs { 0.0 };
    void detachGL();
    bool isGlAttached() const { return comp != nullptr; }   // 1.1.59 : enregistre dans la surface commune
    void requestFrame();                                     // une image de cet ecran (tout fil)

    // ── à appeler depuis le thread GL ──
    // compile + lie un programme (nullptr en cas d'échec : glFailed est levé)
    std::unique_ptr<juce::OpenGLShaderProgram> compileProgram(const char* vs, const char* fs, const char* gs=nullptr);
    void onContextCreated();     // mémorise la carte, réarme la V-Sync
    void applyVsync();           // en tête de renderOpenGL()
public:
    std::atomic<int> framesDrawn { 0 };   // images rendues (test « Optimiser », v1.81.65)
    // Axone (ouverture, 1.1.33) : tant que c'est vrai, chaque image n'est qu'un aplat de
    // cette couleur (pas de contenu sombre visible avant que le voile soit en place)
    void setLoadingHold (bool hold, juce::Colour c) { holdColour = c.getARGB(); loadingHold = hold; if (! hold) requestFrame(); }
    std::atomic<bool> loadingHold { false };
    std::atomic<juce::uint32> holdColour { 0xffe3e7ec };
protected:
    // rendu propre au module ; la base y ajoute la passe « intensité des
    // couleurs » (v1.81.59) et libère ses objets GL à la fermeture du contexte
    virtual void renderGL() = 0;
    virtual void closingGL() = 0;
    float renderingScale() const { return rScale.load(); }   // pixels physiques par pixel logique de l'ecran
    // anticrénelage étendu à l'intérieur des surfaces (ombrage par
    // échantillon) : à placer autour du dessin des reliefs
    void beginSampleShading();
    void endSampleShading();

    // ── calque 2D ──
    void paintGlImage(juce::Graphics&);       // 1.1.59 : ecran en mode image (a peindre en premier)
    void paintScreenFrame(juce::Graphics&);   // coins arrondis + bord du verre
    void paintGlFailure(juce::Graphics&);     // message si OpenGL indisponible

    // cadence fixe (< 60 i/s) puis uiTick() ~30 fois par seconde
    void timerCallback() override;
    virtual void uiTick() {}

    ScopeHost& processor;
    std::atomic<bool> glFailed { false };

private:
    friend struct GpuFramePacer;
    void updateAttachment();
    void updateUiTimer();        // timer actif seulement à l'écran
    void updateRenderActive();   // à l'écran et attaché : le fil de cadence peut déclencher des images
    void quiescePacer();         // plus d'image déclenchée par le fil de cadence (avant un détachement)
    // fil de cadence : une image par rafraîchissement de l'écran (V-Sync),
    // sans dépasser frameHz, à pas fixe sur l'horloge des images
    void onFrameTick(double timestampSec);
    void applyPixelFormat();

    bool suspended { false };
    bool loadDeferred { false };
    // 1.1.59 : surface commune
    GlCompositor* comp { nullptr };
    std::atomic<bool> frameWanted { true };
    std::atomic<float> rScale { 1.f };
    juce::SpinLock areaLock;
    juce::Rectangle<float> glArea;          // dans l'editeur (pixels logiques de l'editeur)
    float glLogicalW { 1.f };
    bool glShowing { false };
    bool glInit { false };                  // fil GL : newOpenGLContextCreated() deja appele
    bool asImage { false };
    juce::Image glImage;                    // fil GL (mode image) : rendu de l'ecran, peint par paint()
    unsigned int compMsFbo { 0 }, compMsColor { 0 }, compMsDepth { 0 }, compFbo { 0 }, compTex { 0 }, compDepth { 0 };
    int compW { 0 }, compH { 0 }, compSamples { -1 };
    bool ensureCompTarget(int w, int h);    // fil GL : vrai si (re)cree
    void releaseComp();
    int  msaa { 4 }, frameHz { 60 }, requestedFps { 60 };
    std::atomic<int>  frameHzA { 60 };
    std::atomic<bool> vsyncWanted { true };
    std::atomic<bool> renderActive { false };
    int  vsyncApplied { -1 };   // thread GL
    bool sampleShadingOk { false };   // thread GL : contexte multi-échantillonné + ombrage par échantillon dispo
    void* minSampleShadingFn { nullptr };   // glMinSampleShadingARB
    std::shared_ptr<GpuFramePacer> pacer;
    void renderOpenGL() final;
    void openGLContextClosing() final;
    bool ensureVividTargets(int w, int h);
    void releaseVivid();
    std::unique_ptr<juce::OpenGLShaderProgram> vividProg;   // thread GL
    unsigned int vividMsFbo { 0 }, vividMsColor { 0 }, vividMsDepth { 0 };   // image du module (multi-échantillonnée)
    unsigned int vividTex { 0 }, vividFbo { 0 }, vividVao { 0 };            // image résolue, lue par la passe
    int vividW { 0 }, vividH { 0 }, vividSamples { -1 };
    void followMonitor();   // thread de messages : fil de cadence de l'écran de la fenêtre
    double lastTickTs { 0.0 }, framePeriod { 1.0/60.0 }, nextFrameTs { 0.0 };   // fil de cadence uniquement
    int    uiTickDiv { 0 };
    double shownSampleRate { 0.0 };   // fréquence des graduations du calque 2D

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GpuModuleBase)
};
