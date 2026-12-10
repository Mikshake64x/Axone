#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include "FeedbackCompressor.h"   // 1.1.54 : moteur du Suppressor
#include "Params.h"               // 1.1.58 : cibles de modulation

//==============================================================================
// Multi-effet d'Axone (1.1.23) : EQ 3 bandes, Chorus, Delay stereo (5 modes),
// Reverb (7 modeles). Tout en stereo, apres le moteur et avant le soft clip,
// dans l'ordre choisi (Chain::order). Chaque effet s'allume / s'eteint en
// fondu de 20 ms (pas de clic). SEND = ce qui entre dans l'effet,
// MIX = dosage effet / son direct en sortie de la case.
//==============================================================================
namespace Fx
{
constexpr double kPi = 3.14159265358979323846;
enum Id { EQ = 0, CHORUS, DELAY, REVERB, DISTORTION, COMP, kCount };   // 1.1.47 : + Distorsion, 1.1.54 : + Compresseur
inline const char* onParamId (int id)
{
    static const char* n[] { "eq_on", "ch_on", "dl_on", "rv_on", "ds_on", "cp_on" };
    return n[id < 0 ? 0 : id >= kCount ? kCount - 1 : id];
}
// 1.1.62 : jusqu'a 3 exemplaires d'un meme effet. Un effet = type + kCount * exemplaire
// (0..kIds-1). L'exemplaire 1 garde ses reglages d'origine ("dl_fb") ; les copies ont les leurs,
// ajoutes a la fin ("dl2_fb", "dl3_fb"). Le panneau a toujours 6 cases.
constexpr int kInst = 3, kIds = kCount * kInst, kSlots = 6;
inline int typeOf (int id) noexcept { return id < 0 ? 0 : id % kCount; }
inline int instOf (int id) noexcept { return id < 0 ? 0 : id / kCount; }
// "dl_fb", 1 -> "dl2_fb" (identifiant de base : 2 lettres, puis "_")
inline juce::String pid (const juce::String& base, int inst)
{
    if (inst <= 0 || base.length() < 4 || base[2] != '_') return base;
    return base.substring (0, 2) + juce::String (inst + 1) + base.substring (2);
}
// "Delay Feedback", 1 -> "Delay 2 Feedback"
inline juce::String pname (const juce::String& n, int inst)
{
    if (inst <= 0) return n;
    const int sp = n.indexOfChar (' ');
    return sp < 0 ? n + " " + juce::String (inst + 1) : n.substring (0, sp) + " " + juce::String (inst + 1) + n.substring (sp);
}
inline juce::String onPid (int id) { return pid (onParamId (typeOf (id)), instOf (id)); }

//------------------------------------------------------------------------------
struct Biquad
{
    enum Kind { Peak = 0, LowShelf, HighShelf, HighPass, LowPass };
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] {}, z2[2] {};

    void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
    inline float process (float x, int ch) noexcept
    {
        const double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }
    static void coefs (Kind k, double fs, double f, double gDb, double q, double* c)   // c : b0 b1 b2 a0 a1 a2
    {
        f = juce::jlimit (10.0, fs * 0.45, f);
        q = juce::jmax (0.1, q);
        const double A = std::pow (10.0, gDb / 40.0), w = 2.0 * kPi * f / fs, cs = std::cos (w), sn = std::sin (w);
        const double al = sn / (2.0 * q), sA = 2.0 * std::sqrt (A) * al;
        switch (k)
        {
            case LowShelf:  c[0] = A * ((A + 1) - (A - 1) * cs + sA); c[1] = 2 * A * ((A - 1) - (A + 1) * cs); c[2] = A * ((A + 1) - (A - 1) * cs - sA);
                            c[3] = (A + 1) + (A - 1) * cs + sA; c[4] = -2 * ((A - 1) + (A + 1) * cs); c[5] = (A + 1) + (A - 1) * cs - sA; break;
            case HighShelf: c[0] = A * ((A + 1) + (A - 1) * cs + sA); c[1] = -2 * A * ((A - 1) + (A + 1) * cs); c[2] = A * ((A + 1) + (A - 1) * cs - sA);
                            c[3] = (A + 1) - (A - 1) * cs + sA; c[4] = 2 * ((A - 1) - (A + 1) * cs); c[5] = (A + 1) - (A - 1) * cs - sA; break;
            case HighPass:  c[0] = (1 + cs) / 2; c[1] = -(1 + cs); c[2] = (1 + cs) / 2; c[3] = 1 + al; c[4] = -2 * cs; c[5] = 1 - al; break;
            case LowPass:   c[0] = (1 - cs) / 2; c[1] = 1 - cs; c[2] = (1 - cs) / 2; c[3] = 1 + al; c[4] = -2 * cs; c[5] = 1 - al; break;
            default:        c[0] = 1 + al * A; c[1] = -2 * cs; c[2] = 1 - al * A; c[3] = 1 + al / A; c[4] = -2 * cs; c[5] = 1 - al / A; break;
        }
    }
    void set (Kind k, double fs, double f, double gDb, double q)
    {
        double c[6];
        coefs (k, fs, f, gDb, q, c);
        b0 = c[0] / c[3]; b1 = c[1] / c[3]; b2 = c[2] / c[3]; a1 = c[4] / c[3]; a2 = c[5] / c[3];
    }
    // reponse en dB a la frequence hz (pour le graphe de l'EQ)
    static double magDb (Kind k, double fs, double f, double gDb, double q, double hz)
    {
        double c[6];
        coefs (k, fs, f, gDb, q, c);
        const double w = 2.0 * kPi * hz / fs, c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        const double nr = c[0] + c[1] * c1 + c[2] * c2, ni = -(c[1] * s1 + c[2] * s2);
        const double dr = c[3] + c[4] * c1 + c[5] * c2, di = -(c[4] * s1 + c[5] * s2);
        return 10.0 * std::log10 ((nr * nr + ni * ni) / juce::jmax (1.0e-30, dr * dr + di * di));
    }
};

//------------------------------------------------------------------------------
// Ligne a retard : on LIT avant d'ECRIRE ; read (d) = l'entree d'il y a d echantillons (d >= 1)
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    void prepare (int maxSamples)
    {
        int n = 16;
        while (n < maxSamples + 8) n <<= 1;
        buf.assign ((size_t) n, 0.0f);
        mask = n - 1; w = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }
    inline float read (float d) const noexcept
    {
        d = juce::jlimit (1.0f, (float) (mask - 4), d);
        const int i = (int) d;
        const float fr = d - (float) i;
        const float a = buf[(size_t) ((w - i) & mask)], b = buf[(size_t) ((w - i - 1) & mask)];
        return a + (b - a) * fr;
    }
    inline float readInt (int d) const noexcept { return buf[(size_t) ((w - d) & mask)]; }
    inline void push (float x) noexcept { buf[(size_t) w] = x; w = (w + 1) & mask; }
};

//------------------------------------------------------------------------------
class Eq
{
public:
    struct P { int t1 = 0; float f1 = 110, g1 = 0, q1 = 0.71f, f2 = 1000, g2 = 0, q2 = 1.2f; int t3 = 0; float f3 = 6500, g3 = 0, q3 = 0.71f, outDb = 0; };
    static Biquad::Kind kind1 (int t) { return t == 0 ? Biquad::LowShelf : t == 1 ? Biquad::Peak : Biquad::HighPass; }
    static Biquad::Kind kind3 (int t) { return t == 0 ? Biquad::HighShelf : t == 1 ? Biquad::Peak : Biquad::LowPass; }

