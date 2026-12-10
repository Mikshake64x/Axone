#include "GpuModule.h"
#include "WaveUi.h"   // Col::, Neu::, Ui::, WindowsDisplay
#include <map>

using namespace juce::gl;

namespace { juce::SpinLock rendererLock; juce::String rendererInfo; }

//==============================================================================
// GpuFramePacer — horloge d'images commune à tous les modules GPU : un fil
// dédié attend chaque composition de l'écran par Windows (DwmFlush) puis
// déclenche les images dues. Le signal de synchro de JUCE passait par le
// thread de messages : quand l'interface était chargée il arrivait en retard
// et une image sautait (saccades de l'oscilloscope).
//==============================================================================
// v1.81.57 : un fil par écran, calé sur SON rafraîchissement (WaitForVBlank) ;
// chaque module suit l'écran de sa fenêtre (voir followMonitor()).
struct GpuFramePacer : private juce::Thread
{
    explicit GpuFramePacer(void* mon) : juce::Thread("Axone GPU frame pacer"), monitor(mon) { startThread(juce::Thread::Priority::high); }
    ~GpuFramePacer() override { stopThread(2000); }

    void add(GpuModuleBase* m)    { const juce::ScopedLock sl(lock); modules.addIfNotAlreadyThere(m); }
    void remove(GpuModuleBase* m) { const juce::ScopedLock sl(lock); modules.removeFirstMatchingValue(m); }
    void barrier()                { const juce::ScopedLock sl(lock); }   // attend la fin d'un passage en cours

    static std::shared_ptr<GpuFramePacer> acquire(void* mon)
    {
        static std::mutex m;
        static std::map<void*, std::weak_ptr<GpuFramePacer>> shared;
        const std::lock_guard<std::mutex> g(m);
        auto p=shared[mon].lock();
        if(p==nullptr){ p=std::make_shared<GpuFramePacer>(mon); shared[mon]=p; }
        return p;
    }
    void* const monitor;

private:
    void run() override
    {
        // Grille des rafraîchissements de l'écran (v1.81.57) : chaque signal est
        // rattaché à SON rafraîchissement. Avec deux écrans sur deux cartes,
        // WaitForVBlank / DwmFlush rendaient parfois la main deux fois par période
        // (doublon : ignoré) ; un réveil en retard compte quand même pour son
        // rafraîchissement (avant : image sautée, trou de 33 ms).
        double hz=WindowsDisplay::refreshHz(monitor), anchor=0.0, pMeas=0.0, prevTs=0.0;
        juce::int64 lastIdx=-1;
        juce::uint32 hzReadMs=juce::Time::getMillisecondCounter();
        while(!threadShouldExit()){
            if(!WindowsDisplay::waitForVBlank(monitor) && !WindowsDisplay::waitForNextFrame())
                juce::Thread::sleep(16);   // ni écran ni composition : ~60 Hz
            const double ts=juce::Time::getMillisecondCounterHiRes()*0.001;
            if(juce::Time::getMillisecondCounter()-hzReadMs>2000){ hz=WindowsDisplay::refreshHz(monitor); hzReadMs=juce::Time::getMillisecondCounter(); }
            const double pNom=hz>1.0 ? 1.0/hz : 1.0/60.0;
            // période réelle mesurée (Windows annonce 60 Hz pour un écran à 59,94...)
            if(prevTs>0.0){ const double dt=ts-prevTs; if(dt>0.8*pNom && dt<1.2*pNom) pMeas=pMeas>0.0 ? pMeas+(dt-pMeas)*0.01 : dt; }
            prevTs=ts;
            if(pMeas>0.0 && std::abs(pMeas-pNom)>0.1*pNom) pMeas=pNom;   // fréquence changée
            const double p=pMeas>0.0 ? pMeas : pNom;
            if(anchor<=0.0 || ts-anchor>(double)(lastIdx+4)*p+1.0){ anchor=ts; lastIdx=-1; }   // départ, ou longue pause
            const juce::int64 idx=(juce::int64)std::floor((ts-anchor)/p+0.25);
            const double off=ts-(anchor+(double)idx*p);   // retard sur le rafraîchissement supposé
            if(off<0.0)        anchor+=off;        // rafraîchissement plus tôt que prévu : la grille recule
            else if(off<0.5*p) anchor+=off*0.02;   // suit lentement (les réveils en retard ne pèsent presque pas)
            if(idx<=lastIdx) continue;              // doublon dans la même période
            lastIdx=idx;
            const double vblank=anchor+(double)idx*p;   // heure du rafraîchissement : horloge régulière des images
            const juce::ScopedLock sl(lock);
            for(auto* m : modules) m->onFrameTick(vblank);
        }
    }

