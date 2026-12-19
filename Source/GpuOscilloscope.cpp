#include "FastShadow.h"
#include "GpuOscilloscope.h"
#include "WaveUi.h"   // Col::, Neu::, Ui::, ReleaseFader

using namespace juce::gl;

//==============================================================================
// Shaders (GLSL 1.50) — commentaires en ASCII uniquement
//==============================================================================
// Fond : quad plein ecran sans tampon, texture du fond (ligne 0 = haut)
static const char* kOscBgVS = R"(#version 150
out vec2 vUv;
void main()
{
    vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vUv = c;
    gl_Position = vec4(c*2.0-1.0, 0.0, 1.0);
}
)";

static const char* kOscBgFS = R"(#version 150
in vec2 vUv;
out vec4 fragColour;
uniform sampler2D tex;
void main() { fragColour = texture(tex, vec2(vUv.x, 1.0-vUv.y)); }
)";

// Trace : chaque segment devient un ruban anti-aliase (geometry shader)
static const char* kOscLineVS = R"(#version 150
in vec2 lv;                   // px logiques depuis le haut
uniform vec2 view;
void main() { gl_Position = vec4(lv.x/view.x*2.0-1.0, 1.0-lv.y/view.y*2.0, 0.0, 1.0); }
)";

static const char* kOscLineGS = R"(#version 150
layout(lines) in;
layout(triangle_strip, max_vertices = 4) out;
uniform vec2  view;
uniform float halfW;
out float vSide;
void main()
{
    vec2 ap = (gl_in[0].gl_Position.xy*0.5+0.5)*view;
    vec2 bp = (gl_in[1].gl_Position.xy*0.5+0.5)*view;
    vec2 d = bp-ap;
    float len = length(d);
    vec2 dir = len > 1e-4 ? d/len : vec2(1.0, 0.0);
    vec2 n = vec2(-dir.y, dir.x)*halfW;
    // prolongement aux raccords : les petits segments se recouvrent uniformément ;
    // sur un long segment, il ferait un point brillant à chaque raccord
    vec2 e = dir*halfW*0.5*(1.0-smoothstep(1.5*halfW, 3.0*halfW, len));
    vec2  q[4] = vec2[4](ap-e+n, ap-e-n, bp+e+n, bp+e-n);
    float s[4] = float[4](1.0, -1.0, 1.0, -1.0);
    for(int k = 0; k < 4; ++k){
        gl_Position = vec4(q[k]/view*2.0-1.0, 0.0, 1.0);
        vSide = s[k];
        EmitVertex();
    }
    EndPrimitive();
}
)";

static const char* kOscLineFS = R"(#version 150
in float vSide;
out vec4 fragColour;
uniform vec4  col;            // premultiplie
uniform float sharp;
void main() { fragColour = col*exp(-vSide*vSide*sharp); }
)";

// Phosphore (Wavecheck) : image de rémanence recopiée sur l'écran, et
// fondu de cette image (couleur nulle, mélange par une constante)
static const char* kOscAccFS = R"(#version 150
in vec2 vUv;
out vec4 fragColour;
uniform sampler2D tex;
uniform float gain;
void main() { fragColour = texture(tex, vUv)*gain; }
)";

static const char* kOscDecayFS = R"(#version 150
out vec4 fragColour;
void main() { fragColour = vec4(0.0); }
)";

// Densité (Ultra) : intensité accumulée -> couleur. 1.0.32 : échelle log (les
// passages rares restent visibles), 3 palettes : 0 arc-en-ciel (bleu rare ...
// rouge fréquent), 1 phosphore (teinte de la trace, vers le blanc), 2 thermique
static const char* kOscDensFS = R"(#version 150
in vec2 vUv;
out vec4 fragColour;
uniform sampler2D tex;
uniform float logK;
uniform int mode;
uniform vec3 tint;
void main()
{
    vec4 t = texture(tex, vUv);
    float acc = max(t.r, max(t.g, t.b));
    float v = clamp(log(1.0 + acc) / log(1.0 + logK), 0.0, 1.0);
    vec3 c; float a;
    if (mode == 1) {
        c = tint * min(1.0, v * 1.15) + (vec3(1.0) - tint) * v * v;
        a = clamp(v * 1.6, 0.0, 1.0);
    } else if (mode == 2) {
        c = v < 0.2  ? mix(vec3(0.0), vec3(0.16,0.04,0.33), v/0.2)
          : v < 0.45 ? mix(vec3(0.16,0.04,0.33), vec3(0.55,0.12,0.43), (v-0.2)/0.25)
          : v < 0.65 ? mix(vec3(0.55,0.12,0.43), vec3(0.9,0.35,0.16), (v-0.45)/0.2)
          : v < 0.85 ? mix(vec3(0.9,0.35,0.16), vec3(0.99,0.75,0.16), (v-0.65)/0.2)
          :            mix(vec3(0.99,0.75,0.16), vec3(1.0,1.0,0.9), (v-0.85)/0.15);
        a = clamp(v * 2.2, 0.0, 1.0);
    } else {
        c = v < 0.25 ? mix(vec3(0.0,0.2,0.9), vec3(0.0,0.8,1.0), v/0.25)
          : v < 0.5  ? mix(vec3(0.0,0.8,1.0), vec3(0.2,1.0,0.3), (v-0.25)/0.25)
          : v < 0.75 ? mix(vec3(0.2,1.0,0.3), vec3(1.0,0.9,0.1), (v-0.5)/0.25)
          :            mix(vec3(1.0,0.9,0.1), vec3(1.0,0.2,0.1), (v-0.75)/0.25);
        a = clamp(v * 2.2, 0.0, 1.0);
    }
    fragColour = vec4(c * a, a);
}
)";

// Aire sous la courbe (style rempli)
static const char* kOscFillVS = R"(#version 150
in vec2 fv;
uniform vec2 view;
void main() { gl_Position = vec4(fv.x/view.x*2.0-1.0, 1.0-fv.y/view.y*2.0, 0.0, 1.0); }
)";

static const char* kOscFillFS = R"(#version 150
out vec4 fragColour;
uniform vec4 col;
void main() { fragColour = col; }
)";

