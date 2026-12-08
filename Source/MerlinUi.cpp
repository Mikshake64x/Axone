#include "FastShadow.h"
#include "MerlinUi.h"
#include <cmath>

namespace Merlin
{
//==============================================================================
// Band labels
//==============================================================================
// (+ bandes ultrasoniques, affichées selon la fréquence d'échantillonnage)
const char* SpectrumDisplayLeak::BAND_LABELS_15[MerlinHost::N_BANDS_15+MerlinHost::N_EXTRA_15]={
    "25","40","63","100","160","250","400","630",
    "1k","1k6","2k5","4k","6k3","10k","16k",
    "25k","40k","63k"
};
const char* SpectrumDisplayLeak::BAND_LABELS_31[MerlinHost::N_BANDS_31+MerlinHost::N_EXTRA_31]={
    "20","25","31.5","40","50","63","80","100","125","160","200","250","315","400","500",
    "630","800","1k","1k25","1k6","2k","2k5","3k15","4k","5k","6k3","8k","10k","12k5","16k","20k",
    "25k","31k5","40k","50k","63k","80k"
};
const char* SpectrumDisplayLeak::BAND_LABELS_62[MerlinHost::N_BANDS_62+MerlinHost::N_EXTRA_62]={
    "20","22.4","25","28","31.5","35.5","40","45","50","56","63","71",
    "80","90","100","112","125","140","160","180","200","224","250","280",
    "315","355","400","450","500","560","630","710","800","900","1k","1k12",
    "1k25","1k4","1k6","1k8","2k","2k24","2k5","2k8","3k15","3k55","4k","4k5",
    "5k","5k6","6k3","7k1","8k","9k","10k","11k2","12k5","14k","16k","18k","20k","22k",
    "25k","28k","31k5","35k5","40k","45k","50k","56k","63k","71k","80k","90k"
};

//==============================================================================
// Theme — palettes d'accent sélectionnables depuis le panneau Settings
//==============================================================================
namespace Theme {
    const Palette palettes[NUM_PALETTES] = {
        { 0xFF00FFB2, 0xFF0B3030, "TEAL"   },
        { 0xFFFFA000, 0xFF2A200A, "AMBER"  },
        { 0xFF00B2FF, 0xFF0A2030, "BLUE"   },
        { 0xFFB266FF, 0xFF201030, "PURPLE" },
        { 0xFFFF3355, 0xFF300A10, "RED"    },
    };
    void applyCustom(const CustomColors& c)
    {
        Col::accent  = juce::Colour(c.accent);
        Col::midCol  = juce::Colour(c.accent);
        Col::grid    = juce::Colour(c.grid);
        Col::gridCtr = Col::grid.brighter(0.55f);
        Col::border  = Col::grid.brighter(0.25f);
        Col::bg      = juce::Colour(c.bg).withAlpha(1.0f);   // opaque : les modules sont déclarés opaques
        Col::panel   = Col::bg.brighter(0.03f);
        Col::knobDim = Col::bg.brighter(0.10f);
        Col::textHi  = juce::Colour(c.text);
        Col::textMid = Col::textHi.interpolatedWith(Col::bg, 0.35f);
        Col::sideCol = juce::Colour(c.side);
        Col::spectroLow  = juce::Colour(c.spectroLow);
        Col::spectroMid  = juce::Colour(c.spectroMid);
        Col::spectroHigh = juce::Colour(c.spectroHigh);
        Col::darkAccent  = Col::accent;
        Col::darkTextHi  = Col::textHi;
        Col::darkTextMid = Col::textMid;
        if(Col::paper){
            // écrans Papier (aperçu validé, variante A) : blanc cassé, grille
            // gris-bleu fine, encre ardoise ; accent et Side tirés des couleurs choisies
            Col::bg      = juce::Colour(0xFFF8FAFC);
            Col::panel   = juce::Colour(0xFFF0F3F7);
            Col::grid    = juce::Colour(0xFFE0E5EB);
            Col::gridCtr = juce::Colour(0xFFC6CFD9);
            Col::border  = juce::Colour(0xFFCBD3DD);
            Col::knobDim = juce::Colour(0xFFE4E9EF);
            Col::textHi  = juce::Colour(0xFF26303B);
            Col::textMid = juce::Colour(0xFF7C8898);
            Col::accent  = Col::ink(juce::Colour(c.accent));
            Col::midCol  = Col::accent;
            Col::sideCol = Col::ink(juce::Colour(c.side));
        }
        ++Col::generation;
    }
}

juce::Colour Col::ink(juce::Colour c)
{
    if(!paper) return c;
    float h, s, b; c.getHSB(h, s, b);
    if(s<0.15f)   // gris / blanc : la lumière devient de l'encre
        return juce::Colour::fromHSV(h, s, juce::jlimit(0.16f, 0.55f, 1.f-b*0.82f), c.getFloatAlpha());
    // teinte gardée, assez sombre pour se lire sur du blanc (rouges, oranges
    // et jaunes un peu moins, sinon ils tournent au brun)
    const float maxB=(h<0.20f || h>0.95f) ? 0.86f : 0.66f;
    return juce::Colour::fromHSV(h, juce::jmax(s, 0.72f), juce::jmin(b, maxB), c.getFloatAlpha());
}

//==============================================================================
void draw3DButtonL(juce::Graphics& g,juce::Rectangle<float> b,bool isDown,bool isOn,
                   juce::Colour face,juce::Colour lit)
{
    const float r=4.f;
    g.setColour(Col::cb(juce::Colour(0xFF000000).withAlpha(Col::paper ? 0.16f : 0.5f)));
    g.fillRoundedRectangle(b.translated(0.f,isDown?0.5f:1.5f),r);
    juce::ColourGradient grad=isDown
        ?juce::ColourGradient(face.darker(0.55f),b.getX(),b.getY(),face.darker(0.2f),b.getX(),b.getBottom(),false)
        :juce::ColourGradient(face.brighter(0.22f),b.getX(),b.getY(),face.darker(0.28f),b.getX(),b.getBottom(),false);
    g.setGradientFill(Col::cb(grad));g.fillRoundedRectangle(b,r);
    if(!isDown){g.setColour(Col::cb(juce::Colours::white.withAlpha(Col::paper ? 0.55f : 0.09f)));g.fillRoundedRectangle(b.withHeight(b.getHeight()*0.42f),r);}
    if(isOn){g.setColour(Col::cb(lit.withAlpha(0.85f)));g.drawRoundedRectangle(b.reduced(0.5f),r,1.2f);}
    else{g.setColour(Col::cb(Col::border));g.drawRoundedRectangle(b.reduced(0.5f),r,0.8f);}
}

// Cartes neumorphiques : saillie autour de chaque écran (module), lunette
// sombre (Neu::bezelW) dans la carte, rayon des coins de l'écran.
static constexpr float kCardPad      = 7.f;
static constexpr float kScreenRadius = Neu::screenRadius;

//==============================================================================
// SpectroReadout — bulle de lecture au survol des spectrogrammes
//==============================================================================
namespace SpectroReadout {
float timeTickStep(float span)
{
    return span<=2.5f ? 0.5f : span<=6.f ? 1.f : span<=12.f ? 2.f : 5.f;
}

juce::String formatTimeTick(float sec, float step)
{
    if(sec<=0.001f) return "0 s";
    return "-"+(step<1.f ? juce::String(sec,1) : juce::String(juce::roundToInt(sec)))+" s";
}

}   // namespace SpectroReadout (rouvert juste après)

void Ui::drawTitleDecor(juce::Graphics& g, float W, float y, float endX, bool darkScreen)
{
    if(titleStyle==0) return;
    const float x0=8.f, x1=endX>0.f ? endX : W-8.f;
    if(titleStyle==1){
        const auto acc=darkScreen ? Col::darkAccent : Col::accent;
        juce::ColourGradient line(acc, x0, 0.f, acc.withAlpha(0.f), x1, 0.f, false);
        line.addColour(0.45, acc.withAlpha(0.33f));
        g.setGradientFill(Col::cb(line));
        g.fillRect(x0, y, x1-x0, 1.f);
    } else {
        const bool paper=Col::paper && !darkScreen;
        const auto tint=paper ? Col::textHi : juce::Colours::white;
        g.setColour(Col::cb(tint.withAlpha(0.05f)));
        g.fillRect(0.f, 0.f, W, y);
        g.setColour(Col::cb(tint.withAlpha(paper ? 0.22f : 0.16f)));
        g.fillRect(0.f, y, endX>0.f ? endX : W, 1.f);
    }
}

float Ui::titleEndBeforeRing(float cx, float cy, float r)
{
    const float dy=cy-kTitleLineY;
    if(dy>=r+2.f) return 0.f;
    return juce::jmax(40.f, cx-std::sqrt(juce::jmax(0.f, r*r-dy*dy))-6.f);
}

void Ui::drawCorrRing(juce::Graphics& g, float cx, float cy, float r, float corr, float height)
{
    const float pi=juce::MathConstants<float>::pi;
    const auto angle=[pi](float c){ return pi-juce::jlimit(-1.f, 1.f, c)*pi*0.5f; };   // 0 en haut, sens horaire : -1 à gauche, 0 en bas, +1 à droite
    auto stroke=[&](float from, float to, float width){
        juce::Path arc; arc.addCentredArc(cx, cy, r, r, 0.f, from, to, true);
        g.strokePath(arc, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    g.setColour(Col::cb(Col::light(Col::paper ? 0.18f : 0.14f)));
    stroke(pi*0.5f, pi*1.5f, 3.2f);

    if(corrStyle==2){
        g.setColour(Col::cb(Col::textMid));
        for(int k=-4; k<=4; ++k){
            const float a=angle((float)k*0.25f);
            const bool big=k%4==0;
            const float r0=r-(big ? 5.6f : 3.2f), r1=r+(big ? 5.6f : 3.2f);
            g.drawLine(cx+std::sin(a)*r0, cy-std::cos(a)*r0, cx+std::sin(a)*r1, cy-std::cos(a)*r1, big ? 1.3f : 0.8f);
        }
        g.setFont(Ui::iceland(7.5f));
        const juce::Rectangle<float> tag(0.f, 0.f, 22.f, 12.f);
        if(cy+r+20.f<height) g.drawText("0", tag.withCentre({ cx, cy+r+13.6f }), juce::Justification::centred, false);
        g.drawText("-1", tag.withPosition(cx-r+2.f, cy+7.f), juce::Justification::centredLeft, false);
        g.drawText("+1", tag.withPosition(cx+r-24.f, cy+7.f), juce::Justification::centredRight, false);
    }

    const auto col=corr>=0.f ? Col::accent.interpolatedWith(Col::ink(juce::Colour(0xFFFFD200)), 1.f-corr) : Col::ink(juce::Colour(0xFFFF5530));
    const float a=angle(corr);
    g.setColour(Col::cb(col));
    stroke(a-0.05f, a+0.05f, 6.4f);
}

void Ui::drawAxisLabels(juce::Graphics& g, const std::vector<AxisLabel>& labels, float y, float h, juce::Range<float> clipX, float gap)
{
    const auto font=g.getCurrentFont();
    std::vector<juce::Range<float>> used;
    for(int pass=0; pass<2; ++pass)
        for(const auto& l : labels){
            if(l.priority!=(pass==0)) continue;
            const float w=juce::GlyphArrangement::getStringWidth(font, l.text)+2.f;
            const juce::Range<float> r(l.x-w*0.5f, l.x+w*0.5f);
            if(r.getStart()<clipX.getStart() || r.getEnd()>clipX.getEnd()) continue;
            bool free=true;
            for(const auto& u : used) if(r.getStart()<u.getEnd()+gap && u.getStart()<r.getEnd()+gap){ free=false; break; }
            if(!free) continue;
            used.push_back(r);
            g.drawText(l.text, juce::Rectangle<float>(r.getStart(), y, w, h), juce::Justification::centredTop, false);
        }
}

namespace SpectroReadout {

void drawShadowedText(juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Colour c)
{
    g.setColour(Col::cb(Col::shade(0.65f)));
    g.drawText(t, r.translated(0.8f, 0.8f), j, false);
    g.setColour(Col::cb(c));
    g.drawText(t, r, j, false);
}

void drawFreqMarks(juce::Graphics& g, float topHz, std::function<bool(float, juce::Point<float>&)> posAt,
                   float labelH, juce::Rectangle<float> clip)
{
    struct Mark { float hz; const char* label; bool decade; };
    static const Mark marks[] = { {50.f,"50",false},{100.f,"100",true},{200.f,"200",false},{500.f,"500",false},
                                  {1000.f,"1k",true},{2000.f,"2k",false},{5000.f,"5k",false},{10000.f,"10k",true},
                                  {20000.f,"20k",false},{40000.f,"40k",false},{80000.f,"80k",false},{160000.f,"160k",false} };
    const auto font=g.getCurrentFont();
    std::vector<juce::Range<float>> used;
    for(int pass=0; pass<2; ++pass)
        for(const auto& m : marks){
            if(m.decade!=(pass==0) || m.hz>topHz*0.95f) continue;   // au-delà de 20 kHz seulement si l'axe y va
            juce::Point<float> at;
            if(!posAt(m.hz, at)) continue;
            const float x=at.x, y=at.y;
            const float w=juce::GlyphArrangement::getStringWidth(font, m.label)+2.f;
            const juce::Range<float> r(x-w*0.5f, x+w*0.5f);
            if(r.getStart()<clip.getX() || r.getEnd()>clip.getRight() || y<clip.getY() || y+labelH>clip.getBottom()) continue;
            bool free=true;
            for(const auto& u : used) if(r.getStart()<u.getEnd()+5.f && u.getStart()<r.getEnd()+5.f){ free=false; break; }
            if(!free) continue;
            used.push_back(r);
            drawShadowedText(g, m.label, { r.getStart()-1.f, y, w+2.f, labelH }, juce::Justification::centredTop, Col::textMid.withAlpha(0.9f));
        }
}

juce::String formatHz(float hz)
{
    return hz<100.f   ? juce::String(hz,1)+" Hz"
         : hz<1000.f  ? juce::String(juce::roundToInt(hz))+" Hz"
         : hz<10000.f ? juce::String(hz*0.001f,2)+" kHz"
                      : juce::String(hz*0.001f,1)+" kHz";
}

static void bubbleTexts(float hz, float db, float ageSec, juce::String& f, juce::String& a, juce::String& t)
{
    f = formatHz(hz);
    a = db<=-99.9f ? juce::String(juce::CharPointer_UTF8("\xe2\x89\xa4 -100 dB")) : juce::String(db,1)+" dB";
    t = ageSec<=0.02f ? juce::String("LIVE") : "-"+juce::String(ageSec,2)+" s";
}

void draw(juce::Graphics& g, juce::Rectangle<float> area, juce::Point<float> at,
          float hz, float db, float ageSec)
{
    juce::String f, a, t;
    bubbleTexts(hz, db, ageSec, f, a, t);
    drawLines(g, area, at, f, a, t);
}

// place de la bulle : à droite et au-dessus du point, retournée près des bords
static juce::Rectangle<float> bubbleBox(juce::Rectangle<float> area, juce::Point<float> at,
                                        const juce::String& f, const juce::String& a, const juce::String& t)
{
    const auto fBig=Ui::iceland(13.f), fSmall=Ui::iceland(10.5f);
    const float tw=juce::jmax(juce::GlyphArrangement::getStringWidth(fBig, f),
                              juce::GlyphArrangement::getStringWidth(fBig, a),
                              juce::GlyphArrangement::getStringWidth(fSmall, t));
    const float bw=tw+16.f, bh=fBig.getHeight()*2.f+fSmall.getHeight()+10.f;
    float x=at.x+14.f, y=at.y-bh-10.f;
    if(x+bw>area.getRight()-4.f)  x=at.x-14.f-bw;
    if(y<area.getY()+20.f)        y=at.y+14.f;
    x=juce::jlimit(area.getX()+4.f, juce::jmax(area.getX()+4.f, area.getRight()-bw-4.f), x);
    y=juce::jlimit(area.getY()+4.f, juce::jmax(area.getY()+4.f, area.getBottom()-bh-4.f), y);
    return { x, y, bw, bh };
}

juce::Image renderBubble(juce::Rectangle<float> area, juce::Point<float> at,
                         float hz, float db, float ageSec, float scale, juce::Rectangle<float>& box)
{
    juce::String f, a, t;
    bubbleTexts(hz, db, ageSec, f, a, t);
    box=bubbleBox(area, at, f, a, t);
    juce::Image img(juce::Image::ARGB, juce::jmax(1, (int)std::ceil(box.getWidth()*scale)),
                    juce::jmax(1, (int)std::ceil(box.getHeight()*scale)), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.addTransform(juce::AffineTransform::translation(-box.getX(), -box.getY()).scaled(scale));
    drawLines(g, area, at, f, a, t);
    return img;
}

juce::Image renderBubbleText(juce::Rectangle<float> area, juce::Point<float> at, const juce::String& line1,
                             float db, float ageSec, float scale, juce::Rectangle<float>& box)
{
    juce::String f, a, t;
    bubbleTexts(1000.f, db, ageSec, f, a, t);
    f=line1;
    box=bubbleBox(area, at, f, a, t);
    juce::Image img(juce::Image::ARGB, juce::jmax(1, (int)std::ceil(box.getWidth()*scale)),
                    juce::jmax(1, (int)std::ceil(box.getHeight()*scale)), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.addTransform(juce::AffineTransform::translation(-box.getX(), -box.getY()).scaled(scale));
    drawLines(g, area, at, f, a, t);
    return img;
}

void drawLines(juce::Graphics& g, juce::Rectangle<float> area, juce::Point<float> at,
               const juce::String& f, const juce::String& a, const juce::String& t)
{
    const auto fBig=Ui::iceland(13.f), fSmall=Ui::iceland(10.5f);
    const float lineBig=fBig.getHeight(), lineSmall=fSmall.getHeight();
    const juce::Rectangle<float> box=bubbleBox(area, at, f, a, t);

    g.setColour(Col::cb(Col::pick(juce::Colours::black.withAlpha(0.72f), juce::Colours::white.withAlpha(0.92f))));
    g.fillRoundedRectangle(box, 5.f);
    g.setColour(Col::cb(Col::accent.withAlpha(0.7f)));
    g.drawRoundedRectangle(box.reduced(0.5f), 5.f, 1.f);

    auto r=box.reduced(8.f, 5.f);
    g.setFont(fBig);   g.setColour(Col::cb(Col::textHi));
    g.drawText(f, r.removeFromTop(lineBig), juce::Justification::left, false);
    g.setColour(Col::cb(Col::accent));
    g.drawText(a, r.removeFromTop(lineBig), juce::Justification::left, false);
    g.setFont(fSmall); g.setColour(Col::cb(Col::textMid));
    g.drawText(t, r.removeFromTop(lineSmall), juce::Justification::left, false);
}
}

//==============================================================================
// Neu — châssis neumorphique
//==============================================================================
namespace Neu {
void apply(bool lightTint, bool contrast, bool slate, bool paperScreens)
{
    light = lightTint;
    highContrast = contrast;
    Col::paper = light && paperScreens;   // palette relue par Theme::applyCustom()
    if(!light && slate){
        // ardoise bleutée de la maquette de Sunny (plaque, cartes, creux)
        surface     = juce::Colour(0xFF2A3240);
        frame       = juce::Colour(0xFF20262F);
        well        = juce::Colour(0xFF141A22);
        bezel       = juce::Colour(0xFF111417);
        shadowDark  = juce::Colours::black.withAlpha(0.62f);
        shadowLight = juce::Colours::white.withAlpha(0.075f);
        text        = juce::Colour(0xFFDDE3EA);
        textDim     = juce::Colour(0xFF8D99A8);
    } else if(light){
        surface     = juce::Colour(0xFFE2E7EE);
        frame       = juce::Colour(0xFFD4DBE4);
        well        = juce::Colour(0xFFC8D0DB);
        bezel       = juce::Colour(0xFF2A3136);
        shadowDark  = juce::Colour(0xFFA3B1C6).withAlpha(0.90f);
        shadowLight = juce::Colours::white.withAlpha(0.95f);
        text        = juce::Colour(0xFF353E4B);
        textDim     = juce::Colour(0xFF6F7A8B);
    } else {
        surface     = juce::Colour(0xFF262A30);
        frame       = juce::Colour(0xFF1D2025);
        well        = juce::Colour(0xFF15181C);
        bezel       = juce::Colour(0xFF111417);
        shadowDark  = juce::Colours::black.withAlpha(0.62f);
        shadowLight = juce::Colours::white.withAlpha(0.075f);
        text        = juce::Colour(0xFFD9DFE7);
        textDim     = juce::Colour(0xFF8B95A3);
    }
    if(highContrast){
        // reliefs plus marqués, textes plus francs
        shadowDark  = shadowDark.withAlpha(1.0f);
        shadowLight = shadowLight.withAlpha(light ? 1.0f : 0.16f);
        text        = light ? juce::Colour(0xFF111720) : juce::Colours::white;
        textDim     = light ? juce::Colour(0xFF3E4857) : juce::Colour(0xFFC3CAD4);
    }
}

juce::Colour accentInk()
{
    return light ? Col::accent.darker(0.9f) : Col::accent;
}

void drawRaised(juce::Graphics& g, juce::Rectangle<float> r, float radius, float depth)
{
    juce::Path p; p.addRoundedRectangle(r, radius);
    const int blur=juce::jmax(2, juce::roundToInt(depth*2.4f));
    const int off =juce::jmax(1, juce::roundToInt(depth));
    FastShadow::draw (g, juce::DropShadow (shadowDark,  blur, { off,  off}), p);
    FastShadow::draw (g, juce::DropShadow (shadowLight, blur, {-off, -off}), p);
    // face : à peine plus claire côté lumière (haut-gauche)
    juce::ColourGradient face(surface.brighter(light ? 0.015f : 0.05f), r.getX(), r.getY(),
                              surface.darker  (light ? 0.025f : 0.07f), r.getRight(), r.getBottom(), false);
    g.setGradientFill(Col::cb(face)); g.fillPath(p);
    if(highContrast){   // contour net autour de chaque relief
        g.setColour(Col::cb(light ? juce::Colours::black.withAlpha(0.22f) : juce::Colours::white.withAlpha(0.14f)));
        g.strokePath(p, juce::PathStrokeType(1.f));
    }
}

void drawInset(juce::Graphics& g, juce::Rectangle<float> r, float radius, float depth)
{
    juce::Path p; p.addRoundedRectangle(r, radius);
    g.setColour(Col::cb(well)); g.fillPath(p);
    // ombres internes : celles d'un cadre qui entoure le creux, limitées au creux
    juce::Path ring; ring.addRectangle(r.expanded(depth*6.f)); ring.addRoundedRectangle(r, radius);
    ring.setUsingNonZeroWinding(false);
    const int blur=juce::jmax(2, juce::roundToInt(depth*2.4f));
    const int off =juce::jmax(1, juce::roundToInt(depth));
    g.saveState();
    g.reduceClipRegion(p);
    FastShadow::draw (g, juce::DropShadow (shadowDark,  blur, { off,  off}), ring);
    FastShadow::draw (g, juce::DropShadow (shadowLight, blur, {-off, -off}), ring);
    g.restoreState();
}

// Rayon extérieur de la lunette : les modules sont des rectangles (coins arrondis
// par-dessus via drawScreenGlass) ; avec screenRadius+bezelW (16 px), le coin du
// rectangle sortait d'un pixel hors de la courbe extérieure. Le coin reste
// dedans tant que (R - bezelW)·√2 < R, soit R < 3,41·bezelW : on garde une marge.
static float bezelOuterRadius() { return juce::jmin(screenRadius+bezelW, bezelW*3.1f); }
// anneau autour d'un écran Papier : la carte, un ton plus bas
static juce::Colour paperBezel() { return surface.darker(0.05f); }

void drawBezel(juce::Graphics& g, juce::Rectangle<float> s)
{
    const auto o=s.expanded(bezelW);
    const float R=bezelOuterRadius();
    juce::Path p; p.addRoundedRectangle(o, R);
    if(Col::paper){
        // écran Papier : pas de lunette sombre, l'écran est creusé dans la carte
        // (anneau à peine plus foncé que la carte, filet gris-bleu net)
        g.setColour(Col::cb(paperBezel())); g.fillPath(p);
        g.setColour(Col::cb(juce::Colour(0xFFB4BFCC)));
        g.drawRoundedRectangle(o.reduced(0.5f), R-0.5f, 1.f);
        return;
    }
    g.setColour(Col::cb(bezel)); g.fillPath(p);
    // la lunette s'enfonce dans la carte : filet sombre net sur son bord extérieur
    // (une ombre floue assombrissait tout l'anneau, et les coins de l'écran,
    // peints à la couleur pure par drawScreenGlass, ressortaient en petits angles clairs)
    g.setColour(Col::cb(juce::Colours::black.withAlpha(light ? 0.45f : 0.6f)));
    g.drawRoundedRectangle(o.reduced(0.5f), R-0.5f, 1.f);
    juce::ColourGradient lip(juce::Colours::transparentWhite, o.getX(), o.getY(),
                             shadowLight.withMultipliedAlpha(light ? 0.9f : 1.f), o.getX(), o.getBottom(), false);
    g.setGradientFill(Col::cb(lip));
    g.drawRoundedRectangle(o.expanded(0.5f), R+0.5f, 1.f);
}

// creux des écrans Papier, mis en cache (voir drawScreenGlass)
static juce::Image paperRecessImage(float w, float h, float k)
{
    struct Entry { int w, h, k100; juce::Image img; };
    static std::mutex m;
    static std::vector<Entry> cache;
    const int iw=juce::roundToInt(w), ih=juce::roundToInt(h), k100=juce::roundToInt(k*100.f);
    if(iw<4 || ih<4) return {};
    const std::lock_guard<std::mutex> lock(m);
    for(auto& e : cache) if(e.w==iw && e.h==ih && e.k100==k100) return e.img;
    juce::Image img(juce::Image::ARGB, juce::jmax(1, juce::roundToInt((float)iw*k)), juce::jmax(1, juce::roundToInt((float)ih*k)), true, juce::SoftwareImageType());
    {
        juce::Graphics gi(img);
        gi.addTransform(juce::AffineTransform::scale(k));
        const juce::Rectangle<float> r(0.f, 0.f, (float)iw, (float)ih);
        juce::Path glass; glass.addRoundedRectangle(r, screenRadius);
        juce::Path ring; ring.addRectangle(r.expanded(24.f)); ring.addRoundedRectangle(r, screenRadius);
        ring.setUsingNonZeroWinding(false);
        gi.reduceClipRegion(glass);
        FastShadow::draw (gi, juce::DropShadow (juce::Colour(0xFF283C5A).withAlpha(0.20f), 9, { 3,  3}), ring);
        FastShadow::draw (gi, juce::DropShadow (juce::Colours::white.withAlpha(0.85f),     7, {-2, -2}), ring);
    }
    if(cache.size()>=12) cache.erase(cache.begin());   // tailles d'écran d'avant (redimensionnements)
    cache.push_back({ iw, ih, k100, img });
    return img;
}

void drawScreenGlass(juce::Graphics& g, juce::Rectangle<float> s, bool darkScreen)
{
    // coins : les modules peignent des rectangles, la lunette les arrondit
    juce::Path caps; caps.addRectangle(s); caps.addRoundedRectangle(s, screenRadius);
    caps.setUsingNonZeroWinding(false);
    juce::Path glass; glass.addRoundedRectangle(s, screenRadius);
    if(Col::paper){
        // écran Papier creusé : ombre interne en haut à gauche, lumière en bas
        // à droite, filet net ; pas de reflet
        g.setColour(Col::cb(paperBezel())); g.fillPath(caps);
        if(darkScreen){   // le même creux, sans halo blanc sur un écran sombre
            g.setColour(Col::cb(juce::Colours::black.withAlpha(0.55f)));
            g.drawRoundedRectangle(s.reduced(0.5f), screenRadius, 1.f);
            return;
        }
        // Creux (deux ombres floues) calculé une fois par taille et par échelle,
        // puis recollé (v1.81.59). Recalculé à chaque repeint, il coûtait des
        // dizaines de ms sur un grand écran : les modules GPU en thème clair
        // bloquaient l'interface (glisser un spectrogramme détaché : 6 i/s).
        const float k=juce::jlimit(1.f, 4.f, (float)g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto img=paperRecessImage(s.getWidth(), s.getHeight(), k);
        if(img.isValid())
            g.drawImage(img, s, juce::RectanglePlacement::stretchToFit);
        g.setColour(Col::cb(juce::Colour(0xFFC3CCD7)));
        g.drawRoundedRectangle(s.reduced(0.5f), screenRadius, 1.f);
        return;
    }
    g.setColour(Col::cb(bezel)); g.fillPath(caps);
    // bord de la vitre : filet sombre tout autour + léger reflet en haut
    g.setColour(Col::cb(juce::Colours::black.withAlpha(0.55f)));
    g.drawRoundedRectangle(s.reduced(0.5f), screenRadius, 1.f);
    g.saveState();
    g.reduceClipRegion(glass);
    juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.07f), s.getX(), s.getY(),
                               juce::Colours::transparentWhite, s.getX(), s.getY()+10.f, false);
    g.setGradientFill(Col::cb(sheen));
    g.fillRect(s.withHeight(10.f));
    g.restoreState();
}
}


//==============================================================================
// BandAxis — axe des bandes du Corrélateur et du Panorama (même principe que
// le Spectrum) : log calé sur les BORDS des bandes extrêmes (elles ne sont
// plus coupées par le cadre), colonnes de largeur égale calées au pixel.
//==============================================================================
namespace {
struct BandAxis
{
    BandAxis(const float* F, int N, float xStart, float width)
        : x0(xStart), w(width), n(juce::jmax(1, N))
    {
        const float half=N>1 ? (std::log10(F[N-1])-std::log10(F[0]))/(float)(N-1)*0.5f : 0.15f;
        logMin=std::log10(F[0])-half;
        logMax=std::log10(F[juce::jmax(0, N-1)])+half;
    }
    float freqToX(float f) const { return x0+(std::log10(juce::jmax(1.f, f))-logMin)/(logMax-logMin)*w; }
    float colX(int i) const      { return std::round(x0+(float)i*w/(float)n); }
    float colW(int i) const      { const float cw=w/(float)n; return juce::jmax(1.f, colX(i+1)-colX(i)-(cw>=10.f ? 2.f : 1.f)); }
    int   bandAt(float px) const { return juce::jlimit(0, n-1, (int)std::floor((px-x0)/w*(float)n)); }
    float x0, w, logMin { 0.f }, logMax { 1.f };
    int   n;
};
}

//==============================================================================
// Spec3D — style "Blocks 3D" du Spectrum
//==============================================================================
// Intensité des couleurs (v1.81.60) : même formule que la passe GPU
// (GpuModule.cpp, kVividFS). Gris, noir et blanc rendus tels quels.
// ── Mode daltonien (v1.81.81) ───────────────────────────────────────────────
// Simulation de Machado (2009, sévérité 1) puis daltonisation (Fidaner) :
// c' = c + S·(c − Sim·c), avec S qui reporte l'erreur rouge sur le vert et le
// bleu. Le tout tient dans une matrice : (I + S·(I − Sim)).
void Col::cvdMatrix(int mode, float m[9])
{
    static const float sim[3][9]={
        { 0.367322f,0.860646f,-0.227968f, 0.280085f,0.672501f,0.047413f, -0.011820f,0.042940f,0.968881f },   // deutéranopie
        { 0.152286f,1.052583f,-0.204868f, 0.114503f,0.786281f,0.099216f, -0.003882f,-0.048116f,1.051998f },  // protanopie
        { 1.255528f,-0.076749f,-0.178779f, -0.078411f,0.930809f,0.147602f, 0.004733f,0.691367f,0.303900f }   // tritanopie
    };
    const int k=juce::jlimit(0, 2, mode-kCvdDeut);
    float e[9];   // I − Sim
    for(int i=0;i<9;++i) e[i]=((i%4)==0 ? 1.f : 0.f)-sim[k][i];
    static const float S[9]={ 0.f,0.f,0.f, 0.7f,1.f,0.f, 0.7f,0.f,1.f };
    for(int r=0;r<3;++r) for(int c=0;c<3;++c){
        float v=(r==c ? 1.f : 0.f);
        for(int j=0;j<3;++j) v+=S[r*3+j]*e[j*3+c];
        m[r*3+c]=v;
    }
}

namespace {
    // rouge-vert : teinte d'origine → nouvelle teinte (degrés), interpolée.
    // Même table que la passe GPU (GpuModule.cpp, kCvdHue)
    constexpr float kHueMap[][2]={ {0,22},{20,30},{45,48},{60,56},{90,190},{120,205},{150,200},{170,192},
                                    {190,192},{220,222},{270,270},{300,300},{330,345},{360,382} };
    float remapHue(float h)
    {
        for(size_t i=0;i+1<std::size(kHueMap);++i){
            const float a=kHueMap[i][0], A=kHueMap[i][1], b=kHueMap[i+1][0], B=kHueMap[i+1][1];
            if(h>=a && h<=b) return std::fmod(A+(B-A)*(h-a)/(b-a), 360.f);
        }
        return h;
    }
}

juce::Colour Col::cvdApply(int mode, juce::Colour c)
{
    float r=c.getFloatRed(), g=c.getFloatGreen(), b=c.getFloatBlue();
    const float mx=juce::jmax(r, g, b), mn=juce::jmin(r, g, b);
    if(mx-mn<0.004f) return c;   // gris, noir, blanc
    if(mode==kCvdRemap){
        const float d=mx-mn, s=d/mx;
        if(s<0.04f) return c;
        float h;
        if(mx==r)      h=std::fmod((g-b)/d, 6.f);
        else if(mx==g) h=(b-r)/d+2.f;
        else           h=(r-g)/d+4.f;
        h*=60.f; if(h<0.f) h+=360.f;
        h=remapHue(h);
        const float cc=mx*s, x=cc*(1.f-std::abs(std::fmod(h/60.f, 2.f)-1.f)), m0=mx-cc;
        float R=0, G=0, B=0;
        if(h<60)       { R=cc; G=x; }
        else if(h<120) { R=x; G=cc; }
        else if(h<180) { G=cc; B=x; }
        else if(h<240) { G=x; B=cc; }
        else if(h<300) { R=x; B=cc; }
        else           { R=cc; B=x; }
        return juce::Colour::fromFloatRGBA(R+m0, G+m0, B+m0, c.getFloatAlpha());
    }
    float m[9]; cvdMatrix(mode, m);
    auto k=[](float x){ return juce::jlimit(0.f, 1.f, x); };
    return juce::Colour::fromFloatRGBA(k(m[0]*r+m[1]*g+m[2]*b), k(m[3]*r+m[4]*g+m[5]*b), k(m[6]*r+m[7]*g+m[8]*b), c.getFloatAlpha());
}

juce::ColourGradient Col::cb(juce::ColourGradient grad)
{
    if(cvd.load()==kCvdOff) return grad;
    for(int i=0; i<grad.getNumColours(); ++i) grad.setColour(i, cb(grad.getColour(i)));
    return grad;
}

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

juce::ColourGradient Col::viv(juce::ColourGradient grad)
{
    if(vivid.load()<=0) return grad;
    for(int i=0; i<grad.getNumColours(); ++i) grad.setColour(i, viv(grad.getColour(i)));
    return grad;
}

namespace Spec3D {
float depthFor(float slotW) { return juce::jlimit(2.f, 10.f, slotW*0.32f); }

juce::ColourGradient levelGradient(float plotTop, float plotBottom)
{
    // mêmes couleurs que le Classic, mais opaques en bas : les blocs restent
    // pleins même à bas niveau
    juce::ColourGradient g(Col::ink(juce::Colour(0xFFFF1500)).withAlpha(0.95f), 0.f, plotTop,
                           juce::Colour(0xFF00C88C).withAlpha(0.60f), 0.f, plotBottom, false);
    g.addColour(0.12, Col::ink(juce::Colour(0xFFFF6600)).withAlpha(0.93f));
    g.addColour(0.28, Col::ink(juce::Colour(0xFFFFD200)).withAlpha(0.90f));
    g.addColour(0.52, Col::ink(juce::Colour(0xFF00FF55)).withAlpha(0.86f));
    g.addColour(0.78, Col::ink(juce::Colour(0xFF00FFB2)).withAlpha(0.80f));
    return g;
}

void drawSocle(juce::Graphics& g, juce::Rectangle<float> slot)
{
    const float d=depthFor(slot.getWidth()), dy=d*0.7f;
    const float fw=juce::jmax(1.f, slot.getWidth()-d), x=slot.getX(), b=slot.getBottom();
    juce::Path top;
    top.startNewSubPath(x, b); top.lineTo(x+d, b-dy); top.lineTo(x+fw+d, b-dy); top.lineTo(x+fw, b); top.closeSubPath();
    g.setColour(Col::cb(Col::viv(Col::grid.withAlpha(0.8f)))); g.fillPath(top);
}

void drawBlock(juce::Graphics& g, juce::Rectangle<float> slot, float top, juce::Colour topCol,
               const juce::ColourGradient& front, const juce::ColourGradient& side,
               float peakY, juce::Colour peakCol)
{
    const float d=depthFor(slot.getWidth()), dy=d*0.7f;
    const float fw=juce::jmax(1.f, slot.getWidth()-d), x=slot.getX(), bottom=slot.getBottom();
    const float h=bottom-top;
    if(h>0.5f){
        // face avant : dégradé de niveau + lumière sur le tiers gauche
        g.setGradientFill(Col::cb(Col::viv(front))); g.fillRect(x, top, fw, h);
        g.setColour(Col::cb(Col::viv(juce::Colours::white.withAlpha(0.12f)))); g.fillRect(x, top, fw*0.35f, h);
        // flanc : même dégradé (décalé), assombri
        juce::Path sideP;
        sideP.startNewSubPath(x+fw, top); sideP.lineTo(x+fw+d, top-dy); sideP.lineTo(x+fw+d, bottom-dy);
        sideP.lineTo(x+fw, bottom); sideP.closeSubPath();
        g.setGradientFill(Col::cb(Col::viv(side))); g.fillPath(sideP);
        g.setColour(Col::cb(Col::viv(juce::Colours::black.withAlpha(0.5f)))); g.fillPath(sideP);
        // dessus : couleur du niveau atteint, éclairée
        juce::Path topP;
        topP.startNewSubPath(x, top); topP.lineTo(x+d, top-dy); topP.lineTo(x+fw+d, top-dy); topP.lineTo(x+fw, top);
        topP.closeSubPath();
        g.setColour(Col::cb(Col::viv(topCol.interpolatedWith(juce::Colours::white, 0.35f)))); g.fillPath(topP);
        // arête avant gauche
        g.setColour(Col::cb(Col::viv(juce::Colours::white.withAlpha(0.35f)))); g.fillRect(x, top, 1.f, h);
    }
    if(peakY>=0.f){
        // crête : fine dalle flottante avec son dessus
        const float py=peakY-1.5f;
        g.setColour(Col::cb(Col::viv(peakCol))); g.fillRect(x, py, fw, 2.5f);
        juce::Path pt;
        pt.startNewSubPath(x, py); pt.lineTo(x+d, py-dy); pt.lineTo(x+fw+d, py-dy); pt.lineTo(x+fw, py); pt.closeSubPath();
        g.setColour(Col::cb(Col::viv(peakCol.interpolatedWith(juce::Colours::white, 0.4f)))); g.fillPath(pt);
    }
}
}

//==============================================================================
// NeuAnimButton — bouton animé de la barre de contrôles
//==============================================================================
void NeuAnimButton::mouseDown(const juce::MouseEvent& e)
{
    ripplePos=e.position; ripple=0.f;   // onde au point de clic
    kick();
    juce::TextButton::mouseDown(e);
}

void NeuAnimButton::timerCallback()
{
    constexpr float dt=1.f/60.f;
    const bool on=getToggleState(), down=isDown(), over=isOver();
    // ressort légèrement sous-amorti : petit rebond en fin de course
    const float target=(on||down) ? 1.f : 0.f;
    constexpr float k=520.f, c=26.f;
    pressVel+=((target-press)*k-pressVel*c)*dt;
    press+=pressVel*dt;
    hover+=((over ? 1.f : 0.f)-hover)*0.22f;
    glow +=((on   ? 1.f : 0.f)-glow )*0.16f;
    if(ripple>=0.f){ ripple+=dt/0.45f; if(ripple>=1.f) ripple=-1.f; }

    const bool settled=std::abs(target-press)<0.002f && std::abs(pressVel)<0.01f
                    && std::abs((over ? 1.f : 0.f)-hover)<0.01f && std::abs((on ? 1.f : 0.f)-glow)<0.01f
                    && ripple<0.f;
    if(settled){
        press=target; pressVel=0.f; hover=over ? 1.f : 0.f; glow=on ? 1.f : 0.f;
        stopTimer();
    }
    repaint();
}

// Symbole marche/arrêt (cercle ouvert en haut + trait), centre c, rayon rad
static juce::Path powerGlyph(juce::Point<float> c, float rad)
{
    juce::Path p;
    p.addCentredArc(c.x, c.y, rad, rad, 0.f, juce::degreesToRadians(38.f), juce::degreesToRadians(322.f), true);
    p.startNewSubPath(c.x, c.y-rad*1.18f);
    p.lineTo(c.x, c.y-rad*0.28f);
    return p;
}

void NeuAnimButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const bool on=getToggleState();
    if(!initialised){
        initialised=true;
        press=(on||down) ? 1.f : 0.f; glow=on ? 1.f : 0.f; hover=over ? 1.f : 0.f;
    }
    // tout changement d'état (clic, survol, bascule par programme) relance l'animation
    if(std::abs(((on||down) ? 1.f : 0.f)-press)>0.002f || std::abs((on ? 1.f : 0.f)-glow)>0.01f
       || std::abs((over ? 1.f : 0.f)-hover)>0.01f)
        kick();

    // marge réservée dans les bounds pour le relief (pas de dessin hors limites)
    const auto r=getLocalBounds().toFloat().reduced(reliefMargin>=0.f ? reliefMargin : arrowDir!=0 ? 1.5f : 2.5f);
    const float rad=juce::jmin(r.getHeight()*0.5f, 9.f);
    juce::Path shape; shape.addRoundedRectangle(r, rad);
    const float raised=juce::jlimit(0.f, 1.f, 1.f-press);
    const float sunk  =juce::jlimit(0.f, 1.f, press);

    // relief extérieur : s'efface en s'enfonçant, se soulève au survol
    if(raised>0.01f){
        const float depth=1.6f+hover*0.9f;
        const int blur=juce::roundToInt(depth*2.4f), off=juce::jmax(1, juce::roundToInt(depth));
        FastShadow::draw (g, juce::DropShadow (Neu::shadowDark .withMultipliedAlpha(raised), blur, { off,  off}), shape);
        FastShadow::draw (g, juce::DropShadow (Neu::shadowLight.withMultipliedAlpha(raised), blur, {-off, -off}), shape);
    }
    g.setColour(Col::cb(Neu::surface.interpolatedWith(Neu::well, sunk*0.75f)));
    g.fillPath(shape);

    // ombres internes quand il est enfoncé
    if(sunk>0.01f){
        juce::Path ring; ring.addRectangle(r.expanded(10.f)); ring.addRoundedRectangle(r, rad);
        ring.setUsingNonZeroWinding(false);
        g.saveState(); g.reduceClipRegion(shape);
        FastShadow::draw (g, juce::DropShadow (Neu::shadowDark .withMultipliedAlpha(sunk), 4, { 2,  2}), ring);
        FastShadow::draw (g, juce::DropShadow (Neu::shadowLight.withMultipliedAlpha(sunk), 4, {-2, -2}), ring);
        g.restoreState();
    }

    const auto acc=Neu::accentInk();
    if(glow>0.01f){
        // lueur d'accent qui monte du bas + barre lumineuse ouverte depuis le centre
        g.saveState(); g.reduceClipRegion(shape);
        juce::ColourGradient lg(acc.withAlpha(0.22f*glow), r.getCentreX(), r.getBottom(),
                                acc.withAlpha(0.f), r.getCentreX(), r.getY(), false);
        g.setGradientFill(Col::cb(lg)); g.fillRect(r);
        g.restoreState();
        const auto bar=juce::Rectangle<float>(r.getWidth()*0.46f*glow, 2.f).withCentre({r.getCentreX(), r.getBottom()-4.f});
        g.setColour(Col::cb(acc.withAlpha(0.35f*glow))); g.fillRoundedRectangle(bar.expanded(2.f, 1.5f), 2.f);
        g.setColour(Col::cb(acc.withAlpha(glow)));       g.fillRoundedRectangle(bar, 1.f);
    }
    if(ripple>=0.f){
        // onde qui s'étend depuis le point de clic et s'éteint
        const float rr=std::hypot(r.getWidth(), r.getHeight())*(0.15f+0.85f*ripple);
        g.saveState(); g.reduceClipRegion(shape);
        g.setColour(Col::cb(acc.withAlpha(0.35f*(1.f-ripple))));
        g.fillEllipse(ripplePos.x-rr, ripplePos.y-rr, rr*2.f, rr*2.f);
        g.restoreState();
    }

    // texte : descend d'un pixel en s'enfonçant, vire à l'accent quand actif
    g.setColour(Col::cb(Neu::text.withAlpha(0.85f).interpolatedWith(acc, glow)));
    if(arrowDir==2){
        // marche/arrêt : accent quand les mesures tournent, rouge à l'arrêt
        const float pr=juce::jmin(r.getWidth(), r.getHeight())*0.25f;
        const auto c=r.getCentre().translated(0.f, pr*0.1f+sunk*0.6f);
        if(! on) g.setColour(Col::cb(juce::Colour(0xFFFF5A52)));
        g.strokePath(powerGlyph(c, pr), juce::PathStrokeType(juce::jmax(1.6f, pr*0.26f), juce::PathStrokeType::curved,
                                                              juce::PathStrokeType::rounded));
        return;
    }
    if(arrowDir!=0){
        // flèche pleine centrée, à la place du texte (suit l'enfoncement)
        const float h=juce::jmin(r.getHeight()*0.48f, r.getWidth()*0.32f), w=h*1.7f;
        const auto c=r.getCentre().translated(0.f, sunk*0.6f);
        juce::Path tri;
        if(arrowDir>0) tri.addTriangle(c.x-w*0.5f, c.y+h*0.5f, c.x+w*0.5f, c.y+h*0.5f, c.x, c.y-h*0.5f);
        else           tri.addTriangle(c.x-w*0.5f, c.y-h*0.5f, c.x+w*0.5f, c.y-h*0.5f, c.x, c.y+h*0.5f);
        g.fillPath(tri);
        return;
    }
    const int textLen=juce::jmax(1, getButtonText().length());
    const float maxFsByW=(r.getWidth()-1.f)/((float)textLen*0.62f);
    const float fs=juce::jlimit(7.f, 15.f*Ui::textScale, juce::jmin((r.getHeight()+5.f)*0.5f*Ui::textScale, maxFsByW));
    g.setFont(Ui::icelandAbs(fs));   // taille ajustée à la largeur, déjà à l'échelle
    g.drawText(getButtonText(), getLocalBounds().toFloat().translated(0.f, sunk-glow), juce::Justification::centred);
}

//==============================================================================
namespace
{
    constexpr int kWindowBarH = 22;

    struct WindowBarButton final : public juce::Button
    {
        explicit WindowBarButton(int t) : juce::Button("window"), type(t) {}

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto r=getLocalBounds().toFloat();
            const bool close=type==juce::DocumentWindow::closeButton;
            if(over || down){
                g.setColour(Col::cb(close ? juce::Colour(0xffd9443f).withAlpha(down ? 0.8f : 1.f)
                                  : Neu::text.withAlpha(down ? 0.2f : 0.1f)));
                g.fillRoundedRectangle(r.reduced(1.f), 4.f);
            }
            g.setColour(Col::cb(close && (over || down) ? juce::Colours::white : Neu::text.withAlpha(0.8f)));
            const auto c=r.getCentre();
            const float a=4.f, t=1.2f;
            if(type==juce::DocumentWindow::minimiseButton)
                g.drawLine(c.x-a, c.y, c.x+a, c.y, t);
            else if(close){
                g.drawLine(c.x-a, c.y-a, c.x+a, c.y+a, t);
                g.drawLine(c.x-a, c.y+a, c.x+a, c.y-a, t);
            } else if((bool)getProperties()["fullScreen"]){
                // module détaché : quatre coins vers l'extérieur (plein écran), vers l'intérieur pour en sortir
                const float len=2.8f;
                for(float sx : { -1.f, 1.f })
                    for(float sy : { -1.f, 1.f }){
                        if(! getToggleState()){
                            const juce::Point<float> p(c.x+sx*a, c.y+sy*a);
                            g.drawLine(p.x, p.y, p.x-sx*len, p.y, t); g.drawLine(p.x, p.y, p.x, p.y-sy*len, t);
                        } else {
                            const juce::Point<float> p(c.x+sx*a*0.35f, c.y+sy*a*0.35f);
                            g.drawLine(p.x, p.y, p.x+sx*len, p.y, t); g.drawLine(p.x, p.y, p.x, p.y+sy*len, t);
                        }
                    }
            } else if(getToggleState()){   // fenêtre agrandie : restaurer
                g.drawRect(juce::Rectangle<float>(a*1.6f, a*1.6f).withCentre({ c.x-1.5f, c.y+1.5f }), t);
                g.drawLine(c.x-a+2.5f, c.y-a, c.x+a, c.y-a, t);
                g.drawLine(c.x+a, c.y-a, c.x+a, c.y+a-2.5f, t);
            } else
                g.drawRect(juce::Rectangle<float>(a*2.f, a*2.f).withCentre(c), t);
        }

        int type;
    };
}

juce::ColourGradient Neu::plateFace(juce::Rectangle<float> r)
{
    return juce::ColourGradient(surface.brighter(light ? 0.02f : 0.04f), r.getX(), r.getY(),
                                surface.darker  (light ? 0.03f : 0.06f), r.getRight(), r.getBottom(), false);
}


juce::Colour Col::paperHeat(float t)
{
    static const juce::uint8 stops[8][3] = {
        {236,241,245},{170,222,205},{45,179,138},{140,198,63},{241,194,50},{240,138,44},{224,65,47},{150,24,44} };
    t=juce::jlimit(0.f,1.f,t)*7.f;
    const int i=juce::jmin(6,(int)t);
    const float f=t-(float)i;
    auto mix=[&](int c){ return (juce::uint8)juce::roundToInt((float)stops[i][c]+((float)stops[i+1][c]-(float)stops[i][c])*f); };
    return juce::Colour(mix(0),mix(1),mix(2));
}

//==============================================================================
// ReleaseFader
//==============================================================================
void ReleaseFader::paint(juce::Graphics& g)
{
    // Style A "rail intégré à l'écran" (preview validée) : pas de support, un
    // rail fin translucide directement sur l'écran du module, remplissage
    // d'accent lumineux depuis le bas, petit curseur clair (plus grand au
    // survol, lueur renforcée pendant le glisser).
    const int W=getWidth(), H=getHeight();
    const auto acc=darkScreen ? Col::darkAccent : Col::accent;
    const auto mid=darkScreen ? Col::darkTextMid : Col::textMid;
    const bool paper=Col::paper && !darkScreen;
    if(horizontal){
        // même rail, couché : étiquette à gauche, valeur à droite
        if(W<60||H<8) return;
        const float lw=30.f*Ui::textScale, vw=46.f*Ui::textScale, cy=(float)H*0.5f;   // gros texte : "TIME" ne mord plus sur le rail
        const float x0=lw, x1=(float)W-vw;
        g.setFont(Ui::iceland(9.f));
        g.setColour(Col::cb(Col::viv(mid.withAlpha(0.8f))));
        g.drawFittedText(TR(label),0,0,(int)lw-2,H,juce::Justification::centredRight,1,0.6f);
        juce::Path rail; rail.startNewSubPath(x0, cy); rail.lineTo(x1, cy);
        const juce::PathStrokeType railStroke(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(Col::cb(Col::viv(acc.withAlpha(0.12f)))); g.strokePath(rail, railStroke);
        const float xv=x0+(x1-x0)*range.convertTo0to1(value);
        juce::Path fill; fill.startNewSubPath(x0, cy); fill.lineTo(xv, cy);
        g.setColour(Col::cb(Col::viv(acc.withAlpha(dragging ? 0.35f : 0.18f))));
        g.strokePath(fill, juce::PathStrokeType(9.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(Col::cb(Col::viv(acc))); g.strokePath(fill, railStroke);
        const float tw=hovered||dragging ? 7.f : 6.f, th=hovered||dragging ? 16.f : 14.f;
        const auto thumb=juce::Rectangle<float>(tw, juce::jmin(th,(float)H)).withCentre({xv, cy});
        g.setColour(Col::cb(Col::viv(juce::Colours::black.withAlpha(paper ? 0.22f : 0.5f)))); g.fillRoundedRectangle(thumb.translated(1.f, 0.f), tw*0.5f);
        g.setColour(Col::cb(Col::viv((paper ? juce::Colours::white : juce::Colour(0xFFE8FFF6))))); g.fillRoundedRectangle(thumb, tw*0.5f);
        g.setFont(Ui::iceland(9.5f));
        g.setColour(Col::cb(Col::viv(acc)));
        g.drawFittedText(valueText(),(int)x1+6,0,(int)vw-6,H,juce::Justification::centredLeft,1,0.6f);
        return;
    }
    if(W<6||H<20) return;
    const float s=Ui::textScale;   // gros texte : rangées du libellé et de la valeur plus hautes
    const float trackY0=4.f+11.f*s, trackY1=(float)H-5.f-11.f*s;
    const float cx=(float)W*0.5f;

    g.setFont(Ui::iceland(9.f));
    g.setColour(Col::cb(Col::viv(mid.withAlpha(0.8f))));
    g.drawFittedText(TR(label),0,1,W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.45f);   // "TIME" tient dans le rail

    // rail
    juce::Path rail; rail.startNewSubPath(cx, trackY0); rail.lineTo(cx, trackY1);
    const juce::PathStrokeType railStroke(4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(Col::cb(Col::viv(acc.withAlpha(0.12f))));
    g.strokePath(rail, railStroke);

    // remplissage avec lueur
    const float frac=range.convertTo0to1(value);
    const float yv=trackY1-(trackY1-trackY0)*frac;
    juce::Path fill; fill.startNewSubPath(cx, yv); fill.lineTo(cx, trackY1);
    g.setColour(Col::cb(Col::viv(acc.withAlpha(dragging ? 0.35f : 0.18f))));
    g.strokePath(fill, juce::PathStrokeType(9.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(Col::cb(Col::viv(acc)));
    g.strokePath(fill, railStroke);

    // curseur
    const float tw=hovered||dragging ? 16.f : 14.f, th=hovered||dragging ? 7.f : 6.f;
    const auto thumb=juce::Rectangle<float>(tw, th).withCentre({cx, yv});
    g.setColour(Col::cb(Col::viv(juce::Colours::black.withAlpha(paper ? 0.22f : 0.5f)))); g.fillRoundedRectangle(thumb.translated(0.f, 1.f), th*0.5f);
    g.setColour(Col::cb(Col::viv((paper ? juce::Colours::white : juce::Colour(0xFFE8FFF6))))); g.fillRoundedRectangle(thumb, th*0.5f);

    g.setFont(Ui::iceland(9.5f));
    g.setColour(Col::cb(Col::viv(acc)));
    g.drawFittedText(valueText(),0,H-2-juce::roundToInt(11.f*s),W,juce::roundToInt(11.f*s),juce::Justification::centred,1,0.6f);   // resserré plutôt que "2…"
}
void ReleaseFader::setFromPos(juce::Point<int> p)
{
    float frac;
    if(horizontal){
        // mêmes bornes que paint()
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
// SpectrumDisplayLeak
//==============================================================================
SpectrumDisplayLeak::SpectrumDisplayLeak(MerlinHost& p) : processor(p)
{
    for(int i=0;i<NMAX;++i){
        levels[i]=sideLevel[i]=peaks[i]=sidePeaks[i]=-120.f;
        prevLevels[i]=prevSideLevel[i]=-120.f;
        prevPeaks[i]=prevSidePeaks[i]=-120.f;
        peakTimers[i]=sidePeakTimers[i]=0.f;
        clipLatch[i]=false;clipHoldF[i]=0;
        bandBuf[i]=sideBuf[i]=-120.f;
    }
    lastHoveredBand=-1;cachedTipW=0.f;
    addAndMakeVisible(relFader);
    relFader.setValue(processor.spectrumReleaseSec,juce::dontSendNotification);
    setReleaseSec(processor.spectrumReleaseSec);
    relFader.onValueChange=[this](float v){ processor.spectrumReleaseSec=v; setReleaseSec(v); };
    startTimerHz(60);  // fluide 60Hz — le dirty-check évite les repaints inutiles, pas la fréquence elle-même
}
SpectrumDisplayLeak::~SpectrumDisplayLeak(){stopTimer();}

void SpectrumDisplayLeak::setActiveBands(int n)
{
    activeBands=n;
    for(int i=0;i<NMAX;++i){
        levels[i]=sideLevel[i]=-120.f;
        prevLevels[i]=prevSideLevel[i]=-120.f;
        bandBuf[i]=sideBuf[i]=-120.f;
    }
    resetPeaks();
    // Les indices de bandes changent de sens entre 15/31/62 — on efface
    // toute sélection de bandes (elle désignerait d'autres fréquences).
    if(soloBand!=-1 || multiSelectMask!=0ULL){
        soloBand=-1; multiSelectMask=0; lastDragBand=-1;
        processor.setAuditionBands(0ULL);
    }
    cacheValid=false;gridImageValid=false;
    if(getWidth()>10&&getHeight()>10) rebuildCache();
    repaint();
}
void SpectrumDisplayLeak::setReleaseSec(float s)
{
    releaseSec=juce::jmax(0.01f,s);
}
void SpectrumDisplayLeak::resetPeaks()
{ for(int i=0;i<NMAX;++i){peaks[i]=sidePeaks[i]=prevPeaks[i]=prevSidePeaks[i]=-120.f;peakTimers[i]=sidePeakTimers[i]=0.f;} }
void SpectrumDisplayLeak::resetAll()
{
    resetPeaks();
    for(int i=0;i<NMAX;++i){
        levels[i]=sideLevel[i]=-120.f;
        prevLevels[i]=prevSideLevel[i]=-120.f;
        bandBuf[i]=sideBuf[i]=-120.f;
        clipLatch[i]=false;clipHoldF[i]=0;
    }
    globalClipLatch=false;
    // RESET efface aussi toute sélection de bandes.
    if(soloBand!=-1 || multiSelectMask!=0ULL){
        soloBand=-1; multiSelectMask=0; lastDragBand=-1;
        processor.setAuditionBands(0ULL);
    }
    repaint();
}
void SpectrumDisplayLeak::invalidateCache(){cacheValid=false;gridImageValid=false;}
void SpectrumDisplayLeak::resized(){
    invalidateCache();rebuildCache();
    relFader.setBounds(2,(int)padT(),(int)kReleaseFaderW-4,juce::jmax(10,(int)cachedGH));
}

// Axe log calé sur les BORDS des bandes extrêmes (et non sur leurs centres) :
// la première et la dernière bande sont entières, pas coupées par le cadre.
float SpectrumDisplayLeak::freqToX(float f) const
{ return cachedPadL+(std::log10(f)-cachedLogMin)/(cachedLogMax-cachedLogMin)*cachedGW; }
float SpectrumDisplayLeak::dbToY(float db) const
{ return padT()+juce::jlimit(0.f,1.f,db/-dbRange)*cachedGH; }
int SpectrumDisplayLeak::xToBand(float px) const
{ int best=0;float bd=1e9f;
  for(int i=0;i<activeBands;++i){
      const auto& c=barCache[i];float cx=c.x+c.bw*.5f;
      if(px>=c.x&&px<=c.x+c.bw)return i;
      float d=std::abs(cx-px);if(d<bd){bd=d;best=i;}}return best; }

void SpectrumDisplayLeak::rebuildCache()
{
    const int W=getWidth(),H=getHeight();if(W<10||H<10)return;
    // la résolution a pu changer côté moteur (preset rappelé, fréquence
    // d'échantillonnage) avant setActiveBands() : le nombre de bandes doit
    // suivre, sinon étiquettes et fréquences du nouveau mode sont lues
    // au-delà de leur table (plantage au rappel d'un preset, v1.52.0)
    if(activeBands!=processor.getNumActiveBands()){ setActiveBands(processor.getNumActiveBands()); return; }
    cachedPadL=kReleaseFaderW+juce::jlimit(22.f,34.f,W*.042f)*Ui::textScale; // + fader RELEASE local, échelle dB
    cachedGW=(float)W-cachedPadL-4.f;
    const float* F=processor.getBandFreqs();
    const int mode=processor.getBandMode();
    const int N=juce::jmin(activeBands, MerlinHost::bandTableSize(mode));
    cacheMode=mode;
    float divisor=((mode==62)?130.f:(mode==15)?35.f:70.f)*(float)N/(float)mode;   // bandes ultrasoniques : même place par étiquette
    const float wScale=cachedGW/divisor;
    const float hScale=juce::jlimit(7.f,14.f,((float)H-padT()-34.f*Ui::textScale)*0.05f);
    labelFontSize=juce::jlimit(6.f,14.f,juce::jmin(wScale,hScale))*Ui::textScale;
    labelFont=Ui::icelandAbs(labelFontSize);
    // marge du bas = juste les deux rangées d'étiquettes (taille réelle du
    // texte) : plus de bande vide sous les fréquences dans un petit slot
    cachedPadB=juce::jmin(34.f*Ui::textScale, labelFontSize*2.1f+labelFontSize*0.4f+3.f);
    cachedGH=(float)H-padT()-padB();
    // Bandes espacées régulièrement en log : axe étendu d'un demi-pas de part
    // et d'autre, colonnes de largeur égale calées au pixel, écart constant.
    {
        const float halfStep=N>1 ? (std::log10(F[N-1])-std::log10(F[0]))/(float)(N-1)*0.5f : 0.15f;
        cachedLogMin=std::log10(F[0])  -halfStep;
        cachedLogMax=std::log10(F[N-1])+halfStep;
        const float colW=cachedGW/(float)juce::jmax(1,N);
        const float gap=colW>=10.f ? 2.f : 1.f;
        for(int i=0;i<N;++i){
            const float x0=std::round(cachedPadL+(float)i*colW);
            const float x1=std::round(cachedPadL+(float)(i+1)*colW);
            barCache[i].x=x0;
            barCache[i].bw=juce::jmax(1.f,x1-x0-gap);
        }
    }
    const char** labels=(mode==62)?BAND_LABELS_62:(mode==15)?BAND_LABELS_15:BAND_LABELS_31;
    const float gy0=padT(),gh=cachedGH;
    const float rowA=gy0+gh+labelFontSize+1.f,rowB=gy0+gh+labelFontSize*2.1f+1.f;
    float lastA=-99.f,lastB=-99.f;
    juce::GlyphArrangement ga;
    for(int i=0;i<N;++i){
        const auto& bc=barCache[i];float cx=bc.x+bc.bw*.5f;
        ga.clear();ga.addLineOfText(labelFont,labels[i],0.f,0.f);
        float tw=ga.getNumGlyphs()>0?ga.getBoundingBox(0,ga.getNumGlyphs(),true).getWidth():0.f;
        float row=(i%2==0)?rowA:rowB;float& last=(i%2==0)?lastA:lastB;
        if(cx-tw*.5f>last+2.f){barCache[i].labelX=cx-tw*.5f;barCache[i].labelY=row-labelFontSize;
            barCache[i].showLabel=true;last=cx+tw*.5f;}else barCache[i].showLabel=false;
    }
    // Grid image
    gridImage=juce::Image(juce::Image::ARGB,(int)(cachedGW+cachedPadL+4.f),(int)(cachedGH+padT()+padB()),true);
    {
        juce::Graphics gi(gridImage);
        gi.setColour(Col::cb(Col::viv(Col::bg)));gi.fillAll();
        for(int db=-(int)dbRange;db<=0;db+=10){
            float y=std::round(dbToY((float)db))+.5f;
            gi.setColour(Col::cb(Col::viv(db==0?Col::gridCtr:Col::grid)));gi.drawLine(cachedPadL,y,cachedPadL+cachedGW,y,1.f);
            float fs=juce::jlimit(8.f,12.f,cachedGH*.065f);
            gi.setFont(Ui::iceland((fs)));
            gi.setColour(Col::cb(Col::viv(db==0?Col::textHi:Col::textMid)));
            // (« +0 » un peu plus bas : la ligne du titre passe juste au-dessus)
            gi.drawText(db==0?"+0":juce::String(db),0,(int)y-7+(db==0 ? 4 : 0),(int)cachedPadL-4,14,juce::Justification::centredRight);
        }
        static const float vRef[]={20,50,100,200,500,1000,2000,5000,10000,20000};
        gi.setColour(Col::cb(Col::viv(Col::grid)));
        for(float f:vRef){float x=std::round(freqToX(f))+.5f;gi.drawLine(x,padT(),x,padT()+cachedGH,1.f);}
    }
    // Gradient images
    const int gradH=juce::jmax(1,(int)cachedGH);
    barGradImage  = juce::Image(juce::Image::ARGB,1,gradH,true);
    {
        juce::Graphics gg(barGradImage);
        juce::ColourGradient grad(
            Col::ink(juce::Colour(0xFFFF1500)).withAlpha(0.95f),0.f,0.f,
            Col::ink(juce::Colour(0xFF00FFB2)).withAlpha(0.10f),0.f,(float)gradH,false);
        grad.addColour(0.12,Col::ink(juce::Colour(0xFFFF6600)).withAlpha(0.92f));
        grad.addColour(0.28,Col::ink(juce::Colour(0xFFFFD200)).withAlpha(0.88f));
        grad.addColour(0.52,Col::ink(juce::Colour(0xFF00FF55)).withAlpha(0.82f));
        grad.addColour(0.78,Col::ink(juce::Colour(0xFF00FFB2)).withAlpha(0.75f));
        gg.setGradientFill(Col::cb(Col::viv(grad)));gg.fillRect(0,0,1,gradH);
    }
    lastHoveredBand=-1;
    cacheValid=true;gridImageValid=true;cacheGen=Col::generation;
}

void SpectrumDisplayLeak::timerCallback()
{
    if(!cacheValid) rebuildCache();
    // pas réel depuis l'image précédente : le timer prend du retard quand
    // l'interface est chargée, et compter 1/60 s par image allongeait le peak
    // hold (2 s affichées en ~3 s) ; durée du hold et lissages en vrai temps
    const double nowMs=juce::Time::getMillisecondCounterHiRes();
    const float dt=lastTickMs>0.0 ? (float)juce::jlimit(0.001, 0.1, (nowMs-lastTickMs)*0.001) : 1.f/(float)currentHz;
    lastTickMs=nowMs;
    // fréquence d'échantillonnage changée : bandes ultrasoniques ajoutées / retirées
    if(processor.getNumActiveBands()!=activeBands){ setActiveBands(processor.getNumActiveBands()); return; }
    processor.getBandLevels(bandBuf,activeBands);
    bool crestChanged=false;
    if(crestMode){
        processor.getCrestData(crestRms, crestPk, activeBands);
        for(int i=0;i<activeBands;++i){
            const float v=crestPk[i]+crestRms[i]*0.5f;
            if(std::abs(v-prevCrest[i])>0.1f){ crestChanged=true; prevCrest[i]=v; }
        }
    }
    const bool isMSMode=(analysisMode==MerlinHost::AnalysisMode::MS);
    if(isMSMode) processor.getSideLevels(sideBuf,activeBands);
    const float attackK =1.f-std::exp(-dt/.005f);
    const float releaseK=1.f-std::exp(-dt/releaseSec);
    const float peakRelK=1.f-std::exp(-dt/juce::jmax(releaseSec*2.f,1.f));
    bool anyChanged=false;
    for(int i=0;i<activeBands;++i){
        float target=juce::jlimit(-120.f,6.f,bandBuf[i]);
        levels[i]+=(target>levels[i])?(target-levels[i])*attackK:(target-levels[i])*releaseK;
        if(isMSMode){
            float st=juce::jlimit(-120.f,6.f,sideBuf[i]);
            sideLevel[i]+=(st>sideLevel[i])?(st-sideLevel[i])*attackK:(st-sideLevel[i])*releaseK;
        }
        if(peakOn){
            if(levels[i]>=peaks[i])     {peaks[i]=levels[i];peakTimers[i]=peakHoldSec;}
            else if(peakHoldSec>9000.f) {}
            else if(peakTimers[i]>0.f)  peakTimers[i]-=dt;
            else peaks[i]+=(-120.f-peaks[i])*peakRelK;
            if(isMSMode){
                if(sideLevel[i]>=sidePeaks[i])  {sidePeaks[i]=sideLevel[i];sidePeakTimers[i]=peakHoldSec;}
                else if(peakHoldSec>9000.f)      {}
                else if(sidePeakTimers[i]>0.f)   sidePeakTimers[i]-=dt;
                else sidePeaks[i]+=(-120.f-sidePeaks[i])*peakRelK;
            }
        }
        if(levels[i]>-.3f)     {clipLatch[i]=true;clipHoldF[i]=55;}
        else if(clipHoldF[i]>0) --clipHoldF[i];
        else                    clipLatch[i]=false;
        if(std::abs(levels[i]-prevLevels[i])>0.2f){anyChanged=true;prevLevels[i]=levels[i];}
        if(isMSMode&&std::abs(sideLevel[i]-prevSideLevel[i])>0.2f){anyChanged=true;prevSideLevel[i]=sideLevel[i];}
        // Le hold-peak évolue indépendamment de levels[] (décroissance propre,
        // pas pilotée par le RELEASE du module) : sans son propre dirty-check,
        // un RELEASE très court fait se stabiliser levels[] avant que le peak
        // ait fini de redescendre — les repaint() s'arrêtent et le peak se fige.
        if(peakOn && std::abs(peaks[i]-prevPeaks[i])>0.2f){anyChanged=true;prevPeaks[i]=peaks[i];}
        if(peakOn && isMSMode && std::abs(sidePeaks[i]-prevSidePeaks[i])>0.2f){anyChanged=true;prevSidePeaks[i]=sidePeaks[i];}
    }
    if(crestChanged) anyChanged=true;
    globalClipLatch=false;
    for(int i=0;i<activeBands;++i) if(clipLatch[i]){globalClipLatch=true;break;}
    if(anyChanged) repaint();

    // Rafraîchissement périodique du tooltip de survol (toutes les ~0.5s)
    // même si la souris reste immobile sur la même bande
    if(hoveredBand>=0){
        if(++hoverRefreshCounter>=HOVER_REFRESH_FRAMES){
            hoverRefreshCounter=0;
            forceTipRefresh=true;
            repaint();
        }
    } else {
        hoverRefreshCounter=0;
    }
}


void SpectrumDisplayLeak::mouseMove(const juce::MouseEvent& e)
{
    hoverPixX=(float)e.x;
    float gx0=cachedPadL,gx1=(float)getWidth()-4.f,gy0=padT(),gy1=padT()+cachedGH;
    int nb=(e.x>=(int)gx0&&e.x<=(int)gx1&&e.y>=(int)gy0&&e.y<=(int)gy1)?xToBand((float)e.x):-1;
    if(nb!=hoveredBand){hoveredBand=nb;hoverRefreshCounter=0;repaint();}
    else if(hoveredBand>=0){
        const int tipW=(int)cachedTipW+24;
        const int tipX=juce::jlimit(0,(int)(getWidth()-tipW),e.x+10);
        repaint(tipX-2,(int)gy0,tipW+(int)hoverPixX-tipX+14,(int)cachedGH);
    }
}
void SpectrumDisplayLeak::mouseExit(const juce::MouseEvent&)
{
    if(hoveredBand!=-1){hoveredBand=-1;repaint();}
    // Le clic-maintenu mono-bande s'arrête si la souris sort du composant,
    // mais la sélection multi-bandes (Ctrl) reste active.
    if(soloBand!=-1){
        soloBand=-1;
        processor.setAuditionBands(multiSelectMask);
        repaint();
    }
}
void SpectrumDisplayLeak::mouseDown(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;  // clic droit = menu slot
    const float gx0=cachedPadL,gx1=(float)getWidth()-4.f;
    const float gy0=padT(),gy1=padT()+cachedGH;
    if(e.x>=(int)gx0&&e.x<=(int)gx1&&e.y>=(int)gy0&&e.y<=(int)gy1){
        const int band=xToBand((float)e.x);
        if(e.mods.isCtrlDown()||e.mods.isCommandDown()){
            // Ctrl+clic : bascule la bande dans la sélection multi-bandes persistante
            if(band>=0){
                multiSelectMask ^= MerlinHost::bandBit(band);
                lastDragBand=band;
                processor.setAuditionBands(multiSelectMask);
            }
        } else {
            // Clic simple : bande isolée tant que le bouton est enfoncé, efface la sélection multi
            multiSelectMask=0;
            soloBand=band;
            processor.setAuditionBand(soloBand);
        }
        if(onSelectionChanged) onSelectionChanged();
        repaint();
    }
}
void SpectrumDisplayLeak::mouseDrag(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;
    if(!(e.mods.isCtrlDown()||e.mods.isCommandDown())) return; // le drag sans Ctrl ne fait rien (mono-bande reste figée sur le clic initial)
    const float gx0=cachedPadL,gx1=(float)getWidth()-4.f;
    const float gy0=padT(),gy1=padT()+cachedGH;
    if(e.x>=(int)gx0&&e.x<=(int)gx1&&e.y>=(int)gy0&&e.y<=(int)gy1){
        const int band=xToBand((float)e.x);
        if(band>=0 && band!=lastDragBand){
            // En glissant avec Ctrl maintenu, chaque nouvelle bande survolée
            // est ajoutée à la sélection (mode "peinture", pas de toggle ici
            // pour éviter de retirer une bande qu'on vient de traverser).
            multiSelectMask |= MerlinHost::bandBit(band);
            lastDragBand=band;
            processor.setAuditionBands(multiSelectMask);
            repaint();
        }
    }
}
void SpectrumDisplayLeak::mouseUp(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;
    lastDragBand=-1;
    if(soloBand!=-1){
        soloBand=-1;
        processor.setAuditionBands(multiSelectMask);
        // Relâcher le clic mono-bande retombe sur la sélection multi-bandes
        // (vide si aucune n'est active).
        repaint();
    }
}

void SpectrumDisplayLeak::paint(juce::Graphics& g)
{
    const int W=getWidth(),H=getHeight();if(W<10||H<10)return;
    if(!cacheValid || cacheGen!=Col::generation) rebuildCache();
    const float gy0=padT(),gh=cachedGH,gw=cachedGW,gx0=cachedPadL;
    const float minY=dbToY(-dbRange),zeroY=dbToY(0.f);
    const int N=activeBands;
    const bool isMSMode=(analysisMode==MerlinHost::AnalysisMode::MS);

    if(gridImageValid){
        g.setColour(Col::cb(Col::viv(Col::bg)));g.fillRect(getLocalBounds());
        g.drawImageAt(gridImage,0,0);
    } else {g.setColour(Col::cb(Col::viv(Col::bg)));g.fillRect(getLocalBounds());}

    {using AM=MerlinHost::AnalysisMode;
     float lfs=juce::jlimit(8.f,11.f,gh*.06f);
     g.setFont(Ui::iceland((lfs)));
     if(analysisMode==AM::Mid){g.setColour(Col::cb(Col::viv(Col::midCol.withAlpha(.75f))));g.drawText("MID",(int)gx0+2,(int)gy0+2,36,(int)lfs+2,juce::Justification::left);}
     else if(analysisMode==AM::Side){g.setColour(Col::cb(Col::viv(Col::sideCol.withAlpha(.75f))));g.drawText("SIDE",(int)gx0+2,(int)gy0+2,36,(int)lfs+2,juce::Justification::left);}
     else if(isMSMode){g.setColour(Col::cb(Col::viv(Col::midCol.withAlpha(.7f))));g.drawText("MID",(int)gx0+2,(int)gy0+2,30,(int)lfs+2,juce::Justification::left);
         g.setColour(Col::cb(Col::viv(Col::light(.8f))));g.drawText("SIDE",(int)gx0+34,(int)gy0+2,36,(int)lfs+2,juce::Justification::left);}}

    clipOn.clear();clipOff.clear();
    bool anyClipOn=false,anyClipOff=false;
    static const juce::Colour kRefMark=juce::Colour(0xCCFFD200);

    // couleurs de pointe (niveau) et de crête — communes Classic / Blocks 3D
    auto tipColour=[](float d){
        if(d>=-3.f)  return Col::ink(juce::Colour(0xFFFF1500));
        if(d>=-6.f)  return Col::ink(juce::Colour(0xFFFF6600));
        if(d>=-14.f) return Col::ink(juce::Colour(0xFFFFD200));
        if(d>=-26.f) return Col::ink(juce::Colour(0xFF00FF55));
        return Col::ink(juce::Colour(0xFF00FFB2)); };
    auto peakColour=[](float d){
        if(d>=-3.f)  return Col::ink(juce::Colour(0xFFFF1500));
        if(d>=-6.f)  return Col::ink(juce::Colour(0xFFFF6600));
        if(d>=-12.f) return Col::ink(juce::Colour(0xFFFFD200));
        if(d>=-24.f) return Col::ink(juce::Colour(0xFF00FF55));
        return Col::ink(juce::Colour(0xFF00FFB2)); };

    // Blocks 3D : sol éclairé + dalles, dégradé de niveau calé sur le tracé
    juce::ColourGradient front3D, side3D;
    if(blocks3D){
        juce::ColourGradient floor(Col::accent.withAlpha(0.08f), gx0+gw*0.5f, minY,
                                   juce::Colours::transparentBlack, gx0+gw*0.5f, minY-gh*0.45f, false);
        g.setGradientFill(Col::cb(Col::viv(floor))); g.fillRect(gx0, gy0, gw, gh);
        for(int i=0;i<N;++i) Spec3D::drawSocle(g, {barCache[i].x, gy0, barCache[i].bw, minY-gy0});
        const float dy=N>0 ? Spec3D::depthFor(barCache[0].bw)*0.7f : 0.f;
        front3D=Spec3D::levelGradient(gy0, minY);
        side3D =Spec3D::levelGradient(gy0-dy, minY-dy);   // le flanc est décalé vers le haut
    }

    // CREST : écart crête − RMS (rouge < 6 dB écrasé, jaune 6–10, accent au-delà)
    auto crestColour=[](float c){
        if(c<6.f)  return Col::ink(juce::Colour(0xFFFF5A4A));
        if(c<10.f) return Col::ink(juce::Colour(0xFFFFC23A));
        return Col::accent; };
    if(crestMode){
        g.setFont(Ui::iceland(juce::jlimit(8.f, 11.f, gh*0.05f)));
        for(int i=0;i<N;++i){
            const float bx=barCache[i].x, bw=barCache[i].bw;
            if(crestRms[i]<=-119.f) continue;
            const float rms=juce::jmax(crestRms[i], -dbRange), pk=juce::jmax(crestPk[i], rms);
            const float yR=juce::jmax(dbToY(rms), gy0), yP=juce::jmax(dbToY(pk), gy0);
            const float cr=crestPk[i]-crestRms[i];
            const juce::Colour cc=crestColour(cr);
            if(minY-yR>0.5f){ g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.32f)))); g.fillRect(bx, yR, bw, minY-yR); }
            if(yR-yP>0.5f){ g.setColour(Col::cb(Col::viv(cc.withAlpha(0.78f)))); g.fillRect(bx, yP, bw, yR-yP); }
            g.setColour(Col::cb(Col::viv(Col::accent))); g.fillRect(bx, yR-0.75f, bw, 1.5f);     // niveau RMS
            g.setColour(Col::cb(Col::viv(Col::textHi))); g.fillRect(bx, yP-1.f, bw, 2.f);        // crête
            if(bw>=13.f && yP-gy0>10.f){
                g.setColour(Col::cb(Col::viv(cc)));
                g.drawText(juce::String(juce::roundToInt(cr)), juce::Rectangle<float>(bx-4.f, yP-13.f, bw+8.f, 11.f), juce::Justification::centred, false);
            }
        }
    }
    for(int i=0;i<N && !crestMode;++i){
        const float bx=barCache[i].x,bw=barCache[i].bw;
        const float db=juce::jmax(levels[i],-dbRange);
        const float barT=juce::jmax(dbToY(db),gy0);
        const float barB=minY,barH=barB-barT;
        if(blocks3D){
            const float peakY=(peakOn&&peaks[i]>-dbRange) ? juce::jmax(dbToY(peaks[i]),gy0) : -1.f;
            Spec3D::drawBlock(g, {bx, gy0, bw, barB-gy0}, barH>0.5f ? barT : barB, tipColour(db),
                              front3D, side3D, peakY, peakColour(peaks[i]));
        }
        else if(barH>0.5f){
            g.drawImage(barGradImage,(int)bx,(int)barT,(int)bw,(int)barH,0,(int)(barT-gy0),1,(int)barH);
            const juce::Colour tipCol=tipColour(db);
            g.setColour(Col::cb(Col::viv(tipCol)));
            g.fillRect(bx,barT,bw,1.5f);
            if(i!=soloBand && (multiSelectMask & MerlinHost::bandBit(i))==0ULL){
                for(int rd=-5;rd>=-(int)dbRange;rd-=5){
                    if(levels[i]>(float)rd){
                        const float ry=std::round(dbToY((float)rd));
                        if(rd%10==0){g.setColour(Col::cb(Col::viv(kRefMark)));g.fillRect(bx,ry-1.f,bw,1.5f);}
                        else{g.setColour(Col::cb(Col::viv(Col::pick(juce::Colour(0x44AAFFDD), Col::accent.withAlpha(0.30f)))));g.fillRect(bx,ry-0.5f,bw,1.0f);}
                    }
                }
            }
        }
        if(isMSMode){
            const float sDb=juce::jmax(sideLevel[i],-dbRange);
            const float sTop=juce::jmax(dbToY(sDb),gy0),sH=barB-sTop;
            // Side en "verre dépoli" (preview validée) : barre blanche
            // translucide posée sur le Mid — voile sombre léger, contour,
            // reflet vertical et cap blanc. Couleur neutre : elle ne se
            // mélange jamais au dégradé de niveau du Mid.
            const float inset=bw>=8.f ? 2.f : 1.f;
            const float sx=bx+inset, sw=juce::jmax(2.f,bw-2.f*inset);
            if(sH>0.5f){
                const juce::Rectangle<float> glass(sx,sTop,sw,sH);
                g.setColour(Col::cb(Col::viv(Col::bg.withAlpha(0.35f)))); g.fillRect(glass);
                g.setGradientFill(Col::cb(Col::viv(juce::ColourGradient(Col::light(0.32f),0.f,sTop,
                                                       Col::light(0.06f),0.f,barB,false))));
                g.fillRect(glass);
                g.setColour(Col::cb(Col::viv(Col::light(0.75f)))); g.drawRect(glass,1.f);
                if(sw>4.f){
                    g.setColour(Col::cb(Col::viv(Col::light(0.18f))));
                    g.fillRect(glass.reduced(1.f).withWidth(juce::jmax(1.f,(sw-2.f)*0.3f)));
                }
                g.setColour(Col::cb(Col::viv(Col::light(1.f)))); g.fillRect(sx,sTop,sw,1.5f);
            }
            if(peakOn&&sidePeaks[i]>-dbRange){
                const float spy=juce::jmax(dbToY(sidePeaks[i]),gy0);
                g.setColour(Col::cb(Col::viv(Col::light(0.8f)))); g.fillRect(sx,spy-0.75f,sw,1.5f);
            }
        }
        if(!blocks3D && peakOn&&peaks[i]>-dbRange){   // (Blocks 3D : crête dessinée avec le bloc)
            const float py=juce::jmax(dbToY(peaks[i]),gy0);
            const juce::Colour peakCol=peakColour(peaks[i]);
            g.setColour(Col::cb(Col::viv(peakCol.withAlpha(0.28f))));g.fillRect(bx,py-3.f,bw,5.f);
            g.setColour(Col::cb(Col::viv(peakCol)));g.fillRect(bx,py-1.5f,bw,2.f);
        }
        const float ledY=gy0-16.f;
        if(clipLatch[i]){clipOn.add(bx,ledY,bw,8.f);anyClipOn=true;}
        else            {clipOff.add(bx,ledY,bw,8.f);anyClipOff=true;}
    }

    if(anyClipOff){g.setColour(Col::cb(Col::viv(Col::pick(juce::Colour(0xFF0A1A1A), Col::knobDim))));g.fillRectList(clipOff);
                   g.setColour(Col::cb(Col::viv(Col::border)));for(auto&r:clipOff)g.drawRect(r,0.5f);}
    if(anyClipOn) {g.setColour(Col::cb(Col::viv(Col::ink(juce::Colour(0xFFFF1010)))));g.fillRectList(clipOn);
                   g.setColour(Col::cb(Col::viv(Col::ink(juce::Colour(0xFFFF5555)))));for(auto&r:clipOn)g.drawRect(r,0.5f);}

    // Solo visuel : assombrit les bandes non sélectionnées, encadre les bandes actives
    // (soloBand = clic mono-bande momentané, multiSelectMask = sélection Ctrl persistante)
    if(soloBand>=0 || multiSelectMask!=0ULL){
        g.setColour(Col::cb(Col::viv(Col::pick(juce::Colour(0xBB000000), Col::bg.withAlpha(0.73f)))));
        for(int i=0;i<N;++i){
            const bool sel = (i==soloBand) || ((multiSelectMask & MerlinHost::bandBit(i))!=0ULL);
            if(!sel) g.fillRect(barCache[i].x,gy0,barCache[i].bw,gh);
        }
        // cadre tracé À L'INTÉRIEUR de la colonne : il ne doit pas combler
        // l'écart avec les bandes voisines (sinon elles semblent se rejoindre)
        g.setColour(Col::cb(Col::viv(Col::accent)));
        for(int i=0;i<N;++i){
            const bool sel = (i==soloBand) || ((multiSelectMask & MerlinHost::bandBit(i))!=0ULL);
            if(sel) g.drawRect(juce::Rectangle<float>(barCache[i].x,gy0,barCache[i].bw,gh),
                               juce::jlimit(1.f,1.5f,barCache[i].bw*0.2f));
        }
    }

    g.setColour(Col::cb(Col::viv(Col::gridCtr.brighter(.3f))));g.drawLine(gx0,zeroY,gx0+gw,zeroY,1.f);
    g.setColour(Col::cb(Col::viv(Col::border)));g.drawRect(gx0,gy0,gw,gh,1.f);
    g.setFont(labelFont);g.setColour(Col::cb(Col::viv(Col::textMid)));
    // étiquettes du mode avec lequel le cache a été construit (même nombre de bandes)
    const char** labels=(cacheMode==62)?BAND_LABELS_62:(cacheMode==15)?BAND_LABELS_15:BAND_LABELS_31;
    for(int i=0;i<juce::jmin(N, MerlinHost::bandTableSize(cacheMode));++i) if(barCache[i].showLabel) g.drawSingleLineText(labels[i],(int)barCache[i].labelX,(int)(barCache[i].labelY+labelFontSize));

    if(hoveredBand>=0){
        g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(.18f))));g.drawLine(hoverPixX,gy0,hoverPixX,gy0+gh,1.f);
        if(hoveredBand!=lastHoveredBand || forceTipRefresh){
            const float* F=processor.getBandFreqs();float f=F[juce::jmin(hoveredBand, processor.getNumActiveBands()-1)];
            juce::String freqStr=(f>=1000.f)?(juce::String(f/1000.f,(std::fmod(f,1000.f)==0.f)?0:2)+" kHz"):(juce::String((int)f)+" Hz");
            cachedTipStr=crestMode ? freqStr+"  |  RMS "+juce::String(crestRms[hoveredBand],1)+"  "+TR("crête")+" "
                                         +juce::String(crestPk[hoveredBand],1)+"  CREST "+juce::String(crestPk[hoveredBand]-crestRms[hoveredBand],1)+" dB"
                        :isMSMode?freqStr+"  M:"+juce::String(levels[hoveredBand],1)+"  S:"+juce::String(sideLevel[hoveredBand],1)+" dB"
                                 :freqStr+"  |  "+juce::String(levels[hoveredBand],1)+" dB";
            float tfs=juce::jlimit(9.f,12.f,gh*.07f);
            juce::Font tipFont=Ui::iceland(tfs);
            juce::GlyphArrangement ga;ga.addLineOfText(tipFont,cachedTipStr,0.f,0.f);
            cachedTipW=ga.getNumGlyphs()>0?ga.getBoundingBox(0,ga.getNumGlyphs(),true).getWidth()+14.f:80.f;
            lastHoveredBand=hoveredBand;
            forceTipRefresh=false;
        }
        float tfs=juce::jlimit(9.f,12.f,gh*.07f);
        float th=tfs+8.f,tx=hoverPixX+10.f;
        if(tx+cachedTipW>(float)W-4.f) tx=hoverPixX-cachedTipW-10.f;
        g.setColour(Col::cb(Col::viv(Col::panel)));g.fillRoundedRectangle(tx,gy0+6.f,cachedTipW,th,3.f);
        g.setColour(Col::cb(Col::viv(Col::border)));g.drawRoundedRectangle(tx,gy0+6.f,cachedTipW,th,3.f,.8f);
        g.setFont(Ui::iceland((tfs)));
        g.setColour(Col::cb(Col::viv(Col::accent)));g.drawText(cachedTipStr,(int)(tx+7.f),(int)(gy0+6.f),(int)(cachedTipW-8.f),(int)th,juce::Justification::centredLeft);
    }

    Ui::drawTitleDecor(g, (float)getWidth());
    g.setFont(Ui::iceland((10.5f)).withExtraKerningFactor(0.08f));
    g.setColour(Col::cb(Col::viv(Col::textHi.withAlpha(0.85f))));
    g.drawFittedText(TR("SPECTRUM"),8,4,juce::jmax(40,getWidth()/2),13,juce::Justification::left,1,0.7f);
}


//==============================================================================
// MultibandCorrDisplay
// Barres de corrélation L/R par bande fréquentielle
// Cyan = en phase (+1)  ·  Rouge = en opposition (-1)
//==============================================================================
MultibandCorrDisplay::MultibandCorrDisplay(MerlinHost& p) : processor(p)
{
    std::fill(std::begin(rawCorr),std::end(rawCorr),0.f);
    std::fill(std::begin(corr),   std::end(corr),   0.f);
    std::fill(std::begin(prevCorr),std::end(prevCorr),0.f);
    addAndMakeVisible(relFader);
    relFader.setValue(processor.corrReleaseSec,juce::dontSendNotification);
    setReleaseSec(processor.corrReleaseSec);
    relFader.onValueChange=[this](float v){ processor.corrReleaseSec=v; setReleaseSec(v); };
    startTimerHz(60);  // fluide
}
void MultibandCorrDisplay::resized()
{
    const float padT=22.f, padB=8.f;
    relFader.setBounds(2,(int)padT,(int)kReleaseFaderW-4,juce::jmax(10,(int)((float)getHeight()-padT-padB)));
}
void MultibandCorrDisplay::setReleaseSec(float s)
{
    releaseSec=juce::jmax(0.02f,s);
}
void MultibandCorrDisplay::timerCallback()
{
    processor.getBandCorr(rawCorr, NMAX);
    const float dt=1.f/(float)currentHz;                 // cadence réelle du timer
    const float k=1.f-std::exp(-dt/releaseSec);
    const int N=processor.getNumActiveBands();
    bool changed=false;
    for(int b=0;b<N;++b){
        const float target=rawCorr[b];
        corr[b]+=(target-corr[b])*k;
        // Comparé à la dernière valeur repeinte (pas à la frame précédente) :
        // à un RELEASE long, le pas par frame est minuscule mais s'accumule
        // jusqu'à dépasser le seuil — sans ça l'affichage se figeait tant que
        // le signal n'avait pas fini de converger (jamais, en pratique).
        if(std::abs(corr[b]-prevCorr[b])>0.004f){changed=true;prevCorr[b]=corr[b];}
    }
    if(changed) repaint();  // dirty-check : pas de repaint si déjà stabilisé (silence/signal stable)
}
int MultibandCorrDisplay::xToBand(float px) const
{
    const int W=getWidth();
    const float padL=kReleaseFaderW+juce::jlimit(18.f,32.f,W*.042f)*Ui::textScale, padR=4.f;
    const float gw=(float)W-padL-padR;
    return BandAxis(processor.getBandFreqs(), processor.getNumActiveBands(), padL, gw).bandAt(px);
}
void MultibandCorrDisplay::mouseDown(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;  // clic droit = menu slot
    const int band=xToBand((float)e.x);
    if(e.mods.isCtrlDown()||e.mods.isCommandDown()){
        // Ctrl+clic : bascule la bande dans la sélection multi-bandes persistante
        if(band>=0){
            multiSelectMask ^= MerlinHost::bandBit(band);
            lastDragBand=band;
            processor.setAuditionBands(multiSelectMask);
        }
    } else {
        // Clic simple : bande isolée tant que le bouton est enfoncé, efface la sélection multi
        multiSelectMask=0;
        soloBand=band;
        processor.setAuditionBand(soloBand);
    }
    if(onSelectionChanged) onSelectionChanged();
    repaint();
}
void MultibandCorrDisplay::mouseUp(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;
    lastDragBand=-1;
    if(soloBand!=-1){
        soloBand=-1;
        processor.setAuditionBands(multiSelectMask);
        // Relâcher le clic mono-bande retombe sur la sélection multi-bandes (vide si aucune)
        repaint();
    }
}
void MultibandCorrDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if(e.mods.isRightButtonDown()) return;
    if(!(e.mods.isCtrlDown()||e.mods.isCommandDown())) return;
    const int band=xToBand((float)e.x);
    if(band>=0 && band!=lastDragBand){
        multiSelectMask |= MerlinHost::bandBit(band);
        lastDragBand=band;
        processor.setAuditionBands(multiSelectMask);
        repaint();
    }
}
void MultibandCorrDisplay::mouseMove(const juce::MouseEvent& e)
{
    hoverPixX=(float)e.x;
    const int nb=xToBand(hoverPixX);
    if(nb!=hoveredBand){hoveredBand=nb;repaint();}
}
void MultibandCorrDisplay::mouseExit(const juce::MouseEvent&)
{
    bool needsRepaint=false;
    if(soloBand!=-1){soloBand=-1;processor.setAuditionBands(multiSelectMask);needsRepaint=true;}
    if(hoveredBand!=-1){hoveredBand=-1;needsRepaint=true;}
    if(needsRepaint) repaint();
}
void MultibandCorrDisplay::paint(juce::Graphics& g)
{
    const int W=getWidth(), H=getHeight();
    if(W<10||H<10) return;

    g.setColour(Col::cb(Col::viv(Col::bg))); g.fillRect(getLocalBounds());

    const float padL=kReleaseFaderW+juce::jlimit(18.f,32.f,W*.042f)*Ui::textScale;
    const float padR=4.f, padT=22.f, padB=8.f;
    const float gw=(float)W-padL-padR;
    const float gh=(float)H-padT-padB;
    const float cy=padT+gh*0.5f;     // y de la ligne corr=0
    const BandAxis axis(processor.getBandFreqs(), processor.getNumActiveBands(), padL, gw);
    const float ghalf=gh*0.5f;

    // ── Grille horizontale ────────────────────────────────────────────────
    auto hline=[&](float corrVal, bool center){
        const float y=cy-corrVal*ghalf;
        g.setColour(Col::cb(Col::viv(center?Col::gridCtr.withAlpha(0.9f):Col::grid.withAlpha(0.45f))));
        g.drawLine(padL,y,padL+gw,y,center?0.8f:0.5f);
    };
    hline( 0.f,true);
    hline( 0.5f,false); hline(-0.5f,false);
    hline( 1.f,false);  hline(-1.f,false);

    // Labels corrélation (gauche)
    g.setFont(Ui::iceland((7.f)));
    for(auto [cv,lbl] : std::initializer_list<std::pair<float,const char*>>{
            {1.f,"+1"},{0.5f,"+.5"},{0.f,"0"},{-0.5f,"-.5"},{-1.f,"-1"}})
    {
        g.setColour(Col::cb(Col::viv(Col::textMid.withAlpha(cv==0.f?0.7f:0.45f))));
        // (« +1 » un peu plus bas : la ligne du titre passe juste au-dessus)
        g.drawText(lbl, 0,(int)(cy-cv*ghalf)-4+(cv==1.f ? 3 : 0),(int)padL-2,9,juce::Justification::centredRight);
    }

    // ── Grille verticale fréquence ───────────────────────────────────────
    auto freqToX=[&](float f)->float{ return axis.freqToX(f); };
    // Police des chiffres de fréquence — gardée pour le calcul de la grille verticale
    // (les nombres ne sont plus affichés en permanence : ils apparaissent au survol)
    for(auto [f,lbl] : std::initializer_list<std::pair<float,const char*>>{
            {50.f,"50"},{100.f,"100"},{200.f,"200"},{500.f,"500"},
            {1000.f,"1k"},{2000.f,"2k"},{5000.f,"5k"},{10000.f,"10k"}})
    {
        (void)lbl;
        const float fx=freqToX(f);
        g.setColour(Col::cb(Col::viv(Col::grid.withAlpha(0.28f))));
        g.drawLine(fx,padT,fx,padT+gh,0.5f);
    }

    // ── Barres de corrélation ─────────────────────────────────────────────
    const int N=processor.getNumActiveBands();

    // Bornes par bande (réutilisées pour le rendu et le surlignage solo) :
    // colonnes égales, bandes extrêmes entières
    float bandX0[NMAX] {}, bandBW[NMAX] {};
    for(int b=0;b<N;++b){ bandX0[b]=axis.colX(b); bandBW[b]=axis.colW(b); }

    // Surlignage persistant des bandes multi-sélectionnées (Ctrl+clic/glisser)
    if(multiSelectMask!=0ULL){
        for(int b=0;b<N;++b){
            if(multiSelectMask & MerlinHost::bandBit(b)){
                g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.16f))));
                g.fillRect(bandX0[b]-2.f, padT, bandBW[b]+4.f, gh);
                g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.5f))));
                g.drawRect(bandX0[b]-1.f, padT, bandBW[b]+2.f, gh, 1.0f);
            }
        }
    }

    // Surlignage de la bande soloée — colonne complète, sous les barres
    if(soloBand>=0 && soloBand<N){
        g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.10f))));
        g.fillRect(bandX0[soloBand]-2.f, padT, bandBW[soloBand]+4.f, gh);
    }

    for(int b=0;b<N;++b){
        const float c=juce::jlimit(-1.f,1.f,corr[b]);
        const float barH=std::abs(c)*ghalf;
        if(barH<0.5f) continue;
        const float x0=bandX0[b], bw=bandBW[b];

        if(c >= 0.f){
            // Corrélation positive : cyan → blanc selon intensité
            const juce::Colour col=Col::hot(Col::accent,c*0.35f);
            g.setColour(Col::cb(Col::viv(col.withAlpha(0.78f))));
            g.fillRect(x0+0.5f, cy-barH, bw, barH);
            g.setColour(Col::cb(Col::viv(col.brighter(0.2f))));
            g.fillRect(x0+0.5f, cy-barH, bw, 1.5f);   // cap haut
        } else {
            // Corrélation négative : rouge-orange selon intensité
            const float nc=-c;
            const juce::Colour col=Col::ink(juce::Colour(0xFFFF2200)).interpolatedWith(Col::ink(juce::Colour(0xFFFF7700)),nc*0.5f);
            g.setColour(Col::cb(Col::viv(col.withAlpha(0.78f))));
            g.fillRect(x0+0.5f, cy, bw, barH);
            g.setColour(Col::cb(Col::viv(col.brighter(0.2f))));
            g.fillRect(x0+0.5f, cy+barH-1.5f, bw, 1.5f);  // cap bas
        }
    }

    // Cadre de la bande soloée (par-dessus les barres)
    if(soloBand>=0 && soloBand<N){
        g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.65f))));
        g.drawRect(bandX0[soloBand]-1.f, padT, bandBW[soloBand]+2.f, gh, 1.2f);
    }

    // Axes
    g.setColour(Col::cb(Col::viv(Col::gridCtr.withAlpha(0.5f))));
    g.drawLine(padL, padT, padL, padT+gh, 0.7f);
    g.drawLine(padL, padT+gh, padL+gw, padT+gh, 0.7f);

    // ── Tooltip de survol : fréquence uniquement ───────────────────────────
    if(hoveredBand>=0 && hoveredBand<N){
        const float fx=bandX0[hoveredBand]+bandBW[hoveredBand]*0.5f;   // centre de la colonne
        g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.16f))));
        g.drawLine(fx,padT,fx,padT+gh,1.f);

        const float f=processor.getBandFreqs()[hoveredBand];
        const juce::String freqStr=(f>=1000.f)
            ?(juce::String(f/1000.f,(std::fmod(f,1000.f)==0.f)?0:2)+" kHz")
            :(juce::String((int)f)+" Hz");
        const float tfs=juce::jlimit(8.f,11.f,gh*.06f);
        juce::Font tipFont=Ui::iceland(tfs);
        juce::GlyphArrangement ga; ga.addLineOfText(tipFont,freqStr,0.f,0.f);
        const float tipW=ga.getNumGlyphs()>0?ga.getBoundingBox(0,ga.getNumGlyphs(),true).getWidth()+12.f:60.f;
        const float th=tfs+8.f;
        float tx=hoverPixX+8.f;
        if(tx+tipW>(float)W-4.f) tx=hoverPixX-tipW-8.f;
        const float ty=padT+4.f;
        g.setColour(Col::cb(Col::viv(Col::panel))); g.fillRoundedRectangle(tx,ty,tipW,th,3.f);
        g.setColour(Col::cb(Col::viv(Col::border))); g.drawRoundedRectangle(tx,ty,tipW,th,3.f,0.7f);
        g.setFont(tipFont); g.setColour(Col::cb(Col::viv(Col::accent)));
        g.drawText(freqStr,(int)(tx+6.f),(int)ty,(int)(tipW-7.f),(int)th,juce::Justification::centredLeft);
    }

    Ui::drawTitleDecor(g, (float)W);
    g.setFont(Ui::iceland((10.5f)).withExtraKerningFactor(0.08f));
    g.setColour(Col::cb(Col::viv(Col::textHi.withAlpha(0.85f))));
    g.drawFittedText(TR("MULTIBAND CORRELATOR"), 6,5,W-12,13,juce::Justification::left,1,0.7f);
    g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.4f))));
    g.drawText("+",(int)(W-14),4,10,9,juce::Justification::centred);
    g.setColour(Col::cb(Col::viv(Col::ink(juce::Colour(0xFFFF3300)).withAlpha(0.4f))));
    g.drawText("-",(int)(W-14),(int)(H-14),10,9,juce::Justification::centred);
}


