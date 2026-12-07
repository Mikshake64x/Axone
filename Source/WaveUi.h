#pragma once
#include <JuceHeader.h>
#include <atomic>
#include "Lang.h"

//==============================================================================
// WaveUi — ce que l'oscilloscope de Merlin Alpha empruntait à l'éditeur de
// Merlin (PluginEditor.h / .cpp) : couleurs des écrans, polices, verre de
// l'écran, fader AMP / TIME (ReleaseFader) et horloge de l'écran
// (SystemLoopback.h). Repris à l'identique, sans le thème Papier ni les
// palettes de Merlin : l'écran de Wavecheck reste sombre.
//==============================================================================
namespace Col {
    inline juce::Colour textHi  { 0xFFC8FFE8 };
    inline juce::Colour textMid { 0xFF7AB8A8 };
    inline juce::Colour accent  { 0xFF00FFB2 };
    inline bool paper      { false };   // écrans Papier de Merlin : jamais dans Wavecheck
    inline int  generation { 0 };       // change quand la palette change (fonds en cache)
    inline juce::Colour darkAccent  { 0xFF00FFB2 };
    inline juce::Colour darkTextHi  { 0xFFC8FFE8 };
    inline juce::Colour darkTextMid { 0xFF7AB8A8 };

    // Options > Graphismes > Saturation des couleurs (fader 0..100 %) :
    // saturation + contraste des seules couleurs (passe GPU, viv() en 2D)
    inline std::atomic<int> vivid { 0 };
    inline void vividParams(int v, float& sat, float& con)
    {
        const float a = (float) juce::jlimit(0, 100, v) * 0.01f;
        sat = 1.f + 0.5f*a;
        con = 1.f + 0.08f*a;
    }
    juce::Colour viv(juce::Colour c);
}

// Châssis neumorphique de Merlin (thème sombre « ardoise »)
namespace Neu {
    inline juce::Colour surface     { 0xFF2A3240 };
    inline juce::Colour frame       { 0xFF20262F };
    inline juce::Colour well        { 0xFF141A22 };
    inline juce::Colour bezel       { 0xFF111417 };
    inline juce::Colour shadowDark  { 0x9E000000 };
    inline juce::Colour shadowLight { 0x13FFFFFF };
    inline juce::Colour text        { 0xFFDDE3EA };
    inline juce::Colour textDim     { 0xFF8D99A8 };
    inline constexpr float screenRadius = 12.f;
    inline constexpr float bezelW       = 4.f;
    void drawRaised(juce::Graphics&, juce::Rectangle<float>, float radius, float depth);
    void drawBezel(juce::Graphics&, juce::Rectangle<float> screen);        // cadre, sous le module
    void drawScreenGlass(juce::Graphics&, juce::Rectangle<float> screen, bool darkScreen=false);  // coins + bord de la vitre
}

namespace Ui {
    inline float textScale { 1.0f };
    inline juce::Font iceland(float h)    { return juce::Font(Lang::withScriptFallback(juce::FontOptions().withName("Iceland").withHeight(h*textScale))); }
    inline juce::Font icelandAbs(float h) { return juce::Font(Lang::withScriptFallback(juce::FontOptions().withName("Iceland").withHeight(h))); }
    inline int titleStyle { 1 };   // filet d'accent sous le titre
    inline constexpr float kTitleLineY = 19.f;
    void drawTitleDecor(juce::Graphics&, float width, float lineY=kTitleLineY, float endX=0.f, bool darkScreen=false);
}

//==============================================================================
// Skin — habillages de Wavecheck (1.0.15) : 0 aucun, 1 façade en plastique
// blanc laqué, 2 cadre blanc fin autour de l'interface sombre, 3 plastique
// ivoire de labo. Dessiné en 2D (calque du module, au-dessus du rendu GL).
//==============================================================================
namespace Skin
{
    enum { None = 0, Facade = 1, Frame = 2, Ivory = 3 };
    inline bool isPanel (int skin) { return skin == Facade || skin == Ivory; }   // commandes imprimées sur le plastique
    struct Palette { juce::Colour top, mid, bot, edge, chamTop, chamBot, ink; float gloss; };
    const Palette& palette (int skin);
    // plastique laqué ; hole : ouverture (écran + chanfrein), rien n'y est peint
    void drawPlastic (juce::Graphics&, juce::Rectangle<float> body, float radius, const Palette&,
                      juce::Rectangle<float> hole, float holeRadius);
    // chanfrein entre l'ouverture du plastique et l'écran (sombre en haut, clair en bas)
    void drawRecess (juce::Graphics&, juce::Rectangle<float> screen, float radius, float depth, const Palette&);
    // verre : ombre du bord en haut et à gauche, reflet en diagonale, lueur du haut
    void drawGlass (juce::Graphics&, juce::Rectangle<float> screen, float radius, bool bulge);
    void drawScrews (juce::Graphics&, juce::Rectangle<float> body);   // ivoire : une vis à chaque coin
}