    void prepare (double sr) { fs = sr; reset(); }
    void reset() { for (auto& b : bq) b.reset(); last = {}; last.f1 = -1; outGain = 1.0f; }
    void process (float* L, float* R, int n, const P& p)
    {
        if (p.t1 != last.t1 || p.f1 != last.f1 || p.g1 != last.g1 || p.q1 != last.q1) bq[0].set (kind1 (p.t1), fs, p.f1, p.g1, p.q1);
        if (p.f2 != last.f2 || p.g2 != last.g2 || p.q2 != last.q2 || last.f1 < 0) bq[1].set (Biquad::Peak, fs, p.f2, p.g2, p.q2);
        if (p.t3 != last.t3 || p.f3 != last.f3 || p.g3 != last.g3 || p.q3 != last.q3 || last.f1 < 0) bq[2].set (kind3 (p.t3), fs, p.f3, p.g3, p.q3);
        last = p;
        const float target = juce::Decibels::decibelsToGain (p.outDb);
        for (int i = 0; i < n; ++i)
        {
            outGain += (target - outGain) * 0.002f;
            float l = L[i], r = R[i];
            for (auto& b : bq) { l = b.process (l, 0); r = b.process (r, 1); }
            L[i] = l * outGain; R[i] = r * outGain;
        }
    }
private:
    double fs = 48000.0;
    Biquad bq[3];
    P last;
    float outGain = 1.0f;
};

//------------------------------------------------------------------------------
class Chorus
{
public:
    struct P { int voices = 3; float rate = 0.6f, depth = 0.45f, delayMs = 9, spread = 0.8f, fb = 0.1f, send = 1, mix = 0.4f, lowHz = 150; };
    void prepare (double sr) { fs = sr; line.prepare ((int) (sr * 0.08)); reset(); }
    void reset() { line.reset(); split.reset(); ph = 0.0; }
    void process (float* L, float* R, int n, const P& p)
    {
        split.set (Biquad::LowPass, fs, p.lowHz, 0, 0.707);
        const int nv = juce::jlimit (2, 4, p.voices);
        const float dep = p.depth * juce::jmin (p.delayMs, 8.0f) * 0.9f;
        const float norm = 1.2f / std::sqrt ((float) nv);
        float gl[4], gr[4];
        for (int v = 0; v < nv; ++v)
        {
            const float pan = (((float) v / (float) (nv - 1)) * 2.0f - 1.0f) * p.spread;
            gl[v] = std::sqrt (0.5f * (1.0f - pan)) * norm;
            gr[v] = std::sqrt (0.5f * (1.0f + pan)) * norm;
        }
        const double inc = p.rate / fs;
        const float msToS = (float) fs * 0.001f;
        for (int i = 0; i < n; ++i)
        {
            const float lowL = split.process (L[i], 0), lowR = split.process (R[i], 1);
            const float hiL = L[i] - lowL, hiR = R[i] - lowR;   // graves gardes nets (separation complementaire)
            const float in = 0.5f * (hiL + hiR) * p.send;
            float wl = 0.0f, wr = 0.0f, sum = 0.0f;
            for (int v = 0; v < nv; ++v)
            {
                const double pv = ph + (double) v / (double) nv;
                const float s = (float) std::sin (2.0 * kPi * pv);
                const float y = line.read ((p.delayMs + dep * s) * msToS);
                wl += y * gl[v]; wr += y * gr[v]; sum += y;
            }
            line.push (in + p.fb * sum / (float) nv);
            ph += inc; if (ph >= 1.0) ph -= 1.0;
            L[i] = lowL + hiL * (1.0f - p.mix) + wl * p.mix;
            R[i] = lowR + hiR * (1.0f - p.mix) + wr * p.mix;
        }
    }
private:
    double fs = 48000.0, ph = 0.0;
    DelayLine line;
    Biquad split;
};

//------------------------------------------------------------------------------
// Niveau de la sortie d'un effet, par tranches de 5 ms (pour l'affichage de la
// queue en direct) : ecrit par le fil audio, lu par le fil OpenGL.
struct TailMeter
{
    static constexpr int kN = 600;   // 3 s
    std::array<std::atomic<float>, kN> l {}, r {};
    std::atomic<int> w { 0 };
    void prepare (double sr)
    {
        chunk = juce::jmax (16, (int) (sr * 0.005));
        for (int i = 0; i < kN; ++i) { l[(size_t) i].store (0.0f); r[(size_t) i].store (0.0f); }
        accL = accR = 0.0f; cnt = 0;
    }
    inline void add (float a, float b) noexcept
    {
        accL = juce::jmax (accL, std::abs (a));
        accR = juce::jmax (accR, std::abs (b));
        if (++cnt >= chunk) flush();
    }
    void addSilence (int n) noexcept
    {
        while (n > 0) { const int take = juce::jmin (n, chunk - cnt); cnt += take; n -= take; if (cnt >= chunk) flush(); }
    }
private:
    void flush() noexcept
    {
        const int i = w.load (std::memory_order_relaxed);
        l[(size_t) i].store (accL, std::memory_order_relaxed);
        r[(size_t) i].store (accR, std::memory_order_relaxed);
        w.store ((i + 1) % kN, std::memory_order_release);
        accL = accR = 0.0f; cnt = 0;
    }
    float accL = 0.0f, accR = 0.0f;
    int cnt = 0, chunk = 240;
};

//------------------------------------------------------------------------------
class Delay
{
public:
    enum Mode { Stereo = 0, PingPong, Cross, Mono, Haas };
    struct P { int mode = 1; float tL = 375, tR = 500, fb = 0.45f, send = 1, mix = 0.3f, width = 1, lowHz = 150, highHz = 6000, haasMs = 14; };
    void prepare (double sr)
    {
        fs = sr;
        for (auto& d : dl) d.prepare ((int) (sr * 2.6));
        tail.prepare (sr);
        reset();
    }
    TailMeter tail;
    void reset() { for (auto& d : dl) d.reset(); hp.reset(); lp.reset(); curL = curR = -1.0f; }
    void process (float* L, float* R, int n, const P& p)
    {
        hp.set (Biquad::HighPass, fs, p.lowHz, 0, 0.707);
        lp.set (Biquad::LowPass, fs, p.highHz, 0, 0.707);
        const float maxS = (float) fs * 2.5f;
        const float tgtL = juce::jlimit (1.0f, maxS, p.tL * (float) fs * 0.001f);
        const float tgtR = juce::jlimit (1.0f, maxS, (p.mode == Haas ? p.haasMs : p.tR) * (float) fs * 0.001f);
        if (curL < 0.0f) { curL = tgtL; curR = tgtR; }
        const float k = 1.0f - std::exp (-1.0f / (0.06f * (float) fs));   // le temps glisse (pas de craquement)
        auto loop = [this] (float y, int ch) noexcept { return lp.process (hp.process (y, ch), ch); };
        for (int i = 0; i < n; ++i)
        {
            curL += (tgtL - curL) * k; curR += (tgtR - curR) * k;
            const float inL = L[i] * p.send, inR = R[i] * p.send;
            float yL = 0.0f, yR = 0.0f;
            switch (p.mode)
            {
                case Stereo:
                    yL = dl[0].read (curL); yR = dl[1].read (curR);
                    dl[0].push (inL + p.fb * loop (yL, 0)); dl[1].push (inR + p.fb * loop (yR, 1));
                    break;
                case PingPong:
                {
                    const float m = 0.5f * (inL + inR);
                    yL = dl[0].read (curL); yR = dl[1].read (curL);
                    dl[0].push (m + p.fb * loop (yR, 1)); dl[1].push (p.fb * loop (yL, 0));
                    break;
                }
                case Cross:
                    yL = dl[0].read (curL); yR = dl[1].read (curR);
                    dl[0].push (inL + p.fb * loop (yR, 1)); dl[1].push (inR + p.fb * loop (yL, 0));
                    break;
                case Mono:
                {
                    const float m = 0.5f * (inL + inR);
                    yL = yR = dl[0].read (curL);
                    dl[0].push (m + p.fb * loop (yL, 0));
                    break;
                }
                default:   // Haas : la droite est juste retardee de quelques ms
                    yL = inL; yR = dl[1].read (curR);
                    dl[1].push (inR);
                    break;
            }
            if (p.mode != Haas)
            {
                const float mid = 0.5f * (yL + yR), side = 0.5f * (yL - yR) * p.width;
                yL = mid + side; yR = mid - side;
            }
            tail.add (yL * p.mix, yR * p.mix);
            L[i] = L[i] * (1.0f - p.mix) + yL * p.mix;
            R[i] = R[i] * (1.0f - p.mix) + yR * p.mix;
        }
    }
private:
    double fs = 48000.0;
    DelayLine dl[2];
    Biquad hp, lp;
    float curL = -1.0f, curR = -1.0f;
};

