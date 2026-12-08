#include "GpuWaveView.h"
#include "PluginProcessor.h"
#include "Wavetable.h"
#include "SoftLook.h"

using namespace juce::gl;

//==============================================================================
// Shaders. Placement commun : 'oblique' (Standard, Neon : frames decalees en
// diagonale, comme l'ancienne vue) ou 3D (Maillage, Cristal : surface vue de
// trois quarts, phase de gauche a droite, frames vers le fond).
//==============================================================================
static const char* kCommon = R"(
uniform sampler2D tbl;
uniform sampler2D tbl2;  // table 2 (morphing)
uniform float rows;      // frames dans la texture
uniform float rows2;
uniform float mixAmt;    // 0 : table 1, 1 : table 2
uniform int   proj;      // 0 oblique, 1 3D
uniform vec2  ang;       // lacet, tangage
uniform vec3  ext;       // demi-largeur, hauteur, demi-profondeur
uniform vec2  fit;
float t1At(vec2 q) { return texture(tbl, vec2((clamp(q.x, 0.0, 1.0)*255.0 + 0.5)/256.0, (clamp(q.y, 0.0, 1.0)*(rows - 1.0) + 0.5)/rows)).r; }
float t2At(vec2 q) { return texture(tbl2, vec2((clamp(q.x, 0.0, 1.0)*255.0 + 0.5)/256.0, (clamp(q.y, 0.0, 1.0)*(rows2 - 1.0) + 0.5)/rows2)).r; }
float tblAt(vec2 q) { return mixAmt <= 0.0005 ? t1At(q) : (mixAmt >= 0.9995 ? t2At(q) : mix(t1At(q), t2At(q), mixAmt)); }
vec3 world(vec2 q, float h) { return vec3((q.x*2.0 - 1.0)*ext.x, h*ext.y, (1.0 - 2.0*q.y)*ext.z); }
vec3 rotv(vec3 p)
{
    float cy = cos(ang.x), sy = sin(ang.x), cp = cos(ang.y), sp = sin(ang.y);
    vec3 a = vec3(cy*p.x + sy*p.z, p.y, -sy*p.x + cy*p.z);
    return vec3(a.x, cp*a.y - sp*a.z, sp*a.y + cp*a.z);
}
vec3 unrot(vec3 p)
{
    float cy = cos(ang.x), sy = sin(ang.x), cp = cos(ang.y), sp = sin(ang.y);
    vec3 a = vec3(p.x, cp*p.y + sp*p.z, -sp*p.y + cp*p.z);
    return vec3(cy*a.x - sy*a.z, a.y, sy*a.x + cy*a.z);
}
vec4 place(vec2 q, float h)
{
    if (proj == 2) return vec4(-0.94 + 1.88*q.x, h*0.72, 0.0, 1.0);
    if (proj == 0)
        return vec4(-1.0 + 2.0*(0.05 + q.y*0.32 + q.x*0.58), -1.0 + 2.0*(0.20 + q.y*0.52 + h*0.12), q.y*0.5, 1.0);
    vec3 c = rotv(world(q, h));
    return vec4(c.x*fit.x, c.y*fit.y, -c.z*0.2, 1.0);
}
)";

static const std::string kSurfVS = std::string ("#version 150\nin vec2 uv;\nout vec2 vUV;\nout float vH;\nout vec3 vPos;\n") + kCommon + R"(
void main() { float h = tblAt(uv); vUV = uv; vH = h; vPos = world(uv, h); gl_Position = place(uv, h); }
)";