//==============================================================================
// PanoramaLedDisplay
//==============================================================================
PanoramaLedDisplay::PanoramaLedDisplay(MerlinHost& p) : processor(p)
{
    std::fill(std::begin(inCorr), std::end(inCorr), 1.f);
    std::fill(std::begin(dbS),    std::end(dbS),    -120.f);
    addAndMakeVisible(relFader);
    relFader.setValue(processor.panoReleaseSec, juce::dontSendNotification);
    relFader.onValueChange=[this](float v){ processor.panoReleaseSec=v; };   // même release que le Panorama
    startTimerHz(60);
}

void PanoramaLedDisplay::resized()
{
    const float padT=22.f, padB=6.f;
    relFader.setBounds(2,(int)padT,(int)kReleaseFaderW-4,juce::jmax(10,(int)((float)getHeight()-padT-padB)));
    offKey=0;   // grille éteinte à refaire
}

// mêmes couleurs que le Panorama (heatColor) : écart au centre
juce::Colour PanoramaLedDisplay::ledColour(float dev)
{
    dev=juce::jlimit(0.f, 1.f, std::abs(dev));
    const juce::Colour stops[5] = { Col::accent, Col::ink(juce::Colour(0xFF30FF40)), Col::ink(juce::Colour(0xFFFFE030)),
                                    Col::ink(juce::Colour(0xFFFF8800)), Col::ink(juce::Colour(0xFFFF2020)) };
    const float seg=dev*4.f;
    const int   i=juce::jlimit(0,3,(int)seg);
    return stops[i].interpolatedWith(stops[i+1], seg-(float)i);
}