//------------------------------------------------------------------------------
// Reverb : premieres reflexions (lignes a prises, motif propre a chaque modele),
// diffusion (4 passe-tout), puis reseau de 8 lignes a retour (matrice de Householder)
// avec amorti (passe-bas dans chaque ligne). TAILLE etire les reflexions et les lignes.
// 1.1.57 : reverb refaite (l'ancienne sonnait metallique : 8 lignes a espacement presque
// regulier, sans modulation, diffuseurs courts et forts). Nouveau moteur, methodes publiques :
//  - Room, Hall, Chamber, Early Ref., Reflective, Stage : diffuseur stereo a 8 canaux en
//    plusieurs etages (retards au hasard, melange Hadamard, inversions de signe : la queue est
//    dense tout de suite), puis reseau de 16 lignes a retour (Householder), longueurs reparties
//    sans regularite, chacune modulee lentement a sa propre vitesse (aucun mode ne reste fige),
//    amortissement des aigus dans la boucle ;
//  - Plate : la plaque de J. Dattorro (Effect Design part 1, JAES 1997).
// Memes reglages qu'avant (modele, send, mix, taille, decay, pre-delay, amorti, largeur, coupes).
class Reverb
{
public:
    // erCount..lenScale : lus par le graphe de la fenetre ; diffSteps..modMs : moteur 1.1.57
    struct Model { int erCount; float erSpanMs, erGain; bool slap, flutter; float diffusion, tail, lenScale;
                   int diffSteps; float diffMs, lMinMs, lMaxMs, modMs; };
    static const Model& model (int m)
    {
        static const Model M[] {
            { 9,  22.0f, 0.80f, false, false, 0.62f, 0.80f, 0.60f, 3, 14.0f, 14.0f, 48.0f, 0.18f },    // Room
            { 7,  60.0f, 0.55f, false, false, 0.70f, 1.00f, 1.30f, 4, 38.0f, 52.0f, 140.0f, 0.45f },   // Hall
            { 0,  10.0f, 0.00f, false, false, 0.78f, 1.10f, 0.85f, 0, 0.0f,  0.0f,  0.0f,  0.0f },     // Plate (Dattorro)
            { 12, 35.0f, 0.70f, false, false, 0.72f, 0.90f, 0.80f, 4, 26.0f, 28.0f, 85.0f, 0.30f },    // Chamber
            { 10, 45.0f, 1.00f, false, false, 0.50f, 0.12f, 0.70f, 2, 10.0f, 18.0f, 55.0f, 0.15f },    // Early Ref.
            { 14, 50.0f, 1.00f, false, true,  0.45f, 0.90f, 1.00f, 2, 12.0f, 30.0f, 95.0f, 0.10f },    // Reflective
            { 5,  80.0f, 0.75f, true,  false, 0.65f, 0.85f, 1.10f, 4, 32.0f, 40.0f, 120.0f, 0.35f } }; // Stage
        return M[juce::jlimit (0, 6, m)];
    }
    struct P { int model = 1; float send = 1, mix = 0.3f, size = 0.8f, decay = 2.4f, preMs = 24, damp = 0.35f, width = 1, lowHz = 120, highHz = 7000; };

    void prepare (double sr)
    {
        fs = sr;
        pre[0].prepare ((int) (sr * 0.26)); pre[1].prepare ((int) (sr * 0.26));
        er.prepare ((int) (sr * 0.35));
        for (auto& st : diff) for (auto& d : st) d.prepare ((int) (sr * 0.06));
        for (auto& l : lines) l.prepare ((int) (sr * 0.32));
        for (auto& a : pl.in) a.prepare ((int) (sr * 0.03));
        for (auto& a : pl.mod) a.prepare ((int) (sr * 0.06));
        for (auto& a : pl.ap) a.prepare ((int) (sr * 0.12));
        for (auto& d : pl.dl) d.prepare ((int) (sr * 0.25));
        tail.prepare (sr);
        // longueurs et vitesses fixes (graine fixe : le meme son a chaque fois)
        juce::Random rnd (0x41786f6e);
        for (int k = 0; k < kL; ++k) { lineJit[k] = rnd.nextFloat(); lfoRate[k] = 0.07f + 0.85f * rnd.nextFloat(); lfoPh[k] = rnd.nextFloat() * 6.2831853f; }
        for (int st = 0; st < kSteps; ++st)
            for (int c = 0; c < kC; ++c) { diffJit[st][c] = rnd.nextFloat(); flip[st][c] = rnd.nextBool(); }
        reset();
    }
    TailMeter tail;
    TailMeter* meter = nullptr;   // 1.1.64 : le moteur de rechange ecrit dans le meme afficheur
    bool quiet = false;           // 1.1.64 : moteur qui s'efface : il n'ecrit plus dans l'afficheur
    void reset()
    {
        pre[0].reset(); pre[1].reset(); er.reset();
        for (auto& st : diff) for (auto& d : st) d.reset();
        for (auto& l : lines) l.reset();
        for (auto& v : lp) v = 0.0f;
        for (auto& a : pl.in) a.reset();
        for (auto& a : pl.mod) a.reset();
        for (auto& a : pl.ap) a.reset();
        for (auto& d : pl.dl) d.reset();
        pl.lp[0] = pl.lp[1] = pl.fbL = pl.fbR = 0.0f;
        for (int c = 0; c < 2; ++c) { inHp[c].reset(); inLp[c].reset(); }
        lastModel = -1; lenInit = false;
    }