static const std::string kSurfFS = std::string ("#version 150\nin vec2 vUV;\nin float vH;\nin vec3 vPos;\nout vec4 frag;\n") + kCommon + R"(
uniform int  mode;       // 0 cristal, 1 cristal clair, 2 aplat (masque du maillage)
uniform vec3 flatCol;
vec3 crystal(float t)
{
    t = clamp(t, 0.0, 1.0);
    const vec3 g = vec3(0.10, 0.60, 0.22), g2 = vec3(0.36, 0.86, 0.20), y = vec3(1.0, 0.90, 0.15);
    const vec3 o = vec3(1.0, 0.52, 0.06), r = vec3(0.92, 0.12, 0.10), v = vec3(0.62, 0.18, 0.92);
    if (t < 0.35) return mix(g, g2, t/0.35);
    if (t < 0.55) return mix(g2, y, (t - 0.35)/0.20);
    if (t < 0.72) return mix(y, o, (t - 0.55)/0.17);
    if (t < 0.92) return mix(o, r, (t - 0.72)/0.20);
    return mix(r, v, (t - 0.92)/0.08);
}
vec3 softRamp(float t)
{
    t = clamp(t, 0.0, 1.0)*4.0;
    vec3 s0 = vec3(0.31, 0.27, 0.90), s1 = vec3(0.49, 0.36, 0.90), s2 = vec3(0.69, 0.38, 0.82), s3 = vec3(0.84, 0.27, 0.42), s4 = vec3(0.94, 0.59, 0.35);
    if (t < 1.0) return mix(s0, s1, t);
    if (t < 2.0) return mix(s1, s2, t - 1.0);
    if (t < 3.0) return mix(s2, s3, t - 2.0);
    return mix(s3, s4, t - 3.0);
}
float lineMask(float c)
{
    float w = max(fwidth(c), 1e-5);
    float px = abs(fract(c + 0.5) - 0.5)/w;
    float dens = clamp(1.0 - (w - 0.25)*3.0, 0.0, 1.0);
    return (1.0 - smoothstep(0.55, 1.45, px))*dens;
}
void main()
{
    if (mode == 2) { frag = vec4(flatCol, 1.0); return; }
    float du = 1.0/255.0, dv = 1.0/max(rows - 1.0, 1.0);
    float hx = (tblAt(vUV + vec2(du, 0.0)) - tblAt(vUV - vec2(du, 0.0)))*ext.y/(4.0*ext.x*du);
    float hz = (tblAt(vUV + vec2(0.0, dv)) - tblAt(vUV - vec2(0.0, dv)))*ext.y/(-4.0*ext.z*dv);
    vec3 n = normalize(vec3(-hx, 1.0, -hz));
    vec3 V = normalize(unrot(vec3(0.0, 0.0, 1.0)));
    if (dot(n, V) < 0.0) n = -n;
    float t = clamp(vH*0.5 + 0.5, 0.0, 1.0);
    vec3 L1 = normalize(vec3(3.0, 7.0, -6.0)), L2 = normalize(vec3(-4.0, 6.0, 5.0));
    float d1 = max(dot(n, L1), 0.0), d2 = max(dot(n, L2), 0.0);
    float s1 = pow(max(dot(n, normalize(L1 + V)), 0.0), 90.0);
    vec3 col;
    if (mode == 1) col = softRamp(t)*(0.55 + 0.35*d1 + 0.45*d2) + vec3(1.0)*s1*0.6;
    else           col = crystal(t)*(0.32 + 0.35*d1 + 0.45*d2) + vec3(0.60, 1.0, 0.93)*s1*0.75;
    float g = max(lineMask(vUV.x*32.0), lineMask(vUV.y*(rows - 1.0)*0.5));
    col *= 1.0 - (mode == 1 ? 0.18 : 0.24)*g;
    frag = vec4(col, 1.0);
}
)";

static const std::string kLineVS = std::string ("#version 150\nin vec2 uv;\nout float vDepth;\n") + kCommon + R"(
void main() { vDepth = uv.y; gl_Position = place(uv, tblAt(uv)); }
)";

static const std::string kLineFS = R"(#version 150
in float vDepth;
out vec4 frag;
uniform vec4 col;
uniform float fade;     // opacite au fond (1 = pas de fondu)
void main() { frag = vec4(col.rgb, col.a*mix(1.0, fade, vDepth)); }
)";

