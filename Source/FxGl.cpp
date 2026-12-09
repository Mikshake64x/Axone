#include "FxGl.h"
#include "PluginProcessor.h"
#include "FxUi.h"

using namespace juce::gl;

namespace FxGl
{
static const char* kVS = R"(#version 150
in vec2 pos;
in vec4 col;
out vec4 vCol;
void main() { vCol = col; gl_Position = vec4(pos, 0.0, 1.0); }
)";
static const char* kFS = R"(#version 150
in vec4 vCol;
out vec4 frag;
void main() { frag = vCol; }
)";

LineView::LineView (AxoneProcessor& p) : GpuModuleBase (p.scopeHost), proc (p)
{
    theme = Theme::current();
    frame.useTheme();
    addAndMakeVisible (frame);
    setGraphics (4, true, 60);
    setCompositeAsImage (true);   // 1.1.59 : pose dans la fenetre d'effet, par-dessus les commandes du synthe
}

LineView::~LineView() { detachGL(); }

void LineView::setTheme (const Theme& t)
{
    { const juce::SpinLock::ScopedLockType sl (lock); theme = t; }
    ++themeVersion;
    repaint();
}

Theme LineView::getTheme()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return theme;
}

void LineView::push (float x, float y, juce::Colour c)
{
    verts.push_back ({ x / cw * 2.0f - 1.0f, 1.0f - y / ch * 2.0f, c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), c.getFloatAlpha() });
}

// trait epais : deux triangles par segment (l'anticrenelage lisse les jointures)
void LineView::line (const float* xs, const float* ys, int n, juce::Colour c, float width)
{
    const float hw = juce::jmax (0.5f, width * 0.5f);
    for (int i = 0; i + 1 < n; ++i)
    {
        const float dx = xs[i + 1] - xs[i], dy = ys[i + 1] - ys[i];
        const float len = std::sqrt (dx * dx + dy * dy);
        if (len < 1.0e-4f) continue;
        const float nx = -dy / len * hw, ny = dx / len * hw;
        // un peu de recouvrement aux jointures
        const float ex = dx / len * hw * 0.5f, ey = dy / len * hw * 0.5f;
        const float x0 = xs[i] - ex, y0 = ys[i] - ey, x1 = xs[i + 1] + ex, y1 = ys[i + 1] + ey;
        push (x0 + nx, y0 + ny, c); push (x0 - nx, y0 - ny, c); push (x1 + nx, y1 + ny, c);
        push (x1 + nx, y1 + ny, c); push (x0 - nx, y0 - ny, c); push (x1 - nx, y1 - ny, c);
    }
}

void LineView::fill (const float* xs, const float* ys, int n, float baseY, juce::Colour c)
{
    for (int i = 0; i + 1 < n; ++i)
    {
        push (xs[i], ys[i], c); push (xs[i], baseY, c); push (xs[i + 1], ys[i + 1], c);
        push (xs[i + 1], ys[i + 1], c); push (xs[i], baseY, c); push (xs[i + 1], baseY, c);
    }
}

void LineView::dot (float x, float y, float r, juce::Colour c)
{
    const int seg = 16;
    for (int i = 0; i < seg; ++i)
    {
        const float a0 = juce::MathConstants<float>::twoPi * (float) i / (float) seg, a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) seg;
        push (x, y, c); push (x + r * std::cos (a0), y + r * std::sin (a0), c); push (x + r * std::cos (a1), y + r * std::sin (a1), c);
    }
}

void LineView::newOpenGLContextCreated()
{
    onContextCreated();
    glFailed = false;
    prog = compileProgram (kVS, kFS);
    if (prog == nullptr) return;
    GLint prevVao = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGenVertexArrays (1, &vao);
    glBindVertexArray (vao);
    glGenBuffers (1, &vbo);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    const GLint lp = glGetAttribLocation (prog->getProgramID(), "pos");
    const GLint lc = glGetAttribLocation (prog->getProgramID(), "col");
    if (lp >= 0) { glEnableVertexAttribArray ((GLuint) lp); glVertexAttribPointer ((GLuint) lp, 2, GL_FLOAT, GL_FALSE, sizeof (Vtx), nullptr); }
    if (lc >= 0) { glEnableVertexAttribArray ((GLuint) lc); glVertexAttribPointer ((GLuint) lc, 4, GL_FLOAT, GL_FALSE, sizeof (Vtx), (void*) (2 * sizeof (float))); }
    glBindVertexArray ((GLuint) prevVao);
}