//==============================================================================
GpuOscilloscopeDisplay::GpuOscilloscopeDisplay(ScopeHost& p) : GpuModuleBase(p)
{
    lastSoundMs = juce::Time::getMillisecondCounterHiRes();   // Lot 4 : ouverture = comme du son
    for(auto* v : { &rawL, &rawR, &trigSig, &lockSig }) v->assign((size_t)MAXN, 0.f);
    for(auto* v : { &bufL, &bufR, &bufM, &tmpM, &lockRef, &msMid, &msSide, &msRefMid, &msRefSide }) v->assign((size_t)kMaxWindow, 0.f);
    for(auto* v : { &capL, &capR }) v->assign((size_t)kCapLen, 0.f);
    for(auto& h : refs){ h.l.assign((size_t)kCapLen, 0.f); h.r.assign((size_t)kCapLen, 0.f); }
    for(int i=0;i<kHist;++i){ histL[i].assign((size_t)kMaxWindow, 0.f); histR[i].assign((size_t)kMaxWindow, 0.f); }
    verts.reserve((size_t)kMaxWindow*4);

    // ST : L et R superposées ; SPLIT : l'une au-dessus de l'autre (aussi dans les
    // Options) ; MONO : une trace (L+R)/2
    voicesBtn.onClick=[this]{
        // 1.0.26 : ST -> SPLIT -> MONO -> M/S (Mid / Side, superposées ou séparées comme L / R)
        if(processor.oscMS)         processor.oscMS=processor.oscMono=processor.oscSplit=false;
        else if(processor.oscMono){ processor.oscMono=false; processor.oscMS=true; }
        else if(processor.oscSplit) processor.oscMono=true;
        else                        processor.oscSplit=true;
        syncFromProcessor();
        if(onSplitChanged) onSplitChanged();
    };
    addAndMakeVisible(voicesBtn);
    // calage d'avant la v1.81.7 (phase de la fondamentale) ; éteint à chaque ouverture
    precisionBtn.setClickingTogglesState(true);
    // gardée dans le processeur : la fenêtre du plugin rouverte la retrouve (v1.81.46) ;
    // en mémoire seulement, éteinte à l'ouverture de Merlin
    // Wavecheck 1.0.21 : PRÉCISION toujours active, plus de bouton dans l'en-tête
    precisionBtn.setToggleState(true, juce::dontSendNotification);
    precisionA=true;
    processor.oscPrecision=true;
    optionsBtn.onClick=[this]{ if(onOptions) onOptions(); };
    addAndMakeVisible(optionsBtn);
    for(auto* v : { &zoneL, &zoneR, &zoneM, &hdL, &hdR, &hdM, &maskV }) v->assign((size_t)kMaxWindow, 0.f);
    for(int k=0;k<3;++k){
        trigBtns[k].onClick=[this, k]{ processor.ultTrig=k; trigSrcA=k; syncUltraButtons(); };
        addChildComponent(trigBtns[k]);
    }
    hdSlider.setRange(0.0, 100.0); hdSlider.step=1.0; hdSlider.defaultValue=0.0;
    hdSlider.onValueChange=[this](double v){ processor.ultHd=juce::roundToInt(v); hdA=processor.ultHd; repaint(); };
    addChildComponent(hdSlider);
    zoneBtn.onClick=[this]{
        if(zoneOnA.load() || zoneArmed){ zoneOnA=false; zoneArmed=false; zoneDragging=false; }
        else zoneArmed=true;   // on trace la zone à la souris sur l'écran
        setMouseCursor(zoneArmed ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        syncUltraButtons(); repaint();
    };
    maskBtn.onClick=[this]{ const bool on=!maskOnA.load(); if(on) maskGrabA=true; maskOnA=on; syncUltraButtons(); };
    densBtn.onClick=[this]{ processor.ultDens=!processor.ultDens; densA=processor.ultDens; syncUltraButtons(); };
    for(auto* c : std::initializer_list<juce::Component*>{ &zoneBtn, &maskBtn, &densBtn }) addChildComponent(c);
    for(int k=0;k<4;++k){
        tabBtns[k].onClick=[this, k]{ designTab=k; layoutDesign(); repaint(); };
        addChildComponent(tabBtns[k]);
    }
    tabBtns[0].setButtonText(TR("DÉCLENCHEMENT"));
    ultraBtn.setClickingTogglesState(true);
    ultraBtn.onClick=[this]{ processor.oscUltra=ultraBtn.getToggleState(); syncFromProcessor(); if(onUltraChanged) onUltraChanged(); };
    addAndMakeVisible(ultraBtn);
    histSlider.step=1.0; histSlider.defaultValue=0.0;
    histSlider.onValueChange=[this](double v){ histViewA=juce::roundToInt(v); repaint(); };
    addChildComponent(histSlider);
    histLiveBtn.onClick=[this]{ histSlider.setValue(0.0); histViewA=0; repaint(); };
    addChildComponent(histLiveBtn);

    // arme la capture du prochain coup ; autre appui : retour au direct, sauf
    // avec SUPERPOSE, où il relance un coup sur la même référence
    captureBtn.onClick=[this]{
        const int cap=captureA.load();
        const bool sup=superposeA.load();
        if(cap==kCapLive || (cap==kCapHeld && sup))        captureA=kCapArmed;
        else if(cap==kCapArmed && sup && capValidA.load()) captureA=kCapHeld;   // attente annulée
        else { captureA=kCapLive; superposeA=false; capValidA=false; viewLenA=0; }
    };
    addAndMakeVisible(captureBtn);
    // grisé hors capture ; la mesure gardée devient la référence, le coup suivant s'y superpose
    superposeBtn.setEnabled(false);
    // v1.81.35 : chaque appui garde le coup affiché et en attend un autre (4
    // captures au plus, la plus vieille sort) ; pendant l'attente, il éteint SUPERPOSE
    superposeBtn.onClick=[this]{
        const int cap=captureA.load();
        if(superposeA.load() && cap==kCapArmed){ superposeA=false; return; }
        superposeA=true;
        if(capValidA.load()) pushRefA=true;
        if(cap==kCapHeld) captureA=kCapArmed;
    };
    addAndMakeVisible(superposeBtn);
    // un clic affiche ou masque une capture ; jamais toutes masquées
    for(int i=0;i<kMaxShots;++i){
        chips[i].onClick=[this, i]{
            const int count=refCountA.load()+1;
            const int all=(1<<count)-1;
            const int m=(showMaskA.load()^(1<<i))&all;
            if(m!=0) showMaskA=m;
        };
        addChildComponent(chips[i]);
    }
    resetChip.onClick=[this]{ resetCaptures(); };
    addChildComponent(resetChip);

    // AMP (vertical, à gauche) et TIME (horizontal, en bas) : mêmes plages que
    // les boutons de la barre du bas
    ampFader=std::make_unique<ReleaseFader>();
    ampFader->setDarkScreen(true);
    ampFader->configure("AMP", 0.5f, 4.f, 1.f, 1.f);
    ampFader->formatValue=[](float v){ return juce::String(v, 1)+"x"; };
    ampFader->onValueChange=[this](float v){
        processor.oscAmpVal=v; setAmplitude(v);
        if(minimal) rebuildBackgroundIfNeeded();   // Axone : les lignes de niveau suivent AMP
    };
    addAndMakeVisible(*ampFader);
    timeFader=std::make_unique<ReleaseFader>();
    timeFader->setDarkScreen(true);
    timeFader->setHorizontal(true);
    timeFader->configure("TIME", 128.f, (float)kMaxWindow, 2048.f, 1200.f);
    timeFader->getDefault=[this]{ return (float)processor.oscDefaultWindow(); };   // double-clic : 25 ms
    timeFader->formatValue=[this](float v){
        const double sr=juce::jmax(1.0, processor.getCurrentSampleRate());
        return juce::String((double)v/sr*1000.0, 1)+" ms";
    };
    timeFader->onValueChange=[this](float v){
        const int n=juce::roundToInt(v);
        processor.oscTimeDiv=n; setTimeDiv(n);
        viewLenA=0;
    };
    addAndMakeVisible(*timeFader);
    syncFromProcessor();
}

// boutons de la barre Ultra : enfoncés quand ils sont actifs
void GpuOscilloscopeDisplay::syncUltraButtons()
{
    for(int k=0;k<3;++k) trigBtns[k].setToggleState(trigSrcA.load()==k, juce::dontSendNotification);
    zoneBtn.setToggleState(zoneOnA.load() || zoneArmed, juce::dontSendNotification);
    maskBtn.setToggleState(maskOnA.load(), juce::dontSendNotification);
    densBtn.setToggleState(densA.load(), juce::dontSendNotification);
}

//==============================================================================
// Designs (1.0.22)
//==============================================================================
// largeur minimale d'une rangée unique (graphite, flottant) : boutons resserrés
// à 60 %, faders à 90 px ; en dessous, ces designs passent sur deux lignes
static constexpr float kDesignOneRowMin = (118.f+184.f+140.f+56.f)*0.6f + 2.f*90.f + 4.f*14.f + 16.f*4.f;

bool GpuOscilloscopeDisplay::designTwoRows(float W) const
{
    const int d=designA.load();
    return (d==1 || d==3) && ultraA.load() && (W-40.f) < kDesignOneRowMin;
}

// hauteur du panneau du bas ; 0 quand l'écran deviendrait trop petit ou la
// fenêtre trop étroite (le panneau se cache plutôt que d'être coupé)
float GpuOscilloscopeDisplay::designPanelHeight(float W, float H) const
{
    const int d=designA.load();
    const bool u=ultraA.load();
    if(W < (u ? 380.f : 260.f)) return 0.f;
    float ph=!u ? 38.f : d==1 ? 60.f : d==2 ? 66.f : d==3 ? 40.f : 66.f;
    if(designTwoRows(W)) ph=d==1 ? 70.f : 66.f;
    return (H-30.f-28.f-ph-8.f) < 60.f ? 0.f : ph;
}

juce::Rectangle<float> GpuOscilloscopeDisplay::designPanel(float W, float H) const
{
    const float ph=designPanelHeight(W, H);
    return ph<=0.f ? juce::Rectangle<float>() : juce::Rectangle<float>(10.f, H-28.f-ph, W-20.f, ph);
}

// écran : à droite d'AMP, sous l'en-tête, au-dessus du panneau (le signal n'est jamais recouvert)
juce::Rectangle<float> GpuOscilloscopeDisplay::designScreen(float W, float H) const
{
    const float ph=designPanelHeight(W, H);
    const float bottom=ph>0.f ? H-28.f-ph-8.f : H-30.f;
    return { 34.f, 30.f, juce::jmax(40.f, W-44.f), juce::jmax(30.f, bottom-30.f) };
}

juce::String GpuOscilloscopeDisplay::hdText() const
{
    const int v=hdA.load();
    const float hz=20000.f*std::pow(500.f/20000.f, (float)v/100.f);
    return v<=0 ? TR("Off") : hz>=1000.f ? juce::String(hz/1000.f, 1)+" kHz" : juce::String(juce::roundToInt(hz))+" Hz";
}

// place les commandes du bas selon le design ; rien ne déborde : les largeurs
// fixes se resserrent (jusqu'à 55 %), les faders gardent au moins 90 px, et
// graphite / flottant passent sur deux lignes quand une seule ne tient plus
void GpuOscilloscopeDisplay::layoutDesign()
{
    const float W=(float)getWidth(), H=(float)getHeight();
    const int d=designA.load();
    const bool u=ultraA.load();
    const auto scr=designScreen(W, H);
    const auto pan=designPanel(W, H);
    if(ampFader)  ampFader->setBounds(6, juce::roundToInt(scr.getY()), 24, juce::roundToInt(scr.getHeight()));
    if(timeFader) timeFader->setBounds(34, juce::roundToInt(H)-24, juce::jmax(60, juce::roundToInt(W)-46), 20);
    designLabels.clear();

    const int look=(d==2 || d==3) ? 2 : 1;
    for(auto& b : trigBtns) b.setLook(look);
    for(auto* b : { &zoneBtn, &maskBtn, &densBtn, &histLiveBtn }) b->setLook(look);
    histSlider.setLook(1); hdSlider.setLook(1);
    for(auto* c : std::initializer_list<ScopeButton*>{ &captureBtn, &superposeBtn, &resetChip, &chips[0], &chips[1], &chips[2], &chips[3] }) c->setLook(look);
    for(auto& b : tabBtns) b.setLook(3);

    std::vector<juce::Component*> all { &trigBtns[0], &trigBtns[1], &trigBtns[2], &hdSlider, &histSlider, &histLiveBtn,
                                        &zoneBtn, &maskBtn, &densBtn, &captureBtn, &superposeBtn, &tabBtns[0], &tabBtns[1], &tabBtns[2], &tabBtns[3] };
    for(auto* c : all) c->setVisible(false);
    captureGroupShown=false;
    // pastilles de capture : de la place seulement pour celles qui sont affichées
    const int refsNow=refCountA.load();
    layoutShots=refsNow>0 ? refsNow+1 : 0;
    layoutReset=capValidA.load();
    if(pan.isEmpty()) return;

    struct Item { juce::Component* c; float w; bool flex; };
    const auto isCapture=[this](juce::Component* c){ return c==&resetChip || c==&chips[0] || c==&chips[1] || c==&chips[2] || c==&chips[3]; };
    auto row=[&](juce::Rectangle<float> rr, const std::vector<Item>& items, float gap) -> std::vector<juce::Rectangle<float>> {
        float fixed=0.f; int flex=0;
        for(auto& it : items){ if(it.flex) ++flex; else fixed+=it.w; }
        const float avail=rr.getWidth()-gap*(float)juce::jmax(0, (int)items.size()-1);
        const float k=juce::jlimit(0.55f, 1.f, (avail-(float)flex*90.f)/juce::jmax(1.f, fixed));
        const float flexW=flex>0 ? juce::jmax(30.f, (avail-fixed*k)/(float)flex) : 0.f;
        std::vector<juce::Rectangle<float>> out;
        float x=rr.getX();
        for(auto& it : items){
            const float w=it.flex ? flexW : it.w*k;
            juce::Rectangle<float> b(x, rr.getY(), w, rr.getHeight());
            if(b.getRight()>rr.getRight()+0.5f) b=b.withRight(rr.getRight());   // jamais au-delà du panneau
            out.push_back(b);
            if(it.c!=nullptr){
                const bool fits=b.getWidth()>=12.f;
                it.c->setBounds(b.toNearestInt());
                if(!isCapture(it.c)) it.c->setVisible(fits);
            }
            x+=w+gap;
        }
        return out;
    };
    const std::vector<Item> trig { { &trigBtns[0], 34.f, false }, { &trigBtns[1], 40.f, false }, { &trigBtns[2], 44.f, false } };
    const std::vector<Item> anal { { &zoneBtn, 52.f, false }, { &maskBtn, 66.f, false }, { &densBtn, 66.f, false } };
    std::vector<Item> capt { { &captureBtn, 64.f, false }, { &superposeBtn, 76.f, false } };
    for(int k=0;k<layoutShots && k<kMaxShots;++k) capt.push_back({ &chips[k], 18.f, false });
    if(layoutReset) capt.push_back({ &resetChip, 44.f, false });
    auto cat=[](std::initializer_list<std::vector<Item>> parts, float sepW){
        std::vector<Item> v; bool first=true;
        for(auto& p : parts){ if(!first) v.push_back({ nullptr, sepW, false }); first=false; for(auto& it : p) v.push_back(it); }
        return v;
    };
    auto label=[&](juce::Rectangle<float> rr, const juce::String& t, int kind){ designLabels.push_back({ rr, t, kind }); };
    // deux lignes (verre dépoli, et graphite / flottant quand c'est étroit)
    auto twoRows=[&](juce::Rectangle<float> inner, float y1, float y2){
        row(inner.withY(y1).withHeight(24.f), cat({ trig, anal, capt }, 14.f), 4.f);
        const auto pos=row(inner.withY(y2).withHeight(22.f), { { nullptr, 26.f, false }, { &hdSlider, 0.f, true }, { nullptr, 60.f, false }, { nullptr, 8.f, false },
                                                               { nullptr, 74.f, false }, { &histSlider, 0.f, true }, { nullptr, 34.f, false }, { &histLiveBtn, 56.f, false } }, 4.f);
        label(pos[0], "HD", 0); label(pos[2], {}, 1);
        label(pos[4], TR("HISTORIQUE"), 0); label(pos[6], {}, 2);
    };

    if(!u){   // sans Ultra : la capture seule
        const auto rr=(d==3) ? pan.reduced(14.f, 7.f) : pan.reduced(10.f, 7.f);
        row(rr.withWidth(juce::jmin(rr.getWidth(), 360.f)), capt, 4.f);
        captureGroupShown=true;
        return;
    }
    if(d==2 || designTwoRows(W)){
        const auto inner=pan.reduced(d==3 ? 16.f : 12.f, 0.f);
        twoRows(inner, pan.getY()+8.f, pan.getY()+(d==1 ? 40.f : 38.f));
    } else if(d==1){   // labo graphite : groupes étiquetés sur une ligne
        const auto rr=pan.reduced(10.f, 0.f).withTrimmedTop(24.f).withHeight(26.f);
        std::vector<Item> v=cat({ trig, { { &hdSlider, 0.f, true } }, { { &histSlider, 0.f, true }, { &histLiveBtn, 56.f, false } }, anal, capt }, 14.f);
        const auto pos=row(rr, v, 4.f);
        auto span=[&](int a, int b){ return pos[(size_t)a].getUnion(pos[(size_t)b]).withY(pan.getY()+4.f).withHeight(16.f); };
        label(span(0, 2), TR("DÉCLENCHEMENT"), 0);
        label(span(4, 4), "HD", 1);
        label(span(6, 7), TR("HISTORIQUE"), 2);
        label(span(9, 11), TR("ANALYSE"), 0);
        label(span(13, (int)pos.size()-1), TR("CAPTURE"), 0);
    } else if(d==3){   // plein écran flottant : une seule barre compacte
        const auto pos=row(pan.reduced(16.f, 7.f), cat({ trig, { { nullptr, 20.f, false }, { &hdSlider, 0.f, true } },
                                                        { { nullptr, 34.f, false }, { &histSlider, 0.f, true }, { &histLiveBtn, 50.f, false } }, anal, capt }, 10.f), 3.f);
        label(pos[4], "HD", 0); label(pos[7], "HIST.", 0);   // libellés devant les deux faders
    } else {   // onglets : une rangée d'onglets, puis les commandes de l'onglet choisi
        designTab=juce::jlimit(0, 3, designTab);
        const auto tabsR=pan.withHeight(24.f);
        row(tabsR.withWidth(juce::jmin(tabsR.getWidth(), 460.f)), { { &tabBtns[0], 118.f, false }, { &tabBtns[1], 82.f, false },
                                                                    { &tabBtns[2], 96.f, false }, { &tabBtns[3], 80.f, false } }, 4.f);
        for(int k=0;k<4;++k) tabBtns[k].setToggleState(k==designTab, juce::dontSendNotification);
        const auto rr=pan.withTrimmedTop(30.f).reduced(10.f, 6.f);
        if(designTab==0){
            const auto pos=row(rr, cat({ trig, { { nullptr, 22.f, false }, { &hdSlider, 0.f, true }, { nullptr, 60.f, false } } }, 18.f), 4.f);
            label(pos[4], "HD", 0); label(pos[6], {}, 1);
        } else if(designTab==1){
            row(rr.withWidth(juce::jmin(rr.getWidth(), 260.f)), anal, 4.f);
        } else if(designTab==2){
            const auto pos=row(rr, { { &histLiveBtn, 60.f, false }, { &histSlider, 0.f, true }, { nullptr, 40.f, false } }, 6.f);
            label(pos[2], {}, 2);
        } else {
            row(rr.withWidth(juce::jmin(rr.getWidth(), 360.f)), capt, 4.f);
        }
    }
    captureGroupShown=(d!=4 || designTab==3);
    if(!captureGroupShown){ captureBtn.setVisible(false); superposeBtn.setVisible(false); }
}

// fonds et panneaux du design (calque 2D, au-dessus du rendu GL, jamais sur l'écran)
void GpuOscilloscopeDisplay::paintDesign(juce::Graphics& g, juce::Rectangle<float> scr)
{
    const int d=designA.load();
    const auto b=getLocalBounds().toFloat();
    const float rad=(d==2 || d==3) ? 10.f : 6.f;
    const juce::Colour bg=d==1 ? juce::Colour(0xFF15181C) : d==2 ? juce::Colour(0xFF0B1014) : d==3 ? juce::Colour(0xFF070C10) : juce::Colour(0xFF121519);
    juce::Path frame; frame.addRectangle(b); frame.addRoundedRectangle(scr, rad); frame.setUsingNonZeroWinding(false);
    g.setColour(bg); g.fillPath(frame);
    g.setColour(juce::Colours::white.withAlpha(0.07f)); g.drawRoundedRectangle(scr.expanded(0.5f), rad, 1.f);

    const auto pan=designPanel(b.getWidth(), b.getHeight());
    if(!pan.isEmpty()){
        if(d==1){ g.setColour(juce::Colour(0xFF1B1F24)); g.fillRoundedRectangle(pan, 8.f);
                  g.setColour(juce::Colours::white.withAlpha(0.05f)); g.drawRoundedRectangle(pan, 8.f, 1.f); }
        else if(d==2){   // verre dépoli
            g.setColour(juce::Colour(0xBD1C2830)); g.fillRoundedRectangle(pan, 14.f);
            g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.10f), 0.f, pan.getY(), juce::Colours::transparentWhite, 0.f, pan.getY()+26.f, false));
            g.fillRoundedRectangle(pan.withHeight(26.f), 14.f);
            g.setColour(juce::Colours::white.withAlpha(0.14f)); g.drawRoundedRectangle(pan, 14.f, 1.f);
        } else if(d==3){   // barre flottante
            g.setColour(juce::Colour(0xCC081218)); g.fillRoundedRectangle(pan, pan.getHeight()*0.5f);
            g.setColour(juce::Colour(0x388FF6FF)); g.drawRoundedRectangle(pan, pan.getHeight()*0.5f, 1.f);
        } else {   // onglets : zone des commandes sous les onglets
            g.setColour(juce::Colour(0xFF1E242A)); g.fillRoundedRectangle(pan.withTrimmedTop(26.f), 8.f);
        }
    }
    g.setFont(Ui::iceland(9.f));
    for(auto& l : designLabels){
        if(l.kind==0){ g.setColour(d==2 ? juce::Colour(0xFF8FA7B3) : juce::Colour(0xFF6F7C86)); g.drawFittedText(l.text, l.r.toNearestInt(), juce::Justification::centredLeft, 1, 0.6f); continue; }
        const int hv=histViewA.load();
        const juce::String v=l.kind==1 ? hdText() : (hv<0 ? juce::String(hv) : TR("Direct"));
        const bool active=l.kind==1 ? hdA.load()>0 : hv<0;
        if(l.text.isNotEmpty()){   // libellé à gauche, valeur à droite (labo graphite)
            g.setColour(juce::Colour(0xFF6F7C86)); g.drawFittedText(l.text, l.r.toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
        }
        g.setColour(active ? juce::Colour(0xFF8FF6FF) : juce::Colour(0xFF8D99A8));
        g.drawFittedText(v, l.r.toNearestInt(), l.text.isNotEmpty() ? juce::Justification::centredRight : juce::Justification::centredLeft, 1, 0.6f);
    }
}

// barre d'outils Ultra (design Classique) : 1.0.30, sous l'écran, au-dessus de
// la ligne CAPTURE, comme dans les autres designs (elle était sous l'en-tête)
juce::Rectangle<int> GpuOscilloscopeDisplay::ultraBarArea() const
{
    const float W=(float)getWidth(), H=(float)getHeight();
    const bool panel=Skin::isPanel(skinA.load());
    const float x=panel ? kFaderL+4.f : kFaderL+2.f, y=H-kFaderB-(panel ? 76.f : 75.f);
    return juce::Rectangle<float>(x, y, W-x-(panel ? 16.f : 8.f), 56.f).toNearestInt();   // deux lignes (1.0.20)
}

// Historique (Ultra) : chaque nouvelle trace en direct est gardée ; jusqu'à 120
// traces, moins sur les longues fenêtres (16 Mo au plus)
void GpuOscilloscopeDisplay::pushUltraHistory(int n)
{
    if(n<=0) return;
    if(n!=uhN){
        uhN=n;
        uhCap=juce::jlimit(8, 120, (int)((16*1024*1024)/((size_t)n*2*sizeof(float))));
        uhL.assign((size_t)uhCap*(size_t)n, 0.f); uhR.assign((size_t)uhCap*(size_t)n, 0.f);
        uhHead=0; uhCount=0;
    }
    std::memcpy(uhL.data()+(size_t)uhHead*(size_t)n, bufL.data(), (size_t)n*sizeof(float));
    std::memcpy(uhR.data()+(size_t)uhHead*(size_t)n, bufR.data(), (size_t)n*sizeof(float));
    uhHead=(uhHead+1)%uhCap;
    uhCount=juce::jmin(uhCount+1, uhCap);
    histCountA=uhCount;
}

// trace d'âge age (1 = la plus récente) remise dans bufL / bufR
bool GpuOscilloscopeDisplay::loadUltraHistory(int age, int n)
{
    if(uhCount<=0 || n!=uhN) return false;
    age=juce::jlimit(1, uhCount, age);
    const int idx=(uhHead-age+uhCap*2)%uhCap;
    std::memcpy(bufL.data(), uhL.data()+(size_t)idx*(size_t)n, (size_t)n*sizeof(float));
    std::memcpy(bufR.data(), uhR.data()+(size_t)idx*(size_t)n, (size_t)n*sizeof(float));
    for(int i=0;i<n;++i) bufM[(size_t)i]=0.5f*(bufL[(size_t)i]+bufR[(size_t)i]);
    curN=n;
    return true;
}

// Couleur de la capture i (0 = la plus vieille) parmi count : la dernière garde
// le cyan du tracé, les plus anciennes orange, rose, vert pomme
juce::Colour GpuOscilloscopeDisplay::shotColour(int i, int count)
{
    if(i>=count-1) return juce::Colour(0xFF8FF6FF);
    static const juce::uint32 older[kMaxShots-1]={ kRefColour, 0xFFFF6FB5, 0xFFC6F26B };
    return juce::Colour(older[juce::jlimit(0, kMaxShots-2, i)]);
}

void GpuOscilloscopeDisplay::resetCaptures()
{
    captureA=kCapLive;
    superposeA=false;
    capValidA=false;
    viewLenA=0;
}

void GpuOscilloscopeDisplay::refreshFaders()
{
    if(ampFader)  ampFader ->setValue(processor.oscAmpVal, juce::dontSendNotification);
    if(timeFader){ timeFader->setValue((float)processor.oscTimeDiv, juce::dontSendNotification); timeFader->repaint(); }
    // 1.0.18 : la fenêtre et l'amplitude affichées suivent aussi les valeurs
    // gardées (avant : faders à jour mais tracé sur 512 échantillons et ×1
    // jusqu'au premier mouvement ; dans Merlin, c'était l'éditeur qui les posait)
    setTimeDiv(processor.oscTimeDiv);
    setAmplitude(processor.oscAmpVal);
}

GpuOscilloscopeDisplay::~GpuOscilloscopeDisplay()
{
    detachGL();
}