static const std::string kRibVS = std::string ("#version 150\nin vec2 us;\n") + kCommon + R"(
uniform float pos, pos2, k, k2, halfW, lift;
uniform vec2 vp;
// forme jouee : table 1 a sa position, table 2 a la sienne, melangees par le morph
float bx(float u, float kk) { float x = clamp(u, 0.0, 0.9995); if (abs(kk - 1.0) > 1e-4) x = x/(x + kk*(1.0 - x)); return x; }
float hb(float u) { return mix(t1At(vec2(bx(u, k), pos)), t2At(vec2(bx(u, k2), pos2)), mixAmt); }
void main()
{
    float u = us.x, e = 1.0/200.0;
    vec4 a = place(vec2(u, pos), hb(u));
    float u2 = u < 1.0 - e ? u + e : u - e;
    vec4 b = place(vec2(u2, pos), hb(u2));
    vec2 d = (b.xy - a.xy)*vp;
    if (u2 < u) d = -d;
    vec2 nrm = normalize(vec2(-d.y, d.x) + vec2(1e-6));
    a.xy += nrm*us.y*halfW*2.0/vp;
    a.z -= lift;
    gl_Position = a;
}
)";

static const std::string kRibFS = R"(#version 150
out vec4 frag;
uniform vec4 col;
void main() { frag = col; }
)";

//==============================================================================
GpuWaveView::GpuWaveView (AxoneProcessor& p, int o) : GpuModuleBase (p.scopeHost), proc (p), osc (o)
{
    setGraphics (4, true, 60);
    addAndMakeVisible (frame);
}

GpuWaveView::~GpuWaveView()
{
    detachGL();
}

void GpuWaveView::setStyle (int s)
{
    style = juce::jlimit (0, numStyles - 1, s);
    repaint();
}

// thread de messages : table changee -> texture a renvoyer ; position jouee
void GpuWaveView::uiTick()
{
    for (int ti = 0; ti < 2; ++ti)
    {
    const auto* t = proc.getTable (osc + 2 * ti);
    if (t != nullptr && t != lastTable[ti])
    {
        lastTable[ti] = t;
        const int rowsN = juce::jmin (t->numFrames, kMaxRows);
        std::vector<float> d ((size_t) (rowsN * kCols));
        for (int r = 0; r < rowsN; ++r)
        {
            const int f = rowsN == 1 ? 0 : juce::roundToInt ((float) r * (float) (t->numFrames - 1) / (float) (rowsN - 1));
            const float* src = t->rawFrame (f);
            for (int c = 0; c < kCols; ++c)
            {
                const float x = (float) c / (float) (kCols - 1) * (float) (Wavetable::N - 1);
                const int i0 = (int) x;
                const float fr = x - (float) i0;
                d[(size_t) (r * kCols + c)] = src[i0] + fr * (src[juce::jmin (Wavetable::N - 1, i0 + 1)] - src[i0]);
            }
        }
        {
            const juce::SpinLock::ScopedLockType sl (dataLock);
            data[ti].swap (d);
            dataRows[ti] = rowsN;
        }
        ++dataVersion[ti];
    }
    }
    const bool live = proc.engine.activeVoices.load() > 0;
    // sans note : la valeur avec les macros et les LFO (on voit la modulation tourner)
    static const int tMorph[2] { Params::modTargetIndex ("o1_morph"), Params::modTargetIndex ("o2_morph") };
    // table 2 : ses reglages, ou ceux de la table 1 quand LINK les lie
    auto& en = proc.engine;
    posA   = live ? en.dispPos[osc].load()   : en.previewTable (osc, 0, 0);
    pos2A  = live ? en.dispPos2[osc].load()  : en.previewTable (osc, 0, 1);
    bendA  = live ? en.dispBend[osc].load()  : en.previewTable (osc, 1, 0);
    bend2A = live ? en.dispBend2[osc].load() : en.previewTable (osc, 1, 1);
    // 1.1.53 : l'ecran montre ce qu'on entend (MORPH 0 % = table 1, 100 % = table 2, entre les
    // deux le melange), quel que soit l'onglet ouvert. Seule exception : apres un clic sur un
    // onglet ou un reglage de sa POSITION / son BEND, cette table est montree 1,5 s.
    // (1.1.51 montrait l'onglet ouvert a 0 et 100 % : a 100 % on revoyait la table 1.)
    const float morph = juce::jlimit (0.0f, 1.0f, live ? proc.engine.dispMorph[osc].load() : proc.engine.previewValue (tMorph[osc]));
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (lastMorph < 0.0f) lastMorph = morph;
    if (std::abs (morph - lastMorph) > 0.002f) { lastMorph = morph; morphMovedMs = now; }
    {
        const juce::String pre (osc == 0 ? "o1_" : "o2_");
        auto raw = [this] (const juce::String& id) { auto* a = proc.apvts.getRawParameterValue (id); return a != nullptr ? a->load() : 0.0f; };
        const float tp = raw (pre + (tab == 0 ? "pos" : "pos2")), tb = raw (pre + (tab == 0 ? "bend" : "bend2"));
        if (tab != lastTab) { if (lastTab >= 0) tabShownMs = now; lastTab = tab; }
        else if (std::abs (tp - lastTabPos) > 1.0e-4f || std::abs (tb - lastTabBend) > 1.0e-4f) tabShownMs = now;
        lastTabPos = tp; lastTabBend = tb;
    }
    const bool morphMoving = now - morphMovedMs < 700.0;
    const bool showTab = ! morphMoving && now - tabShownMs < 1500.0;
    const float target = showTab ? (float) tab : morph;
    mixShown += (target - mixShown) * 0.35f;   // passage en douceur
    if (std::abs (target - mixShown) < 0.002f) mixShown = target;
    mixA = mixShown;
    const int pct = morphMoving ? juce::roundToInt (morph * 100.0f) : -1;   // le % seulement pendant le mouvement
    if (pct != shownMorph) { shownMorph = pct; repaint(); }
}