    void process (float* L, float* R, int n, const P& p)
    {
        const auto& md = model (p.model);
        for (int c = 0; c < 2; ++c) { inHp[c].set (Biquad::HighPass, fs, p.lowHz, 0, 0.707); inLp[c].set (Biquad::LowPass, fs, p.highHz, 0, 0.707); }
        if (p.model != lastModel || p.size != lastSize) build (p);
        const float preS = juce::jmax (1.0f, p.preMs * (float) fs * 0.001f);
        const float a = juce::jlimit (0.0f, 0.9f, p.damp * 0.88f);   // amorti des aigus dans la boucle (comme avant)
        const bool plate = p.model == 2;
        const float rt = juce::jmax (0.1f, p.decay);
        // gains de boucle : -60 dB en DECAY secondes
        float g[kL];
        if (! plate) for (int k = 0; k < kL; ++k) g[k] = std::pow (10.0f, -3.0f * lenTarget[k] / (rt * (float) fs));
        const float plateG = std::pow (10.0f, -3.0f * pl.loopS / (4.0f * rt));   // 4 passages par tour de plaque
        const float twoPi = 6.2831853f;

        for (int i = 0; i < n; ++i)
        {
            float xl = inLp[0].process (inHp[0].process (L[i] * p.send, 0), 0);
            float xr = inLp[1].process (inHp[1].process (R[i] * p.send, 0), 0);
            pre[0].push (xl); pre[1].push (xr);
            const float pdl = pre[0].read (preS), pdr = pre[1].read (preS);
            // premieres reflexions (comme avant)
            float eL = 0.0f, eR = 0.0f;
            for (int t = 0; t < nTaps; ++t) { const float sv = er.readInt (tapS[t]); eL += sv * tapL[t]; eR += sv * tapR[t]; }
            er.push (0.5f * (pdl + pdr));

            float oL, oR;
            if (plate) plateSample (0.5f * (pdl + pdr), a, plateG, oL, oR);
            else
            {
                // diffuseur : 8 canaux, chaque etage = retards au hasard -> Hadamard -> inversions
                float ch[kC];
                for (int c = 0; c < kC; ++c) ch[c] = (c & 1) ? pdr : pdl;
                for (int st = 0; st < nSteps; ++st)
                {
                    for (int c = 0; c < kC; ++c) { diff[st][c].push (ch[c]); ch[c] = diff[st][c].readInt (diffS[st][c]); }
                    hadamard8 (ch);
                    for (int c = 0; c < kC; ++c) if (flip[st][c]) ch[c] = -ch[c];
                }
                // reseau a retour : 16 lignes modulees, amorti, Householder
                float y[kL], sum = 0.0f;
                for (int k = 0; k < kL; ++k)
                {
                    lenCur[k] += 0.0005f * (lenTarget[k] - lenCur[k]);   // TAILLE qui bouge : glissement, pas de saut
                    lfoPh[k] += twoPi * lfoRate[k] / (float) fs;
                    if (lfoPh[k] > twoPi) lfoPh[k] -= twoPi;
                    const float d = lenCur[k] + modS * (1.0f + std::sin (lfoPh[k]));
                    const float r = lines[k].readCubic (d);
                    lp[k] += (1.0f - a) * (r - lp[k]);
                    y[k] = lp[k] * g[k];
                    sum += y[k];
                }
                sum *= 2.0f / (float) kL;
                oL = 0.0f; oR = 0.0f;
                for (int k = 0; k < kL; ++k)
                {
                    lines[k].push (y[k] - sum + 0.5f * ch[k & 7] * ((k >> 3) ? -1.0f : 1.0f));
                    oL += (kSignL >> k & 1) ? y[k] : -y[k];
                    oR += (kSignR >> k & 1) ? y[k] : -y[k];
                }
                oL *= 0.3f; oR *= 0.3f;
            }
            float wl = eL * md.erGain + oL * md.tail;
            float wr = eR * md.erGain + oR * md.tail;
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * p.width;
            wl = mid + side; wr = mid - side;
            if (! quiet) (meter != nullptr ? *meter : tail).add (wl * p.mix, wr * p.mix);
            L[i] = L[i] * (1.0f - p.mix) + wl * p.mix;
            R[i] = R[i] * (1.0f - p.mix) + wr * p.mix;
        }
    }

private:
    static constexpr int kC = 8, kL = 16, kSteps = 5, kMaxTaps = 16;
    static constexpr unsigned kSignL = 0xA5C3u, kSignR = 0x3C5Au;   // motifs de signes orthogonaux (decorrelation G / D)

    struct Ring
    {
        std::vector<float> b;
        int w = 0, mask = 0;
        void prepare (int len) { int sz = 16; while (sz < len + 8) sz <<= 1; b.assign ((size_t) sz, 0.0f); mask = sz - 1; w = 0; }
        void reset() { std::fill (b.begin(), b.end(), 0.0f); w = 0; }
        inline void push (float x) noexcept { b[(size_t) w] = x; w = (w + 1) & mask; }
        inline float at (int d) const noexcept { return b[(size_t) ((w - 1 - d) & mask)]; }   // d = 0 : le plus recent
        inline float readInt (int d) const noexcept { return at (juce::jlimit (0, mask - 4, d - 1)); }
        inline float readCubic (float d) const noexcept   // Hermite (pas de perte d'aigus quand la longueur bouge)
        {
            d = juce::jlimit (2.0f, (float) (mask - 4), d - 1.0f);
            const int i = (int) d;
            const float f = d - (float) i;
            const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * f + c2) * f + c1) * f + y1;
        }
    };

    static inline void hadamard8 (float* x) noexcept
    {
        for (int h = 1; h < 8; h <<= 1)
            for (int i = 0; i < 8; i += h * 2)
                for (int j = i; j < i + h; ++j) { const float u = x[j], v = x[j + h]; x[j] = u + v; x[j + h] = u - v; }
        constexpr float sc = 0.35355339f;   // 1 / racine (8)
        for (int i = 0; i < 8; ++i) x[i] *= sc;
    }

    // allpass a treillis : v = x - g z ; y = z + g v
    struct Ap { Ring r; void prepare (int l) { r.prepare (l); } void reset() { r.reset(); }
        inline float run (float x, float d, float gain) noexcept { const float z = r.readCubic (d); const float v = x - gain * z; r.push (v); return z + gain * v; }
        inline float runInt (float x, int d, float gain) noexcept { const float z = r.readInt (d); const float v = x - gain * z; r.push (v); return z + gain * v; } };

    // plaque de Dattorro (longueurs donnees a 29 761 Hz, mises a l'echelle de fs et de la TAILLE)
    struct Plate
    {
        Ap in[4], mod[2], ap[2];
        Ring dl[4];
        float lp[2] {}, fbL = 0.0f, fbR = 0.0f, ph = 0.0f, loopS = 0.7f;
        int inS[4] {}, apS[2] {}, dlS[4] {}, tapS[14] {};
        float modS[2] {}, exc = 16.0f;
    } pl;

    void plateSample (float x, float a, float gdec, float& outL, float& outR) noexcept
    {
        auto& q = pl;
        static const float inG[4] { 0.75f, 0.75f, 0.625f, 0.625f };
        for (int k = 0; k < 4; ++k) x = q.in[k].runInt (x, q.inS[k], inG[k]);
        q.ph += 6.2831853f * 0.9f / (float) fs;
        if (q.ph > 6.2831853f) q.ph -= 6.2831853f;
        const float e0 = q.exc * (1.0f + std::sin (q.ph)), e1 = q.exc * (1.0f + std::cos (q.ph * 1.13f));
        const float dd2 = juce::jlimit (0.25f, 0.5f, gdec + 0.15f);
        // branche gauche
        float l = q.mod[0].run (x + q.fbR, q.modS[0] + e0, -0.70f);
        q.dl[0].push (l); l = q.dl[0].readInt (q.dlS[0]);
        q.lp[0] += (1.0f - a) * (l - q.lp[0]); l = q.lp[0] * gdec;
        l = q.ap[0].runInt (l, q.apS[0], dd2);
        q.dl[1].push (l); l = q.dl[1].readInt (q.dlS[1]) * gdec;
        // branche droite
        float r = q.mod[1].run (x + q.fbL, q.modS[1] + e1, -0.70f);
        q.dl[2].push (r); r = q.dl[2].readInt (q.dlS[2]);
        q.lp[1] += (1.0f - a) * (r - q.lp[1]); r = q.lp[1] * gdec;
        r = q.ap[1].runInt (r, q.apS[1], dd2);
        q.dl[3].push (r); r = q.dl[3].readInt (q.dlS[3]) * gdec;
        q.fbL = l; q.fbR = r;
        // sorties : prises de Dattorro (dl[0]=4453, ap[0]=1800, dl[1]=3720, dl[2]=4217, ap[1]=2656, dl[3]=3163)
        const int* t = q.tapS;
        outL = 0.6f * ( q.dl[2].readInt (t[0]) + q.dl[2].readInt (t[1]) - q.ap[1].r.readInt (t[2]) + q.dl[3].readInt (t[3])
                       - q.dl[0].readInt (t[4]) - q.ap[0].r.readInt (t[5]) - q.dl[1].readInt (t[6]));
        outR = 0.6f * ( q.dl[0].readInt (t[7]) + q.dl[0].readInt (t[8]) - q.ap[0].r.readInt (t[9]) + q.dl[1].readInt (t[10])
                       - q.dl[2].readInt (t[11]) - q.ap[1].r.readInt (t[12]) - q.dl[3].readInt (t[13]));
    }

    void build (const P& p)
    {
        const auto& md = model (p.model);
        lastModel = p.model; lastSize = p.size;
        const float sc = 0.5f + p.size;                      // TAILLE : 0,5 a 1,5 fois les longueurs du modele
        const float ms = (float) fs * 0.001f;
        // diffuseur : chaque etage plus long que le precedent, retards au hasard dans l'etage
        nSteps = juce::jmin (kSteps, md.diffSteps);
        float stepLen = md.diffMs * sc / (float) juce::jmax (1, (1 << nSteps) - 1);
        for (int st = 0; st < nSteps; ++st, stepLen *= 2.0f)
            for (int c = 0; c < kC; ++c)
                diffS[st][c] = juce::jlimit (1, (int) (fs * 0.055), (int) (stepLen * ms * ((float) c + diffJit[st][c]) / (float) kC) + 1);
        // lignes : reparties en exponentielle entre lMin et lMax, decalees au hasard (pas de longueurs regulieres)
        for (int k = 0; k < kL; ++k)
        {
            const float u = ((float) k + lineJit[k]) / (float) kL;
            lenTarget[k] = juce::jmin ((float) fs * 0.29f, md.lMinMs * sc * std::pow (md.lMaxMs / juce::jmax (1.0f, md.lMinMs), u) * ms);
            if (! lenInit) lenCur[k] = lenTarget[k];
        }
        lenInit = true;
        modS = md.modMs * ms;
        // plaque
        const float r = (float) fs / 29761.0f * (0.6f + 0.6f * p.size);
        static const int inL[4] { 142, 107, 379, 277 }, dlL[4] { 4453, 3720, 4217, 3163 }, apL[2] { 1800, 2656 }, modL[2] { 672, 908 };
        static const int tp[14] { 266, 2974, 1913, 1996, 1990, 187, 1066, 353, 3627, 1228, 2673, 2111, 335, 121 };
        for (int k = 0; k < 4; ++k) { pl.inS[k] = juce::jmax (1, (int) (inL[k] * r)); pl.dlS[k] = juce::jmax (1, (int) (dlL[k] * r)); }
        for (int k = 0; k < 2; ++k) { pl.apS[k] = juce::jmax (1, (int) (apL[k] * r)); pl.modS[k] = (float) modL[k] * r; }
        for (int k = 0; k < 14; ++k) pl.tapS[k] = juce::jmax (1, (int) (tp[k] * r));
        pl.exc = 16.0f * r;
        pl.loopS = (float) (dlL[0] + dlL[1] + dlL[2] + dlL[3] + apL[0] + apL[1] + modL[0] + modL[1]) * r / (float) fs;
        // premieres reflexions (inchangees)
        auto hash = [] (int i) { const double sv = std::sin (i * 12.9898 + 78.233) * 43758.5453; return (float) (sv - std::floor (sv)); };
        const float span = md.erSpanMs * (0.4f + 1.2f * p.size) * ms;
        nTaps = juce::jmin (kMaxTaps, md.erCount);
        for (int i = 0; i < nTaps; ++i)
        {
            float t = md.flutter ? ((float) i + 1.0f) / (float) nTaps : ((float) i + 0.5f + 0.6f * (hash (i) - 0.5f)) / (float) nTaps;
            float gain = (1.0f - 0.6f * (float) i / (float) nTaps) * (0.7f + 0.3f * hash (i + 9));
            if (md.slap && i == 0) { t = 0.7f; gain = 1.2f; }
            if (md.flutter) gain = 0.85f - 0.25f * (float) (i % 3) / 2.0f;
            const float pan = hash (i + 17) * 2.0f - 1.0f;
            tapS[i] = juce::jlimit (1, er.mask - 4, (int) (t * span) + 1);
            tapL[i] = gain * std::sqrt (0.5f * (1.0f - pan)) * 0.6f;
            tapR[i] = gain * std::sqrt (0.5f * (1.0f + pan)) * 0.6f;
        }
    }

    double fs = 48000.0;
    DelayLine pre[2], er;
    Ring diff[kSteps][kC], lines[kL];
    Biquad inHp[2], inLp[2];
    float lp[kL] {}, lenTarget[kL] {}, lenCur[kL] {}, lineJit[kL] {}, lfoRate[kL] {}, lfoPh[kL] {}, diffJit[kSteps][kC] {}, modS = 0.0f;
    bool flip[kSteps][kC] {}, lenInit = false;
    int diffS[kSteps][kC] {}, nSteps = 0;
    int tapS[kMaxTaps] {}, nTaps = 0, lastModel = -1;
    float tapL[kMaxTaps] {}, tapR[kMaxTaps] {}, lastSize = -1.0f;
};