int GpuOscilloscopeDisplay::maxFrameRate() const
{
    return juce::jlimit(10, 144, processor.oscFps);
}

void GpuOscilloscopeDisplay::syncFromProcessor()
{
    styleA=juce::jlimit(0, 3, processor.oscStyle);
    layoutBottomRow();   // la place des légendes dépend du style
    monoA=processor.oscMono;
    splitA=processor.oscSplit;
    msA=processor.oscMS && !processor.oscMono;
    {   // palette du style courant (1.0.26)
        juce::uint32 h=17;
        const auto& p=processor.oscPal[(size_t)styleA.load()];
        for(int i=0;i<ScopeHost::kPalSize;++i){ palA[i]=p[(size_t)i]; h=h*31u+p[(size_t)i]; }
        palHashA=(int)h;
    }
    persistA=processor.oscPersistAmt>0;
    persistMsA=ScopeHost::persistMs(processor.oscPersistAmt);
    clipRedA=processor.oscClipRed;
    trigSrcA=juce::jlimit(0, 2, processor.ultTrig);
    hdA=juce::jlimit(0, 100, processor.ultHd);
    hdSlider.setValue((double)hdA.load(), juce::dontSendNotification);
    densA=processor.ultDens;
    densLookA=juce::jlimit(0, 3, processor.densLook);
    syncUltraButtons();
    {   // mode Ultra
        const bool u=processor.oscUltra;
        ultraBtn.setToggleState(u, juce::dontSendNotification);
        if(u!=ultraA.load()){
            ultraA=u;
            if(!u){ histViewA=0; histSlider.setValue(0.0, juce::dontSendNotification); zoneOnA=false; zoneArmed=false; maskOnA=false; }
            resized(); bgKey=0;
        }
    }
    {   // design (1.0.22) : remplace l'habillage
        const int d=juce::jlimit(0, 4, processor.oscDesign);
        if(d!=designA.load()){ designA=d; bgKey=0; }
    }
    {   // habillage : boutons et faders imprimés sur le plastique (façade, ivoire) ; design classique seulement
        const int skin=designA.load()>0 ? 0 : juce::jlimit(0, 1, processor.oscSkin);
        const bool changed=skin!=skinA.load();
        skinA=skin;
        const bool light=Skin::isPanel(skin);
        for(auto* b : { &voicesBtn, &precisionBtn, &optionsBtn, &captureBtn, &superposeBtn, &resetChip }) b->setLight(light);
        for(auto& c : chips) c.setLight(light);
        if(ampFader)  ampFader->setPanelSkin(light ? skin : 0);
        histSlider.setLight(light); histLiveBtn.setLight(light);
        for(auto& b : trigBtns) b.setLight(light);
        hdSlider.setLight(light); zoneBtn.setLight(light); maskBtn.setLight(light); densBtn.setLight(light);
        if(timeFader) timeFader->setPanelSkin(light ? skin : 0);
        if(changed){ resized(); bgKey=0; }
    }
    // curseur 0..100 → ×0,12 (trait d'un pixel) à ×2,52 ; 20 par défaut (×0,6)
    widthMulA=0.12f+0.024f*(float)juce::jlimit(0, 100, processor.oscLineWidth);
    classicTraceA=processor.oscTraceMode==1;
    refreshHzA=juce::jmax(0, processor.oscRefreshHz);
    refreshFaders();
    rebuildBackgroundIfNeeded();
    refreshFrameRate();
    repaint();
}

void GpuOscilloscopeDisplay::ScopeButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto r=getLocalBounds().toFloat().reduced(0.5f);
    const float rad=juce::jmin(4.f, r.getHeight()*0.35f);
    const bool enabled=isEnabled(), on=enabled && getToggleState();
    if(look!=0){   // designs 1.0.22 : même dessin que les autres commandes du bas
        const auto rr=getLocalBounds().toFloat().reduced(0.5f, 1.f);
        const float rd=look==2 ? rr.getHeight()*0.5f : 4.f;
        const auto c=enabled ? colour : Col::darkTextMid;
        g.setColour(on ? c.withAlpha(0.22f) : juce::Colours::white.withAlpha((over || down) ? 0.10f : look==2 ? 0.07f : 0.04f));
        g.fillRoundedRectangle(rr, rd);
        if(look==1){ g.setColour(on ? c.withAlpha(0.8f) : juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(rr, rd, 1.f); }
        g.setColour(c.withAlpha(enabled ? 0.95f : 0.4f));
        g.setFont(Ui::iceland(10.f));
        g.drawFittedText(getButtonText(), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1, 0.6f);
        return;
    }
    const auto base=enabled ? colour : Col::darkTextMid;
    // plastique blanc (habillage) : la couleur devient une encre foncée, lisible sur le clair
    const auto c=light ? base.withMultipliedSaturation(1.1f).withMultipliedBrightness(0.62f) : base;
    if(on || over || down){
        g.setColour(on ? c : c.withAlpha(light ? 0.12f : 0.16f));
        g.fillRoundedRectangle(r, rad);
    }
    g.setColour(on ? c : c.withAlpha(enabled ? (light ? 0.85f : 0.65f) : 0.25f));
    g.drawRoundedRectangle(r, rad, light ? 1.2f : 1.f);
    g.setColour(on ? (light ? juce::Colours::white : juce::Colour(0xFF0B1A1F)) : c.withAlpha(enabled ? 0.95f : 0.4f));
    g.setFont(Ui::icelandAbs(juce::jlimit(6.f, 11.f*Ui::textScale, (float)getHeight()*0.72f)));
    g.drawFittedText(getButtonText(), getLocalBounds().reduced(2, 0), juce::Justification::centred, 1, 0.6f);
}

void GpuOscilloscopeDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if(! capValidA.load()){ juce::Component::mouseWheelMove(e, w); return; }   // en direct, le tracé bouge
    const auto pr=plotAreaFor(styleA.load(), (float)getWidth(), (float)getHeight());
    const float at=juce::jlimit(0.f, 1.f, (e.position.x-pr.getX())/pr.getWidth());
    const int n=nPts.load(), oldLen=viewLenA.load()>0 ? viewLenA.load() : n, oldStart=viewLenA.load()>0 ? viewStartA.load() : 0;
    const int len=juce::jlimit(juce::jmin(kMinView, n), n, juce::roundToInt((float)oldLen*std::pow(1.6f, -w.deltaY)));   // ~25 % par cran
    const float sample=(float)oldStart+at*(float)oldLen;   // reste sous le pointeur
    viewStartA=juce::jlimit(0, n-len, juce::roundToInt(sample-at*(float)len));
    viewLenA=len<n ? len : 0;
    repaint();   // ms/div
}

void GpuOscilloscopeDisplay::mouseDown(const juce::MouseEvent& e)
{
    dragStartView=viewStartA.load();
    const auto pr=plotAreaFor(styleA.load(), (float)getWidth(), (float)getHeight());
    if(zoneArmed && pr.contains(e.position)){   // Ultra : début de la zone
        zoneDragging=true; zoneDragStart=zoneDragEnd=e.position; repaint();
    }
}

void GpuOscilloscopeDisplay::mouseUp(const juce::MouseEvent&)
{
    if(!zoneDragging) return;
    zoneDragging=false;
    const auto pr=plotAreaFor(styleA.load(), (float)getWidth(), (float)getHeight());
    const auto z=juce::Rectangle<float>(zoneDragStart, zoneDragEnd).getIntersection(pr);
    if(z.getWidth()>4.f && z.getHeight()>4.f){
        zoneX0=(z.getX()-pr.getX())/pr.getWidth();      zoneX1=(z.getRight()-pr.getX())/pr.getWidth();
        zoneY0=(z.getY()-pr.getY())/pr.getHeight();     zoneY1=(z.getBottom()-pr.getY())/pr.getHeight();
        zoneOnA=true; zoneArmed=false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    syncUltraButtons(); repaint();
}

void GpuOscilloscopeDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if(zoneDragging){ zoneDragEnd=e.position; repaint(); return; }
    const int len=viewLenA.load();
    if(len<=0 || !e.mods.isLeftButtonDown()) return;
    const auto pr=plotAreaFor(styleA.load(), (float)getWidth(), (float)getHeight());
    const int moved=juce::roundToInt((float)e.getDistanceFromDragStartX()/pr.getWidth()*(float)len);
    viewStartA=juce::jlimit(0, nPts.load()-len, dragStartView-moved);   // le tracé suit la souris
}

void GpuOscilloscopeDisplay::mouseDoubleClick(const juce::MouseEvent&)
{
    viewLenA=0;
    repaint();
}

namespace
{
    constexpr float kCaptureW[7]={ 44.f, 52.f, 16.f, 16.f, 16.f, 16.f, 32.f };   // CAPTURE, SUPERPOSE, 1 à 4, RESET
    constexpr float kCaptureGap=3.f;

    float captureRowWidth()
    {
        float total=6.f*kCaptureGap;
        for(float w : kCaptureW) total+=w*Ui::textScale;
        return total;
    }

    float textWidth(const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth(f, t); }
    float perDivWidth(const juce::Font& f) { return textWidth(f, "000.00 ms/div")+8.f; }
}

// couleurs des voies L / R (ou L+R) de chaque style, pour les pastilles de la barre
std::pair<juce::Colour, juce::Colour> GpuOscilloscopeDisplay::styleColours(int) const
{
    // palette : L / R, Mid / Side (1.0.26), MONO a sa propre couleur (1.0.27)
    const bool mono=monoA.load(), ms=msA.load() && !mono;
    return { pal(mono ? 6 : ms ? 4 : 2), pal(ms ? 5 : 3) };
}

// place des pastilles « L » « R » (la plus large des deux vues : L+R seul est plus court)
float GpuOscilloscopeDisplay::legendChipsWidth()
{
    const auto f=Ui::iceland(9.f);
    return textWidth(f, "L")+10.f+4.f+textWidth(f, "R")+10.f;
}

// « CH1 L » / « CH2 R » tiennent à côté de la capture et de la base de temps
bool GpuOscilloscopeDisplay::roomyLegends(const juce::Font& f, float plotW) const
{
    const float gap=6.f*Ui::textScale;
    return plotW >= textWidth(f, "CH1 L")+gap+textWidth(f, "CH2 R")+gap+captureRowWidth()+perDivWidth(f);
}

// TIME a toute la barre du bas. La capture passe sur la ligne des légendes,
// entre elles : chaque bouton a sa place, même caché (1, 2 et RESET
// n'apparaissent que lorsqu'un coup est gardé)
void GpuOscilloscopeDisplay::layoutBottomRow()
{
    if(designA.load()>0){ layoutDesign(); return; }
    const int W=getWidth(), H=getHeight();
    const int pad=skinA.load()==Skin::Ivory ? 16 : 0;   // ivoire : vis dans les coins
    if(timeFader) timeFader->setBounds((int)kFaderL, H-(int)kFaderB+2, juce::jmax(60, W-(int)kFaderL-6-pad), (int)kFaderB-2);

    // disposition A (1.0.13), identique pour les 4 styles : pastilles des
    // voies à gauche, capture centrée sous l'écran, base de temps à droite
    const auto pr=plotAreaFor(0, (float)W, (float)H);
    const auto font=Ui::iceland(9.f);
    const float gap=6.f*Ui::textScale;
    // module étroit (1.0.14) : la capture garde ses mots entiers ; la base de
    // temps se cache d'abord, puis les pastilles des voies
    const float total=captureRowWidth(), chipsW=legendChipsWidth()+gap, timeW=perDivWidth(font);
    barTime=barChips=true;
    if(pr.getWidth()-chipsW-timeW < total*0.85f) barTime=false;
    if(pr.getWidth()-chipsW < total*0.85f)       barChips=false;
    const float left=barChips ? chipsW : 0.f, right=barTime ? timeW : 0.f;
    const float room=juce::jmax(1.f, pr.getWidth()-left-right);
    const float k=juce::jlimit(0.55f, 1.f, room/total);
    const float lo=pr.getX()+left, hi=juce::jmax(lo, pr.getRight()-right-total*k);
    float x=juce::jlimit(lo, hi, pr.getCentreX()-total*k*0.5f);
    const int bh=juce::roundToInt(12.f*Ui::textScale), y=H-(int)kFaderB-16;
    ScopeButton* row[7]={ &captureBtn, &superposeBtn, &chips[0], &chips[1], &chips[2], &chips[3], &resetChip };
    for(int i=0;i<7;++i){
        const float w=kCaptureW[i]*Ui::textScale*k;
        row[i]->setBounds(juce::roundToInt(x), y, juce::roundToInt(w), bh);
        x+=w+kCaptureGap;
    }
}

void GpuOscilloscopeDisplay::resized()
{
    viewW=juce::jmax(1, getWidth());
    viewH=juce::jmax(1, getHeight());
    const float ts=Ui::textScale;
    auto px=[ts](float v){ return juce::roundToInt(v*ts); };
    {   // en-tête : réglages de la vue, à droite du titre ; Options tout à droite (Wavecheck)
        const int vw=px(56.f), pw=px(44.f), ow=px(48.f), bh=px(12.f);
        const int pad=skinA.load()==Skin::Ivory ? 16 : 0;   // ivoire : vis dans les coins
        optionsBtn.setBounds(getWidth()-ow-4-pad, 2, ow, bh);
        voicesBtn.setBounds(optionsBtn.getX()-vw-6, 2, vw, bh);
        juce::ignoreUnused(pw);
        ultraBtn.setBounds(voicesBtn.getX()-px(38.f)-9, 2, px(38.f), bh);   // 1.0.21 : à la place de PRÉCISION
        precisionBtn.setBounds(ultraBtn.getBounds());   // caché, gardé comme repère
        topDividerX=voicesBtn.getX()-5;
    }
    if(minimal){
        for(auto* c : std::initializer_list<juce::Component*>{ &optionsBtn, &voicesBtn, &ultraBtn, &precisionBtn, &captureBtn, &superposeBtn,
                                                              &resetChip, &chips[0], &chips[1], &chips[2], &chips[3], &histSlider, &histLiveBtn,
                                                              &hdSlider, &zoneBtn, &maskBtn, &densBtn })
            c->setVisible(false);
        for(auto& b : tabBtns) b.setVisible(false);
        for(auto& b : trigBtns) b.setVisible(false);
        captureGroupShown=false;
        const int W=getWidth(), H=getHeight();
        if(ampFader)  ampFader->setBounds(4, 8, (int)kFaderL-6, juce::jmax(10, H-8-(int)kFaderB-6));
        if(timeFader) timeFader->setBounds((int)kFaderL, H-(int)kFaderB-2, juce::jmax(60, W-(int)kFaderL-12), (int)kFaderB-2);
        rebuildBackgroundIfNeeded();
        return;
    }
    if(designA.load()>0){ layoutDesign(); rebuildBackgroundIfNeeded(); return; }
    for(auto& b : tabBtns) b.setVisible(false);
    captureBtn.setVisible(true); superposeBtn.setVisible(true);
    captureGroupShown=true;
    for(auto* c : std::initializer_list<juce::Component*>{ &captureBtn, &superposeBtn, &resetChip, &chips[0], &chips[1], &chips[2], &chips[3] })
        static_cast<ScopeButton*>(c)->setLook(0);
    for(auto& b : trigBtns) b.setLook(0);
    for(auto* b : { &zoneBtn, &maskBtn, &densBtn, &histLiveBtn }) b->setLook(0);
    histSlider.setLook(0); hdSlider.setLook(0);
    {   // barre Ultra : « HISTORIQUE » (peint), fader, DIRECT
        const bool on=ultraA.load();
        const auto bar=ultraBarArea();
        histSlider.setVisible(on); histLiveBtn.setVisible(on);
        for(auto& b : trigBtns) b.setVisible(on);
        for(auto* c : std::initializer_list<juce::Component*>{ &hdSlider, &zoneBtn, &maskBtn, &densBtn }) c->setVisible(on);
        if(on){
            auto row1=bar.withHeight(28).reduced(4, 0), row2=bar.withTrimmedTop(28).reduced(4, 0);
            row1.removeFromLeft(78);   // libellé HISTORIQUE
            histLiveBtn.setBounds(row1.removeFromRight(70));
            row1.removeFromRight(46);  // position
            histSlider.setBounds(row1.withSizeKeepingCentre(row1.getWidth(), 24));
            // ligne 2 : DÉCL. L MID SIDE | HD fader valeur | ZONE GABARIT DENSITÉ
            const int need=40+34+42+46+10+24+60+56+12+56+72+72;
            const float k=juce::jlimit(0.55f, 1.f, (float)row2.getWidth()/(float)(need+80));
            auto take=[&](int w){ return row2.removeFromLeft(juce::roundToInt((float)w*k)); };
            trigLabel=take(40);
            trigBtns[0].setBounds(take(34)); trigBtns[1].setBounds(take(42)); trigBtns[2].setBounds(take(46));
            take(10);
            densBtn.setBounds(row2.removeFromRight(juce::roundToInt(72.f*k)));
            maskBtn.setBounds(row2.removeFromRight(juce::roundToInt(72.f*k)));
            zoneBtn.setBounds(row2.removeFromRight(juce::roundToInt(56.f*k)));
            row2.removeFromRight(juce::roundToInt(12.f*k));
            hdLabel=take(24);
            hdValue=row2.removeFromRight(juce::roundToInt(60.f*k));
            hdSlider.setBounds(row2.withSizeKeepingCentre(juce::jmax(20, row2.getWidth()), 24));
        }
    }
    // AMP le long du bord gauche
    if(ampFader) ampFader->setBounds(2, 22, (int)kFaderL-4, juce::jmax(10, getHeight()-22-(int)kFaderB-4));
    layoutBottomRow();
    rebuildBackgroundIfNeeded();
}