void PanoramaLedDisplay::timerCallback()
{
    const int N=juce::jlimit(0, NMAX, processor.getNumActiveBands());
    if(N<=0) return;
    processor.getBandPan   (inPan,  N);
    processor.getBandLevels(inDb,   N);
    processor.getBandCorr  (inCorr, N);
    // nombre de bandes connu (lancement) ou changé : grille à (re)dessiner même
    // sans son — sinon le module restait vide jusqu'au premier signal
    const bool layoutChanged=N!=nBands;
    if(layoutChanged){
        nBands=N; offKey=0;
        for(int b=0;b<N;++b){ panS[b]=inPan[b]; levS[b]=0.f; widS[b]=0.f; dbS[b]=inDb[b]; }
    }
    // position et largeur lissées ; niveau : montée rapide, retombée selon la
    // release du Panorama
    const float dt=1.f/(float)currentHz;
    const float kPan=1.f-std::exp(-dt/0.06f), kWid=1.f-std::exp(-dt/0.15f);
    const float kUp=1.f-std::exp(-dt/0.02f), kDown=1.f-std::exp(-dt/juce::jmax(0.02f, processor.panoReleaseSec));
    bool active=false;
    for(int b=0;b<N;++b){
        const float e=juce::jlimit(0.f, 1.f, (inDb[b]+60.f)/54.f);
        levS[b]+=(e-levS[b])*(e>levS[b] ? kUp : kDown);
        dbS[b] +=(inDb[b]-dbS[b])*(inDb[b]>dbS[b] ? kUp : kDown);
        panS[b]+=(juce::jlimit(-1.f, 1.f, inPan[b])-panS[b])*kPan;
        widS[b]+=(juce::jlimit(0.f, 1.f, (1.f-inCorr[b])*0.5f)-widS[b])*kWid;
        if(levS[b]>0.01f) active=true;
    }
    // une dernière image quand tout s'éteint (sinon les dernières LED restaient figées)
    if(active || wasActive || layoutChanged || hovering) repaint();
    wasActive=active;
}