    juce::CriticalSection lock;
    juce::Array<GpuModuleBase*> modules;
};

//==============================================================================
GpuModuleBase::GpuModuleBase(ScopeHost& p) : processor(p)
{
    setOpaque(false);
    // 1.1.59 : plus de contexte propre ; l'ecran se rattache a la surface commune de l'editeur
    // (GlCompositor) quand il y arrive (parentHierarchyChanged)
    pacer=GpuFramePacer::acquire(nullptr);   // écran inconnu tant que la fenêtre n'existe pas
    pacer->add(this);
    // l'attache se fait à l'arrivée dans l'éditeur (parentHierarchyChanged),
    // une fois la classe dérivée entièrement construite ; le timer démarre
    // quand le module devient visible (updateUiTimer)
}

GpuModuleBase::~GpuModuleBase()
{
    if(pacer!=nullptr) pacer->remove(this);
    stopTimer();
    if(comp!=nullptr){ comp->remove(this); comp=nullptr; }   // déjà fait par detachGL() dans la classe dérivée
}

void GpuModuleBase::detachGL()
{
    stopTimer();
    quiescePacer();
    if(pacer!=nullptr) pacer->remove(this);   // plus aucun appel du fil de cadence
    if(comp!=nullptr){ comp->remove(this); comp=nullptr; }   // closingGL() appele tant que la classe derivee existe
}

void GpuModuleBase::applyPixelFormat() {}   // 1.1.59 : l'anticrenelage est celui de la texture de l'ecran (compositeur)

void GpuModuleBase::requestFrame()
{
    frameWanted=true;
    if(auto* c=comp) c->requestFrame();
}

void GpuModuleBase::updateGlArea()
{
    juce::Rectangle<float> a;
    bool show=false;
    juce::Component* owner=nullptr;
    for(auto* c=getParentComponent(); c!=nullptr; c=c->getParentComponent())
        if(dynamic_cast<GlCompositor::Owner*>(c)!=nullptr) owner=c;
    if(owner!=nullptr){
        a=owner->getLocalArea(this, getLocalBounds().toFloat());
        show=isShowing();
    }
    const juce::SpinLock::ScopedLockType sl(areaLock);
    if(a!=glArea || show!=glShowing){ glArea=a; glShowing=show; frameWanted=true; }
    glLogicalW=(float)juce::jmax(1, getWidth());
}

void GpuModuleBase::setGraphics(int msaaSamples, bool vsync, int fps)
{
    // V-Sync : images calées sur l'écran (au plus frameHz par seconde) ;
    // sans V-Sync : cadence fixe du timer
    requestedFps=fps;
    const int hz=juce::jmax(1, juce::jmin(fps, maxFrameRate()));
    const bool pacingChanged=vsync!=vsyncWanted.load() || hz!=frameHz;
    vsyncWanted=vsync;
    frameHz=hz;
    frameHzA=hz;
    if(pacingChanged) updateUiTimer();
    if(msaaSamples!=msaa){
        // 1.1.59 : la texture de l'ecran est refaite avec ce nombre d'echantillons
        msaa=msaaSamples;
        requestFrame();
        updateRenderActive();
    }
}

juce::String GpuModuleBase::getRendererInfo()
{
    const juce::SpinLock::ScopedLockType sl(rendererLock);
    return rendererInfo;
}

void GpuModuleBase::updateAttachment()
{
    // 1.1.59 : rattache a la surface commune de l'editeur (plus de fenetre GL propre).
    // Suspendu = plus d'images (la derniere reste en place, un panneau peint par-dessus) ;
    // on ne se detache plus pour laisser passer un panneau.
    auto* c=loadDeferred ? nullptr : GlCompositor::find(this);
    if(c!=comp){
        if(comp!=nullptr){ quiescePacer(); comp->remove(this); comp=nullptr; }
        if(c!=nullptr){ comp=c; comp->add(this); }
        repaint();
    }
    updateGlArea();
    updateRenderActive();
}

// le fil de cadence ne doit plus toucher au contexte : drapeau baissé, puis
// attente d'un éventuel passage en cours (avant tout détachement)
void GpuModuleBase::quiescePacer()
{
    renderActive=false;
    if(pacer!=nullptr) pacer->barrier();
}