//------------------------------------------------------------------------------
// valeurs de note du delay synchronise (en temps : 1 = une noire)
inline const std::array<std::pair<const char*, float>, 12>& noteValues()
{
    static const std::array<std::pair<const char*, float>, 12> v { {
        { "1/32", 0.125f }, { "1/16T", 1.0f / 6.0f }, { "1/16", 0.25f }, { "1/16.", 0.375f }, { "1/8T", 1.0f / 3.0f }, { "1/8", 0.5f },
        { "1/8.", 0.75f }, { "1/4T", 2.0f / 3.0f }, { "1/4", 1.0f }, { "1/4.", 1.5f }, { "1/2", 2.0f }, { "1/1", 4.0f } } };
    return v;
}

//------------------------------------------------------------------------------
// Distorsion (1.1.47). Les 5 courbes reprennent les equations de la distorsion du
// memoire de Tr3m (Digital-Audio-Effects, saturations Tube / Diode / Soft / Hard /
// Asymetric), reecrites ici : memes gains fixes, memes constantes, meme ordre
// (gain -> courbe -> passe-bas Butterworth 2e ordre -> niveau). Ajouts d'Axone :
// surechantillonnage x2 / x4 (pas de repliement des aigus), MIX son direct / distordu,
// lissage des reglages et un garde-fou a +12 dB (Tube et Diode ne plafonnent pas).
struct Distortion
{
    struct P { int type; float driveDb, tone, levelDb, mix; int os; };

    // la courbe seule, entree x (deja dans l'effet), gain lineaire g = DRIVE
    static float shape (int type, float x, float g) noexcept
    {
        switch (type)
        {
            case 0:   // Tube : point de fonctionnement -0,2, distorsion 10
            {
                const float wp = -0.2f, d = 10.0f, u = x * g - wp;
                const float a = std::abs (u) < 1.0e-6f ? 1.0f / d : u / (1.0f - std::exp (-d * u));
                return a + wp / (1.0f - std::exp (d * wp));
            }
            case 1:   // Diode (Shockley) : +50 dB, Is (exp (0,1 x / ec * Vt) - 1), +23 dB
            {
                const float e = juce::jmin (20.0f, 0.1f * (x * 316.22777f * g) / 1.68f * 0.0253f);
                return 14.125375f * 0.105f * (std::exp (e) - 1.0f);
            }
            case 2:   // Douce : signe (x) (1 - exp (-|g x|)), le gain dans la formule
                return x == 0.0f ? 0.0f : (x > 0.0f ? 1.0f : -1.0f) * (1.0f - std::exp (-std::abs (g * x)));
            case 3:   // Dure : ecretage a 0,6
                return juce::jlimit (-0.6f, 0.6f, x * g);
            default:  // Asymetrique : +40 dB, atan (1,5 x) / atan (1,5) en positif, 0,5 x en negatif, -30 dB
            {
                const float in = x * 100.0f * g;
                const float y = in >= 0.0f ? std::atan (1.5f * in) / std::atan (1.5f) : 0.5f * in;
                return y * 0.031622777f;
            }
        }
    }
    static float safe (float y) noexcept { return juce::jlimit (-4.0f, 4.0f, y); }   // garde-fou +12 dB