//==============================================================================
void GpuWaveView::newOpenGLContextCreated()
{
    glFailed = false;
    surfProg   = compileProgram (kSurfVS.c_str(), kSurfFS.c_str());
    lineProg   = compileProgram (kLineVS.c_str(), kLineFS.c_str());
    ribbonProg = compileProgram (kRibVS.c_str(), kRibFS.c_str());
    if (surfProg == nullptr || lineProg == nullptr || ribbonProg == nullptr) return;

    GLint prevVao = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    auto attrib = [] (juce::OpenGLShaderProgram& prog, const char* name)
    {
        const GLint loc = glGetAttribLocation (prog.getProgramID(), name);
        if (loc >= 0) { glEnableVertexAttribArray ((GLuint) loc); glVertexAttribPointer ((GLuint) loc, 2, GL_FLOAT, GL_FALSE, 2 * sizeof (float), nullptr); }
    };
    auto makeVao = [&] (unsigned int& vao, unsigned int& vbo, const std::vector<float>& v, juce::OpenGLShaderProgram& prog, const char* name)
    {
        glGenVertexArrays (1, &vao);
        glBindVertexArray (vao);
        glGenBuffers (1, &vbo);
        glBindBuffer (GL_ARRAY_BUFFER, vbo);
        glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (v.size() * sizeof (float)), v.data(), GL_STATIC_DRAW);
        attrib (prog, name);
    };

    // surface : grille + triangles
    std::vector<float> g;
    for (int r = 0; r < kMeshRows; ++r)
        for (int c = 0; c < kMeshCols; ++c)
        { g.push_back ((float) c / (float) (kMeshCols - 1)); g.push_back ((float) r / (float) (kMeshRows - 1)); }
    std::vector<unsigned int> idx;
    for (int r = 0; r + 1 < kMeshRows; ++r)
        for (int c = 0; c + 1 < kMeshCols; ++c)
        {
            const unsigned int a = (unsigned int) (r * kMeshCols + c), b = a + 1, d = a + (unsigned int) kMeshCols, e = d + 1;
            idx.insert (idx.end(), { a, b, d, b, e, d });
        }
    makeVao (vaoSurf, vboSurf, g, *surfProg, "uv");
    glGenBuffers (1, &eboSurf);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, eboSurf);
    glBufferData (GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr) (idx.size() * sizeof (unsigned int)), idx.data(), GL_STATIC_DRAW);
    surfIndexCount = (int) idx.size();

    // lignes par frame
    std::vector<float> rv;
    for (int r = 0; r < kLineRows; ++r)
        for (int c = 0; c < kLineCols; ++c)
        { rv.push_back ((float) c / (float) (kLineCols - 1)); rv.push_back ((float) r / (float) (kLineRows - 1)); }
    makeVao (vaoRows, vboRows, rv, *lineProg, "uv");

    // lignes dans la profondeur (maillage)
    std::vector<float> cv;
    for (int c = 0; c < kLineRows; ++c)
        for (int r = 0; r < kMeshRows; ++r)
        { cv.push_back ((float) c / (float) (kLineRows - 1)); cv.push_back ((float) r / (float) (kMeshRows - 1)); }
    makeVao (vaoCols, vboCols, cv, *lineProg, "uv");

    // ruban de la frame jouee
    std::vector<float> bv;
    for (int i = 0; i < 256; ++i)
    {
        const float u = (float) i / 255.0f;
        bv.insert (bv.end(), { u, -1.0f, u, 1.0f });
    }
    makeVao (vaoRib, vboRib, bv, *ribbonProg, "us");

    glBindVertexArray ((GLuint) prevVao);
    glBindBuffer (GL_ARRAY_BUFFER, 0);

    glGenTextures (2, tex);
    for (auto t : tex)
    {
        glBindTexture (GL_TEXTURE_2D, t);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture (GL_TEXTURE_2D, 0);
    uploadedVersion[0] = uploadedVersion[1] = -1;

    onContextCreated();
}