void GpuModuleBase::updateRenderActive()
{
    renderActive = isVisible() && !suspended && comp!=nullptr;
}

void GpuModuleBase::updateUiTimer()
{
    updateRenderActive();
    // module caché : ni images ni lecture au survol à entretenir
    if(!isVisible())          stopTimer();
    else if(vsyncWanted.load()) startTimerHz(30);        // calque 2D seulement
    else                        startTimerHz(frameHz);   // déclenche aussi les images
}

void GpuModuleBase::timerCallback()
{
    // Filet de sécurité : le drapeau de rendu pouvait rester baissé alors que
    // le module est visible et attaché (spectrogramme figé jusqu'à ce qu'on le
    // touche). Le thread de messages ne détache jamais entre quiescePacer() et
    // detach(), donc le relever ici est sans risque.
    if(!renderActive.load() && isVisible() && !suspended && comp!=nullptr){
        updateRenderActive();
    }
    updateGlArea();   // un parent a pu bouger (changement de taille de la fenetre)
    followMonitor();
    const bool vs=vsyncWanted.load();
    if(!vs && comp!=nullptr && wantsFrame()) requestFrame();
    if(vs || ++uiTickDiv>=juce::jmax(1, frameHz/30)){
        uiTickDiv=0;
        // le calque 2D (graduations) n'est repeint que sur demande : il doit
        // suivre un changement de fréquence d'échantillonnage
        const double sr=processor.getCurrentSampleRate();
        if(sr!=shownSampleRate){ shownSampleRate=sr; repaint(); }
        uiTick();
    }
}

// Fil de cadence (une fois par composition de l'écran) : une image par
// rafraîchissement, sans dépasser frameHz, à pas fixe d'une image à l'autre
// (30 i/s sur un écran 60 Hz = exactement une composition sur deux).
void GpuModuleBase::onFrameTick(double ts)
{
    if(lastTickTs>0.0){
        const double dt=ts-lastTickTs;
        if(dt>0.002 && dt<0.1) framePeriod+=(dt-framePeriod)*0.05;   // période de l'écran (estimée)
    }
    lastTickTs=ts;
    if(!vsyncWanted.load() || !renderActive.load()) return;
    const double period=1.0/(double)juce::jmax(1, frameHzA.load());
    // cadence >= écran : une image à chaque rafraîchissement. Avant la v1.81.57,
    // le pas fixe (16,667 ms) dérivait face à un écran à 60,0x Hz et sautait un
    // rafraîchissement toutes les ~10 s (micro-freeze).
    if(period<=framePeriod*1.04){ nextFrameTs=ts; frameTickMs=ts*1000.0; if(wantsFrame()) requestFrame(); return; }
    if(ts+framePeriod*0.5 < nextFrameTs) return;   // pas encore l'heure de la prochaine image
    // pas fixe ; recalage seulement après un vrai retard
    nextFrameTs = (ts-nextFrameTs > period*2.0 || nextFrameTs<=0.0) ? ts+period : nextFrameTs+period;
    frameTickMs=ts*1000.0;
    if(wantsFrame()) requestFrame();
}

// fenêtre passée sur un autre écran : le module change de fil de cadence
void GpuModuleBase::followMonitor()
{
    auto* peer=getPeer();
    void* mon=peer!=nullptr ? WindowsDisplay::monitorOf(peer->getNativeHandle()) : nullptr;
    if(mon==nullptr || (pacer!=nullptr && pacer->monitor==mon)) return;
    auto next=GpuFramePacer::acquire(mon);
    if(pacer!=nullptr) pacer->remove(this);   // attend la fin d'un passage en cours (verrou)
    lastTickTs=0.0; nextFrameTs=0.0;          // horloge de l'autre écran
    pacer=next;
    pacer->add(this);
}

//==============================================================================
// Thread GL
//==============================================================================

