#include "FastShadow.h"
#include "WaveUi.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #include <dxgi.h>
 #include <mutex>
 #include <vector>
 #pragma comment(lib, "dwmapi.lib")
 #pragma comment(lib, "dxgi.lib")
#endif

//==============================================================================
// Couleurs (même formule que la passe GPU, GpuModule.cpp)
//==============================================================================
juce::Colour Col::viv(juce::Colour c)
{
    const int v=vivid.load();
    if(v<=0) return c;
    float sat=1.f, con=1.f;
    vividParams(v, sat, con);
    float r=c.getFloatRed(), g=c.getFloatGreen(), b=c.getFloatBlue();
    const float mx=juce::jmax(r, g, b), mn=juce::jmin(r, g, b);
    if(mx-mn<0.004f) return c;
    const float L=0.2126f*r+0.7152f*g+0.0722f*b;
    r=L+(r-L)*sat; g=L+(g-L)*sat; b=L+(b-L)*sat;
    const float w=juce::jmin(1.f, (mx-mn)*4.f);
    auto k=[&](float x){ return juce::jlimit(0.f, 1.f, x+(((x-0.5f)*con+0.5f)-x)*w); };
    return juce::Colour::fromFloatRGBA(k(r), k(g), k(b), c.getFloatAlpha());
}

//==============================================================================
// Châssis
//==============================================================================
void Neu::drawRaised(juce::Graphics& g, juce::Rectangle<float> r, float radius, float depth)
{
    juce::Path p; p.addRoundedRectangle(r, radius);
    const int blur=juce::jmax(2, juce::roundToInt(depth*2.4f));
    const int off =juce::jmax(1, juce::roundToInt(depth));
    FastShadow::draw (g, juce::DropShadow (shadowDark,  blur, { off,  off}), p);
    FastShadow::draw (g, juce::DropShadow (shadowLight, blur, {-off, -off}), p);
    juce::ColourGradient face(surface.brighter(0.05f), r.getX(), r.getY(),
                              surface.darker(0.07f), r.getRight(), r.getBottom(), false);
    g.setGradientFill(face); g.fillPath(p);
}

static float bezelOuterRadius() { return juce::jmin(Neu::screenRadius+Neu::bezelW, Neu::bezelW*3.1f); }

void Neu::drawBezel(juce::Graphics& g, juce::Rectangle<float> s)
{
    const auto o=s.expanded(bezelW);
    const float R=bezelOuterRadius();
    juce::Path p; p.addRoundedRectangle(o, R);
    g.setColour(bezel); g.fillPath(p);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(o.reduced(0.5f), R-0.5f, 1.f);
    juce::ColourGradient lip(juce::Colours::transparentWhite, o.getX(), o.getY(),
                             shadowLight, o.getX(), o.getBottom(), false);
    g.setGradientFill(lip);
    g.drawRoundedRectangle(o.expanded(0.5f), R+0.5f, 1.f);
}

void Neu::drawScreenGlass(juce::Graphics& g, juce::Rectangle<float> s, bool)
{
    // coins : le module peint un rectangle, la lunette l'arrondit
    juce::Path caps; caps.addRectangle(s); caps.addRoundedRectangle(s, screenRadius);
    caps.setUsingNonZeroWinding(false);
    juce::Path glass; glass.addRoundedRectangle(s, screenRadius);
    g.setColour(bezel); g.fillPath(caps);
    // bord de la vitre : filet sombre tout autour + léger reflet en haut
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(s.reduced(0.5f), screenRadius, 1.f);
    g.saveState();
    g.reduceClipRegion(glass);
    juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.07f), s.getX(), s.getY(),
                               juce::Colours::transparentWhite, s.getX(), s.getY()+10.f, false);
    g.setGradientFill(sheen);
    g.fillRect(s.withHeight(10.f));
    g.restoreState();
}

void Ui::drawTitleDecor(juce::Graphics& g, float W, float y, float endX, bool darkScreen)
{
    if(titleStyle==0) return;
    const float x0=8.f, x1=endX>0.f ? endX : W-8.f;
    const auto acc=darkScreen ? Col::darkAccent : Col::accent;
    juce::ColourGradient line(acc, x0, 0.f, acc.withAlpha(0.f), x1, 0.f, false);
    line.addColour(0.45, acc.withAlpha(0.33f));
    g.setGradientFill(line);
    g.fillRect(x0, y, x1-x0, 1.f);
}