//==============================================================================
// Neu3A — commandes neumorphiques du mode Ultra (style « 3A enfoncé bleu »,
// validé sur aperçu, 1.0.19) : en relief au repos, creusées dans la plaque
// pendant l'appui, creusées et bleues quand elles sont actives. Version claire
// (habillages Façade / Ivoire) ou sombre (Aucun / Cadre).
//==============================================================================
namespace Neu3A
{
    inline juce::Colour plate (bool light) { return light ? juce::Colour (0xFFE2E7EE) : juce::Colour (0xFF2A3038); }
    inline juce::Colour ink (bool light)   { return light ? juce::Colour (0xFF353E4B) : juce::Colour (0xFFDDE3EA); }
    inline juce::Colour dim (bool light)   { return light ? juce::Colour (0xFF6F7A8B) : juce::Colour (0xFF8D99A8); }
    void raised (juce::Graphics&, juce::Rectangle<float>, float radius, bool light, float depth, const juce::ColourGradient* face = nullptr);
    // creux : ombre intérieure en haut à gauche, sans liseré (l'anneau qui la
    // projette reste hors du creux) ; blue : rempli du bleu « actif »
    void sunk (juce::Graphics&, juce::Rectangle<float>, float radius, bool light, float depth, bool blue);
}

class NeuButton : public juce::Button
{
public:
    explicit NeuButton (const juce::String& name) : juce::Button (name) { setMouseClickGrabsKeyboardFocus (false); }
    void setLight (bool l) { if (l != light) { light = l; repaint(); } }
    // 1.0.22 (designs) : 0 neumorphique 3A, 1 plat à contour fin, 2 pilule, 3 onglet
    void setLook (int l) { if (l != look) { look = l; repaint(); } }
    void setTextColour (juce::Colour c) { textColour = c; repaint(); }   // couleur du texte au repos (looks 1-2)
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    bool light { false };
    int look { 0 };
    juce::Colour textColour { 0xFFC9D4DA };
};

// fader horizontal : rainure creusée, remplissage bleu, curseur bombé
class NeuSlider : public juce::Component
{
public:
    void setLight (bool l) { if (l != light) { light = l; repaint(); } }
    void setLook (int l) { if (l != look) { look = l; repaint(); } }   // 0 neumorphique, 1-2 trait fin + bouton rond
    void setRange (double lo, double hi) { rangeLo = lo; rangeHi = juce::jmax (lo + 1e-9, hi); setValue (value, juce::dontSendNotification); repaint(); }
    void setValue (double v, juce::NotificationType nt = juce::sendNotification)
    {
        v = juce::jlimit (rangeLo, rangeHi, step > 0.0 ? std::round (v / step) * step : v);
        if (std::abs (v - value) < 1e-9) return;
        value = v; repaint();
        if (nt != juce::dontSendNotification && onValueChange) onValueChange (value);
    }
    double getValue() const { return value; }
    double step { 1.0 }, defaultValue { 0.0 };
    std::function<void (double)> onValueChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { dragging = true; setFromX (e.position.x); }
    void mouseDrag (const juce::MouseEvent& e) override { setFromX (e.position.x); }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { setValue (defaultValue); }
private:
    void setFromX (float x)
    {
        const float x0 = 12.f, x1 = (float) getWidth() - 12.f;
        setValue (rangeLo + (rangeHi - rangeLo) * juce::jlimit (0.f, 1.f, (x - x0) / juce::jmax (1.f, x1 - x0)));
    }
    double rangeLo { 0.0 }, rangeHi { 1.0 }, value { 0.0 };
    bool light { false }, dragging { false };
    int look { 0 };
};

//==============================================================================
// ReleaseFader — fader compact posé sur l'écran (AMP vertical, TIME horizontal)
//==============================================================================
class ReleaseFader : public juce::Component
{
public:
    ReleaseFader() { range.setSkewForCentre(1.0f); }
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp   (const juce::MouseEvent&) override { dragging=false; repaint(); }
    void mouseEnter(const juce::MouseEvent&) override { hovered=true;   repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovered=false;  repaint(); }
    void mouseDoubleClick(const juce::MouseEvent&) override { setValue(getDefault ? getDefault() : defaultValue); }
    std::function<float()> getDefault;   // valeur du double-clic calculée à la volée
    void setValue(float v, juce::NotificationType nt = juce::sendNotification)
    {
        v = range.snapToLegalValue(v);
        if(std::abs(v-value)<0.0001f) return;
        value=v; repaint();
        if(nt!=juce::dontSendNotification && onValueChange) onValueChange(value);
    }
    float getValue() const { return value; }
    std::function<void(float)> onValueChange;
    std::function<juce::String(float)> formatValue;
    void setHorizontal(bool h) { horizontal=h; repaint(); }
    void setDarkScreen(bool d) { darkScreen=d; repaint(); }
    // habillage façade / ivoire : glissière creusée dans le plastique, curseur blanc,
    // marquages à l'encre (0 = écran sombre habituel)
    void setPanelSkin(int skin) { if(skin!=panelSkin){ panelSkin=skin; repaint(); } }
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
    int   panelSkin { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ReleaseFader)
};

//==============================================================================
// Horloge de l'écran (Windows) : sert de cadence aux images GPU sans passer
// par le thread de messages. Hors Windows : repli sur une attente de ~16 ms.
//==============================================================================
namespace WindowsDisplay
{
    bool  waitForNextFrame();          // DwmFlush ; false : pas de composition
    void* monitorOf(void* nativeHandle);
    bool  waitForVBlank(void* monitor); // DXGI WaitForVBlank de CET écran
    double refreshHz(void* monitor);    // 0 si inconnue
}