// Intensité des couleurs : saturation + contraste des seules couleurs (même
// formule que VividEffect, PluginEditor.cpp). Gris, noir et blanc intacts.
static const char* kVividVS = R"(#version 150
out vec2 uv;
void main(){ vec2 p=vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); uv=p; gl_Position=vec4(p*2.0-1.0,0.0,1.0); }
)";
static const char* kVividFS = R"(#version 150
in vec2 uv; uniform sampler2D tex; uniform float sat, con; out vec4 o;
void main(){
    vec3 c=texture(tex,uv).rgb;
    float mx=max(c.r,max(c.g,c.b)), mn=min(c.r,min(c.g,c.b));
    float L=dot(c, vec3(0.2126,0.7152,0.0722));
    vec3 s=L+(c-L)*sat;
    float w=clamp((mx-mn)*4.0, 0.0, 1.0);
    vec3 k=(s-0.5)*con+0.5;
    o=vec4(clamp(mix(s,k,w), 0.0, 1.0), 1.0);
}
)";

// Intensité des couleurs : le module dessine dans une image hors écran, puis la
// passe la recopie dans la fenêtre. (1re version : relecture de la fenêtre
// après coup -> attente du pilote à chaque module, cadence tombée vers 24 i/s.)
void GpuModuleBase::renderOpenGL()
{
    ++framesDrawn;
    if (loadingHold.load())
    {
        // ouverture d'Axone : rien que la couleur du fond (le module prepare ses ressources a cote)
        const juce::Colour c (holdColour.load());
        glClearColor (c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 1.0f);
        glClear (GL_COLOR_BUFFER_BIT);
        return;
    }
    GLint vp[4]={0,0,0,0};
    glGetIntegerv(GL_VIEWPORT, vp);   // tout le composant (posé par JUCE)
    const int w=vp[2], h=vp[3];
    const bool viv=Col::vivid.load()>0 && w>0 && h>0 && ensureVividTargets(w, h);
    GLint target=0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    if(!viv){ renderGL(); return; }

    glBindFramebuffer(GL_FRAMEBUFFER, vividMsFbo);
    glViewport(0, 0, w, h);
    renderGL();   // le module voit cette image comme sa cible (il lit GL_FRAMEBUFFER_BINDING)

    float sat=1.f, con=1.f;
    Col::vividParams(Col::vivid.load(), sat, con);
    GLint prevVao=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, vividMsFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vividFbo);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
    glViewport(vp[0], vp[1], w, h);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    vividProg->use();
    vividProg->setUniform("tex", 0);
    vividProg->setUniform("sat", sat);
    vividProg->setUniform("con", con);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, vividTex);
    glBindVertexArray(vividVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // état rendu à JUCE (composition du calque 2D)
    glBindVertexArray((GLuint)prevVao);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void GpuModuleBase::openGLContextClosing()
{
    closingGL();
    releaseComp();
    releaseVivid();
    vividProg.reset();
    if(vividVao){ glDeleteVertexArrays(1, &vividVao); vividVao=0; }
}

void GpuModuleBase::releaseVivid()
{
    if(vividMsFbo)  { glDeleteFramebuffers(1, &vividMsFbo); vividMsFbo=0; }
    if(vividMsColor){ glDeleteRenderbuffers(1, &vividMsColor); vividMsColor=0; }
    if(vividMsDepth){ glDeleteRenderbuffers(1, &vividMsDepth); vividMsDepth=0; }
    if(vividFbo)    { glDeleteFramebuffers(1, &vividFbo); vividFbo=0; }
    if(vividTex)    { glDeleteTextures(1, &vividTex); vividTex=0; }
    vividW=vividH=0;
}

// cible hors écran à la taille du composant, même anticrénelage que la fenêtre
bool GpuModuleBase::ensureVividTargets(int w, int h)
{
    if(vividProg==nullptr){ vividProg=compileProgram(kVividVS, kVividFS); if(vividProg==nullptr) return false; }
    if(vividVao==0) glGenVertexArrays(1, &vividVao);
    GLint samples=0;
    {
        GLint cur=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &cur);
        if(cur!=(GLint)vividMsFbo) glGetIntegerv(GL_SAMPLES, &samples);   // celui de la cible de JUCE
        else samples=vividSamples;
    }
    GLint maxSamples=0; glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    samples=juce::jlimit(0, juce::jmax(0, (int)maxSamples), (int)samples);
    if(vividMsFbo!=0 && w==vividW && h==vividH && samples==vividSamples) return true;
    releaseVivid();
    GLint prevFbo=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGenRenderbuffers(1, &vividMsColor);
    glBindRenderbuffer(GL_RENDERBUFFER, vividMsColor);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    glGenRenderbuffers(1, &vividMsDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, vividMsDepth);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
    glGenFramebuffers(1, &vividMsFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, vividMsFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, vividMsColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, vividMsDepth);
    const bool okMs=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glGenTextures(1, &vividTex);
    glBindTexture(GL_TEXTURE_2D, vividTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &vividFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, vividFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, vividTex, 0);
    const bool ok=okMs && glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if(!ok){ releaseVivid(); return false; }
    vividW=w; vividH=h; vividSamples=samples;
    return true;
}
//==============================================================================
// 1.1.59 : texture hors ecran de l'ecran (son "ecran" vu de l'interieur), anticrenelee comme avant
bool GpuModuleBase::ensureCompTarget(int w, int h)
{
    GLint maxSamples=0; glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    const int samples=juce::jlimit(0, juce::jmax(0, (int)maxSamples), msaa);
    if(compFbo!=0 && w==compW && h==compH && samples==compSamples) return false;
    releaseComp();
    GLint prevFbo=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGenTextures(1, &compTex);
    glBindTexture(GL_TEXTURE_2D, compTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &compFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, compFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, compTex, 0);
    if(samples==0){   // sans anticrenelage : profondeur directement sur la cible
        glGenRenderbuffers(1, &compDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, compDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, compDepth);
    }
    bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(samples>0){
        glGenRenderbuffers(1, &compMsColor);
        glBindRenderbuffer(GL_RENDERBUFFER, compMsColor);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        glGenRenderbuffers(1, &compMsDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, compMsDepth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
        glGenFramebuffers(1, &compMsFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, compMsFbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, compMsColor);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, compMsDepth);
        ok=ok && glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        if(!ok){   // carte sans multi-echantillonnage pour ce format : sans anticrenelage
            glDeleteFramebuffers(1, &compMsFbo); compMsFbo=0;
            glDeleteRenderbuffers(1, &compMsColor); compMsColor=0;
            glDeleteRenderbuffers(1, &compMsDepth); compMsDepth=0;
            ok=true;
        }
    }
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    compW=w; compH=h; compSamples=samples;
    return true;
}