//==============================================================================
// Habillages (1.0.15), validés sur aperçu : plastique laqué (dégradé vertical,
// grand reflet doux en haut à gauche, filet de lumière sur l'arête), écran
// enfoncé dans un chanfrein, reflet en diagonale sur le verre
//==============================================================================
const Skin::Palette& Skin::palette(int skin)
{
    static const Palette white { juce::Colour(0xFFFFFFFF), juce::Colour(0xFFEEF0F3), juce::Colour(0xFFD5D9DF),
                                 juce::Colour(0x8C78808C), juce::Colour(0xFFA9AFB8), juce::Colour(0xFFF7F8FA),
                                 juce::Colour(0xFF3A4049), 0.85f };
    static const Palette ivory { juce::Colour(0xFFF6F1E4), juce::Colour(0xFFEBE3D1), juce::Colour(0xFFD8CEB8),
                                 juce::Colour(0x8C786950), juce::Colour(0xFFB3A88F), juce::Colour(0xFFF5EFE1),
                                 juce::Colour(0xFF4A3B2A), 0.5f };
    return skin==Ivory ? ivory : white;
}

void Skin::drawPlastic(juce::Graphics& g, juce::Rectangle<float> b, float radius, const Palette& P,
                       juce::Rectangle<float> hole, float holeRadius)
{
    juce::Path body; body.addRoundedRectangle(b, radius);
    juce::Path shape(body);
    if(!hole.isEmpty()){ shape.addRoundedRectangle(hole, holeRadius); shape.setUsingNonZeroWinding(false); }
    juce::ColourGradient base(P.top, 0.f, b.getY(), P.bot, 0.f, b.getBottom(), false);
    base.addColour(0.55, P.mid);
    g.setGradientFill(base); g.fillPath(shape);
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(shape);
        juce::ColourGradient gloss(juce::Colours::white.withAlpha(P.gloss), b.getX()+b.getWidth()*0.25f, b.getY()-b.getHeight()*0.1f,
                                   juce::Colours::white.withAlpha(0.f), b.getX()+b.getWidth()*0.25f+b.getWidth()*0.75f, b.getY(), true);
        g.setGradientFill(gloss); g.fillRect(b);
        juce::ColourGradient band(juce::Colours::white.withAlpha(P.gloss*0.9f), 0.f, b.getY(),
                                  juce::Colours::white.withAlpha(0.f), 0.f, b.getY()+b.getHeight()*0.18f, false);
        g.setGradientFill(band); g.fillRect(b.withHeight(b.getHeight()*0.18f));
    }
    g.setColour(juce::Colours::white.withAlpha(0.95f));
    g.drawRoundedRectangle(b.reduced(1.5f), juce::jmax(0.f, radius-1.5f), 1.5f);
    g.setColour(P.edge);
    g.drawRoundedRectangle(b.reduced(0.5f), radius, 1.f);
}