//==============================================================================
// Géométrie et fond (thread de messages)
//==============================================================================
// Les écrans laissent la place des faders : kFaderL à gauche, kFaderB en bas,
// et 17 px au-dessus de TIME pour la capture
// Wavecheck 1.0.13 (disposition A) : même écran pour les 4 styles ; le tube
// du style vintage l'entoure au lieu de le réduire
juce::Rectangle<float> GpuOscilloscopeDisplay::tubeAreaFor(float W, float H) const
{
    return plotAreaFor(0, W, H);   // 1.0.14 : plus de débord sur la barre du bas ni sur AMP
}

juce::Rectangle<float> GpuOscilloscopeDisplay::plotAreaFor(int, float W, float H) const
{
    if(minimal) return { kFaderL+2.f, 8.f, W-kFaderL-12.f, H-8.f-kFaderB-8.f };
    if(designA.load()>0) return designScreen(W, H);   // designs : écran au-dessus du panneau du bas
    const float ub=ultraA.load() ? 60.f : 0.f;   // barre d'outils Ultra (deux lignes) sous l'écran (1.0.30)
    if(Skin::isPanel(skinA.load()))   // façade / ivoire : place pour le chanfrein (6 px) tout autour
        return { kFaderL+10.f, 30.f, W-kFaderL-22.f, H-30.f-ub-kFaderB-24.f };
    if(ub>0.f) return { kFaderL+2.f, 24.f, W-kFaderL-10.f, H-24.f-ub-17.f-kFaderB };
    return { kFaderL+2.f, 24.f, W-kFaderL-10.f, H-24.f-17.f-kFaderB };   // barre des voies et de la capture en dessous
}

namespace
{
    void scopeGraticule(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool dotted, bool ticks, int rows=8)
    {
        g.setColour(c);
        for(int i=0;i<=10;++i){
            const float x=std::round(r.getX()+r.getWidth()*(float)i/10.f);
            if(dotted) for(float y=r.getY(); y<=r.getBottom(); y+=4.f) g.fillRect(x, y, 1.f, 1.f);
            else       g.fillRect(x, r.getY(), 1.f, r.getHeight());
        }
        for(int j=0;j<=rows;++j){
            const float y=std::round(r.getY()+r.getHeight()*(float)j/(float)rows);
            if(dotted) for(float x=r.getX(); x<=r.getRight(); x+=4.f) g.fillRect(x, y, 1.f, 1.f);
            else       g.fillRect(r.getX(), y, r.getWidth(), 1.f);
        }
        if(ticks){   // graduations fines sur les axes centraux (5 par division)
            const float cx=std::round(r.getCentreX()), cy=std::round(r.getCentreY());
            for(int k=0;k<=50;++k)     g.fillRect(std::round(r.getX()+r.getWidth()*(float)k/50.f), cy-2.f, 1.f, 5.f);
            for(int k=0;k<=rows*5;++k) g.fillRect(cx-2.f, std::round(r.getY()+r.getHeight()*(float)k/(float)(rows*5)), 5.f, 1.f);
        }
    }


    juce::Rectangle<float> upperHalf(juce::Rectangle<float> r) { return r.withHeight(r.getHeight()*0.5f); }
    juce::Rectangle<float> lowerHalf(juce::Rectangle<float> r) { return r.withTrimmedTop(r.getHeight()*0.5f); }
    juce::Rectangle<float> upperLane(juce::Rectangle<float> r) { return r.withHeight(r.getHeight()*0.5f-3.f); }
    juce::Rectangle<float> lowerLane(juce::Rectangle<float> r) { return r.withTrimmedTop(r.getHeight()*0.5f+3.f); }
}

// fond, graticule et légendes fixes : l'écran reste sombre, même en thème clair
void GpuOscilloscopeDisplay::paintBackground(juce::Graphics& g, int style, bool mono, bool split) const
{
    const float W=(float)getWidth(), H=(float)getHeight();
    const auto pr=plotAreaFor(style, W, H);
    // 1.0.26 : couleurs de la palette (Options > Couleurs)
    const juce::Colour bg=pal(0), grid=pal(1);
    const auto tc=styleColours(style);
    const bool ms=msA.load() && !mono;
    const juce::String nL=ms ? "M" : "L", nR=ms ? "S" : "R";
    auto gridA=[&](float mul){ return grid.withAlpha(juce::jlimit(0.f, 1.f, grid.getFloatAlpha()*mul)); };
    auto glow=[&](float a){ return bg.interpolatedWith(grid.withAlpha(1.f), 0.25f).withAlpha(a); };
    g.setFont(Ui::iceland(9.f));
    auto label=[&](const juce::String& t, float x, float y, juce::Colour c){
        g.setColour(c); g.drawText(t, juce::Rectangle<float>(x, y, 60.f, 11.f), juce::Justification::left, false); };
    // voies séparées : filet entre les deux moitiés et repères L / R
    auto splitMarks=[&](juce::Colour line, juce::Colour cl, juce::Colour cr){
        if(!split) return;
        g.setColour(line);
        g.fillRect(pr.getX(), std::round(pr.getCentreY()), pr.getWidth(), 1.f);
        label(nL, pr.getX()+3.f, pr.getY()+2.f, cl);
        label(nR, pr.getX()+3.f, pr.getCentreY()+3.f, cr);
    };

    if(style==0){            // tube cathodique
        g.fillAll(bg);
        g.setGradientFill(juce::ColourGradient(glow(0.35f), W*0.5f, H*0.55f,
                                               juce::Colours::transparentBlack, W*1.2f, H*0.55f, true));
        g.fillAll();
        scopeGraticule(g, pr, grid, false, true);
        splitMarks(gridA(2.2f), tc.first, tc.second);
    }
    else if(style==1){       // numérique (DSO)
        g.fillAll(bg);
        scopeGraticule(g, pr, minimal ? juce::Colour::fromRGBA(90,220,255,41) : grid, !minimal, minimal);   // Axone : quadrillage plein + graduations (Merlin Alpha)
        g.setColour(gridA(1.25f));
        g.fillRect(pr.getX(), std::round(pr.getCentreY()), pr.getWidth(), 1.f);
        splitMarks(juce::Colours::transparentBlack, tc.first, tc.second);
    }
    else if(style==2){       // vintage à lunette
        g.fillAll(juce::Colour(0xFF16181B));
        const auto tube=tubeAreaFor(W, H);
        juce::Path p; p.addRoundedRectangle(tube.reduced(1.5f), 10.f);   // cadre tracé à l'intérieur de l'écran
        g.setColour(bg); g.fillPath(p);
        {
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(p);
            g.setGradientFill(juce::ColourGradient(glow(0.28f), tube.getCentreX(), tube.getCentreY(),
                                                   juce::Colour::fromRGBA(0,0,0,128), tube.getRight()+tube.getWidth()*0.1f, tube.getCentreY(), true));
            g.fillPath(p);
            scopeGraticule(g, pr, grid, false, false);
            splitMarks(gridA(2.1f), tc.first, tc.second);
            // reflet du verre bombé
            g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.07f), 0.f, tube.getY(),
                                                   juce::Colours::transparentWhite, 0.f, tube.getCentreY(), false));
            g.fillRect(tube.withHeight(tube.getHeight()*0.5f));
        }
        g.setColour(juce::Colour(0xFF2C3036)); g.strokePath(p, juce::PathStrokeType(3.f));
    }
    else {                   // rempli
        g.fillAll(bg);
        // 1.0.25 : même quadrillage que les autres styles (10 x 8 divisions,
        // mêmes positions), aux couleurs du style rempli ; ligne du zéro par voie
        scopeGraticule(g, pr, grid, false, false);
        auto zeroLine=[&](juce::Rectangle<float> r){ g.setColour(gridA(2.5f)); g.fillRect(r.getX(), std::round(r.getCentreY()), r.getWidth(), 1.f); };
        if(!split || mono) zeroLine(pr);
        else {
            zeroLine(upperLane(pr)); zeroLine(lowerLane(pr));
            g.setColour(juce::Colours::white.withAlpha(0.08f));
            g.fillRect(pr.getX(), std::round(pr.getCentreY()), pr.getWidth(), 1.f);
            label(nL, pr.getX()+4.f, upperLane(pr).getY()+2.f, tc.first);
            label(nR, pr.getX()+4.f, lowerLane(pr).getY()+2.f, tc.second);
        }
    }
    if(minimal){
        // Axone : niveaux en dB (0, -3, -6, -12, -18), places selon le zoom AMP ; au-dela du cadre, rien
        const float gain=ampGain.load();
        auto levels=[&](juce::Rectangle<float> r){
            const float cy=r.getCentreY(), amp=r.getHeight()*0.46f;
            static const int dbs[] { 0, -3, -6, -12, -18 };
            for(int db : dbs){
                const float a=std::pow(10.f, (float)db/20.f)*gain;
                if(a>1.001f || a*amp<9.f) continue;
                const float off=std::round(a*amp);
                const auto lc=juce::Colour(0xFF5FD3E6);   // couleur de la trace, discrete
                for(float sgn : { -1.f, 1.f }){
                    const float y=cy+sgn*off;
                    g.setColour(lc.withAlpha(db==0 ? 0.45f : 0.28f));
                    for(float x=r.getX(); x<r.getRight()-52.f; x+=6.f) g.fillRect(x, y, 3.f, 1.f);
                }
                g.setColour(lc.withAlpha(db==0 ? 0.9f : 0.7f));
                g.drawText(juce::String(db) + " dB", juce::Rectangle<float>(r.getRight()-50.f, cy-off-6.f, 48.f, 11.f), juce::Justification::right, false);
            }
        };
        if(split){ levels(upperHalf(pr)); levels(lowerHalf(pr)); }
        else levels(pr);
    }
}

// Le fond est redessiné (image logicielle, résolution physique) quand la
// taille, l'échelle, le style ou le mode changent, puis envoyé en texture.
void GpuOscilloscopeDisplay::rebuildBackgroundIfNeeded()
{
    const int W=getWidth(), H=getHeight();
    if(W<10 || H<10) return;
    double scale=juce::Component::getApproximateScaleFactorForComponent(this);
    if(auto* d=juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds())) scale*=d->scale;
    scale=juce::jlimit(1.0, 4.0, scale);
    const int style=styleA.load();
    const bool mono=monoA.load(), split=splitA.load() && !mono;
    const int key=(((((((W*4099+H)*5+style)*4+(mono ? 1 : 0)+(split ? 2 : 0))*131+juce::roundToInt(scale*100.0))*31+Col::generation)*5+skinA.load())*2+((ultraA.load() ? 1 : 0)+(msA.load() ? 3 : 0))^palHashA.load())
                  + (minimal ? juce::roundToInt(ampGain.load()*100.f)*7919 : 0);   // Axone : lignes de niveau selon AMP
    if(key==bgKey) return;
    bgKey=key;
    juce::Image img(juce::Image::ARGB, juce::jmax(1, juce::roundToInt((double)W*scale)), juce::jmax(1, juce::roundToInt((double)H*scale)),
                    true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale((float)scale));
        paintBackground(g, style, mono, split);
    }
    {
        const juce::SpinLock::ScopedLockType sl(bgLock);
        bgImage=img;
    }
    ++bgVersion;
    repaint();
}