void GpuModuleBase::releaseComp()
{
    glImage = {};   // fil GL : la texture de l'image est liberee avec le contexte actif
    if(compMsFbo)  { glDeleteFramebuffers(1, &compMsFbo); compMsFbo=0; }
    if(compMsColor){ glDeleteRenderbuffers(1, &compMsColor); compMsColor=0; }
    if(compMsDepth){ glDeleteRenderbuffers(1, &compMsDepth); compMsDepth=0; }
    if(compDepth)  { glDeleteRenderbuffers(1, &compDepth); compDepth=0; }
    if(compFbo)    { glDeleteFramebuffers(1, &compFbo); compFbo=0; }
    if(compTex)    { glDeleteTextures(1, &compTex); compTex=0; }
    compW=compH=0; compSamples=-1;
}

//==============================================================================
// GlCompositor
static const char* kBlitVS = R"(#version 150
out vec2 p;
void main(){ vec2 q=vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); p=q; gl_Position=vec4(q*2.0-1.0,0.0,1.0); }
)";
// la zone dessinee deborde d'un pixel tout autour : il reprend le bord de l'image (jamais de trou)
static const char* kBlitFS = R"(#version 150
in vec2 p; uniform sampler2D tex; uniform vec2 full; uniform vec2 inner; out vec4 o;
void main(){ vec2 uv=(p*full-1.0)/inner; o=vec4(texture(tex,uv).rgb,1.0); }
)";

GlCompositor::GlCompositor (juce::Component& c) : owner (c)
{
    context.setPreferredVersion ({ 3, 2 });
    context.setComponentPaintingEnabled (true);   // toute l'interface, posee sur les ecrans
    context.setContinuousRepainting (false);      // images a la demande (fil de cadence des ecrans)
    context.setMultisamplingEnabled (false);      // l'anticrenelage est dans la texture de chaque ecran
    context.setRenderer (this);
}

GlCompositor::~GlCompositor() { detach(); }

void GlCompositor::attach() { if (! context.isAttached()) context.attachTo (owner); }
void GlCompositor::detach() { if (context.isAttached()) context.detach(); }   // openGLContextClosing libere tout

GlCompositor* GlCompositor::find (juce::Component* c)
{
    for (auto* p = c; p != nullptr; p = p->getParentComponent())
        if (auto* o = dynamic_cast<Owner*> (p)) return o->glCompositor();
    return nullptr;
}

void GlCompositor::add (GpuModuleBase* m)
{
    const juce::ScopedLock sl (lock);
    modules.addIfNotAlreadyThere (m);
    m->frameWanted = true;
    requestFrame();
}

