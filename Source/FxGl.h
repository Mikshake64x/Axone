#pragma once
#include <JuceHeader.h>
#include "GpuModule.h"
#include "SoftLook.h"

class AxoneProcessor;

//==============================================================================
// Graphes du multi-effet dessines par la carte graphique (OpenGL), a 60 i/s :
//  - ChorusView : les retards des voix du chorus qui ondulent ;
//  - TailView   : la queue de la reverb ou du delay EN DIRECT (niveau en dB,
//                 gauche en haut, droite en bas, defile de droite a gauche).
// Les traits sont des triangles calcules a chaque image sur le fil OpenGL ;
// les textes et le cadre incruste (Soft::InsetFrame) sont dans le calque 2D.
//==============================================================================
namespace FxGl
{
struct Theme
{
    juce::Colour panel, inset, grid, ink, muted, shadow, light;
    bool dark = false;
    static Theme current()
    {
        return { Soft::bg, Soft::insetBg, Soft::track, Soft::ink, Soft::muted, Soft::shadow, Soft::light, Soft::dark };
    }
    static Theme lerp (const Theme& a, const Theme& b, float k)
    {
        auto m = [k] (juce::Colour x, juce::Colour y) { return x.interpolatedWith (y, k); };
        return { m (a.panel, b.panel), m (a.inset, b.inset), m (a.grid, b.grid), m (a.ink, b.ink), m (a.muted, b.muted),
                 m (a.shadow, b.shadow), m (a.light, b.light), k < 0.5f ? a.dark : b.dark };
    }
};

class LineView : public GpuModuleBase
{
public:
    explicit LineView (AxoneProcessor& p);
    ~LineView() override;
    void setTheme (const Theme& t);
    Theme getTheme();
    Soft::InsetFrame frame;   // creux comme le LFO, par-dessus l'ecran
    void resized() override { frame.setBounds (getLocalBounds()); }
    int maxFrameRate() const override { return 30; }   // 1.1.64 : petites machines (30 i/s suffisent)
    // effet eteint (ou rien a montrer) : plus d'image, sauf si un reglage ou le theme change
    bool wantsFrame() override { return animating() || stateSig() != drawnSig.load(); }

protected:
    virtual bool animating() = 0;              // vrai = une image par rafraichissement (60 i/s)
    virtual juce::int64 paramSig() = 0;        // empreinte des reglages affiches
    juce::int64 stateSig() { return paramSig() * 31 + themeVersion.load() * 1000003 + getWidth() * 7919 + getHeight(); }
    std::atomic<juce::int64> drawnSig { -1 };
    std::atomic<int> themeVersion { 0 };
    // le modele remplit l'image (coordonnees en pixels du composant), fil OpenGL
    virtual void build (float w, float h, double tSec, const Theme& t) = 0;
    void line (const float* xs, const float* ys, int n, juce::Colour c, float width);
    void fill (const float* xs, const float* ys, int n, float baseY, juce::Colour c);
    void dot (float x, float y, float r, juce::Colour c);
    AxoneProcessor& proc;

private:
    struct Vtx { float x, y, r, g, b, a; };
    void push (float x, float y, juce::Colour c);
    void newOpenGLContextCreated() override;
    void renderGL() override;
    void closingGL() override;
    std::vector<Vtx> verts;
    float cw = 1.0f, ch = 1.0f, pxPerUnit = 1.0f;
    std::unique_ptr<juce::OpenGLShaderProgram> prog;
    unsigned int vao = 0, vbo = 0;
    juce::SpinLock lock;
    Theme theme;
};

class ChorusView final : public LineView
{
public:
    using LineView::LineView;
    ~ChorusView() override { detachGL(); }
    void paint (juce::Graphics&) override;
protected:
    void build (float w, float h, double tSec, const Theme& t) override;
    bool animating() override;
    juce::int64 paramSig() override;
};

class TailView final : public LineView
{
public:
    TailView (AxoneProcessor& p, int fxId) : LineView (p), id (fxId) {}
    ~TailView() override { detachGL(); }
    void paint (juce::Graphics&) override;
protected:
    void build (float w, float h, double tSec, const Theme& t) override;
    bool animating() override;
    juce::int64 paramSig() override;
private:
    int id;
};
} // namespace FxGl