    void prepare (double sampleRate, int block)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        maxBlock = juce::jmax (8192, block * 2);
        for (int i = 0; i < 2; ++i)
        {
            os[i] = std::make_unique<juce::dsp::Oversampling<float>> (2, (size_t) (i + 1), juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, true);
            os[i]->initProcessing ((size_t) maxBlock);
        }
        dryL.assign ((size_t) maxBlock + 256, 0.0f);
        dryR.assign ((size_t) maxBlock + 256, 0.0f);
        delL.assign (256, 0.0f); delR.assign (256, 0.0f);
        reset();
    }
    void reset()
    {
        for (auto& o : os) if (o != nullptr) o->reset();
        lp.reset();
        std::fill (delL.begin(), delL.end(), 0.0f); std::fill (delR.begin(), delR.end(), 0.0f);
        dpos = 0; first = true; lastOs = -1; lastTone = -1.0f;
    }

    void process (float* L, float* R, int n, const P& p)
    {
        if (n <= 0 || os[0] == nullptr) return;
        for (int done = 0; done < n; )
        {
            const int m = juce::jmin (n - done, maxBlock);
            processChunk (L + done, R + done, m, p);
            done += m;
        }
    }

private:
    void processChunk (float* L, float* R, int n, const P& p)
    {
        const int osIdx = juce::jlimit (0, 2, p.os);
        if (osIdx != lastOs) { for (auto& o : os) o->reset(); lastOs = osIdx; std::fill (delL.begin(), delL.end(), 0.0f); std::fill (delR.begin(), delR.end(), 0.0f); }
        const float tone = juce::jlimit (20.0f, (float) (sr * 0.45), p.tone);
        if (tone != lastTone) { lp.set (Biquad::LowPass, sr, tone, 0.0, 0.70710678); lastTone = tone; }
        const float g = juce::Decibels::decibelsToGain (p.driveDb, -200.0f);
        const float lvl = juce::Decibels::decibelsToGain (p.levelDb, -200.0f);
        const float mix = juce::jlimit (0.0f, 1.0f, p.mix);
        if (first) { gS = g; lvlS = lvl; mixS = mix; first = false; }
        std::copy (L, L + n, dryL.begin());
        std::copy (R, R + n, dryR.begin());

        // la courbe (au rythme surechantillonne si demande), reglage DRIVE lisse sur le bloc
        float* ch[2] { L, R };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n);
        const float g0 = gS, dg = (g - gS) / (float) n;
        if (osIdx == 0)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) ch[c][i] = safe (shape (p.type, ch[c][i], g0 + dg * (float) i));
        }
        else
        {
            auto& o = *os[(size_t) (osIdx - 1)];
            auto up = o.processSamplesUp (blk);
            const int un = (int) up.getNumSamples(), f = un / juce::jmax (1, n);
            for (size_t c = 0; c < 2; ++c)
            {
                auto* d = up.getChannelPointer (c);
                for (int i = 0; i < un; ++i) d[i] = safe (shape (p.type, d[i], g0 + dg * (float) (i / juce::jmax (1, f))));
            }
            o.processSamplesDown (blk);
        }
        gS = g;

        // le son direct attend la latence du surechantillonnage (pas de filtrage en peigne au MIX)
        const int lat = osIdx == 0 ? 0 : juce::jlimit (0, 255, juce::roundToInt (os[(size_t) (osIdx - 1)]->getLatencyInSamples()));
        for (int i = 0; i < n; ++i)
        {
            float dl = dryL[(size_t) i], dr = dryR[(size_t) i];
            if (lat > 0)
            {
                delL[(size_t) dpos] = dl; delR[(size_t) dpos] = dr;
                const int rd = (dpos - lat + 256) & 255;
                dl = delL[(size_t) rd]; dr = delR[(size_t) rd];
                dpos = (dpos + 1) & 255;
            }
            const float t = (float) (i + 1) / (float) n;
            const float lv = lvlS + (lvl - lvlS) * t, mx = mixS + (mix - mixS) * t;
            const float wl = lp.process (L[i], 0) * lv, wr = lp.process (R[i], 1) * lv;
            L[i] = dl + (wl - dl) * mx;
            R[i] = dr + (wr - dr) * mx;
        }
        lvlS = lvl; mixS = mix;
    }

    double sr = 48000.0;
    int maxBlock = 8192, lastOs = -1, dpos = 0;
    float lastTone = -1.0f, gS = 1.0f, lvlS = 1.0f, mixS = 1.0f;
    bool first = true;
    std::unique_ptr<juce::dsp::Oversampling<float>> os[2];
    Biquad lp;
    std::vector<float> dryL, dryR, delL, delR;
};

//------------------------------------------------------------------------------
// 1.1.54 : Compresseur = le FeedbackCompressor du Suppressor, sans changement (un par canal).
// Reglages pilotes comme le Suppressor en mode Comp : compression et expansion tournent
// ensemble (AboveBelowMode::Both), l'expansion reprend ratio, coude, attaque et release de
// la compression, sa plage (EXPANSION) a 0 = pas d'expansion. Caractere : Optical / Overkill
// (British). NUKE : coloration minimale de 30 %, comme le Suppressor. LINK : les deux canaux
// partagent le niveau du detecteur. Ajouts pour Axone : coude (KNEE) reglable, MIX parallele.
class Compressor
{
public:
    struct P { int ratio, character; float input, attack, release, knee, expand, output, mix; bool hp; float hpf; bool bell; float bellf, bellg; bool link; };
    std::atomic<float> meterDb { 0.0f };   // > 0 : reduction, < 0 : expansion (jamais les deux)

    void prepare (double rate) { for (auto& c : comp) c.prepare (rate); mixS = -1.0f; meterDb.store (0.0f); }
    void reset() { for (auto& c : comp) c.reset(); meterDb.store (0.0f); }

    void process (float* L, float* R, int n, const P& p)
    {
        static constexpr float ratios[7] { 2.0f, 3.0f, 4.0f, 6.0f, 10.0f, 20.0f, 100.0f };
        const int ri = juce::jlimit (0, 6, p.ratio);
        const float colour = ri == 6 ? 30.0f : 0.0f;
        for (auto& c : comp)
        {
            c.setInputDriveDb (p.input);
            c.setRatio (ratios[ri]);
            c.setKneeDb (p.knee);
            c.setAttackMs (p.attack);
            c.setReleaseMs (p.release);
            c.setOutputDb (p.output);
            c.setOptoCharacter (p.character == 1);
            c.setBritishMode (p.character == 2);
            c.setBelowRatio (ratios[ri]);
            c.setBelowKneeDb (p.knee);
            c.setBelowAttackMs (p.attack);
            c.setBelowReleaseMs (p.release);
            c.setAboveBelowMode (FeedbackCompressor::AboveBelowMode::Both);
            c.setExpandRangeDb (p.expand);
            c.setDetectorHpEngaged (p.hp);
            c.setDetectorHpFrequency (p.hpf);
            c.setDetectorHpSlopeSteps (2);
            c.setDetectorBandEmphasis (p.bell);
            c.setDetectorBellFrequency (p.bellf);
            c.setDetectorBellGainDb (p.bellg);
            c.setAudioHpEngaged (false);
            c.setColourAmount (colour);
            c.setColourHarmonicBias (0.0f);
        }
        const float mix = juce::jlimit (0.0f, 1.0f, p.mix);
        if (mixS < 0.0f) mixS = mix;
        const float mStep = (mix - mixS) / (float) juce::jmax (1, n);
        for (int i = 0; i < n; ++i)
        {
            const float dl = L[i], dr = R[i];
            const float yl = comp[0].processSample (dl);
            const float yr = comp[1].processSample (dr);
            if (p.link)
            {
                const float combined = 0.5f * (comp[0].getFeedbackTapLevel() + comp[1].getFeedbackTapLevel());
                comp[0].setFeedbackTapLevel (combined);
                comp[1].setFeedbackTapLevel (combined);
            }
            mixS += mStep;
            L[i] = dl + (yl - dl) * mixS;
            R[i] = dr + (yr - dr) * mixS;
        }
        mixS = mix;
        const float eL = comp[0].getGainReductionDb(), eR = comp[1].getGainReductionDb();
        const float red = juce::jmax (0.0f, eL, eR), up = juce::jmax (0.0f, -eL, -eR);
        meterDb.store (red > 0.0f ? red : -up);
    }

private:
    FeedbackCompressor comp[2];
    float mixS = -1.0f;
};