void GpuWaveView::closingGL()
{
    for (auto* b : { &vboSurf, &eboSurf, &vboRows, &vboCols, &vboRib }) if (*b) { glDeleteBuffers (1, b); *b = 0; }
    for (auto* a : { &vaoSurf, &vaoRows, &vaoCols, &vaoRib }) if (*a) { glDeleteVertexArrays (1, a); *a = 0; }
    if (tex[0]) { glDeleteTextures (2, tex); tex[0] = tex[1] = 0; }
    surfProg.reset(); lineProg.reset(); ribbonProg.reset();
}

// empreinte de ce qui est dessine : position, bend, morph, style, tables, taille, couleurs
juce::int64 GpuWaveView::stateSig() const
{
    auto q = [] (float v) { return (juce::int64) juce::roundToInt (v * 2000.0f); };
    juce::int64 h = q (posA.load()) * 1000003 ^ q (pos2A.load()) * 7919 ^ q (bendA.load()) * 104729 ^ q (bend2A.load()) * 15485863 ^ q (mixA.load()) * 1299709;
    h ^= (juce::int64) style.load() * 15485863 ^ (juce::int64) dataVersion[0].load() * 32452843 ^ (juce::int64) dataVersion[1].load() * 49979687;
    h ^= (juce::int64) getWidth() * 67867967 ^ (juce::int64) getHeight() * 86028121 ^ (juce::int64) panelColour.getARGB() * 3 ^ (juce::int64) theme.accent.getARGB();
    h ^= (juce::int64) uploadedVersion[0] * 179424673 ^ (juce::int64) uploadedVersion[1] * 2038074743;
    return h;
}