void GlCompositor::remove (GpuModuleBase* m)
{
    {
        const juce::ScopedLock sl (lock);
        if (! modules.contains (m)) return;
        modules.removeFirstMatchingValue (m);
    }
    if (m->glInit && context.isAttached())
        context.executeOnGLThread ([m] (juce::OpenGLContext&) { m->openGLContextClosing(); m->glInit = false; }, true);
    m->glInit = false;
    requestFrame();
}

void GlCompositor::requestFrame() { if (context.isAttached()) context.triggerRepaint(); }

void GlCompositor::excludeHoles (juce::Graphics& g, juce::Component& painter)
{
    auto* c = find (&painter);
    if (c == nullptr) return;
    const juce::ScopedLock sl (c->lock);
    for (auto* m : c->modules)
        if (! m->asImage && painter.isParentOf (m) && m->isShowing())
            g.excludeClipRegion (painter.getLocalArea (m, m->getLocalBounds()));
}

void GlCompositor::newOpenGLContextCreated()
{
    context.setSwapInterval (0);   // la cadence vient du fil de cadence des ecrans : SwapBuffers ne doit pas attendre
    blitProg = std::make_unique<juce::OpenGLShaderProgram> (context);
    if (! (blitProg->addVertexShader (kBlitVS) && blitProg->addFragmentShader (kBlitFS) && blitProg->link())) blitProg.reset();
    glGenVertexArrays (1, &blitVao);
}

void GlCompositor::openGLContextClosing()
{
    const juce::ScopedLock sl (lock);
    for (auto* m : modules)
        if (m->glInit) { m->openGLContextClosing(); m->glInit = false; }
    blitProg.reset();
    if (blitVao) { glDeleteVertexArrays (1, &blitVao); blitVao = 0; }
}

void GlCompositor::renderOpenGL()
{
    GLint vp[4] { 0, 0, 0, 0 };
    glGetIntegerv (GL_VIEWPORT, vp);
    const int H = vp[3];
    GLint target = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &target);
    const float sc = (float) context.getRenderingScale();
    const juce::Colour bg (background.load());
    glDisable (GL_SCISSOR_TEST);
    glDisable (GL_DEPTH_TEST);
    glClearColor (bg.getFloatRed(), bg.getFloatGreen(), bg.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);
    const juce::ScopedLock sl (lock);
    for (auto* m : modules)
    {
        juce::Rectangle<float> a;
        float lw;
        bool show;
        {
            const juce::SpinLock::ScopedLockType al (m->areaLock);
            a = m->glArea; lw = m->glLogicalW; show = m->glShowing;
        }
        if (! show || a.getWidth() < 1.0f || a.getHeight() < 1.0f) continue;
        const int x0 = juce::roundToInt (a.getX() * sc), y0 = juce::roundToInt (a.getY() * sc);
        const int pw = juce::jmax (1, juce::roundToInt (a.getWidth() * sc)), ph = juce::jmax (1, juce::roundToInt (a.getHeight() * sc));
        m->rScale = sc * a.getWidth() / juce::jmax (1.0f, lw);
        if (! m->glInit) { m->newOpenGLContextCreated(); m->glInit = true; m->frameWanted = true; }
        const bool fresh = m->ensureCompTarget (pw, ph);
        bool drew = false;
        if (fresh || m->frameWanted.exchange (false))
        {
            drew = true;
            glBindFramebuffer (GL_FRAMEBUFFER, m->compMsFbo != 0 ? m->compMsFbo : m->compFbo);
            glViewport (0, 0, pw, ph);
            glDisable (GL_SCISSOR_TEST);
            const juce::Colour pc = m->placeholderColour();
            glClearColor (pc.getFloatRed(), pc.getFloatGreen(), pc.getFloatBlue(), 1.0f);
            glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            m->renderOpenGL();   // l'ecran dessine dans sa texture comme dans sa fenetre d'avant
            if (m->compMsFbo != 0)
            {
                glBindFramebuffer (GL_READ_FRAMEBUFFER, m->compMsFbo);
                glBindFramebuffer (GL_DRAW_FRAMEBUFFER, m->compFbo);
                glDisable (GL_SCISSOR_TEST);
                glBlitFramebuffer (0, 0, pw, ph, 0, 0, pw, ph, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            }
        }
        if (m->asImage)
        {
            // mode image : recopie dans une image JUCE (meme sens que le rendu), peinte par le paint() de l'ecran
            if (drew)
            {
                if (! m->glImage.isValid() || m->glImage.getWidth() != pw || m->glImage.getHeight() != ph)
                    m->glImage = juce::Image (juce::OpenGLImageType().create (juce::Image::ARGB, pw, ph, true));
                if (auto* fb = juce::OpenGLImageType::getFrameBufferFrom (m->glImage))
                {
                    glBindFramebuffer (GL_READ_FRAMEBUFFER, m->compFbo);
                    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fb->getFrameBufferID());
                    glDisable (GL_SCISSOR_TEST);
                    glBlitFramebuffer (0, 0, pw, ph, 0, 0, pw, ph, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                }
                juce::Component::SafePointer<juce::Component> sp (m);
                juce::MessageManager::callAsync ([sp] { if (sp != nullptr) sp->repaint(); });
            }
            continue;
        }
        if (blitProg == nullptr || m->compTex == 0) continue;
        glBindFramebuffer (GL_FRAMEBUFFER, (GLuint) target);
        glViewport (x0 - 1, H - (y0 + ph) - 1, pw + 2, ph + 2);
        glDisable (GL_SCISSOR_TEST);
        glDisable (GL_DEPTH_TEST);
        glDisable (GL_BLEND);
        blitProg->use();
        blitProg->setUniform ("tex", 0);
        blitProg->setUniform ("full", (float) (pw + 2), (float) (ph + 2));
        blitProg->setUniform ("inner", (float) pw, (float) ph);
        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, m->compTex);
        glBindVertexArray (blitVao);
        glDrawArrays (GL_TRIANGLES, 0, 3);
    }
    // etat rendu a JUCE (composition de l'interface par-dessus)
    glBindTexture (GL_TEXTURE_2D, 0);
    glUseProgram (0);
    glBindFramebuffer (GL_FRAMEBUFFER, (GLuint) target);
    glViewport (vp[0], vp[1], vp[2], vp[3]);
    glDisable (GL_SCISSOR_TEST);
    glDisable (GL_DEPTH_TEST);
    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