//------------------------------------------------------------------------------
// La chaine : lit les parametres, applique les effets dans l'ordre choisi.
class Chain
{
public:
    // effet de la case 1..6 (1.1.62 : 5 bits par case, identifiants 0..kIds-1)
    std::atomic<int> orderPacked { 0 | (1 << 5) | (2 << 10) | (3 << 15) | (4 << 20) | (5 << 25) };
    static int unpack (int packed, int slot) { return (packed >> (slot * 5)) & 31; }
    static int pack (const int* o) { int v = 0; for (int i = 0; i < kSlots; ++i) v |= (o[i] & 31) << (i * 5); return v; }

    // 1.1.58 : un reglage = sa valeur brute + son parametre + son index de cible de modulation
    struct MP { std::atomic<float>* raw = nullptr; juce::RangedAudioParameter* p = nullptr; int t = -1; };
    const float* mods = nullptr;   // modulations globales du bloc (SynthEngine::blockMods), lues sur le fil audio

    void bind (juce::AudioProcessorValueTreeState& s)
    {
        for (int k = 0; k < kInst; ++k)
        {
        auto r = [&s, k] (const char* base) { const auto id = pid (base, k); return MP { s.getRawParameterValue (id), s.getParameter (id), Params::modTargetIndex (id) }; };
        for (int i = 0; i < kCount; ++i) on[i + kCount * k] = r (onParamId (i)).raw;
        auto& q = par[k];
        q.dsType = r ("ds_type"); q.dsDrive = r ("ds_drive"); q.dsTone = r ("ds_tone"); q.dsLevel = r ("ds_level"); q.dsMix = r ("ds_mix"); q.dsOs = r ("ds_os");
        q.eqT1 = r ("eq_t1"); q.eqF1 = r ("eq_f1"); q.eqG1 = r ("eq_g1"); q.eqQ1 = r ("eq_q1");
        q.eqF2 = r ("eq_f2"); q.eqG2 = r ("eq_g2"); q.eqQ2 = r ("eq_q2");
        q.eqT3 = r ("eq_t3"); q.eqF3 = r ("eq_f3"); q.eqG3 = r ("eq_g3"); q.eqQ3 = r ("eq_q3"); q.eqOut = r ("eq_out");
        q.chV = r ("ch_voices"); q.chRate = r ("ch_rate"); q.chDepth = r ("ch_depth"); q.chDelay = r ("ch_delay"); q.chSpread = r ("ch_spread");
        q.chFb = r ("ch_fb"); q.chSend = r ("ch_send"); q.chMix = r ("ch_mix"); q.chLow = r ("ch_low");
        q.dlMode = r ("dl_mode"); q.dlSync = r ("dl_sync"); q.dlLink = r ("dl_link"); q.dlNl = r ("dl_nl"); q.dlNr = r ("dl_nr");
        q.dlTl = r ("dl_tl"); q.dlTr = r ("dl_tr"); q.dlFb = r ("dl_fb"); q.dlSend = r ("dl_send"); q.dlMix = r ("dl_mix");
        q.dlWidth = r ("dl_width"); q.dlLow = r ("dl_low"); q.dlHigh = r ("dl_high"); q.dlHaas = r ("dl_haas");
        q.rvModel = r ("rv_model"); q.rvSend = r ("rv_send"); q.rvMix = r ("rv_mix"); q.rvSize = r ("rv_size"); q.rvDecay = r ("rv_decay");
        q.rvPre = r ("rv_pre"); q.rvDamp = r ("rv_damp"); q.rvWidth = r ("rv_width"); q.rvLow = r ("rv_low"); q.rvHigh = r ("rv_high");
        q.cpRatio = r ("cp_ratio"); q.cpChar = r ("cp_char"); q.cpInput = r ("cp_input"); q.cpAttack = r ("cp_attack"); q.cpRelease = r ("cp_release");
        q.cpKnee = r ("cp_knee"); q.cpExpand = r ("cp_expand"); q.cpOutput = r ("cp_output"); q.cpMix = r ("cp_mix");
        q.cpHp = r ("cp_hp"); q.cpHpf = r ("cp_hpf"); q.cpBell = r ("cp_bell"); q.cpBellf = r ("cp_bellf"); q.cpBellg = r ("cp_bellg"); q.cpLink = r ("cp_link");
        }
    }

    void prepare (double sr, int block)
    {
        for (int k = 0; k < kInst; ++k)
        {
            eq[k].prepare (sr); cho[k].prepare (sr); dly[k].prepare (sr); dist[k].prepare (sr, block); cmp[k].prepare (sr);
            rev[k][0].prepare (sr); rev[k][1].prepare (sr);
            rev[k][1].meter = &rev[k][0].tail;
            revCur[k] = 0; revModel[k] = -1; revFade[k] = 1.0f;
        }
        for (auto& s : sw) s = {};
        for (auto& d : dip) d = false;
        revStep = 1.0f / (0.12f * (float) sr);
        // Lot 3 (audit) : marge pour un hote qui envoie plus que prevu -> pas d'allocation dans process()
        tmpL.assign ((size_t) juce::jmax (8192, block * 2), 0.0f);
        tmpR.assign ((size_t) juce::jmax (8192, block * 2), 0.0f);
        xfL.assign (tmpL.size(), 0.0f);
        xfR.assign (tmpR.size(), 0.0f);
        rampStep = 1.0f / (0.02f * (float) sr);
        for (auto& w : amt) w = 0.0f;
    }