void Skin::drawRecess(juce::Graphics& g, juce::Rectangle<float> scr, float radius, float depth, const Palette& P)
{
    const auto outer=scr.expanded(depth);
    juce::Path ring; ring.addRoundedRectangle(outer, radius+depth); ring.addRoundedRectangle(scr, radius);
    ring.setUsingNonZeroWinding(false);
    g.setGradientFill(juce::ColourGradient(P.chamTop, 0.f, outer.getY(), P.chamBot, 0.f, outer.getBottom(), false));
    g.fillPath(ring);
    g.setColour(juce::Colours::black.withAlpha(0.18f));
    g.drawRoundedRectangle(outer.reduced(0.5f), radius+depth, 1.f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(scr.expanded(0.5f), radius, 1.5f);
}

void Skin::drawGlass(juce::Graphics& g, juce::Rectangle<float> s, float radius, bool bulge)
{
    juce::Graphics::ScopedSaveState ss(g);
    juce::Path glass; glass.addRoundedRectangle(s, radius);
    g.reduceClipRegion(glass);
    // ombre du bord du plastique sur le verre
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.45f), 0.f, s.getY(), juce::Colours::transparentBlack, 0.f, s.getY()+20.f, false));
    g.fillRect(s.withHeight(20.f));
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.35f), s.getX(), 0.f, juce::Colours::transparentBlack, s.getX()+16.f, 0.f, false));
    g.fillRect(s.withWidth(16.f));
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.22f), s.getRight(), 0.f, juce::Colours::transparentBlack, s.getRight()-12.f, 0.f, false));
    g.fillRect(s.withTrimmedLeft(s.getWidth()-12.f));
    // reflet en diagonale
    juce::Path band;
    band.startNewSubPath(s.getX()+s.getWidth()*0.08f, s.getY());
    band.lineTo(s.getX()+s.getWidth()*0.42f, s.getY());
    band.lineTo(s.getX()+s.getWidth()*0.26f, s.getBottom());
    band.lineTo(s.getX()-s.getWidth()*0.08f, s.getBottom());
    band.closeSubPath();
    g.setColour(juce::Colours::white.withAlpha(bulge ? 0.06f : 0.04f));
    g.fillPath(band);
    if(bulge){   // verre bombé
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.10f), s.getX()+s.getWidth()*0.3f, s.getY()+s.getHeight()*0.2f,
                                               juce::Colours::transparentWhite, s.getX()+s.getWidth()*0.75f, s.getY()+s.getHeight()*0.2f, true));
        g.fillRect(s);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.09f), 0.f, s.getY(), juce::Colours::transparentWhite, 0.f, s.getY()+s.getHeight()*0.35f, false));
    g.fillRect(s.withHeight(s.getHeight()*0.35f));
}

void Skin::drawScrews(juce::Graphics& g, juce::Rectangle<float> b)
{
    for(auto c : { juce::Point<float>(b.getX()+10.f, b.getY()+10.f), juce::Point<float>(b.getRight()-10.f, b.getY()+10.f),
                   juce::Point<float>(b.getX()+10.f, b.getBottom()-10.f), juce::Point<float>(b.getRight()-10.f, b.getBottom()-10.f) }){
        const juce::Rectangle<float> r(c.x-4.5f, c.y-4.5f, 9.f, 9.f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white, c.x-1.5f, c.y-1.5f, juce::Colour(0xFF8D8A83), c.x+4.f, c.y+4.f, true));
        g.fillEllipse(r);
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawEllipse(r, 0.8f);
        g.setColour(juce::Colours::black.withAlpha(0.5f));  g.drawLine(c.x-3.f, c.y, c.x+3.f, c.y, 1.f);
    }
}

//==============================================================================
// Neu3A
//==============================================================================
void Neu3A::raised(juce::Graphics& g, juce::Rectangle<float> r, float radius, bool light, float d, const juce::ColourGradient* face)
{
    juce::Path p; p.addRoundedRectangle(r, radius);
    const int blur=juce::jmax(2, juce::roundToInt(d*2.4f)), off=juce::jmax(1, juce::roundToInt(d));
    FastShadow::draw (g, juce::DropShadow (light ? juce::Colour(0xE6A3B1C6) : juce::Colour(0x9E000000), blur, { off, off }), p);
    FastShadow::draw (g, juce::DropShadow (light ? juce::Colour(0xF2FFFFFF) : juce::Colour(0x14FFFFFF), blur, { -off, -off }), p);
    const auto pl=plate(light);
    if(face!=nullptr) g.setGradientFill(*face);
    else g.setGradientFill(juce::ColourGradient(pl.brighter(light ? 0.03f : 0.07f), r.getX(), r.getY(),
                                                pl.darker(light ? 0.03f : 0.08f), r.getRight(), r.getBottom(), false));
    g.fillPath(p);
}

void Neu3A::sunk(juce::Graphics& g, juce::Rectangle<float> r, float radius, bool light, float d, bool blue)
{
    juce::Path p; p.addRoundedRectangle(r, radius);
    if(blue) g.setGradientFill(juce::ColourGradient(juce::Colour(0xFF1E73C6), 0.f, r.getY(), juce::Colour(0xFF2F95E6), 0.f, r.getBottom(), false));
    else     g.setColour(plate(light).darker(light ? 0.05f : 0.07f));
    g.fillPath(p);
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(p);
    // anneau autour du creux, jamais peint lui-même : seule son ombre tombe dedans
    juce::Path ring; ring.addRectangle(r.expanded(d*6.f)); ring.addRoundedRectangle(r.expanded(d*0.6f), radius+d*0.6f);
    ring.setUsingNonZeroWinding(false);
    const int blur=juce::jmax(2, juce::roundToInt(d*2.6f)), off=juce::jmax(1, juce::roundToInt(d));
    FastShadow::draw (g, juce::DropShadow (light ? juce::Colour(0xBF5A6C87) : juce::Colour(0xD9000000), blur, { off, off }), ring);
    FastShadow::draw (g, juce::DropShadow (light ? juce::Colour(0xD9FFFFFF) : juce::Colour(0x1AFFFFFF), blur, { -juce::jmax(1, off*7/10), -juce::jmax(1, off*7/10) }), ring);
}

void NeuButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    if(look!=0){   // designs 1.0.22 : plat, pilule ou onglet ; accent cyan du tracé
        const juce::Colour acc(0xFF8FF6FF);
        const bool on=getToggleState() && isEnabled();
        auto r=getLocalBounds().toFloat().reduced(0.5f, 1.f);
        g.setFont(Ui::iceland(10.f));
        if(look==3){   // onglet : texte, soulignement quand il est choisi
            if(on){ g.setColour(juce::Colour(0xFF1E242A)); g.fillRoundedRectangle(r, 6.f);
                    g.setColour(acc); g.fillRect(r.getX()+10.f, r.getBottom()-2.f, r.getWidth()-20.f, 2.f); }
            g.setColour(on ? acc : (over ? juce::Colour(0xFFB0BCC5) : juce::Colour(0xFF6F7C86)));
            g.drawFittedText(getButtonText(), r.toNearestInt(), juce::Justification::centred, 1, 0.6f);
            return;
        }
        const float rad=look==2 ? r.getHeight()*0.5f : 4.f;
        g.setColour(on ? acc.withAlpha(look==2 ? 0.22f : 0.14f)
                       : juce::Colours::white.withAlpha(down ? 0.14f : over ? 0.10f : look==2 ? 0.07f : 0.04f));
        g.fillRoundedRectangle(r, rad);
        if(look==1){ g.setColour(on ? acc.withAlpha(0.7f) : juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(r, rad, 1.f); }
        g.setColour(on ? acc : textColour);
        g.drawFittedText(getButtonText(), r.toNearestInt().reduced(3, 0), juce::Justification::centred, 1, 0.6f);
        return;
    }
    const auto r=getLocalBounds().toFloat().reduced(3.f);
    const float rad=r.getHeight()*0.5f;
    const bool on=getToggleState() && isEnabled();
    g.setFont(Ui::iceland(10.5f));
    if(on || down){
        Neu3A::sunk(g, r, rad, light, 3.f, on);
        g.setColour(on ? juce::Colours::white : Neu3A::ink(light));
        g.drawFittedText(getButtonText(), r.translated(0.f, 1.5f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        return;
    }
    Neu3A::raised(g, r, rad, light, over ? 3.5f : 3.f);
    g.setColour(isEnabled() ? Neu3A::ink(light) : Neu3A::dim(light));
    g.drawFittedText(getButtonText(), r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

void NeuSlider::paint(juce::Graphics& g)
{
    const float cy=(float)getHeight()*0.5f, x0=12.f, x1=(float)getWidth()-12.f;
    if(x1-x0<8.f) return;
    if(look!=0){   // designs 1.0.22 : trait fin, remplissage cyan, bouton rond clair
        const float t=(float)((value-rangeLo)/(rangeHi-rangeLo)), kx=x0+(x1-x0)*t;
        g.setColour(juce::Colour(0xFF2C343C)); g.fillRoundedRectangle(x0, cy-2.f, x1-x0, 4.f, 2.f);
        g.setColour(juce::Colour(0xFF8FF6FF)); g.fillRoundedRectangle(x0, cy-2.f, kx-x0, 4.f, 2.f);
        const float k=dragging ? 8.f : 7.f;
        g.setColour(juce::Colours::black.withAlpha(0.4f)); g.fillEllipse(kx-k, cy-k+1.f, k*2.f, k*2.f);
        g.setColour(juce::Colour(0xFFDDEBF0)); g.fillEllipse(kx-k, cy-k, k*2.f, k*2.f);
        return;
    }
    const juce::Rectangle<float> rail(x0, cy-4.f, x1-x0, 8.f);
    Neu3A::sunk(g, rail, 4.f, light, 2.f, false);
    const float t=(float)((value-rangeLo)/(rangeHi-rangeLo));
    const float kx=x0+(x1-x0)*t;
    if(kx>x0+2.f){
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xFF3FA9F5), x0, 0.f, juce::Colour(0xFF1E7FD8), kx, 0.f, false));
        g.fillRoundedRectangle(juce::Rectangle<float>(x0+2.f, cy-2.5f, kx-x0-2.f, 5.f), 2.5f);
    }
    const float ks=juce::jmin(20.f, (float)getHeight()-6.f);
    const auto kr=juce::Rectangle<float>(ks, ks).withCentre({ kx, cy+(dragging ? 1.f : 0.f) });
    juce::ColourGradient face(light ? juce::Colours::white : juce::Colour(0xFF5A6472), 0.f, kr.getY(),
                              light ? juce::Colour(0xFFDFE5EE) : juce::Colour(0xFF363D47), 0.f, kr.getBottom(), false);
    Neu3A::raised(g, kr, ks*0.5f, light, dragging ? 2.f : 3.f, &face);
}

// glissière creusée (habillage façade / ivoire) : fente, curseur blanc bombé
static void paintPanelFader(juce::Graphics& g, const Skin::Palette& P, juce::Rectangle<float> slot, juce::Point<float> knob, bool vertical, bool hot, float room)
{
    const float rad=juce::jmin(slot.getWidth(), slot.getHeight())*0.5f;
    g.setGradientFill(juce::ColourGradient(P.chamTop, 0.f, slot.getY(), P.chamBot, 0.f, slot.getBottom(), false));
    g.fillRoundedRectangle(slot, rad);
    g.setColour(juce::Colours::black.withAlpha(0.25f)); g.drawRoundedRectangle(slot, rad, 1.f);
    // curseur tenu dans le composant (1.0.16 : 18 px dans une bande de 18 px était coupé en bas, ombre comprise)
    const float len=juce::jmin(18.f, room-4.f);
    const auto kr=juce::Rectangle<float>(vertical ? len : 10.f, vertical ? 10.f : len).withCentre(knob);
    g.setColour(juce::Colours::black.withAlpha(hot ? 0.4f : 0.3f)); g.fillRoundedRectangle(kr.translated(0.f, 1.5f), 4.f);
    g.setGradientFill(juce::ColourGradient(juce::Colours::white, 0.f, kr.getY(), juce::Colour(0xFFCFD3D9), 0.f, kr.getBottom(), false));
    g.fillRoundedRectangle(kr, 4.f);
    g.setColour(juce::Colours::black.withAlpha(0.2f)); g.drawRoundedRectangle(kr, 4.f, 1.f);
}

//==============================================================================
// ReleaseFader (style « rail intégré à l'écran » de Merlin)
//==============================================================================
void ReleaseFader::paint(juce::Graphics& g)
{
    const int W=getWidth(), H=getHeight();
    if(Skin::isPanel(panelSkin)){
        const auto& P=Skin::palette(panelSkin);
        const bool hot=hovered || dragging;
        if(horizontal){
            if(W<60||H<8) return;
            const float lw=30.f*Ui::textScale, vw=46.f*Ui::textScale, cy=(float)H*0.5f;
            const float x0=lw, x1=(float)W-vw;
            g.setFont(Ui::iceland(9.f)); g.setColour(P.ink.withAlpha(0.85f));
            g.drawFittedText(TR(label),0,0,(int)lw-2,H,juce::Justification::centredRight,1,0.6f);
            const float xv=x0+(x1-x0)*range.convertTo0to1(value);
            paintPanelFader(g, P, { x0, cy-3.f, x1-x0, 6.f }, { xv, cy }, false, hot, (float)H);
            g.setFont(Ui::iceland(9.5f)); g.setColour(P.ink);
            g.drawFittedText(valueText(),(int)x1+6,0,(int)vw-6,H,juce::Justification::centredLeft,1,0.6f);
            return;
        }
        if(W<6||H<20) return;
        const float s=Ui::textScale, trackY0=4.f+11.f*s, trackY1=(float)H-5.f-11.f*s, cx=(float)W*0.5f;
        g.setFont(Ui::iceland(9.f)); g.setColour(P.ink.withAlpha(0.85f));
        g.drawFittedText(TR(label),0,1,W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.45f);
        const float yv=trackY1-(trackY1-trackY0)*range.convertTo0to1(value);
        paintPanelFader(g, P, { cx-3.f, trackY0, 6.f, trackY1-trackY0 }, { cx, yv }, true, hot, (float)W);
        g.setFont(Ui::iceland(9.5f)); g.setColour(P.ink);
        g.drawFittedText(valueText(),0,H-2-juce::roundToInt(11.f*s),W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.6f);
        return;
    }
    const auto acc=darkScreen ? Col::darkAccent : Col::accent;
    const auto mid=darkScreen ? Col::darkTextMid : Col::textMid;
    if(horizontal){
        if(W<60||H<8) return;
        const float lw=30.f*Ui::textScale, vw=46.f*Ui::textScale, cy=(float)H*0.5f;
        const float x0=lw, x1=(float)W-vw;
        g.setFont(Ui::iceland(9.f));
        g.setColour(Col::viv(mid.withAlpha(0.8f)));
        g.drawFittedText(TR(label),0,0,(int)lw-2,H,juce::Justification::centredRight,1,0.6f);
        juce::Path rail; rail.startNewSubPath(x0, cy); rail.lineTo(x1, cy);
        const juce::PathStrokeType railStroke(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(Col::viv(acc.withAlpha(0.12f))); g.strokePath(rail, railStroke);
        const float xv=x0+(x1-x0)*range.convertTo0to1(value);
        juce::Path fill; fill.startNewSubPath(x0, cy); fill.lineTo(xv, cy);
        g.setColour(Col::viv(acc.withAlpha(dragging ? 0.35f : 0.18f)));
        g.strokePath(fill, juce::PathStrokeType(9.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(Col::viv(acc)); g.strokePath(fill, railStroke);
        const float tw=hovered||dragging ? 7.f : 6.f, th=hovered||dragging ? 16.f : 14.f;
        const auto thumb=juce::Rectangle<float>(tw, juce::jmin(th,(float)H)).withCentre({xv, cy});
        g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(thumb.translated(1.f, 0.f), tw*0.5f);
        g.setColour(juce::Colour(0xFFE8FFF6)); g.fillRoundedRectangle(thumb, tw*0.5f);
        g.setFont(Ui::iceland(9.5f));
        g.setColour(Col::viv(acc));
        g.drawFittedText(valueText(),(int)x1+6,0,(int)vw-6,H,juce::Justification::centredLeft,1,0.6f);
        return;
    }
    if(W<6||H<20) return;
    const float s=Ui::textScale;
    const float trackY0=4.f+11.f*s, trackY1=(float)H-5.f-11.f*s;
    const float cx=(float)W*0.5f;

    g.setFont(Ui::iceland(9.f));
    g.setColour(Col::viv(mid.withAlpha(0.8f)));
    g.drawFittedText(TR(label),0,1,W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.45f);

    juce::Path rail; rail.startNewSubPath(cx, trackY0); rail.lineTo(cx, trackY1);
    const juce::PathStrokeType railStroke(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(Col::viv(acc.withAlpha(0.12f)));
    g.strokePath(rail, railStroke);

    const float frac=range.convertTo0to1(value);
    const float yv=trackY1-(trackY1-trackY0)*frac;
    juce::Path fill; fill.startNewSubPath(cx, yv); fill.lineTo(cx, trackY1);
    g.setColour(Col::viv(acc.withAlpha(dragging ? 0.35f : 0.18f)));
    g.strokePath(fill, juce::PathStrokeType(9.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(Col::viv(acc));
    g.strokePath(fill, railStroke);

    const float tw=hovered||dragging ? 16.f : 14.f, th=hovered||dragging ? 7.f : 6.f;
    const auto thumb=juce::Rectangle<float>(tw, th).withCentre({cx, yv});
    g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(thumb.translated(0.f, 1.f), th*0.5f);
    g.setColour(juce::Colour(0xFFE8FFF6)); g.fillRoundedRectangle(thumb, th*0.5f);

    g.setFont(Ui::iceland(9.5f));
    g.setColour(Col::viv(acc));
    g.drawFittedText(valueText(),0,H-2-juce::roundToInt(11.f*s),W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.6f);
}

void ReleaseFader::setFromPos(juce::Point<int> p)
{
    float frac;
    if(horizontal){
        const float x0=30.f*Ui::textScale, x1=(float)getWidth()-46.f*Ui::textScale;
        frac=juce::jlimit(0.f,1.f,((float)p.x-x0)/juce::jmax(4.f,x1-x0));
    } else {
        const float trackY0=4.f+11.f*Ui::textScale, trackY1=(float)getHeight()-5.f-11.f*Ui::textScale;
        frac=juce::jlimit(0.f,1.f,1.f-((float)p.y-trackY0)/juce::jmax(4.f,trackY1-trackY0));
    }
    setValue(range.convertFrom0to1(frac));
}
void ReleaseFader::mouseDown(const juce::MouseEvent& e){ if(!e.mods.isLeftButtonDown()) return; dragging=true; setFromPos(e.getPosition()); repaint(); }
void ReleaseFader::mouseDrag(const juce::MouseEvent& e){ if(!e.mods.isLeftButtonDown()) return; setFromPos(e.getPosition()); }

//==============================================================================
// Horloge de l'écran
//==============================================================================
#if JUCE_WINDOWS
bool WindowsDisplay::waitForNextFrame()
{
    return SUCCEEDED(DwmFlush());
}

void* WindowsDisplay::monitorOf(void* nativeHandle)
{
    auto hwnd=static_cast<HWND>(nativeHandle);
    return hwnd!=nullptr ? (void*)MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
}

namespace
{
    // sorties DXGI (une par écran), relues quand un écran n'est pas trouvé
    struct VBlankOutputs
    {
        std::mutex m;
        std::vector<std::pair<HMONITOR, IDXGIOutput*>> outs;
        juce::uint32 lastScanMs { 0 };

        void rescan()
        {
            for(auto& o : outs) o.second->Release();
            outs.clear();
            lastScanMs=juce::Time::getMillisecondCounter();
            IDXGIFactory1* f=nullptr;
            if(FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f)) || f==nullptr) return;
            IDXGIAdapter1* a=nullptr;
            for(UINT i=0; f->EnumAdapters1(i, &a)!=DXGI_ERROR_NOT_FOUND; ++i){
                IDXGIOutput* o=nullptr;
                for(UINT j=0; a->EnumOutputs(j, &o)!=DXGI_ERROR_NOT_FOUND; ++j){
                    DXGI_OUTPUT_DESC d{};
                    if(SUCCEEDED(o->GetDesc(&d)) && d.AttachedToDesktop) outs.push_back({ d.Monitor, o });
                    else o->Release();
                }
                a->Release();
            }
            f->Release();
        }
        IDXGIOutput* find(HMONITOR mon)
        {
            const std::lock_guard<std::mutex> g(m);
            for(int pass=0; pass<2; ++pass){
                for(auto& o : outs) if(o.first==mon){ o.second->AddRef(); return o.second; }
                if(pass==0 && juce::Time::getMillisecondCounter()-lastScanMs>2000) rescan();
                else break;
            }
            return nullptr;
        }
    };
    VBlankOutputs& vblankOutputs() { static VBlankOutputs v; return v; }
}

double WindowsDisplay::refreshHz(void* monitor)
{
    if(monitor==nullptr) return 0.0;
    MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW((HMONITOR)monitor, &mi)) return 0.0;
    DEVMODEW dm{}; dm.dmSize=sizeof(dm);
    if(!EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) return 0.0;
    return dm.dmDisplayFrequency>1 ? (double)dm.dmDisplayFrequency : 0.0;
}

bool WindowsDisplay::waitForVBlank(void* monitor)
{
    if(monitor==nullptr) return false;
    IDXGIOutput* o=vblankOutputs().find((HMONITOR)monitor);
    if(o==nullptr) return false;
    const bool ok=SUCCEEDED(o->WaitForVBlank());
    o->Release();
    return ok;
}
#else
bool   WindowsDisplay::waitForNextFrame()     { return false; }
void*  WindowsDisplay::monitorOf(void*)        { return nullptr; }
double WindowsDisplay::refreshHz(void*)        { return 0.0; }
bool   WindowsDisplay::waitForVBlank(void*)    { return false; }
#endif