void GpuWaveView::renderGL()
{
    drawnSig = stateSig();
    lastFrameMs = juce::Time::getMillisecondCounter();
    const int st = style.load();
    const bool dark = st == Neon || st == Crystal;
    const auto bg = dark ? juce::Colour (st == Neon ? 0xff070b14 : 0xff06080e) : theme.insetBg;
    // Cadre propre a toutes les echelles : la surface entiere prend la couleur du
    // panneau, puis le fond de l'ecran exactement sur la zone du composant (celle
    // que JUCE donne). Avant, une bande d'1 px restait du fond de l'ecran (liseré).
    GLint vp[4] { 0, 0, 0, 0 };
    glGetIntegerv (GL_VIEWPORT, vp);
    glDisable (GL_SCISSOR_TEST);
    glClearColor (panelColour.getFloatRed(), panelColour.getFloatGreen(), panelColour.getFloatBlue(), 1.0f);
    glClearDepth (1.0);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable (GL_SCISSOR_TEST);
    glScissor (vp[0], vp[1], vp[2], vp[3]);
    glClearColor (bg.getFloatRed(), bg.getFloatGreen(), bg.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);
    glDisable (GL_SCISSOR_TEST);
    if (surfProg == nullptr || lineProg == nullptr || ribbonProg == nullptr || tex[0] == 0) return;
    applyVsync();

    const float scale = renderingScale();   // epaisseur des traits
    const int pw = juce::jmax (1, (int) vp[2]), ph = juce::jmax (1, (int) vp[3]);
    glViewport (vp[0], vp[1], pw, ph);

    // textures des deux tables (renvoyees seulement quand une table change)
    for (int ti = 0; ti < 2; ++ti)
        if (dataVersion[ti].load() != uploadedVersion[ti])
        {
            std::vector<float> d;
            int rowsN = 0;
            {
                const juce::SpinLock::ScopedLockType sl (dataLock);
                d = data[ti];
                rowsN = dataRows[ti];
            }
            uploadedVersion[ti] = dataVersion[ti].load();
            if (rowsN > 0)
            {
                glBindTexture (GL_TEXTURE_2D, tex[ti]);
                glPixelStorei (GL_UNPACK_ALIGNMENT, 4);
                glTexImage2D (GL_TEXTURE_2D, 0, GL_R32F, kCols, rowsN, 0, GL_RED, GL_FLOAT, d.data());
                texRows[ti] = rowsN;
            }
        }

    GLint prevVao = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, tex[1]);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, tex[0]);

    const bool threeD = st == Mesh || st == Crystal || st == CrystalLight;
    const bool flat = st == WaveOnly;
    const float yaw = juce::degreesToRadians (16.0f), pitch = juce::degreesToRadians (34.0f);
    const float hx = 3.2f, hy = 0.45f, hz = 1.0f;
    const float xExt = hx * std::cos (yaw) + hz * std::sin (yaw);
    const float yExt = hy * std::cos (pitch) + hz * std::sin (pitch);
    auto common = [&] (juce::OpenGLShaderProgram& p)
    {
        p.use();
        p.setUniform ("tbl", 0);
        p.setUniform ("tbl2", 1);
        p.setUniform ("rows", (float) texRows[0]);
        p.setUniform ("rows2", (float) texRows[1]);
        p.setUniform ("mixAmt", juce::jlimit (0.0f, 1.0f, mixA.load()));
        p.setUniform ("proj", flat ? 2 : threeD ? 1 : 0);
        p.setUniform ("ang", yaw, pitch);
        p.setUniform ("ext", hx, hy, hz);
        p.setUniform ("fit", 0.94f / xExt, 0.84f / yExt);
    };

    const float pos = juce::jlimit (0.0f, 1.0f, posA.load()), pos2 = juce::jlimit (0.0f, 1.0f, pos2A.load());
    const float k = std::exp (-juce::jlimit (-1.0f, 1.0f, bendA.load()) * 3.0f);
    const float k2 = std::exp (-juce::jlimit (-1.0f, 1.0f, bend2A.load()) * 3.0f);
    const auto playCol = osc == 0 ? theme.accent : theme.coral;

    if (st == Crystal || st == CrystalLight || st == Mesh)
    {
        glEnable (GL_DEPTH_TEST);
        glDepthFunc (GL_LEQUAL);
        glDisable (GL_BLEND);
        common (*surfProg);
        surfProg->setUniform ("mode", st == Crystal ? 0 : st == CrystalLight ? 1 : 2);
        surfProg->setUniform ("flatCol", bg.getFloatRed(), bg.getFloatGreen(), bg.getFloatBlue());
        if (st == Mesh) { glEnable (GL_POLYGON_OFFSET_FILL); glPolygonOffset (1.0f, 1.0f); }
        glBindVertexArray (vaoSurf);
        glDrawElements (GL_TRIANGLES, surfIndexCount, GL_UNSIGNED_INT, nullptr);
        glDisable (GL_POLYGON_OFFSET_FILL);
        if (st == Mesh)
        {
            glEnable (GL_BLEND);
            glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            common (*lineProg);
            lineProg->setUniform ("col", 0.47f, 0.50f, 0.63f, 0.95f);
            lineProg->setUniform ("fade", 0.45f);
            glBindVertexArray (vaoRows);
            for (int r = 0; r < kLineRows; ++r) glDrawArrays (GL_LINE_STRIP, r * kLineCols, kLineCols);
            lineProg->setUniform ("col", 0.64f, 0.67f, 0.73f, 0.8f);
            glBindVertexArray (vaoCols);
            for (int c = 0; c < kLineRows; ++c) glDrawArrays (GL_LINE_STRIP, c * kMeshRows, kMeshRows);
        }
    }
    else if (! flat)
    {
        glDisable (GL_DEPTH_TEST);
        glEnable (GL_BLEND);
        common (*lineProg);
        if (st == Neon)
        {
            glBlendFunc (GL_SRC_ALPHA, GL_ONE);
            lineProg->setUniform ("col", 0.17f, 0.85f, 0.94f, 0.55f);
            lineProg->setUniform ("fade", 0.25f);
        }
        else
        {
            glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            lineProg->setUniform ("col", 0.54f, 0.57f, 0.65f, 0.75f);
            lineProg->setUniform ("fade", 0.35f);
        }
        glBindVertexArray (vaoRows);
        for (int r = kLineRows - 1; r >= 0; --r) glDrawArrays (GL_LINE_STRIP, r * kLineCols, kLineCols);
    }

    // frame jouee (avec le bend) : ruban, halo puis trait
    {
        glEnable (GL_BLEND);
        if (threeD) glDisable (GL_DEPTH_TEST);
        common (*ribbonProg);
        ribbonProg->setUniform ("pos", pos);
        ribbonProg->setUniform ("pos2", pos2);
        ribbonProg->setUniform ("k", k);
        ribbonProg->setUniform ("k2", k2);
        ribbonProg->setUniform ("vp", (float) pw, (float) ph);
        ribbonProg->setUniform ("lift", 0.0f);
        juce::Colour c = st == Neon ? juce::Colour (0xffc9faff) : st == Crystal ? juce::Colours::white
                       : st == CrystalLight ? theme.ink : playCol;
        glBindVertexArray (vaoRib);
        if (st == Neon) glBlendFunc (GL_SRC_ALPHA, GL_ONE); else glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        ribbonProg->setUniform ("halfW", 4.5f * scale);
        ribbonProg->setUniform ("col", c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), st == Neon ? 0.25f : 0.16f);
        glDrawArrays (GL_TRIANGLE_STRIP, 0, 512);
        ribbonProg->setUniform ("halfW", (flat ? 1.6f : 1.25f) * scale);
        ribbonProg->setUniform ("col", c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 1.0f);
        glDrawArrays (GL_TRIANGLE_STRIP, 0, 512);
    }

    glDisable (GL_DEPTH_TEST);
    glBindVertexArray ((GLuint) prevVao);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, 0);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, 0);
    glUseProgram (0);
    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