void LineView::renderGL()
{
    drawnSig = stateSig();
    const Theme t = getTheme();
    // surface entiere a la couleur du panneau, puis le fond de l'ecran sur la zone du composant
    GLint vp[4] { 0, 0, 0, 0 };
    glGetIntegerv (GL_VIEWPORT, vp);
    glDisable (GL_SCISSOR_TEST);
    glClearColor (t.panel.getFloatRed(), t.panel.getFloatGreen(), t.panel.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);
    glEnable (GL_SCISSOR_TEST);
    glScissor (vp[0], vp[1], vp[2], vp[3]);
    glClearColor (t.inset.getFloatRed(), t.inset.getFloatGreen(), t.inset.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);
    glDisable (GL_SCISSOR_TEST);
    if (prog == nullptr || vao == 0) return;
    applyVsync();

    cw = (float) juce::jmax (1, getWidth());
    ch = (float) juce::jmax (1, getHeight());
    verts.clear();
    build (cw, ch, frameClockMs() * 0.001, t);
    if (verts.empty()) return;

    GLint prevVao = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    glViewport (vp[0], vp[1], vp[2], vp[3]);
    glEnable (GL_BLEND);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    prog->use();
    glBindVertexArray (vao);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (verts.size() * sizeof (Vtx)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays (GL_TRIANGLES, 0, (GLsizei) verts.size());
    glBindVertexArray ((GLuint) prevVao);
}

void LineView::closingGL()
{
    if (vbo) { glDeleteBuffers (1, &vbo); vbo = 0; }
    if (vao) { glDeleteVertexArrays (1, &vao); vao = 0; }
    prog.reset();
}

//==============================================================================
static float pvf (AxoneProcessor& p, const char* id)
{
    return FxUi::pv (p, id);   // 1.1.62 : reglages de l'exemplaire de la fenetre ouverte
}

// zone utile du graphe (marges pour les textes du calque 2D)
static juce::Rectangle<float> chorusArea (float w, float h) { return { 60.0f, 16.0f, w - 60.0f - 64.0f, h - 32.0f }; }

void ChorusView::build (float w, float h, double tSec, const Theme& t)
{
    const auto a = chorusArea (w, h);
    const int n = 2 + (int) pvf (proc, "ch_voices");
    const float rate = pvf (proc, "ch_rate"), delay = pvf (proc, "ch_delay"), spread = pvf (proc, "ch_spread");
    const float dep = pvf (proc, "ch_depth") * juce::jmin (delay, 8.0f) * 0.9f;
    const bool on = pvf (proc, "ch_on") > 0.5f;
    auto y = [&] (float ms) { return a.getBottom() - ms / 40.0f * a.getHeight(); };
    // graduations
    for (int ms = 0; ms <= 40; ms += 10)
    {
        const float xs[] { a.getX(), a.getRight() + 50.0f }, ys[] { y ((float) ms), y ((float) ms) };
        line (xs, ys, 2, t.grid.interpolatedWith (t.inset, 0.5f), 1.0f);
    }
    // bande DELAY +- DEPTH
    {
        const float xs[] { a.getX(), a.getRight() + 50.0f }, ys[] { y (delay + dep), y (delay + dep) };
        fill (xs, ys, 2, y (delay - dep), FxUi::colour (1).withAlpha (0.09f));
    }
    const auto left = juce::Colour (t.dark ? 0xff5aa9f0 : 0xff1c7ed6), right = juce::Colour (t.dark ? 0xffff6f96 : 0xffd6456a);
    constexpr int N = 220;
    float xs[N + 1], ys[N + 1];
    for (int v = 0; v < n; ++v)
    {
        const double ph = juce::MathConstants<double>::twoPi * (double) v / n;
        const float pan = ((float) v / (float) (n - 1)) * 2.0f - 1.0f;
        for (int s = 0; s <= N; ++s)
        {
            const double tt = tSec - 4.0 + 4.0 * s / N;
            const float ms = delay + dep * (float) std::sin (juce::MathConstants<double>::twoPi * rate * tt + ph);
            xs[s] = a.getX() + (float) s / (float) N * a.getWidth();
            ys[s] = y (ms);
        }
        // couleur pleine (pas de transparence : les jointures des traits se verraient)
        const auto c = left.interpolatedWith (right, 0.5f + 0.5f * pan * spread).interpolatedWith (t.inset, on ? 0.0f : 0.55f);
        line (xs, ys, N + 1, c, 2.6f);
        dot (xs[N], ys[N], 5.5f, c);
    }
}

// eteint : le dessin s'arrete (une image fixe) ; allume : il ondule a 60 i/s
bool ChorusView::animating() { return pvf (proc, "ch_on") > 0.5f; }
juce::int64 ChorusView::paramSig()
{
    juce::int64 h = 0;
    for (auto* k : { "ch_on", "ch_voices", "ch_rate", "ch_depth", "ch_delay", "ch_spread" })
        h = h * 1000003 + (juce::int64) juce::roundToInt (pvf (proc, k) * 1000.0f);
    return h;
}

void ChorusView::paint (juce::Graphics& g)
{
    paintGlImage (g);   // 1.1.59 : ecran pose dans la fenetre d'effet (mode image)
    const auto a = chorusArea ((float) getWidth(), (float) getHeight());
    g.setFont (Soft::mono (10.5f));
    g.setColour (Soft::muted);
    for (int ms = 0; ms <= 40; ms += 10)
        g.drawText (juce::String (ms) + " ms", juce::Rectangle<float> (12.0f, a.getBottom() - (float) ms / 40.0f * a.getHeight() - 8.0f, 46.0f, 16.0f), juce::Justification::centredLeft);
    g.drawText (U8 ("retard de chaque voix \xc2\xb7 bande : DELAY \xc2\xb1 DEPTH"), juce::Rectangle<float> (a.getX() + 6.0f, 2.0f, 400.0f, 14.0f), juce::Justification::centredLeft);
}

//------------------------------------------------------------------------------
static juce::Rectangle<float> tailArea (float w, float h) { return { 56.0f, 14.0f, w - 56.0f - 18.0f, h - 28.0f }; }

void TailView::build (float w, float h, double, const Theme& t)
{
    const auto a = tailArea (w, h);
    const auto& m = proc.fx.tail (id);
    const int K = Fx::TailMeter::kN;
    const int w0 = m.w.load (std::memory_order_acquire);
    const float mid = a.getCentreY(), half = a.getHeight() * 0.5f - 2.0f;
    auto lvl = [] (float v) { const float db = 20.0f * std::log10 (juce::jmax (1.0e-6f, v)); return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
    // graduations : -20 et -40 dB, et le milieu
    for (float db : { -20.0f, -40.0f })
        for (int side = 0; side < 2; ++side)
        {
            const float yy = mid + (side == 0 ? -1.0f : 1.0f) * ((db + 60.0f) / 60.0f) * half;
            const float xs[] { a.getX(), a.getRight() }, ys[] { yy, yy };
            line (xs, ys, 2, t.grid.interpolatedWith (t.inset, 0.65f), 1.0f);
        }
    { const float xs[] { a.getX(), a.getRight() }, ys[] { mid, mid }; line (xs, ys, 2, t.grid, 1.0f); }
    const auto col = FxUi::colour (Fx::typeOf (id) == Fx::DELAY ? 2 : 3);
    const auto col2 = col.interpolatedWith (t.ink, 0.25f);
    static thread_local std::vector<float> xs, yl, yr;
    xs.resize ((size_t) K); yl.resize ((size_t) K); yr.resize ((size_t) K);
    for (int i = 0; i < K; ++i)
    {
        const int k = (w0 + i) % K;   // le plus ancien a gauche
        xs[(size_t) i] = a.getX() + (float) i / (float) (K - 1) * a.getWidth();
        yl[(size_t) i] = mid - lvl (m.l[(size_t) k].load (std::memory_order_relaxed)) * half;
        yr[(size_t) i] = mid + lvl (m.r[(size_t) k].load (std::memory_order_relaxed)) * half;
    }
    fill (xs.data(), yl.data(), K, mid, col.withAlpha (0.22f));
    fill (xs.data(), yr.data(), K, mid, col2.withAlpha (0.22f));
    line (xs.data(), yl.data(), K, col, 1.8f);
    line (xs.data(), yr.data(), K, col2, 1.8f);
}

// la queue ne defile que si l'effet est allume ET qu'il reste du son dans la fenetre de 3 s
bool TailView::animating()
{
    if (pvf (proc, Fx::typeOf (id) == Fx::DELAY ? "dl_on" : "rv_on") < 0.5f) return false;
    const auto& m = proc.fx.tail (id);
    for (int i = 0; i < Fx::TailMeter::kN; ++i)
        if (m.l[(size_t) i].load (std::memory_order_relaxed) > 1.0e-5f || m.r[(size_t) i].load (std::memory_order_relaxed) > 1.0e-5f) return true;
    return false;
}
juce::int64 TailView::paramSig() { return pvf (proc, Fx::typeOf (id) == Fx::DELAY ? "dl_on" : "rv_on") > 0.5f ? 1 : 0; }

void TailView::paint (juce::Graphics& g)
{
    paintGlImage (g);   // 1.1.59 : ecran pose dans la fenetre d'effet (mode image)
    const auto a = tailArea ((float) getWidth(), (float) getHeight());
    g.setFont (Soft::font (11.0f, true));
    g.setColour (Soft::muted);
    g.drawText ("G", juce::Rectangle<float> (14.0f, a.getY(), 20.0f, a.getHeight() * 0.5f), juce::Justification::centredLeft);
    g.drawText ("D", juce::Rectangle<float> (14.0f, a.getCentreY(), 20.0f, a.getHeight() * 0.5f), juce::Justification::centredLeft);
    g.setColour (FxUi::colour (Fx::typeOf (id) == Fx::DELAY ? 2 : 3));
    g.drawText ("EN DIRECT", juce::Rectangle<float> (a.getX() + 6.0f, 1.0f, 200.0f, 13.0f), juce::Justification::centredLeft);
    g.setColour (Soft::muted);
    g.setFont (Soft::mono (10.0f));
    g.drawText (U8 ("3 s \xe2\x86\x92 maintenant \xc2\xb7 0 / \xe2\x88\x92" "60 dB"), juce::Rectangle<float> (a.getRight() - 260.0f, 1.0f, 256.0f, 13.0f), juce::Justification::centredRight);
}
} // namespace FxGl