void PanoramaLedDisplay::paint(juce::Graphics& g)
{
    const int W=getWidth(), H=getHeight();
    if(W<10||H<10) return;
    g.setColour(Col::cb(Col::viv(Col::bg))); g.fillRect(getLocalBounds());

    // ── cadre identique au Panorama ─────────────────────────────────────
    const float padL=kReleaseFaderW+juce::jlimit(16.f,28.f,W*.038f);
    const float padR=24.f, padT=22.f, padB=6.f;
    const float gw=(float)W-padL-padR, gh=(float)H-padT-padB;
    const float cy=padT+gh*0.5f;
    const int   N=nBands;
    const BandAxis axis(processor.getBandFreqs(), juce::jmax(1, N), padL, gw);

    g.setFont(Ui::iceland((7.5f)));
    g.setColour(Col::cb(Col::viv(Col::textMid.withAlpha(0.45f))));
    g.drawText("100",(int)(padL+gw)+2,(int)padT-1,30,9,juce::Justification::left);   // sous la ligne du titre
    g.drawText("50", (int)(padL+gw)+2,(int)(cy-gh*0.25f)-5,30,9,juce::Justification::left);
    g.drawText("0",  (int)(padL+gw)+2,(int)cy-5,30,9,juce::Justification::left);
    g.drawText("50", (int)(padL+gw)+2,(int)(cy+gh*0.25f)-5,30,9,juce::Justification::left);
    g.drawText("100",(int)(padL+gw)+2,(int)(padT+gh)-5,30,9,juce::Justification::left);
    g.setFont(Ui::iceland((8.f)));
    g.setColour(Col::cb(Col::viv(Col::ink(juce::Colour(0xFF3090FF)).withAlpha(0.7f))));
    g.drawText("L", 0,(int)padT-2,(int)padL,10,juce::Justification::centredRight);   // sous la ligne du titre
    g.setColour(Col::cb(Col::viv(Col::textMid.withAlpha(0.6f))));
    g.drawText("C", 0,(int)cy-5, (int)padL,10,juce::Justification::centredRight);
    g.setColour(Col::cb(Col::viv(Col::sideCol.withAlpha(0.7f))));
    g.drawText("R", 0,(int)(padT+gh)-6,(int)padL,10,juce::Justification::centredRight);

    Ui::drawTitleDecor(g, (float)W);
    g.setFont(Ui::iceland((10.5f)).withExtraKerningFactor(0.08f));
    g.setColour(Col::cb(Col::viv(Col::textHi.withAlpha(0.85f))));
    g.drawFittedText(TR("PANORAMA LED"),6,5,W-12,13,juce::Justification::left,1,0.7f);

    if(N<=0 || gw<10.f || gh<10.f) return;

    // ── LED : nombre impair (une LED pile au centre), pas vertical régulier ──
    int L=juce::jlimit(9, 25, (int)(gh/9.f));
    if((L&1)==0) --L;
    const float dy=gh/(float)(L-1);
    const float ledH=juce::jmax(2.f, dy*0.64f);
    auto ledRect=[&](int b, int k){
        const float bw=juce::jmax(2.f, axis.colW(b)*0.62f);
        const float x=axis.colX(b)+(axis.colW(b)-bw)*0.5f;
        return juce::Rectangle<float>(x, padT+(float)k*dy-ledH*0.5f, bw, ledH);
    };

    // grille éteinte en cache
    const float scale=g.getInternalContext().getPhysicalPixelScaleFactor();
    const int key=W*131+H*7+N*3+L+juce::roundToInt(scale*100.f)*17+Col::generation*7919;
    if(key!=offKey || !offGrid.isValid()){
        offKey=key;
        offGrid=juce::Image(juce::Image::ARGB, juce::jmax(1,juce::roundToInt((float)W*scale)), juce::jmax(1,juce::roundToInt((float)H*scale)), true);
        juce::Graphics og(offGrid);
        og.addTransform(juce::AffineTransform::scale(scale));
        og.setColour(Col::cb(Col::viv(Col::light(Col::paper ? 0.07f : 0.05f))));
        for(int b=0;b<N;++b)
            for(int k=0;k<L;++k) og.fillRoundedRectangle(ledRect(b,k), 1.5f);
        // repère du centre
        og.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.10f))));
        og.fillRect(padL, cy-0.5f, gw, 1.f);
    }
    g.drawImage(offGrid, getLocalBounds().toFloat());

    // LED allumées : position + voisines selon la largeur, éclat selon le niveau
    for(int b=0;b<N;++b){
        const float lev=levS[b];
        if(lev<0.01f) continue;
        const float pos=(panS[b]+1.f)*0.5f*(float)(L-1);
        const float reach=0.6f+widS[b]*(float)L*0.5f;
        const int k0=juce::jmax(0, (int)std::floor(pos-reach)), k1=juce::jmin(L-1, (int)std::ceil(pos+reach));
        for(int k=k0;k<=k1;++k){
            const float on=juce::jmax(0.f, 1.f-std::abs((float)k-pos)/reach)*(0.35f+0.65f*lev);
            if(on<0.02f) continue;
            const auto col=ledColour((float)k/(float)(L-1)*2.f-1.f);
            const auto r=ledRect(b,k);
            if(on>0.55f){   // halo des LED franchement allumées
                g.setColour(Col::cb(Col::viv(col.withAlpha(0.22f*on))));
                g.fillRoundedRectangle(r.expanded(2.f, 1.5f), 3.f);
            }
            g.setColour(Col::cb(Col::viv(col.withAlpha(0.2f+0.8f*on))));
            g.fillRoundedRectangle(r, 1.5f);
        }
    }

    // survol : bande la plus proche, position et niveau
    if(hovering && hoverX>=padL && hoverX<=padL+gw){
        const int b=axis.bandAt(hoverX);
        const float* F=processor.getBandFreqs();
        if(b>=0 && b<N && F!=nullptr){
            const float bx=axis.colX(b)+axis.colW(b)*0.5f;
            const float by=padT+(panS[b]+1.f)*0.5f*gh;
            g.setColour(Col::cb(Col::viv(Col::accent.withAlpha(0.35f))));
            g.drawVerticalLine((int)bx, padT, padT+gh);
            const float p=panS[b];
            const juce::String panTxt = std::abs(p)<0.03f ? juce::String("C")
                                      : juce::String(p<0.f ? "L " : "R ")+juce::String(juce::roundToInt(std::abs(p)*100.f))+" %";
            SpectroReadout::drawLines(g, getLocalBounds().toFloat(), { bx, by }, SpectroReadout::formatHz(F[b]), panTxt,
                                      dbS[b]<=-119.f ? juce::String("--") : juce::String(dbS[b],1)+" dB");
        }
    }
}


juce::String NeuAnimButton::getTooltip()
{
    const auto t=juce::TextButton::getTooltip();
    if(t.isNotEmpty()) return t;
    if(getButtonText()=="HOLD") return TR("Fige l'image (cliquer à nouveau pour reprendre)");
    return {};
}

juce::String ReleaseFader::getTooltip()
{
    const auto t=juce::SettableTooltipClient::getTooltip();
    if(t.isNotEmpty()) return t;
    if(label=="REL")  return TR("Retombée : vitesse à laquelle l'affichage redescend (double-clic : valeur d'origine)");
    if(label=="TIME") return TR("Durée d'historique affichée (double-clic : valeur d'origine)");
    if(label=="AMP")  return TR("Amplitude : zoom vertical du tracé (double-clic : 1x)");
    return {};
}
} // namespace Merlin