//==============================================================================
// Calque 2D : titre, repère de déclenchement, mesures
//==============================================================================
void GpuOscilloscopeDisplay::uiTick()
{
    rebuildBackgroundIfNeeded();   // changement d'écran / d'échelle
    if(ultraA.load()){   // Historique : la course du fader suit le nombre de traces gardées
        const int c=histCountA.load();
        if(c!=shownHistCount){ shownHistCount=c; histSlider.setRange(-(double)juce::jmax(1, c-1), 0.0); }
    }
    // CAPTURE : clignote en attendant le coup, allumé tant qu'il est gardé
    const int cap=captureA.load();
    const bool lit=cap==kCapHeld || (cap==kCapArmed && (juce::Time::getMillisecondCounter()/250)%2==0);
    if(lit!=captureBtn.getToggleState()) captureBtn.setToggleState(lit, juce::dontSendNotification);
    // PRÉCISION ne joue que sur les fenêtres courtes : l'analyse longue défile
    const bool shortView=!isRollView(nPts.load(), juce::jmax(1.0, processor.getCurrentSampleRate()));
    juce::ignoreUnused(shortView);
    const auto voices=TR("VOIES")+" : "+juce::String(processor.oscMono ? "MONO" : processor.oscMS ? "M/S" : processor.oscSplit ? "SPLIT" : "ST");
    if(voices!=voicesBtn.getButtonText()) voicesBtn.setButtonText(voices);
    const bool canSuperpose=cap!=kCapLive, superpose=superposeA.load();
    if(canSuperpose!=superposeBtn.isEnabled()) superposeBtn.setEnabled(canSuperpose);
    if(superpose!=superposeBtn.getToggleState()) superposeBtn.setToggleState(superpose, juce::dontSendNotification);
    // pastilles : une par capture dès qu'il y en a deux, dans l'ordre (1 = la plus vieille)
    const int refsNow=refCountA.load();
    const int shownShots=refsNow>0 ? refsNow+1 : 0;
    if(shownShots==0) showMaskA=0xF;
    for(int i=0;i<kMaxShots;++i){
        const bool want=i<shownShots && captureGroupShown;
        if(want!=chips[i].isVisible()) chips[i].setVisible(want);
        if(i<shownShots) chips[i].setColour(shotColour(i, shownShots));
        chips[i].setToggleState(((showMaskA.load()>>i)&1)!=0, juce::dontSendNotification);
    }
    if(designA.load()>0 && (shownShots!=layoutShots || capValidA.load()!=layoutReset)) layoutDesign();
    const bool canReset=capValidA.load() && captureGroupShown;
    if(canReset!=resetChip.isVisible()) resetChip.setVisible(canReset);
    const bool zoomed=viewLenA.load()>0;
    if(zoomed!=handCursor){
        handCursor=zoomed;
        setMouseCursor(zoomed ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }
    if(++measTick>=8){   // Crête et Crest factor, 4 fois par seconde (lisibles)
        measTick=0;
        const float pk=measPeakDb.load(), cr=measCrestDb.load();
        const juce::String m=(pk<=-119.f ? juce::String("--") : juce::String(pk, 1))+"|"+(pk<=-119.f ? juce::String("--") : juce::String(cr, 1));
        if(m!=shownMeas){ shownMeas=m; repaint(); }
    }
}

void GpuOscilloscopeDisplay::paint(juce::Graphics& g)
{
    const int W=getWidth(), H=getHeight();
    if(W<40 || H<40) return;
    const bool gl=isGlAttached();
    if(!gl){   // rendu suspendu (panneau ouvert) : le fond seul
        juce::Image img;
        { const juce::SpinLock::ScopedLockType sl(bgLock); img=bgImage; }
        if(img.isValid()) g.drawImage(img, getLocalBounds().toFloat());
        else              g.fillAll(juce::Colours::black);
    }

    const int  style=styleA.load();
    const bool mono=monoA.load();
    const auto pr=plotAreaFor(style, (float)W, (float)H);
    const int  skin=skinA.load();
    const bool panel=Skin::isPanel(skin);
    const auto& P=Skin::palette(skin);
    if(panel){   // façade en plastique : tout sauf l'écran, chanfrein, reflet du verre
        constexpr float depth=6.f, rad=10.f;
        Skin::drawPlastic(g, getLocalBounds().toFloat(), 0.f, P, pr.expanded(depth), rad+depth);
        Skin::drawRecess(g, pr, rad, depth, P);
        Skin::drawGlass(g, pr, rad, skin==Skin::Ivory);
        if(skin==Skin::Ivory) Skin::drawScrews(g, getLocalBounds().toFloat());
    }

    if(minimal){
        if(triggerMode.load()){
            const float cy=pr.getCentreY();
            juce::Path tri; tri.addTriangle(pr.getX(), cy-4.f, pr.getX()+6.f, cy, pr.getX(), cy+4.f);
            g.setColour(pal(6).withAlpha(0.8f)); g.fillPath(tri);
        }
        // coins arrondis (couleur du panneau) et ombre interieure du creux
        const auto r=getLocalBounds().toFloat();
        const float rad=14.f;
        juce::Path outside; outside.addRectangle(r.expanded(2.f)); outside.addRoundedRectangle(r, rad);
        outside.setUsingNonZeroWinding(false);
        g.setColour(minimalPanel); g.fillPath(outside);
        // creux : ombre en haut a gauche, reflet en bas a droite (comme les autres ecrans d'Axone)
        {
            juce::Path inner; inner.addRoundedRectangle(r, rad);
            juce::Path ring; ring.addRectangle(r.expanded(40.f)); ring.addRoundedRectangle(r, rad);
            ring.setUsingNonZeroWinding(false);
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(inner);
            FastShadow::draw (g, juce::DropShadow (minimalShadow, 12, { 5, 5 }), ring);
            FastShadow::draw (g, juce::DropShadow (minimalLight.withMultipliedAlpha(0.7f), 12, { -5, -5 }), ring);
        }
        paintGlFailure(g);
        return;
    }
    const int design=designA.load();
    if(design>0) paintDesign(g, pr);

    if(triggerMode.load() && style!=3){
        const juce::Colour c = style==1 ? juce::Colour(0xFFFF9F0A) : styleColours(style).first.withAlpha(0.8f);
        // voies séparées : sur le zéro de la voie L
        const float cy=(splitA.load() && !mono) ? upperHalf(pr).getCentreY() : pr.getCentreY();
        juce::Path tri; tri.addTriangle(pr.getX(), cy-4.f, pr.getX()+6.f, cy, pr.getX(), cy+4.f);
        g.setColour(c); g.fillPath(tri);
    }

    const double sr=juce::jmax(1.0, processor.getCurrentSampleRate());
    const int shownN=viewLenA.load()>0 ? viewLenA.load() : nPts.load();
    const juce::String perDiv=juce::String((double)shownN/sr*100.0, 2)+" ms/div";   // 10 divisions
    g.setFont(Ui::iceland(9.f));
    juce::ignoreUnused(perDiv);   // 1.0.22 : base de temps retirée de l'affichage
    if(design==0){   // barre sous l'écran (disposition A) : voies à gauche
        const auto cols=styleColours(style);
        const float by=(float)captureBtn.getY(), bh=(float)captureBtn.getHeight();
        float x=pr.getX();
        const bool showMono=mono, showSplit=splitA.load() && !mono;
        auto chip=[&](const juce::String& t, juce::Colour c){
            const float w=textWidth(g.getCurrentFont(), t)+10.f;
            const juce::Rectangle<float> r(x, by, w, bh);
            g.setColour(c); g.fillRoundedRectangle(r, 2.f);
            g.setColour(juce::Colour(0xFF03181C)); g.drawText(t, r, juce::Justification::centred, false);
            x+=w+4.f;
        };
        if(barChips){
            if(showMono) chip("L+R", cols.first);
            else if(msA.load()) { chip("M", cols.first); chip("S", cols.second); }
            else { chip("L", cols.first); chip("R", cols.second); }
        }
        juce::ignoreUnused(showSplit);
    }
    {   // mesures (1.0.22) : Crête et Crest factor, en pastilles en haut à droite de l'écran
        const auto parts=juce::StringArray::fromTokens(shownMeas, "|", "");
        if(parts.size()==2 && pr.getWidth()>160.f){
            g.setFont(Ui::iceland(9.5f));
            const juce::String t1=TR("Crête")+" "+parts[0]+" dBFS", t2="Crest "+parts[1]+" dB";
            float x=pr.getRight()-8.f;
            for(const auto& t : { t2, t1 }){
                const float w=textWidth(g.getCurrentFont(), t)+14.f;
                x-=w;
                const juce::Rectangle<float> c(x, pr.getY()+6.f, w, 16.f);
                g.setColour(juce::Colours::black.withAlpha(0.55f)); g.fillRoundedRectangle(c, 8.f);
                g.setColour(juce::Colour(0xFF8FF6FF)); g.drawText(t, c, juce::Justification::centred, false);
                x-=6.f;
            }
        }
    }

    if(design==0 && ultraA.load()){   // barre d'outils Ultra (style 3A) : plaque, libellé, position dans l'historique
        const auto bar=ultraBarArea().toFloat();
        g.setColour(Neu3A::plate(panel));
        g.fillRoundedRectangle(bar, 8.f);
        g.setColour(juce::Colours::black.withAlpha(panel ? 0.08f : 0.35f));
        g.drawRoundedRectangle(bar.reduced(0.5f), 8.f, 1.f);
        g.setFont(Ui::iceland(10.f));
        g.setColour(Neu3A::ink(panel));
        const auto row1=bar.withHeight(28.f);   // libellé et position sur la 1re ligne
        g.drawText(TR("HISTORIQUE"), row1.withTrimmedLeft(10.f).withWidth(74.f), juce::Justification::centredLeft, false);
        const int hv=histViewA.load();
        g.setColour(Neu3A::ink(panel));
        g.drawFittedText(TR("DÉCL."), trigLabel, juce::Justification::centredLeft, 1, 0.6f);
        g.drawFittedText("HD", hdLabel, juce::Justification::centredLeft, 1, 0.6f);
        {   // fréquence de coupure du filtre HD
            const int v=hdA.load();
            const float hz=20000.f*std::pow(500.f/20000.f, (float)v/100.f);
            g.setColour(v>0 ? juce::Colour(0xFF2F95E6) : Neu3A::dim(panel));
            g.drawFittedText(v<=0 ? TR("Off") : hz>=1000.f ? juce::String(hz/1000.f, 1)+" kHz" : juce::String(juce::roundToInt(hz))+" Hz",
                             hdValue, juce::Justification::centredRight, 1, 0.6f);
        }
        g.setColour(hv<0 ? juce::Colour(0xFF2F95E6) : Neu3A::dim(panel));
        g.drawText(hv<0 ? juce::String(hv) : TR("Direct"),
                   juce::Rectangle<float>((float)histLiveBtn.getX()-48.f, row1.getY(), 44.f, row1.getHeight()), juce::Justification::centredRight, false);
    }
    if(ultraA.load() && (zoneOnA.load() || zoneDragging)){   // zone (Ultra) : rectangle pointillé violet
        juce::Rectangle<float> z;
        if(zoneDragging) z=juce::Rectangle<float>(zoneDragStart, zoneDragEnd);
        else z={ pr.getX()+zoneX0.load()*pr.getWidth(), pr.getY()+zoneY0.load()*pr.getHeight(),
                 (zoneX1.load()-zoneX0.load())*pr.getWidth(), (zoneY1.load()-zoneY0.load())*pr.getHeight() };
        g.setColour(juce::Colour(0x14B48CFF)); g.fillRect(z);
        juce::Path dash; dash.addRectangle(z);
        const float d[]={ 5.f, 4.f };
        juce::Path dashed; juce::PathStrokeType(1.5f).createDashedStroke(dashed, dash, d, 2);
        g.setColour(juce::Colour(0xFFB48CFF)); g.fillPath(dashed);
    }
    if(!panel && design==0) Ui::drawTitleDecor(g, (float)W, Ui::kTitleLineY, 0.f, true);
    g.setFont(Ui::iceland(10.5f).withExtraKerningFactor(0.08f));
    g.setColour(panel ? P.ink : Col::darkTextHi.withAlpha(0.85f));
    {   // titre entier, ou rien quand les boutons de l'en-tête prennent la place (1.0.14)
        const auto title=TR("OSCILLOSCOPE");
        const int tx=skin==Skin::Ivory ? 22 : 6;   // ivoire : après la vis du coin
        if(textWidth(g.getCurrentFont(), title)+(float)tx+10.f <= (float)ultraBtn.getX())
            g.drawText(title, tx, 5, ultraBtn.getX()-tx-4, 13, juce::Justification::left, false);
    }

    // filet entre les boutons de l'en-tête
    g.setColour(panel ? P.ink.withAlpha(0.3f) : Col::darkTextMid.withAlpha(0.35f));
    g.fillRect(topDividerX, 3, 1, voicesBtn.getHeight()-2);

    paintGlFailure(g);
    if(!panel && design==0) Neu::drawScreenGlass(g, getLocalBounds().toFloat(), true);   // façade : le plastique fait le cadre
}

//==============================================================================
// Thread GL
//==============================================================================
void GpuOscilloscopeDisplay::newOpenGLContextCreated()
{
    glCreatedMs = juce::Time::getMillisecondCounterHiRes();   // Lot 4 : images entieres les 3 premieres secondes
    glFailed=false;
    bgShader  =compileProgram(kOscBgVS, kOscBgFS);
    lineShader=compileProgram(kOscLineVS, kOscLineFS, kOscLineGS);
    fillShader=compileProgram(kOscFillVS, kOscFillFS);
    if(bgShader==nullptr || lineShader==nullptr || fillShader==nullptr) return;
    accShader  =compileProgram(kOscBgVS, kOscAccFS);
    densShader =compileProgram(kOscBgVS, kOscDensFS);
    decayShader=compileProgram(kOscBgVS, kOscDecayFS);

    GLint prevVao=0; glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGenVertexArrays(1, &vaoQuad);
    auto makeStream=[&](unsigned int& vao, unsigned int& vbo, juce::OpenGLShaderProgram& prog, const char* attr){
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STREAM_DRAW);
        const GLint loc=glGetAttribLocation(prog.getProgramID(), attr);
        if(loc>=0){ glEnableVertexAttribArray((GLuint)loc); glVertexAttribPointer((GLuint)loc, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), nullptr); }
    };
    makeStream(vaoLines, vboLines, *lineShader, "lv");
    makeStream(vaoFill,  vboFill,  *fillShader, "fv");
    glBindVertexArray((GLuint)prevVao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    bgUploaded=-1;   // texture du fond à renvoyer dans ce contexte
    onContextCreated();
}

void GpuOscilloscopeDisplay::closingGL()
{
    for(auto* b : { &vboLines, &vboFill }) if(*b){ glDeleteBuffers(1, b); *b=0; }
    for(auto* a : { &vaoQuad, &vaoLines, &vaoFill }) if(*a){ glDeleteVertexArrays(1, a); *a=0; }
    if(bgTex){ glDeleteTextures(1, &bgTex); bgTex=0; }
    bgShader.reset(); lineShader.reset(); fillShader.reset();
    releaseAccum();
    releaseDens();
    accShader.reset(); decayShader.reset(); densShader.reset();
}

void GpuOscilloscopeDisplay::releaseAccum()
{
    if(accFbo){ glDeleteFramebuffers(1, &accFbo); accFbo=0; }
    if(accTex){ glDeleteTextures(1, &accTex); accTex=0; }
    accW=accH=0;
}

void GpuOscilloscopeDisplay::releaseDens()
{
    if(densFbo){ glDeleteFramebuffers(1, &densFbo); densFbo=0; }
    if(densTex){ glDeleteTextures(1, &densTex); densTex=0; }
    densW=densH=0;
}

// image de densité (Ultra), même principe que la rémanence
bool GpuOscilloscopeDisplay::ensureDens(int w, int h)
{
    if(densFbo!=0 && w==densW && h==densH) return true;
    releaseDens();
    GLint prevFbo=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGenTextures(1, &densTex);
    glBindTexture(GL_TEXTURE_2D, densTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &densFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, densFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, densTex, 0);
    const bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(ok){ glClearColor(0.f, 0.f, 0.f, 0.f); glClear(GL_COLOR_BUFFER_BIT); }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    if(!ok){ releaseDens(); return false; }
    densW=w; densH=h;
    return true;
}

// image de rémanence à la taille de l'écran (pixels réels), vidée à la création
bool GpuOscilloscopeDisplay::ensureAccum(int w, int h)
{
    if(accFbo!=0 && w==accW && h==accH) return true;
    releaseAccum();
    GLint prevFbo=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGenTextures(1, &accTex);
    glBindTexture(GL_TEXTURE_2D, accTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &accFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, accFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, accTex, 0);
    const bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    if(ok){ glClearColor(0.f, 0.f, 0.f, 0.f); glClear(GL_COLOR_BUFFER_BIT); }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    if(!ok){ releaseAccum(); return false; }
    accW=w; accH=h;
    return true;
}

