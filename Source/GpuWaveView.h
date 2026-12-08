#pragma once
#include "SoftLook.h"
#include <JuceHeader.h>
#include <atomic>
#include <vector>
#include "GpuModule.h"

class AxoneProcessor;
struct Wavetable;

//==============================================================================
// Vue des frames d'un oscillateur, dessinee par la carte graphique (OpenGL
// 3.2, meme socle que l'oscilloscope). La table est envoyee une fois en
// texture ; ensuite seules la position jouee et le bend changent.
// Styles (Options > Design) : 0 Standard, 1 Maillage, 2 Neon, 3 Cristal,
// 4 Cristal clair.
//==============================================================================
class GpuWaveView : public GpuModuleBase, public juce::FileDragAndDropTarget
{
public:
    enum Style { Standard = 0, Mesh, Neon, Crystal, CrystalLight, WaveOnly, numStyles };

    GpuWaveView (AxoneProcessor& p, int osc);
    void setTab (int t) { if (t != tab) { tab = t & 1; repaint(); } }   // 0 : table 1, 1 : table 2
    ~GpuWaveView() override;

    void setStyle (int s);
    void paint (juce::Graphics&) override;
    int maxFrameRate() const override { return 60; }

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;
    std::function<void (const juce::File&)> onFileDropped;

    juce::Colour panelColour { 0xffe3e7ec };   // couleur autour (coins arrondis)
    // couleurs du theme gardees ici : l'editeur les change APRES avoir redessine
    // le reste, pour que tout passe de clair a sombre en meme temps
    struct Theme { juce::Colour insetBg { 0xffdde2e8 }, accent { 0xff4f46e5 }, coral { 0xffd6456a }, ink { 0xff2d3340 }, muted { 0xff5e6573 },
                   shadow { 0xffbec4cd }, light { 0xffffffff }; };
    Theme theme;
    void setTheme (juce::Colour panel)
    {
        panelColour = panel;
        theme = { Soft::insetBg, Soft::accent, Soft::coral, Soft::ink, Soft::muted, Soft::shadow, Soft::light };
        frame.setColours (panel, Soft::shadow, Soft::light);
        repaint();
    }
    // fondu clair <-> sombre : couleurs intermediaires (le cadre fait son propre fondu)
    void setThemeColours (const Theme& t, juce::Colour panel) { theme = t; panelColour = panel; repaint(); }
    static Theme lerp (const Theme& a, const Theme& b, float k)
    {
        auto m = [k] (juce::Colour x, juce::Colour y) { return x.interpolatedWith (y, k); };
        return { m (a.insetBg, b.insetBg), m (a.accent, b.accent), m (a.coral, b.coral), m (a.ink, b.ink),
                 m (a.muted, b.muted), m (a.shadow, b.shadow), m (a.light, b.light) };
    }
    juce::Colour placeholderColour() const override
    {
        const int st = style.load();
        return (st == Neon || st == Crystal) ? juce::Colour (st == Neon ? 0xff070b14 : 0xff06080e) : theme.insetBg;
    }
    static Theme current() { return { Soft::insetBg, Soft::accent, Soft::coral, Soft::ink, Soft::muted, Soft::shadow, Soft::light }; }
    Soft::InsetFrame frame;   // creux comme le LFO, par-dessus l'ecran
    // fondu PATCH : voile de la couleur du fond qui recouvre l'ecran (0 = rien, 1 = cache)
    void setVeil (float v, const juce::Image& img) { veil = juce::jlimit (0.0f, 1.0f, v); veilImage = img; repaint(); }
    float veil = 0.0f;
    juce::Image veilImage;   // le morceau du PATCH (ou du synthe) qui recouvre l'ecran
    void resized() override { frame.setBounds (getLocalBounds()); }

protected:
    void newOpenGLContextCreated() override;
    void renderGL() override;
    void closingGL() override;
    void uiTick() override;

private:
    static constexpr int kCols = 256;          // points par frame dans la texture
    static constexpr int kMaxRows = 128;       // frames gardees dans la texture
    static constexpr int kMeshCols = 160, kMeshRows = 48;   // surface
    static constexpr int kLineRows = 22, kLineCols = 160;    // lignes (Standard, Neon)

    AxoneProcessor& proc;
    int osc;
    int tab = 0;
    bool dropHover = false;
    std::atomic<int> style { 0 };
    std::atomic<float> posA { 0.0f }, pos2A { 0.0f }, bendA { 0.0f }, bend2A { 0.0f }, mixA { 0.0f };   // mixA : 0 table 1 .. 1 table 2 (morph)
    int shownMorph = -1;   // % affiche dans le coin (repeint seulement s'il change)
    float lastMorph = -1.0f, mixShown = 0.0f;
    double morphMovedMs = -10000.0;
    int lastTab = -1;                                   // 1.1.53 : onglet montre un moment apres un clic ou un reglage
    float lastTabPos = 0.0f, lastTabBend = 0.0f;
    double tabShownMs = -10000.0;
    std::atomic<juce::int64> drawnSig { -1 };   // etat de la derniere image dessinee
    juce::int64 stateSig() const;
public:
    // une image si l'etat a change, et au moins 2 par seconde (surface recree, fenetre reaffichee...)
    bool wantsFrame() override { return stateSig() != drawnSig.load() || juce::Time::getMillisecondCounter() - lastFrameMs.load() > 500; }
    std::atomic<juce::uint32> lastFrameMs { 0 };
private:

    // table preparee sur le thread de messages, envoyee par le thread GL
    // [0] table 1, [1] table 2 : les deux sont dans la carte graphique, le morph
    // les melange dans le shader (bouger le fader ne coute rien au processeur)
    juce::SpinLock dataLock;
    std::vector<float> data[2];
    int dataRows[2] { 0, 0 };
    std::atomic<int> dataVersion[2] { 0, 0 };
    int uploadedVersion[2] { -1, -1 }, texRows[2] { 1, 1 };
    const Wavetable* lastTable[2] { nullptr, nullptr };

    // GL
    std::unique_ptr<juce::OpenGLShaderProgram> surfProg, lineProg, ribbonProg;
    unsigned int tex[2] { 0, 0 };
    unsigned int vaoSurf = 0, vboSurf = 0, eboSurf = 0; int surfIndexCount = 0;
    unsigned int vaoRows = 0, vboRows = 0;            // lignes par frame
    unsigned int vaoCols = 0, vboCols = 0;            // lignes de maillage (dans la profondeur)
    unsigned int vaoRib = 0, vboRib = 0;              // frame jouee (ruban)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GpuWaveView)
};