// derniere image d'un ecran, relue sur le fil GL (fondus : image d'avant complete)
juce::Image GlCompositor::grab (GpuModuleBase* m)
{
    juce::Image img;
    if (! context.isAttached() || ! m->glInit) return img;
    context.executeOnGLThread ([m, &img] (juce::OpenGLContext&)
    {
        if (m->compFbo == 0 || m->compW <= 0 || m->compH <= 0) return;
        const int w = m->compW, h = m->compH;
        std::vector<juce::uint8> px ((size_t) w * (size_t) h * 4);
        GLint prev = 0; glGetIntegerv (GL_FRAMEBUFFER_BINDING, &prev);
        glBindFramebuffer (GL_FRAMEBUFFER, m->compFbo);
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        glReadPixels (0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glBindFramebuffer (GL_FRAMEBUFFER, (GLuint) prev);
        juce::Image out (juce::Image::ARGB, w, h, false);
        juce::Image::BitmapData bd (out, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            const juce::uint8* src = px.data() + (size_t) (h - 1 - y) * (size_t) w * 4;   // lignes de bas en haut
            for (int x = 0; x < w; ++x)
                bd.setPixelColour (x, y, juce::Colour (src[x * 4], src[x * 4 + 1], src[x * 4 + 2], (juce::uint8) 255));
        }
        img = out;
    }, true);
    return img;
}

void GlCompositor::fillHoles (juce::Image& img, juce::Component& painter, float scale)
{
    auto* c = find (&painter);
    if (c == nullptr || ! img.isValid()) return;
    juce::Array<GpuModuleBase*> list;
    { const juce::ScopedLock sl (c->lock); list = c->modules; }
    for (auto* m : list)
    {
        if (! painter.isParentOf (m) || ! m->isShowing()) continue;
        auto shot = c->grab (m);
        if (! shot.isValid()) continue;
        const auto r = painter.getLocalArea (m, m->getLocalBounds()).toFloat() * scale;
        // sous l'image du composant (son calque 2D garde sa transparence) ; un ecran en mode
        // image est opaque dans le cliche : sa capture se pose par-dessus
        juce::Image under (juce::Image::ARGB, img.getWidth(), img.getHeight(), true);
        {
            juce::Graphics ug (under);
            if (m->asImage) { ug.drawImageAt (img, 0, 0); ug.drawImage (shot, r); }
            else            { ug.drawImage (shot, r); ug.drawImageAt (img, 0, 0); }
        }
        img = under;
    }
}

std::unique_ptr<juce::OpenGLShaderProgram> GpuModuleBase::compileProgram(const char* vs, const char* fs, const char* gs)
{
    auto prog=std::make_unique<juce::OpenGLShaderProgram>(*juce::OpenGLContext::getCurrentContext());   // 1.1.59 : contexte commun
    if(prog->addVertexShader(vs)
       && (gs==nullptr || prog->addShader(gs, GL_GEOMETRY_SHADER))
       && prog->addFragmentShader(fs) && prog->link()) return prog;
    DBG("GPU shader : " << prog->getLastError());
    glFailed=true;
    juce::MessageManager::callAsync([sp=juce::Component::SafePointer<juce::Component>(this)]{ if(sp) sp->repaint(); });
    return {};
}


void GpuModuleBase::onContextCreated()
{
    vsyncApplied=-1;   // synchro verticale appliquée à la 1re image
    auto str=[](GLenum e){ auto* s=(const char*)glGetString(e); return juce::String(s!=nullptr ? s : "?"); };
    {
        const juce::SpinLock::ScopedLockType sl(rendererLock);
        rendererInfo=str(GL_RENDERER)+"  -  OpenGL "+str(GL_VERSION).upToFirstOccurrenceOf(" ", false, false);
    }
    // Anticrénelage : le multi-échantillonnage seul ne lisse que les contours
    // des triangles ; l'intérieur des reliefs (reflets, grille, détails fins
    // calculés dans les shaders) restait crénelé, d'où un réglage sans effet
    // visible. On demande en plus un ombrage par échantillon quand la carte
    // le permet (vrai suréchantillonnage).
    // (JUCE ne charge pas les fonctions d'extension : on va chercher celle-ci)
    GLint sb=0, ns=0;
    glGetIntegerv(GL_SAMPLE_BUFFERS, &sb);
    glGetIntegerv(GL_SAMPLES, &ns);
    minSampleShadingFn=nullptr;
    if(sb>0 && ns>1 && juce::OpenGLHelpers::isExtensionSupported("GL_ARB_sample_shading"))
        minSampleShadingFn=juce::OpenGLHelpers::getExtensionFunction("glMinSampleShadingARB");
    sampleShadingOk = minSampleShadingFn!=nullptr;
}

void GpuModuleBase::beginSampleShading()
{
    if(!sampleShadingOk) return;
    glEnable(GL_SAMPLE_SHADING_ARB);
    using MinSampleShading=void (KHRONOS_APIENTRY*)(GLfloat);
    reinterpret_cast<MinSampleShading>(minSampleShadingFn)(1.f);   // chaque échantillon ombré
}

void GpuModuleBase::endSampleShading()
{
    if(sampleShadingOk) glDisable(GL_SAMPLE_SHADING_ARB);
}

void GpuModuleBase::applyVsync()
{
    // la cadence est donnée par le fil de cadence / le timer : SwapBuffers ne doit
    // jamais attendre (attente active de certains pilotes)
    vsyncApplied=0;   // 1.1.59 : le compositeur regle la synchro une fois pour toute la surface
}

//==============================================================================
// Calque 2D
//==============================================================================
void GpuModuleBase::paintGlImage(juce::Graphics& g)
{
    if(!asImage) return;
    // 1.1.64 : l'image ne se lit qu'avec un contexte OpenGL actif (pas pendant un cliche de fondu)
    if(glImage.isValid() && juce::OpenGLContext::getCurrentContext()!=nullptr) g.drawImage(glImage, getLocalBounds().toFloat());
    else g.fillAll(placeholderColour());
}

void GpuModuleBase::paintScreenFrame(juce::Graphics& g)
{
    // coins arrondis + bord du verre, identiques au calque du châssis (qui ne
    // peut pas passer devant une fenêtre GL)
    Neu::drawScreenGlass(g, getLocalBounds().toFloat());
}

void GpuModuleBase::paintGlFailure(juce::Graphics& g)
{
    if(!glFailed.load()) return;
    g.setFont(Ui::iceland(12.f));
    g.setColour(Col::textMid);
    g.drawFittedText(TR("OpenGL 3.2 indisponible sur cette carte graphique"), getLocalBounds().reduced(10), juce::Justification::centred, 2);
}