void GpuOscilloscopeDisplay::uploadBackground()
{
    const int v=bgVersion.load();
    if(v==bgUploaded && bgTex!=0) return;
    juce::Image img;
    { const juce::SpinLock::ScopedLockType sl(bgLock); img=bgImage; }
    if(!img.isValid()) return;
    bgUploaded=v;
    const int w=img.getWidth(), h=img.getHeight();
    std::vector<juce::uint8> px((size_t)w*(size_t)h*4);
    {
        const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
        for(int y=0;y<h;++y) std::memcpy(px.data()+(size_t)y*(size_t)w*4, bd.getLinePointer(y), (size_t)w*4);   // BGRA prémultiplié
    }
    if(bgTex==0) glGenTextures(1, &bgTex);
    glBindTexture(GL_TEXTURE_2D, bgTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    bgTexW=w; bgTexH=h;
}

// rémanence : l'image affichée passe dans l'historique
void GpuOscilloscopeDisplay::pushHistory()
{
    if(curN<=0 || curN!=histN) return;
    // échos : un toutes les durée/6 seulement, répartis sur toute la traînée
    // (une trace par image se superposait presque à la courante : invisible)
    const double now=frameClockMs();
    const double T=(double)persistMsA.load();
    if(T>0.0 && histCount>0 && now-histTime[(histHead-1+kHist)%kHist] < T/(double)kHist) return;
    histTime[histHead]=now;
    std::memcpy(histL[histHead].data(), bufL.data(), (size_t)curN*sizeof(float));
    std::memcpy(histR[histHead].data(), bufR.data(), (size_t)curN*sizeof(float));
    histHead=(histHead+1)%kHist;
    histCount=juce::jmin(histCount+1, kHist);
}

// Nouvelle fenêtre : celle qui se superpose le mieux aux images d'avant (voir
// matchShape()). Sans référence (démarrage, nouvelle note), secours : phase de
// la fondamentale (période par autocorrélation du signal filtré à ~200 Hz).
// Fondu entre les deux dernières répétitions : image stable qui évolue en
// continu, au plus près du direct.
bool GpuOscilloscopeDisplay::capture()
{
    int n=nPts.load();
    const bool mono=monoA.load();
    if(n!=histN){ histN=n; histCount=0; }
    const double sr=juce::jmax(1.0, processor.getCurrentSampleRate());

    auto finish=[&]{
        curN=n;
        for(int i=0;i<n;++i) bufM[(size_t)i]=0.5f*(bufL[(size_t)i]+bufR[(size_t)i]);
        // mesures de la voie 1 (L, ou L+R en mono) : crête à crête, fréquence
        const float* c1=mono ? bufM.data() : bufL.data();
        float lo=1e9f, hi=-1e9f; int first=-1, last=-1, crossings=0;
        for(int i=0;i<n;++i){
            lo=juce::jmin(lo, c1[i]); hi=juce::jmax(hi, c1[i]);
            if(i>0 && c1[i-1]<0.f && c1[i]>=0.f){ if(first<0) first=i; last=i; ++crossings; }
        }
        measVpp=hi-lo;
        measHz=(crossings>=2 && last>first) ? (float)((double)(crossings-1)*sr/(double)(last-first)) : 0.f;
        // 1.0.22 : crête (dBFS) et crest factor (crête / RMS, dB) de la trace affichée
        float pk=0.f; double ss=0.0; int cnt=0;
        auto acc=[&](const float* b){ for(int i=0;i<n;++i){ const float a=std::abs(b[i]); pk=juce::jmax(pk, a); ss+=(double)a*a; } cnt+=n; };
        if(mono) acc(bufM.data()); else { acc(bufL.data()); acc(bufR.data()); }
        const double rms=cnt>0 ? std::sqrt(ss/(double)cnt) : 0.0;
        measPeakDb=pk>1.0e-6f ? 20.f*std::log10(pk) : -120.f;
        measCrestDb=(pk>1.0e-6f && rms>1.0e-9) ? (float)(20.0*std::log10((double)pk/rms)) : 0.f;
    };

    // CAPTURE : le coup reste à l'écran ; TIME et AMP y restent actifs
    auto showHeld=[&]{
        const int view=viewLenA.load();
        const int shown=view>0 ? juce::jmin(view, n) : n;
        const int start=view>0 ? juce::jlimit(0, n-shown, viewStartA.load()) : 0;
        if(capFresh || shown!=curN || start!=heldStart){
            capFresh=false;
            histCount=0;   // rien de pâle du direct d'avant
            heldStart=start;
            n=shown;
            std::memcpy(bufL.data(), capL.data()+start, (size_t)n*sizeof(float));
            std::memcpy(bufR.data(), capR.data()+start, (size_t)n*sizeof(float));
            finish();
        }
    };
    // SUPERPOSE : à chaque appui, le coup gardé rejoint les captures (la plus
    // vieille sort quand il y en a déjà kMaxShots-1 sous le dernier coup)
    if(!superposeA.load()){ refCount=0; pushRefA=false; }
    else if(pushRefA.exchange(false) && capValidA.load()){
        if(refCount==kMaxShots-1){
            std::rotate(std::begin(refs), std::begin(refs)+1, std::end(refs));
            --refCount;
        }
        auto& h=refs[refCount++];
        h.l=capL; h.r=capR; h.start=capStart; h.pending=capPending;
        showMaskA=0xF;
    }
    refCountA=refCount;
    for(int i=0;i<refCount;++i){
        auto& h=refs[i];
        if(h.pending && processor.getScopeData(rawL.data(), rawR.data(), 0)>=h.start+(juce::uint64)kCapLen)
            readHit(h.start, h.l, h.r, h.pending);
    }

    if(captureA.load()==kCapHeld){
        // la fin du coup arrive pendant qu'il est à l'écran : TIME peut s'élargir dessus
        if(capPending && processor.getScopeData(rawL.data(), rawR.data(), 0)>=capStart+(juce::uint64)kCapLen){
            readHit(capStart, capL, capR, capPending);
            capFresh=true;
        }
        showHeld();
        return false;
    }

    if(!triggerMode.load()){
        pushHistory();
        processor.getScopeData(bufL.data(), bufR.data(), n);
        finish();
        return true;
    }

    const int search=juce::jlimit(256, ScopeHost::SCOPE_MAX_READ-n, (int)(sr*0.12));   // 120 ms : basses jusqu'à ~10 Hz
    const int fetch=n+search;
    const juce::uint64 endAbs=processor.getScopeData(rawL.data(), rawR.data(), fetch);
    const juce::uint64 baseAbs=endAbs-(juce::uint64)fetch;   // indice absolu de rawL[0]

    if(captureA.load()==kCapArmed){
        if(watchForHit(fetch, endAbs, n, sr)){
            capWatching=false;
            int armed=kCapArmed;
            if(captureA.compare_exchange_strong(armed, kCapHeld)){ capFresh=true; capValidA=true; showMaskA=0xF; viewLenA=0; showHeld(); }
            return false;   // rawL vient d'être relu : pas d'image directe à ce tour
        }
        if(refCount>0){ showHeld(); return false; }   // l'image reste en place jusqu'au coup
    } else capWatching=false;

    // Silence (sous -80 dBFS sur la fenêtre la plus récente) : ligne plate
    // tout de suite. Avant, l'image restait figée ~150 ms puis sautait.
    {
        float rawPeak=0.f;
        for(int i=search;i<fetch;++i) rawPeak=juce::jmax(rawPeak, std::abs(rawL[(size_t)i]), std::abs(rawR[(size_t)i]));
        if(rawPeak<1.0e-4f){
            pushHistory();
            std::memcpy(bufL.data(), rawL.data()+search, (size_t)n*sizeof(float));
            std::memcpy(bufR.data(), rawR.data()+search, (size_t)n*sizeof(float));
            period=0.0;
            lockN=lockMiss=0; lockMissMs=0.0;
            finish();
            return true;
        }
    }

    // Analyse longue (dès 250 ms) : la fenêtre dépasse la note, il n'y a plus rien
    // à caler. Balayage continu, à vitesse constante : une horloge lisse l'arrivée
    // de l'audio par blocs, et le tracé avance d'une colonne entière pour que
    // l'enveloppe ne scintille pas. PRÉCISION ne joue que sur les fenêtres courtes.
    if(isRollView(n, sr)){
        const double nowMs=frameClockMs();
        const double target=(double)endAbs-sr*0.03;   // 30 ms de marge : l'audio est toujours arrivé
        rollEnd+=juce::jlimit(0.0, 0.1, (nowMs-rollMs)*0.001)*sr;
        rollMs=nowMs;
        const double late=target-rollEnd;
        rollEnd=std::abs(late)>sr*0.1 ? target : rollEnd+late*0.02;
        const double column=juce::jmax(1.0, (double)n/(double)plotCols);
        const double start=std::floor((rollEnd-(double)n)/column)*column;
        const int at=juce::jlimit(0, search, (int)std::llround(start-(double)baseAbs));
        histCount=0;   // pas de rémanence sur un tracé qui défile
        lockN=lockMiss=0; lockMissMs=0.0;
        std::memcpy(bufL.data(), rawL.data()+at, (size_t)n*sizeof(float));
        std::memcpy(bufR.data(), rawR.data()+at, (size_t)n*sizeof(float));
        finish();
        return true;
    }

    auto trigSrc=[&](int i){ return lockSig[(size_t)i]; };
    const int tsrc=ultraA.load() ? trigSrcA.load() : 0;   // Ultra : calage sur L, Mid (L+R) ou Side (L-R)
    if(tsrc!=lastTrigSrc){ lastTrigSrc=tsrc; lockN=0; }    // autre source : nouvelle référence
    for(int i=0;i<fetch;++i){
        const float l=rawL[(size_t)i], rr=rawR[(size_t)i];
        lockSig[(size_t)i]=tsrc==1 ? 0.5f*(l+rr) : tsrc==2 ? 0.5f*(l-rr) : (mono ? 0.5f*(l+rr) : l);
    }

    const double maxStart=(double)(baseAbs+(juce::uint64)search);
    double startPos=maxStart;
    const bool sameRef=lockN==n && lockMono==mono && !precisionA.load();   // PRÉCISION : secours seul
    const ShapeMatch match=sameRef ? matchShape(n, search, sr) : ShapeMatch{};
    if(match.start>=0){
        startPos=(double)(baseAbs+(juce::uint64)match.start);
        period=(double)match.repeat;
    } else {
        const float a=1.f-std::exp(-juce::MathConstants<float>::twoPi*200.f/(float)sr);
        float y1=0.f, y2=0.f;
        for(int i=0;i<fetch;++i){
            y1+=a*(trigSrc(i)-y1); y2+=a*(y1-y2);
            trigSig[(size_t)i]=y2;
        }
        const int warm=juce::jmin(search/4, (int)(sr*0.01));   // mise en route du filtre ignorée

        period=estimatePeriod(fetch, warm, sr);   // 0 = pas de hauteur nette
        // Période stable d'une capture à l'autre : sur un son complexe (accord,
        // unisson désaccordé) l'estimation sautait entre la période et son double.
        const double fbNowMs=frameClockMs();
        const double fbDt=juce::jlimit(1.0, 250.0, fbLastMs>0.0 ? fbNowMs-fbLastMs : 16.7);
        fbLastMs=fbNowMs;
        if(period>1.0 && fbPeriod>1.0){
            const double r=period/fbPeriod;
            if(std::abs(r-1.0)<0.03){ fbPeriod+=(period-fbPeriod)*0.2; period=fbPeriod; fbCandMs=0.0; }
            else {
                bool related=false;
                for(double k : { 2.0, 3.0, 0.5, 1.0/3.0 }) if(std::abs(r/k-1.0)<0.03) related=true;
                if(related && (fbCandMs+=fbDt)<400.0) period=fbPeriod;   // saut au double / à la moitié : attend 400 ms
                else { fbPeriod=period; fbCandMs=0.0; fbPhaseOk=false; }  // nouvelle note, ou saut confirmé
            }
        } else if(period>1.0){ fbPeriod=period; fbCandMs=0.0; fbPhaseOk=false; }
        if(period>1.0){
            // Calage sur la PHASE DE LA FONDAMENTALE (corrélation complexe à 1/P
            // sur les 4 dernières périodes, fenêtre de Hann) : la fenêtre commence
            // au passage montant de la fondamentale, le plus récent. Les fronts du
            // signal (v1.38.1-1.39.1) glissaient d'un point de l'onde à un autre
            // quand le timbre évolue (note tenue désaccordée) -> sauts.
            const int W=juce::jmin((int)(4.0*period), fetch-warm);
            const int a0=fetch-W;
            const double w0=juce::MathConstants<double>::twoPi/period;
            const double ph0=std::fmod((double)(baseAbs+(juce::uint64)a0), period)*w0;   // phase absolue de rawL[a0]
            double re=0.0, im=0.0;
            double c=std::cos(ph0), s=std::sin(ph0);
            const double dc=std::cos(w0), ds=std::sin(w0);
            for(int i=0;i<W;++i){
                const double h=0.5-0.5*std::cos(juce::MathConstants<double>::twoPi*(double)i/(double)W);
                const double x=(double)trigSrc(a0+i)*h;
                re+=x*c; im-=x*s;
                const double cn=c*dc-s*ds; s=s*dc+c*ds; c=cn;   // rotation d'un échantillon
            }
            const double phi=std::atan2(im, re);
            const double i0=(-juce::MathConstants<double>::halfPi-phi)/w0;   // passage montant (modulo P)
            startPos=i0+std::floor((maxStart-i0)/period)*period;
            // départ lissé (~200 ms, boucle à verrouillage de phase) : suit la
            // dérive réelle du son sans trembler.
            if(fbPhaseOk){
                const double m=std::round((startPos-fbLastStart)/period);
                const double pred=fbLastStart+m*period;
                const double e=startPos-pred;
                const double k=1.0-std::exp(-fbDt/200.0);
                double sp=pred+k*e;
                while(sp>maxStart) sp-=period;   // jamais au-delà des échantillons arrivés
                startPos=sp;
            }
            fbLastStart=startPos; fbPhaseOk=true;
        } else {
            // pas de hauteur nette : front le plus récent (montée à 60 % de la crête)
            float rp=0.f;
            for(int i=juce::jmax(0, fetch-n-(int)(sr*0.04));i<fetch;++i) rp=juce::jmax(rp, trigSrc(i));
            bool armed=false; int last=-1;
            float xPrev=trigSrc(0);
            for(int i=1;i<=search;++i){
                const float x=trigSrc(i);
                if(x<0.2f*rp) armed=true;
                else if(armed && xPrev<0.6f*rp && x>=0.6f*rp){ last=i; armed=false; }
                xPrev=x;
            }
            if(last>=0) startPos=(double)(baseAbs+(juce::uint64)last);
        }
    }
    const int trigPt=juce::jlimit(0, search, (int)std::llround(startPos-(double)baseAbs));
    // référence : suit la forme doucement ; un coup isolé (kick) ne la remplace
    // pas, une nouvelle note la remplace après quelques images
    // (Merlin : 0,2 par image et 6 images, à 60 i/s ; ici les mêmes durées,
    // quelle que soit la cadence des captures)
    constexpr double kFrameMs=1000.0/60.0, kMaxMissMs=6.0*kFrameMs;
    const double nowMs=frameClockMs();
    const double dtMs=juce::jlimit(kFrameMs*0.25, 250.0, lastLockMs>0.0 ? nowMs-lastLockMs : kFrameMs);
    lastLockMs=nowMs;
    const float kRefFollow=(float)(1.0-std::pow(0.8, dtMs/kFrameMs));
    if(match.start>=0){
        lockMissMs=0.0;
        for(int i=0;i<n;++i) lockRef[(size_t)i]+=kRefFollow*(lockSig[(size_t)(trigPt+i)]-lockRef[(size_t)i]);
    } else if(! sameRef || (lockMissMs+=dtMs)>kMaxMissMs){
        lockMissMs=0.0; lockN=n; lockMono=mono;
        std::memcpy(lockRef.data(), lockSig.data()+trigPt, (size_t)n*sizeof(float));
    }
    pushHistory();
    std::memcpy(bufL.data(), rawL.data()+trigPt, (size_t)n*sizeof(float));
    std::memcpy(bufR.data(), rawR.data()+trigPt, (size_t)n*sizeof(float));
    // Fondu entre les deux dernières périodes calées, au prorata du temps
    // écoulé : la forme évolue en continu au lieu d'avancer par bonds d'une
    // période (la note et l'écran n'ont pas le même rythme).
    if(period>1.0){
        const int p0=(int)std::llround(startPos-period-(double)baseAbs);
        const float f=(float)juce::jlimit(0.0, 1.0, (maxStart-startPos)/period);   // poids de la plus récente
        // Fondu seulement entre deux périodes qui se ressemblent (corrélation
        // >= 0,98 : entier ; 0,90 à 0,98 : dosé ; en dessous : vrais échantillons),
        // sinon on dessinait deux ondes superposées.
        float sim=0.f;
        if(p0>=0 && p0<trigPt && f<1.f){
            double xy=0.0, xx=0.0, yy=0.0;
            for(int i=0;i<n;++i){
                const double x=lockSig[(size_t)(trigPt+i)], y=lockSig[(size_t)(p0+i)];
                xy+=x*y; xx+=x*x; yy+=y*y;
            }
            const double c=(xx>1.0e-12 && yy>1.0e-12) ? xy/std::sqrt(xx*yy) : 0.0;
            sim=(float)juce::jlimit(0.0, 1.0, (c-0.90)/0.08);
        }
        if(p0>=0 && p0<trigPt && f<1.f && sim>0.f){
            const float g=(1.f-f)*sim;
            const float fw=1.f-g;
            for(int i=0;i<n;++i){
                bufL[(size_t)i]=fw*bufL[(size_t)i]+g*rawL[(size_t)(p0+i)];
                bufR[(size_t)i]=fw*bufR[(size_t)i]+g*rawR[(size_t)(p0+i)];
            }
        }
    }
    finish();
    return true;
}

// CAPTURE : guette un coup dans les échantillons arrivés depuis l'image d'avant,
// nettement au-dessus du fond (qui suit la musique en cours). Une fois le coup
// remplit la fenêtre affichée, il est copié avec 5 ms avant lui. true : capL/capR prêts.
bool GpuOscilloscopeDisplay::watchForHit(int fetch, juce::uint64 endAbs, int n, double sr)
{
    constexpr float kMinHit=0.01f;    // -40 dBFS
    constexpr float kHitRatio=2.f;    // 6 dB au-dessus du fond

    auto level=[this](int i){ return juce::jmax(std::abs(rawL[(size_t)i]), std::abs(rawR[(size_t)i])); };
    if(! capWatching){
        // armé à l'instant : un coup déjà passé ne compte pas
        capWatching=true;
        capHit=0;
        capSeen=endAbs;
        capFloor=0.f;
        for(int i=juce::jmax(0, fetch-(int)(sr*0.05));i<fetch;++i) capFloor=juce::jmax(capFloor, level(i));
        return false;
    }
    if(capHit==0){
        const int fresh=(int)juce::jmin((juce::uint64)fetch, endAbs-capSeen);
        const float thr=juce::jmax(kMinHit, kHitRatio*capFloor);
        float peak=0.f;
        for(int i=fetch-fresh;i<fetch;++i){
            const float x=level(i);
            if(x>=thr){ capHit=endAbs-(juce::uint64)fetch+(juce::uint64)i; break; }
            peak=juce::jmax(peak, x);
        }
        capFloor=juce::jmax(peak, capFloor*std::pow(0.5f, (float)fresh/(float)(sr*0.05)));   // moitié en 50 ms
        capSeen=endAbs;
        if(capHit==0) return false;
    }
    capStart=capHit-juce::jmin(capHit, (juce::uint64)(sr*0.005));
    if(endAbs<capStart+(juce::uint64)n) return false;
    readHit(capStart, capL, capR, capPending);
    return true;
}

// copie le coup depuis l'anneau ; ce qui n'est pas encore arrivé reste à zéro
void GpuOscilloscopeDisplay::readHit(juce::uint64 start, std::vector<float>& l, std::vector<float>& r, bool& pending)
{
    const int readN=ScopeHost::SCOPE_MAX_READ;
    const juce::uint64 base=processor.getScopeData(rawL.data(), rawR.data(), readN)-(juce::uint64)readN;
    const int offset=(int)juce::jlimit<juce::int64>(0, readN, (juce::int64)start-(juce::int64)base);
    const int got=juce::jmin(kCapLen, readN-offset);
    std::memcpy(l.data(), rawL.data()+offset, (size_t)got*sizeof(float));
    std::memcpy(r.data(), rawR.data()+offset, (size_t)got*sizeof(float));
    std::fill(l.begin()+got, l.end(), 0.f);
    std::fill(r.begin()+got, r.end(), 0.f);
    pending=got<kCapLen;
}

// Fenêtre la plus récente qui se superpose à la référence (corrélation
// normalisée, grossière puis à pleine résolution). La phase de la fondamentale
// ne veut plus rien dire quand cette fondamentale est faible dans le son : sur
// une basse de Massive, le tracé glissait au hasard de 20 % de la largeur entre
// deux images. Ici seule la ressemblance compte, quel que soit le timbre.
GpuOscilloscopeDisplay::ShapeMatch GpuOscilloscopeDisplay::matchShape(int n, int search, double sr)
{
    constexpr float kMinScore=0.7f;     // en dessous : autre chose joue (nouvelle note)
    constexpr float kSameScore=0.01f;   // écart de score entre deux répétitions équivalentes (0,03 : sauts d'une demi-période sans fondamentale)

    ShapeMatch m;
    const int D=juce::jmax(1, (int)(sr/12000.0), juce::jmin(n/128, (int)(sr/750.0)));   // longues fenêtres : assez fin pour une période
    const int pts=n/D, span=juce::jmin(search, (int)(sr*0.06))/D;   // 60 ms en arrière : basses jusqu'à ~17 Hz
    if(pts<4 || span<4) return m;
    const int base=search-span*D;   // rawL[base] = lockDec[0]

    auto reduce=[D](const float* src){ float s=0.f; for(int i=0;i<D;++i) s+=src[i]; return s/(float)D; };
    lockDec.resize((size_t)(span+pts));
    lockRefDec.resize((size_t)pts);
    lockScore.resize((size_t)span+1);
    for(int k=0;k<span+pts;++k) lockDec[(size_t)k]=reduce(lockSig.data()+base+k*D);
    double er=0.0;
    for(int j=0;j<pts;++j){ lockRefDec[(size_t)j]=reduce(lockRef.data()+j*D); er+=(double)lockRefDec[(size_t)j]*lockRefDec[(size_t)j]; }
    if(er<=1.0e-12) return m;

    double ex=0.0;
    for(int j=0;j<pts;++j) ex+=(double)lockDec[(size_t)j]*lockDec[(size_t)j];
    float best=-1.f;
    for(int c=0;c<=span;++c){
        double acc=0.0;
        for(int j=0;j<pts;++j) acc+=(double)lockRefDec[(size_t)j]*lockDec[(size_t)(c+j)];
        const float score=ex>1.0e-12 ? (float)(acc/std::sqrt(er*ex)) : 0.f;
        lockScore[(size_t)c]=score;
        best=juce::jmax(best, score);
        if(c<span){
            const double out=lockDec[(size_t)c], in=lockDec[(size_t)(c+pts)];
            ex=juce::jmax(0.0, ex-out*out+in*in);
        }
    }
    if(best<kMinScore) return m;

    // pics, du plus récent au plus ancien (un bord ne dit pas où est le pic)
    auto isPeak=[this](int c){ return lockScore[(size_t)c]>=lockScore[(size_t)(c-1)] && lockScore[(size_t)c]>=lockScore[(size_t)(c+1)]; };
    int peak=-1, older=-1;
    for(int c=span-1;c>=1;--c){
        if(! isPeak(c) || lockScore[(size_t)c]<best-kSameScore) continue;
        if(peak<0) peak=c;
        else if(peak-c>1){ older=c; break; }
    }
    if(peak<0) return m;

    // à pleine résolution, autour du pic (au plus ~512 points par essai)
    const int stride=juce::jmax(1, n/512);
    auto refine=[&](int around){
        int bestT=around; double bv=-2.0;
        for(int t=juce::jmax(0, around-D); t<=juce::jmin(search, around+D); ++t){
            double acc=0.0, e=0.0;
            for(int i=0;i<n;i+=stride){
                const double x=lockSig[(size_t)(t+i)];
                acc+=x*lockRef[(size_t)i]; e+=x*x;
            }
            const double v=e>1.0e-12 ? acc/std::sqrt(e) : 0.0;
            if(v>bv){ bv=v; bestT=t; }
        }
        return bestT;
    };
    m.start=refine(base+peak*D);
    if(older>=0) m.repeat=m.start-refine(base+older*D);
    return m;
}

// Période de la fondamentale en échantillons (0 = pas de hauteur nette) :
// autocorrélation normalisée (méthode de McLeod) sur le signal de
// déclenchement décimé à ~6 kHz (100 ms), puis affinée à pleine résolution.
double GpuOscilloscopeDisplay::estimatePeriod(int fetch, int warm, double sr)
{
    const int D=juce::jmax(1, (int)std::lround(sr/6000.0));
    const double dsr=sr/(double)D;
    const int L=juce::jmin(kAcMax, (int)(0.1*dsr), (fetch-warm)/D);
    const int tMin=juce::jmax(2, (int)(dsr/1000.0));   // 1 kHz max
    const int tMax=juce::jmin(L/2, (int)(dsr/20.0));    // 20 Hz min
    if(tMax<=tMin+2) return 0.0;
    for(int j=0;j<L;++j) acBuf[j]=trigSig[(size_t)(fetch-(L-j)*D)];
    for(int t=0;t<=tMax;++t){
        double acf=0.0, m=0.0;
        for(int j=0;j+t<L;++j){ acf+=(double)acBuf[j]*acBuf[j+t]; m+=(double)acBuf[j]*acBuf[j]+(double)acBuf[j+t]*acBuf[j+t]; }
        nsdfBuf[t]=m>0.0 ? (float)(2.0*acf/m) : 0.f;
    }
    // maximum de chaque lobe positif ; on garde le PREMIER à 90 % du plus haut
    // = la période de la note. Le plus haut tombait souvent sur 2 périodes
    // (v1.38.1-1.39.0) : l'image restait en place une image sur deux puis
    // sautait de deux périodes.
    int keys[64]; int nk=0; float top=0.f;
    int t=1;
    while(t<=tMax && nsdfBuf[t]>0.f) ++t;   // lobe de l'origine
    while(t<=tMax && nk<64){
        while(t<=tMax && nsdfBuf[t]<=0.f) ++t;
        int best=-1;
        while(t<=tMax && nsdfBuf[t]>0.f){ if(best<0 || nsdfBuf[t]>nsdfBuf[best]) best=t; ++t; }
        if(best>=tMin && best<tMax){ keys[nk++]=best; top=juce::jmax(top, nsdfBuf[best]); }
    }
    if(nk==0 || top<0.5f) return 0.0;
    int tau=keys[0];
    for(int k=0;k<nk;++k) if(nsdfBuf[keys[k]]>=0.9f*top){ tau=keys[k]; break; }

    // affinage à pleine résolution autour de tau·D (précision < 1 échantillon)
    const int W=juce::jmin((int)(0.06*sr), fetch-warm-(tau+1)*D-1);
    if(W<64) return (double)(tau*D);
    auto nsdfAt=[&](int lag){
        double acf=0.0, m=0.0;
        const int s0=fetch-W-lag;
        for(int i=0;i<W;++i){
            const double x=trigSig[(size_t)(s0+i)], y=trigSig[(size_t)(s0+i+lag)];
            acf+=x*y; m+=x*x+y*y;
        }
        return m>0.0 ? 2.0*acf/m : 0.0;
    };
    int bestLag=tau*D; double bv=-2.0;
    for(int lag=juce::jmax(2, tau*D-D); lag<=tau*D+D; ++lag){ const double v=nsdfAt(lag); if(v>bv){ bv=v; bestLag=lag; } }
    const double a=nsdfAt(bestLag-1), c=nsdfAt(bestLag+1), den=a-2.0*bv+c;
    return (double)bestLag + (den<0.0 ? juce::jlimit(-0.5, 0.5, 0.5*(a-c)/den) : 0.0);
}

juce::int64 GpuOscilloscopeDisplay::stateSig() const
{
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&h] (juce::uint64 v) { h ^= v; h *= 1099511628211ull; };
    auto fl = [] (float x) { juce::uint32 u; std::memcpy (&u, &x, sizeof (u)); return (juce::uint64) u; };
    auto in = [] (int v) { return (juce::uint64) (juce::uint32) v; };
    mix (in (nPts.load())); mix (fl (ampGain.load())); mix (triggerMode.load()); mix (in (styleA.load()));
    mix (monoA.load()); mix (persistA.load()); mix (fl (persistMsA.load())); mix (in (skinA.load()));
    mix (ultraA.load()); mix (in (histViewA.load())); mix (in (histCountA.load()));
    mix (in (trigSrcA.load())); mix (in (hdA.load())); mix (densA.load()); mix (in (densLookA.load()));
    mix (zoneOnA.load()); mix (maskOnA.load()); mix (maskGrabA.load());
    mix (fl (zoneX0.load())); mix (fl (zoneX1.load())); mix (fl (zoneY0.load())); mix (fl (zoneY1.load()));
    mix (clipRedA.load()); mix (splitA.load()); mix (msA.load()); mix (in (palHashA.load()));
    for (auto& c : palA) mix (c.load());
    mix (precisionA.load()); mix (in (captureA.load())); mix (superposeA.load()); mix (capValidA.load());
    mix (in (refCountA.load())); mix (in (showMaskA.load())); mix (pushRefA.load());
    mix (in (viewStartA.load())); mix (in (viewLenA.load()));
    mix (fl (widthMulA.load())); mix (classicTraceA.load()); mix (in (viewW.load())); mix (in (viewH.load()));
    mix (in (refreshHzA.load())); mix (in (bgVersion.load())); mix (in (designA.load()));
    mix (in (Col::vivid.load())); mix (holdColour.load()); mix (loadingHold.load());
    return (juce::int64) h;
}