    void process (float* L, float* R, int n, double bpm)
    {
        if ((int) tmpL.size() < n) { tmpL.resize ((size_t) n); tmpR.resize ((size_t) n); xfL.resize ((size_t) n); xfR.resize ((size_t) n); }   // secours seulement
        const int packed = orderPacked.load (std::memory_order_relaxed);
        for (int slot = 0; slot < kSlots; ++slot)
        {
            const int id = unpack (packed, slot);
            if (id < 0 || id >= kIds) continue;
            const int ty = typeOf (id), k = instOf (id);
            // 1.1.64 : un choix qui change (voix, mode, courbe, type) ferait un clic : l'effet
            // s'efface en 20 ms, prend le nouveau choix, puis revient (sans se vider)
            const bool isOn = on[id] != nullptr && on[id]->load() > 0.5f;
            const Sw want = wanted (id);
            if (amt[id] <= 0.0f) sw[id] = want;
            const bool changing = want.a != sw[id].a || want.b != sw[id].b;
            if (changing) dip[id] = true;
            if (! isOn) dip[id] = false;
            const float target = isOn && ! changing ? 1.0f : 0.0f;
            if (target == 0.0f && amt[id] <= 0.0f)                    // eteint : le son passe tel quel
            {
                if (ty == DELAY) dly[k].tail.addSilence (n); else if (ty == REVERB) rev[k][0].tail.addSilence (n); else if (ty == COMP) cmp[k].meterDb.store (0.0f);
                continue;
            }
            if (amt[id] <= 0.0f)                                        // rallume : on repart d'un effet vide
            {
                if (! dip[id])
                {
                    if (ty == EQ) eq[k].reset(); else if (ty == CHORUS) cho[k].reset(); else if (ty == DELAY) dly[k].reset(); else if (ty == DISTORTION) dist[k].reset(); else if (ty == COMP) cmp[k].reset();
                    else { rev[k][0].reset(); rev[k][1].reset(); revModel[k] = -1; revFade[k] = 1.0f; }
                }
                dip[id] = false;
            }
            const bool full = target == 1.0f && amt[id] >= 1.0f;
            float* pl = full ? L : tmpL.data();
            float* pr = full ? R : tmpR.data();
            if (! full) { std::copy (L, L + n, pl); std::copy (R, R + n, pr); }
            run (id, pl, pr, n, bpm);
            if (! full)
                for (int i = 0; i < n; ++i)   // fondu marche / arret
                {
                    amt[id] = target > amt[id] ? juce::jmin (1.0f, amt[id] + rampStep) : juce::jmax (0.0f, amt[id] - rampStep);
                    L[i] += (pl[i] - L[i]) * amt[id];
                    R[i] += (pr[i] - R[i]) * amt[id];
                }
        }
    }

private:
    void run (int fullId, float* L, float* R, int n, double bpm)
    {
        const int id = typeOf (fullId), k = instOf (fullId);
        const auto& q = par[k];
        // valeur du reglage avec ses modulations ; sans modulation : la valeur brute, exactement comme avant
        auto v = [this] (const MP& m, float d = 0.0f)
        {
            if (m.raw == nullptr) return d;
            if (mods != nullptr && m.t >= 0 && m.p != nullptr && mods[m.t] != 0.0f)
                return m.p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, m.p->getValue() + mods[m.t]));
            return m.raw->load();
        };
        if (id == EQ)
        {
            Eq::P p { sw[fullId].a, v (q.eqF1), v (q.eqG1), v (q.eqQ1), v (q.eqF2), v (q.eqG2), v (q.eqQ2), sw[fullId].b, v (q.eqF3), v (q.eqG3), v (q.eqQ3), v (q.eqOut) };
            eq[k].process (L, R, n, p);
        }
        else if (id == CHORUS)
        {
            Chorus::P p { 2 + sw[fullId].a, v (q.chRate), v (q.chDepth), v (q.chDelay), v (q.chSpread), v (q.chFb), v (q.chSend), v (q.chMix), v (q.chLow) };
            cho[k].process (L, R, n, p);
        }
        else if (id == DELAY)
        {
            const bool sync = v (q.dlSync) > 0.5f, link = v (q.dlLink) > 0.5f;
            const double beatMs = 60000.0 / juce::jlimit (20.0, 400.0, bpm > 0.0 ? bpm : 120.0);
            const auto& nv = noteValues();
            const float tl = sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) v (q.dlNl))].second * beatMs) : v (q.dlTl);
            const float tr = link ? tl : (sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) v (q.dlNr))].second * beatMs) : v (q.dlTr));
            Delay::P p { sw[fullId].a, tl, tr, v (q.dlFb), v (q.dlSend), v (q.dlMix), v (q.dlWidth), v (q.dlLow), v (q.dlHigh), v (q.dlHaas) };
            dly[k].process (L, R, n, p);
        }
        else if (id == DISTORTION)
        {
            Distortion::P p { sw[fullId].a, v (q.dsDrive), v (q.dsTone, 20000.0f), v (q.dsLevel), v (q.dsMix, 1.0f), sw[fullId].b };
            dist[k].process (L, R, n, p);
        }
        else if (id == COMP)
        {
            Compressor::P p { (int) v (q.cpRatio, 3.0f), (int) v (q.cpChar), v (q.cpInput), v (q.cpAttack, 5.6f), v (q.cpRelease, 260.0f), v (q.cpKnee, 9.0f),
                              v (q.cpExpand), v (q.cpOutput), v (q.cpMix, 1.0f), v (q.cpHp) > 0.5f, v (q.cpHpf, 100.0f), v (q.cpBell) > 0.5f, v (q.cpBellf, 650.0f),
                              v (q.cpBellg, 6.0f), v (q.cpLink, 1.0f) > 0.5f };
            cmp[k].process (L, R, n, p);
        }
        else
        {
            Reverb::P p { (int) v (q.rvModel), v (q.rvSend), v (q.rvMix), v (q.rvSize), v (q.rvDecay), v (q.rvPre), v (q.rvDamp), v (q.rvWidth), v (q.rvLow), v (q.rvHigh) };
            runReverb (k, L, R, n, p);
        }
    }

    // 1.1.64 : changer de modele de reverb = fondu de 120 ms entre deux moteurs : l'ancien
    // continue sa queue pendant que le nouveau demarre
    void runReverb (int k, float* L, float* R, int n, Reverb::P p)
    {
        if (revModel[k] < 0) revModel[k] = p.model;
        else if (p.model != revModel[k] && revFade[k] >= 1.0f)
        {
            revOld[k] = revLast[k];
            revCur[k] ^= 1;
            rev[k][revCur[k]].reset();
            revModel[k] = p.model;
            revFade[k] = 0.0f;
        }
        p.model = revModel[k];   // un 2e changement attend la fin du fondu
        revLast[k] = p;
        auto& now = rev[k][revCur[k]];
        now.quiet = false;
        if (revFade[k] >= 1.0f) { now.process (L, R, n, p); return; }
        auto& old = rev[k][revCur[k] ^ 1];
        old.quiet = true;
        std::copy (L, L + n, xfL.data());
        std::copy (R, R + n, xfR.data());
        old.process (xfL.data(), xfR.data(), n, revOld[k]);
        now.process (L, R, n, p);
        for (int i = 0; i < n; ++i)
        {
            revFade[k] = juce::jmin (1.0f, revFade[k] + revStep);
            L[i] = xfL[(size_t) i] + revFade[k] * (L[i] - xfL[(size_t) i]);
            R[i] = xfR[(size_t) i] + revFade[k] * (R[i] - xfR[(size_t) i]);
        }
    }

    // choix a bouton de chaque effet (ceux qui font un saut quand ils changent)
    struct Sw { int a = 0, b = 0; };
    Sw wanted (int id) const noexcept
    {
        const auto& q = par[instOf (id)];
        auto c = [] (const MP& m) { return m.raw != nullptr ? (int) m.raw->load() : 0; };
        switch (typeOf (id))
        {
            case EQ:         return { c (q.eqT1), c (q.eqT3) };
            case CHORUS:     return { c (q.chV), 0 };
            case DELAY:      return { c (q.dlMode), 0 };
            case DISTORTION: return { c (q.dsType), c (q.dsOs) };
            default:         return {};
        }
    }
    Sw sw[kIds] {};
    bool dip[kIds] {};

    Eq eq[kInst]; Chorus cho[kInst]; Delay dly[kInst]; Reverb rev[kInst][2]; Distortion dist[kInst];
    int revCur[kInst] {}, revModel[kInst] {};
    float revFade[kInst] {}, revStep = 0.001f;
    Reverb::P revLast[kInst], revOld[kInst];
    std::vector<float> xfL, xfR;
public:
    Compressor cmp[kInst];   // public : les diodes de sa fenetre lisent cmp[exemplaire].meterDb
    const TailMeter& tail (int id) const { return typeOf (id) == DELAY ? dly[instOf (id)].tail : rev[instOf (id)][0].tail; }
private:
    std::vector<float> tmpL, tmpR;
    float amt[kIds] {}, rampStep = 0.001f;
    std::atomic<float>* on[kIds] {};
    struct Par   // les reglages d'un exemplaire (1.1.62)
    {
    MP eqT1 {}, eqF1 {}, eqG1 {}, eqQ1 {}, eqF2 {}, eqG2 {}, eqQ2 {}, eqT3 {}, eqF3 {}, eqG3 {}, eqQ3 {}, eqOut {};
    MP chV {}, chRate {}, chDepth {}, chDelay {}, chSpread {}, chFb {}, chSend {}, chMix {}, chLow {};
    MP dlMode {}, dlSync {}, dlLink {}, dlNl {}, dlNr {}, dlTl {}, dlTr {}, dlFb {}, dlSend {}, dlMix {}, dlWidth {}, dlLow {}, dlHigh {}, dlHaas {};
    MP dsType {}, dsDrive {}, dsTone {}, dsLevel {}, dsMix {}, dsOs {};
    MP rvModel {}, rvSend {}, rvMix {}, rvSize {}, rvDecay {}, rvPre {}, rvDamp {}, rvWidth {}, rvLow {}, rvHigh {};
    MP cpRatio {}, cpChar {}, cpInput {}, cpAttack {}, cpRelease {}, cpKnee {}, cpExpand {}, cpOutput {}, cpMix {};
    MP cpHp {}, cpHpf {}, cpBell {}, cpBellf {}, cpBellg {}, cpLink {};
    };
    Par par[kInst];
};
} // namespace Fx