//==============================================================================
// Calque 2D : coins arrondis, ombre interieure, glisser-deposer
void GpuWaveView::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const float rad = 16.0f;
    juce::ignoreUnused (rad);
    // coins arrondis et creux : le cadre commun (frame, enfant pose par-dessus)
    const int st = style.load();
    const bool dark = st == Neon || st == Crystal;
    juce::ignoreUnused (dark);
    // rien d'ecrit au repos (1.1.25) ; seulement pendant qu'on fait glisser un .wav au-dessus
    if (dropHover)
    {
        auto hint = juce::Rectangle<float> (r.getRight() - 186.0f, r.getBottom() - 30.0f, 174.0f, 22.0f);
        g.setColour (theme.accent);
        const float dash[] { 3.0f, 3.0f };
        juce::Path hp; hp.addRoundedRectangle (hint, 8.0f);
        juce::Path dp; juce::PathStrokeType (1.0f).createDashedStroke (dp, hp, dash, 2);
        g.fillPath (dp);
        g.setFont (Soft::font (12.0f));
        g.drawText (U8 ("l\xc3\xa2" "che le .wav"), hint, juce::Justification::centred);
        g.setColour (theme.accent.withAlpha (0.10f));
        g.fillRoundedRectangle (r.reduced (2.0f), rad);
    }
    if (shownMorph >= 0)
    {
        g.setFont (Soft::mono (12.0f));
        Soft::plateText (g, "morph " + juce::String (shownMorph) + " %", getLocalBounds().reduced (10, 8), juce::Justification::topRight, theme.coral);
    }
    if (veil > 0.001f && veilImage.isValid()) { g.setOpacity (veil); g.drawImage (veilImage, getLocalBounds().toFloat()); g.setOpacity (1.0f); }
    paintGlFailure (g);
}

bool GpuWaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files) if (f.endsWithIgnoreCase (".wav")) return true;
    return false;
}

void GpuWaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".wav"))
        {
            if (onFileDropped) onFileDropped (juce::File (f));
            break;
        }
    repaint();
}