bool GpuOscilloscopeDisplay::wantsFrame()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (processor.soundSince (soundCursor)) lastSoundMs = now;
    bool want = true;
    if (! ultraA.load() && ! densA.load() && captureA.load() == kCapLive && ! loadingHold.load()
        && now - glCreatedMs.load() > 3000.0)
    {
        // assez de silence pour que la fenetre affichee ne contienne que des zeros et que la
        // remanence (fondu exp(-t/T)) soit sous le plus petit niveau affichable (e^-6 < 1/255)
        const double sr = juce::jmax (1.0, processor.getCurrentSampleRate());
        const double quiet = 1000.0 + (double) nPts.load() * 1000.0 / sr + 6.0 * (double) persistMsA.load();
        want = now - lastSoundMs.load() < quiet
            || stateSig() != drawnSig.load()
            || juce::Time::getMillisecondCounter() - lastFrameMs.load() > 500;   // filet de securite
    }
    if (! want) skipped = true;
    return want;
}

void GpuOscilloscopeDisplay::renderGL()
{
    // Lot 4 (audit) : etat dessine, et reprise apres des images sautees comme apres une seule image
    // (fondu de la remanence et suivi de la reference de calage au pas d'une image, comme en continu)
    drawnSig = stateSig();
    lastFrameMs = juce::Time::getMillisecondCounter();
    if (skipped.exchange (false)) { accLastMs = 0.0; lastLockMs = 0.0; }
    // Axone (minimal) : surface a la couleur du panneau, dessin exactement sur la zone
    // du composant donnee par JUCE -> plus de liseré sombre aux echelles non entieres
    GLint jvp[4]={0,0,0,0};
    glGetIntegerv(GL_VIEWPORT, jvp);
    if(minimal) glClearColor(minimalPanel.getFloatRed(), minimalPanel.getFloatGreen(), minimalPanel.getFloatBlue(), 1.f);
    else        glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    if(bgShader==nullptr || lineShader==nullptr || fillShader==nullptr || vaoQuad==0) return;
    applyVsync();

    const float scale=renderingScale();
    const int w=viewW.load(), h=viewH.load();
    if(minimal && jvp[2]>0 && jvp[3]>0) glViewport(jvp[0], jvp[1], jvp[2], jvp[3]);
    else glViewport(0, 0, juce::jmax(1, juce::roundToInt(scale*(float)w)), juce::jmax(1, juce::roundToInt(scale*(float)h)));

    GLint prevVao=0; glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    glDisable(GL_DEPTH_TEST);

    // 1) fond (dégradé, graticule, légendes)
    uploadBackground();
    if(bgTex!=0){
        glDisable(GL_BLEND);
        bgShader->use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, bgTex);
        bgShader->setUniform("tex", 0);
        glBindVertexArray(vaoQuad);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    // 2) nouvelle fenêtre (Wavecheck : au rythme choisi, voir refreshHzA)
    bool fresh=false;   // nouvelle trace à cette image (phosphore)
    {
        const int rh=refreshHzA.load();
        const double nowMs=frameClockMs();
        const double sr=juce::jmax(1.0, processor.getCurrentSampleRate());
        const bool paced=rh>0 && captureA.load()==kCapLive && !isRollView(nPts.load(), sr)
                         && curN==nPts.load() && nowMs-lastCaptureMs>=0.0;
        const int hv=ultraA.load() ? histViewA.load() : 0;
        if(hv<0 && captureA.load()==kCapLive && loadUltraHistory(1-hv, nPts.load())){
            // Ultra : trace passée à l'écran, l'historique ne bouge plus
        } else if(!paced || nowMs-lastCaptureMs >= 1000.0/(double)rh-4.0){
            fresh=capture();
            lastCaptureMs=nowMs;
            if(fresh && ultraA.load() && captureA.load()==kCapLive) pushUltraHistory(curN);
        }
    }
    const int n=curN;
    if(n>=2){
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const int  style=styleA.load();
        const bool mono=monoA.load(), split=splitA.load() && !mono;
        const auto pr=plotAreaFor(style, (float)w, (float)h);
        const auto top=split ? upperHalf(pr) : pr, bottom=split ? lowerHalf(pr) : pr;   // L, R
        const float gain=ampGain.load();
        // ── Ultra (1.0.20) : zone, filtre HD, gabarit ──
        const bool ultra=ultraA.load();
        const float* DL=bufL.data(); const float* DR=bufR.data(); const float* DM=bufM.data();
        if(ultra && histViewA.load()==0 && captureA.load()==kCapLive && zoneOnA.load()){
            // zone : seule une trace qui la traverse remplace celle qui est affichée
            if(fresh){
                const float zx0=zoneX0.load(), zx1=zoneX1.load(), zy0=zoneY0.load(), zy1=zoneY1.load();
                auto touches=[&](const float* b){
                    const int i0=juce::jlimit(0, n-1, (int)std::floor(zx0*(float)(n-1))), i1=juce::jlimit(0, n-1, (int)std::ceil(zx1*(float)(n-1)));
                    for(int i=i0;i<=i1;++i){
                        const float fy=0.5f-juce::jlimit(-1.f, 1.f, b[i]*gain)*0.46f;
                        if(fy>=zy0 && fy<=zy1) return true;
                    }
                    return false;
                };
                if(zoneN!=n || (mono ? touches(bufM.data()) : (touches(bufL.data()) || touches(bufR.data())))){
                    std::memcpy(zoneL.data(), bufL.data(), (size_t)n*sizeof(float));
                    std::memcpy(zoneR.data(), bufR.data(), (size_t)n*sizeof(float));
                    std::memcpy(zoneM.data(), bufM.data(), (size_t)n*sizeof(float));
                    zoneN=n;
                }
            }
            if(zoneN==n){ DL=zoneL.data(); DR=zoneR.data(); DM=zoneM.data(); }
        }
        if(ultra && hdA.load()>0){
            // HD : passe-bas sans retard (aller-retour, deux fois) de 20 kHz à 500 Hz
            const double srHd=juce::jmax(1.0, processor.getCurrentSampleRate());
            const double fc=20000.0*std::pow(500.0/20000.0, (double)hdA.load()/100.0);
            const float a=(float)(1.0-std::exp(-juce::MathConstants<double>::twoPi*fc/srHd));
            auto lp=[&](const float* src, std::vector<float>& dst){
                float* o=dst.data(); std::memcpy(o, src, (size_t)n*sizeof(float));
                for(int pass=0; pass<2; ++pass){
                    float y=o[0]; for(int i=0;i<n;++i){ y+=a*(o[i]-y); o[i]=y; }
                    y=o[n-1];     for(int i=n-1;i>=0;--i){ y+=a*(o[i]-y); o[i]=y; }
                }
            };
            lp(DL, hdL); lp(DR, hdR); lp(DM, hdM);
            DL=hdL.data(); DR=hdR.data(); DM=hdM.data();
        }
        const bool ms=msA.load() && !mono;
        if(ms){   // 1.0.26 : Mid (L+R)/2 et Side (L-R)/2 à la place de L et R
            for(int i=0;i<n;++i){ msMid[(size_t)i]=0.5f*(DL[i]+DR[i]); msSide[(size_t)i]=0.5f*(DL[i]-DR[i]); }
            DL=msMid.data(); DR=msSide.data();
        }
        if(ultra && maskGrabA.exchange(false)){   // gabarit : copie de la trace affichée
            std::memcpy(maskV.data(), mono ? DM : DL, (size_t)n*sizeof(float));
            maskN=n;
        }
        const bool maskOn=ultra && maskOnA.load() && maskN==n;
        const bool dens=ultra && densA.load();

        // trace -> sommets (px logiques). Tous les échantillons sont reliés à
        // leur abscisse exacte (sous-pixel) tant qu'il y en a moins de 12 par
        // pixel réel : l'enveloppe min / max par colonne, utilisée dès 2 par
        // pixel, découpait la courbe en marches (aliasing visible à 25 ms).
        // Au-delà (longues fenêtres, fenêtre étroite) : premier, extrêmes et
        // dernier de chaque colonne PHYSIQUE, à leur abscisse exacte : même
        // courbe que tous les échantillons, sans marches, pour 4 points par colonne.
        // Tracé « classique » (Options) : l'enveloppe d'avant la v1.66.3, dès
        // 2 échantillons par pixel logique — trait plus net, moins de détail.
        const bool classic=classicTraceA.load();
        const float widthMul=widthMulA.load();
        auto build=[&](const float* buf, juce::Rectangle<float> r, bool area){
            verts.clear();
            const float cy=r.getCentreY(), amp=r.getHeight()*0.46f;
            auto add=[&](float x, float y){ verts.push_back(x); verts.push_back(y); if(area){ verts.push_back(x); verts.push_back(cy); } };
            const int cols=juce::jmax(1, classic ? (int)r.getWidth() : (int)(r.getWidth()*scale));
            plotCols=cols;
            auto addSample=[&](int i){ add(r.getX()+(float)i/(float)(n-1)*r.getWidth(), cy-juce::jlimit(-1.f, 1.f, buf[i]*gain)*amp); };
            if(!classic && n>cols*12){
                int last=-1;
                for(int c=0;c<cols;++c){
                    const int i0=c*n/cols, i1=juce::jmin(n, juce::jmax(i0+1, (c+1)*n/cols));
                    int iMin=i0, iMax=i0;
                    for(int i=i0+1;i<i1;++i){ if(buf[i]<buf[iMin]) iMin=i; if(buf[i]>buf[iMax]) iMax=i; }
                    for(int i : { i0, juce::jmin(iMin, iMax), juce::jmax(iMin, iMax), i1-1 })
                        if(i!=last){ addSample(i); last=i; }
                }
            } else if(n>cols*2 && classic){
                float prevY=cy;
                for(int c=0;c<cols;++c){
                    const int i0=c*n/cols, i1=juce::jmax(i0+1, (c+1)*n/cols);
                    float mn=1.f, mx=-1.f;
                    for(int i=i0;i<i1 && i<n;++i){ const float v=juce::jlimit(-1.f, 1.f, buf[i]*gain); mn=juce::jmin(mn, v); mx=juce::jmax(mx, v); }
                    const float x=r.getX()+((float)c+0.5f)/(float)cols*r.getWidth();
                    const float yHi=cy-mx*amp, yLo=cy-mn*amp;
                    const bool hiFirst=std::abs(yHi-prevY) < std::abs(yLo-prevY);   // trait continu
                    add(x, hiFirst ? yHi : yLo);
                    add(x, hiFirst ? yLo : yHi);
                    prevY=hiFirst ? yLo : yHi;
                }
            } else {
                for(int i=0;i<n;++i) addSample(i);
            }
            return (int)(verts.size()/2);
        };
        bool refPass=false;   // SUPERPOSE : chaque capture gardée, d'une seule couleur, sous le dernier coup
        auto refInk=juce::Colour(kRefColour);
        auto colourUniform=[](juce::OpenGLShaderProgram& prog, juce::Colour c, float alpha){
            const float a=c.getFloatAlpha()*alpha;
            prog.setUniform("col", c.getFloatRed()*a, c.getFloatGreen()*a, c.getFloatBlue()*a, a);
        };
        bool clipPass=false;   // trace courante : passages à 0 dBFS repassés en rouge (1.0.15)
        auto line=[&](const float* buf, juce::Rectangle<float> r, juce::Colour c, float alpha, float width, float halo){
            width*=widthMul;   // Options : épaisseur du trait
            if(refPass) c=refInk;
            const int nv=build(buf, r, false);
            if(nv<2) return;
            lineShader->use();
            lineShader->setUniform("view", (float)w, (float)h);
            glBindVertexArray(vaoLines);
            glBindBuffer(GL_ARRAY_BUFFER, vboLines);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STREAM_DRAW);
            if(halo>0.f){   // halo serré (tube, vintage), proportionné à l'épaisseur choisie
                lineShader->setUniform("halfW", width*0.5f+2.4f*juce::jmin(1.f, widthMul));
                lineShader->setUniform("sharp", 1.3f);
                colourUniform(*lineShader, c, 0.22f*halo*alpha);
                glDrawArrays(GL_LINE_STRIP, 0, nv);
            }
            // marge de lissage des bords : 0,6 px, réduite pour les traits fins
            // (0,9 avant v1.68.1, trait trop large)
            lineShader->setUniform("halfW", width*0.5f+0.35f+0.25f*juce::jmin(1.f, widthMul));
            lineShader->setUniform("sharp", 3.f);
            colourUniform(*lineShader, c, alpha);
            glDrawArrays(GL_LINE_STRIP, 0, nv);
            // 0 dB en rouge : seuls les segments dont les deux échantillons sont à
            // 0 dBFS (|x| >= 0,999, niveau réel, sans le zoom AMP) passent en rouge
            if(clipPass && !refPass && clipRedA.load() && n>=2){
                verts.clear();
                const float cy=r.getCentreY(), amp=r.getHeight()*0.46f;
                auto vx=[&](int i){ return r.getX()+(float)i/(float)(n-1)*r.getWidth(); };
                auto vy=[&](int i){ return cy-juce::jlimit(-1.f, 1.f, buf[i]*gain)*amp; };
                for(int i=1;i<n;++i)
                    if(std::abs(buf[i-1])>=0.999f && std::abs(buf[i])>=0.999f){
                        verts.push_back(vx(i-1)); verts.push_back(vy(i-1));
                        verts.push_back(vx(i));   verts.push_back(vy(i));
                    }
                if(!verts.empty()){
                    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STREAM_DRAW);
                    lineShader->setUniform("halfW", width*0.5f+0.6f+0.25f*juce::jmin(1.f, widthMul));
                    colourUniform(*lineShader, juce::Colour(0xFFFF3B30), alpha);
                    glDrawArrays(GL_LINES, 0, (GLsizei)(verts.size()/2));
                }
            }
        };
        auto fill=[&](const float* buf, juce::Rectangle<float> r, juce::Colour c, float alpha){
            const int nv=build(buf, r, true);
            if(nv<4) return;
            fillShader->use();
            fillShader->setUniform("view", (float)w, (float)h);
            colourUniform(*fillShader, c, alpha);
            glBindVertexArray(vaoFill);
            glBindBuffer(GL_ARRAY_BUFFER, vboFill);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, nv);
        };
        // une image (courante : halo, aire ; rémanence : plus pâle, sans halo ni aire)
        const auto tcol=styleColours(style);   // 1.0.26 : palette (L / R, L+R, Mid / Side)
        const juce::Colour cA=tcol.first, cB=tcol.second;
        auto frame=[&](const float* L, const float* R, const float* M, float alpha, bool current){
            const float halo=current ? 1.f : 0.f;
            if(style==0){
                if(!mono) line(R, bottom, cB, alpha, 1.4f, halo);
                line(M, top, cA, alpha, 1.6f, halo);
            } else if(style==1){
                line(M, top, cA, alpha, 1.5f, 0.f);
                if(!mono) line(R, bottom, cB, alpha, 1.3f, 0.f);
            } else if(style==2){
                if(mono) line(M, pr, cA, alpha, 1.7f, 1.3f*halo);
                else {
                    line(L, top,    cA, alpha, 1.6f, 1.2f*halo);
                    line(R, bottom, cB, alpha, 1.6f, 1.2f*halo);
                }
            } else {
                auto lane=[&](const float* buf, juce::Rectangle<float> r, juce::Colour c){
                    if(current) fill(buf, r, c, 0.13f*alpha);
                    line(buf, r, c, alpha, 1.5f, 0.f);
                };
                if(mono) lane(M, pr, cA);
                else { lane(L, split ? upperLane(pr) : pr, cA);
                       lane(R, split ? lowerLane(pr) : pr, cB); }
            }
        };

        // Rémanence (Wavecheck 1.0.11), durée réglable dans les Options
        const float persistT=persistMsA.load();
        const bool phosphor=!dens && persistA.load() && accShader!=nullptr && decayShader!=nullptr;
        if(phosphor){
            // Phosphore : l'image de rémanence s'estompe à chaque image
            // (exp(-dt/T)) puis garde le plus clair d'elle-même et de la
            // nouvelle trace ; elle est ajoutée sous la trace courante
            const int pw=juce::jmax(1, juce::roundToInt(scale*(float)w)), ph=juce::jmax(1, juce::roundToInt(scale*(float)h));
            const int key=(((n*4+style)*2+(mono ? 1 : 0))*2+(split ? 1 : 0))*2+(ms ? 1 : 0);
            if(key!=accKey){ accKey=key; releaseAccum(); }   // autre fenêtre ou autre vue : on repart à vide
            if(ensureAccum(pw, ph)){
                GLint target=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
                glBindFramebuffer(GL_FRAMEBUFFER, accFbo);
                glViewport(0, 0, pw, ph);
                const double nowMs=frameClockMs();
                const double dt=juce::jlimit(0.0, 200.0, accLastMs>0.0 ? nowMs-accLastMs : 16.7);
                accLastMs=nowMs;
                glBlendEquation(GL_FUNC_ADD);
                glBlendColor(0.f, 0.f, 0.f, (float)std::exp(-dt/juce::jmax(1.0, (double)persistT)));
                glBlendFunc(GL_ZERO, GL_CONSTANT_ALPHA);
                decayShader->use();
                glBindVertexArray(vaoQuad);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                if(fresh){
                    glBlendEquation(GL_MAX);
                    frame(DL, DR, mono ? DM : DL, 0.6f, false);
                    glBlendEquation(GL_FUNC_ADD);
                }
                glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
                glViewport(0, 0, pw, ph);
                glBlendFunc(GL_ONE, GL_ONE);
                accShader->use();
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, accTex);
                accShader->setUniform("tex", 0);
                accShader->setUniform("gain", 0.85f);
                glBindVertexArray(vaoQuad);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glBindTexture(GL_TEXTURE_2D, 0);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            }
        } else if(accFbo!=0) releaseAccum();
        const int mask=showMaskA.load();
        for(int s=0;s<refCount;++s){   // de la plus vieille à la plus récente
            if(((mask>>s)&1)==0) continue;
            refPass=true;
            refInk=shotColour(s, refCount+1);
            const float* rl=refs[s].l.data()+heldStart;
            const float* rr=refs[s].r.data()+heldStart;
            if(ms){
                for(int i=0;i<n;++i){ msRefMid[(size_t)i]=0.5f*(rl[i]+rr[i]); msRefSide[(size_t)i]=0.5f*(rl[i]-rr[i]); }
                rl=msRefMid.data(); rr=msRefSide.data();
            }
            if(mono) for(int i=0;i<n;++i) tmpM[(size_t)i]=0.5f*(rl[i]+rr[i]);
            frame(rl, rr, mono ? tmpM.data() : rl, 0.85f, false);
            refPass=false;
        }
        const auto maskRect=split ? upperHalf(pr) : pr;   // gabarit : voie L (ou L+R), comme la trace
        auto mapY=[&](float v){ return maskRect.getCentreY()-juce::jlimit(-1.f, 1.f, v*gain)*maskRect.getHeight()*0.46f; };
        auto mapX=[&](int i){ return maskRect.getX()+(float)i/(float)(n-1)*maskRect.getWidth(); };
        constexpr float kMaskTol=0.12f;   // tolérance du gabarit (hauteur d'écran / 2)
        if(maskOn){   // bande du gabarit, sous la trace
            verts.clear();
            for(int i=0;i<n;++i){
                const float m=maskV[(size_t)i];
                verts.push_back(mapX(i)); verts.push_back(mapY(m+kMaskTol/juce::jmax(0.05f, gain)));
                verts.push_back(mapX(i)); verts.push_back(mapY(m-kMaskTol/juce::jmax(0.05f, gain)));
            }
            fillShader->use();
            fillShader->setUniform("view", (float)w, (float)h);
            colourUniform(*fillShader, juce::Colour(0xFFFFB454), 0.12f);
            glBindVertexArray(vaoFill);
            glBindBuffer(GL_ARRAY_BUFFER, vboFill);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, (GLsizei)(verts.size()/2));
        }
        if(dens && accShader!=nullptr && decayShader!=nullptr && densShader!=nullptr){
            // Densité : chaque trace s'ajoute (en additif) dans une image qui
            // s'estompe en ~0,4 s ; la couleur dit combien de fois elle est passée
            const int pw=juce::jmax(1, juce::roundToInt(scale*(float)w)), ph=juce::jmax(1, juce::roundToInt(scale*(float)h));
            const int key=(((n*4+style)*2+(mono ? 1 : 0))*2+(split ? 1 : 0))*2+(ms ? 1 : 0);
            if(key!=densKey){ densKey=key; releaseDens(); }
            if(ensureDens(pw, ph)){
                GLint target=0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
                glBindFramebuffer(GL_FRAMEBUFFER, densFbo);
                glViewport(0, 0, pw, ph);
                const double nowMs=frameClockMs();
                const double dt=juce::jlimit(0.0, 200.0, densLastMs>0.0 ? nowMs-densLastMs : 16.7);
                densLastMs=nowMs;
                glBlendEquation(GL_FUNC_ADD);
                // 1.0.32 : traînée selon le rendu (lumineux 250, phosphore / thermique 300, réactif 120 ms)
                const int look=densLookA.load();
                const double densT=look==3 ? 120.0 : look==0 ? 250.0 : 300.0;
                glBlendColor(0.f, 0.f, 0.f, (float)std::exp(-dt/densT));
                glBlendFunc(GL_ZERO, GL_CONSTANT_ALPHA);
                decayShader->use();
                glBindVertexArray(vaoQuad);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                if(fresh){   // chaque trace ajoute 1 (blanc) : la palette ne dépend pas de la couleur des traces
                    glBlendFunc(GL_ONE, GL_ONE);
                    refPass=true; refInk=juce::Colours::white;
                    frame(DL, DR, mono ? DM : DL, 1.f, false);
                    refPass=false;
                }
                glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
                glViewport(0, 0, pw, ph);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                densShader->use();
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, densTex);
                densShader->setUniform("tex", 0);
                {
                    const auto tint=styleColours(style).first;
                    densShader->setUniform("mode", look==1 ? 1 : look==2 ? 2 : 0);
                    densShader->setUniform("logK", look==3 ? 6.f : look==1 ? 12.f : 14.f);
                    densShader->setUniform("tint", tint.getFloatRed(), tint.getFloatGreen(), tint.getFloatBlue());
                }
                glBindVertexArray(vaoQuad);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glBindTexture(GL_TEXTURE_2D, 0);
            }
        } else if(densFbo!=0) releaseDens();
        if(!dens && (refCount==0 || ((mask>>refCount)&1)!=0)){
            clipPass=true;
            frame(DL, DR, mono ? DM : DL, 1.f, true);
            clipPass=false;
        }
        if(dens && densLookA.load()!=2){   // 1.0.32 : trace nette par-dessus le nuage (sauf thermique)
            clipPass=true;
            const bool white=densLookA.load()!=1;   // lumineux / réactif : blanche ; phosphore : couleur de la trace
            if(white){ refPass=true; refInk=juce::Colours::white.withAlpha(0.85f); }
            frame(DL, DR, mono ? DM : DL, white ? 1.f : 0.9f, false);
            refPass=false;
            clipPass=false;
        }
        if(maskOn){   // gabarit : ce qui sort de la bande passe en rouge
            const float* tv=mono ? DM : DL;
            verts.clear();
            for(int i=1;i<n;++i){
                const bool out0=std::abs((tv[i-1]-maskV[(size_t)i-1])*gain)>kMaskTol, out1=std::abs((tv[i]-maskV[(size_t)i])*gain)>kMaskTol;
                if(out0 || out1){
                    verts.push_back(mapX(i-1)); verts.push_back(mapY(tv[i-1]));
                    verts.push_back(mapX(i));   verts.push_back(mapY(tv[i]));
                }
            }
            if(!verts.empty()){
                lineShader->use();
                lineShader->setUniform("view", (float)w, (float)h);
                lineShader->setUniform("halfW", 1.4f);
                lineShader->setUniform("sharp", 3.f);
                colourUniform(*lineShader, juce::Colour(0xFFFF3B30), 1.f);
                glBindVertexArray(vaoLines);
                glBindBuffer(GL_ARRAY_BUFFER, vboLines);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size()*sizeof(float)), verts.data(), GL_STREAM_DRAW);
                glDrawArrays(GL_LINES, 0, (GLsizei)(verts.size()/2));
            }
        }
    }

    // état rendu à JUCE (composition du calque 2D)
    glBindVertexArray((GLuint)prevVao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(0);
}
