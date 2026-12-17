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
enum Id { EQ = 0, CHORUS, DELAY, REVERB, DISTORTION, COMP,          // 1.1.47 : + Distorsion, 1.1.54 : + Compresseur
          SAT, FUZZ, WAH, PHASER, FLANGER, RACK, REVERSE, DIMENSION, FILTER, GEQ, SPLIT, CASSETTE, CONSOLE, kCount };   // 1.1.70 (FxMore.h) ; 1.1.85 : + Cassette
inline const char* onParamId (int id)
{
    static const char* n[] { "eq_on", "ch_on", "dl_on", "rv_on", "ds_on", "cp_on",
                             "sa_on", "fz_on", "wa_on", "ph_on", "fl_on", "rk_on", "rs_on", "dm_on", "ft_on", "gq_on", "sp_on", "ca_on", "co_on" };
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
// 1.1.69 : aucun reglage ne saute (un saut = un crepitement). Deux etages en serie : depart et
// arrivee en douceur. Knob immobile : la valeur exacte, donc exactement le son d'avant.
inline float smoothCoef (double fs, double seconds, int samples = 1) noexcept { return 1.0f - std::exp (-(float) samples / (float) (seconds * fs)); }
struct Smooth
{
    float s = 0.0f, v = 0.0f;
    void snap (float t) noexcept { s = v = t; }
    bool moving (float t) const noexcept { return v != t || s != t; }
    float next (float t, float a) noexcept
    {
        auto go = [a] (float& x, float to) noexcept
        {
            if (x == to) return;
            const float n = x + a * (to - x);
            x = (n == x || std::abs (to - n) <= 1.0e-5f * juce::jmax (1.0f, std::abs (to))) ? to : n;
        };
        go (s, t); go (v, s);
        return v;
    }
};
// une frequence (ou un Q) glisse en octaves
struct SmoothHz
{
    Smooth o;
    float lastHz = -1.0f, lastLog = 0.0f;
    float log (float hz) noexcept { if (hz != lastHz) { lastHz = hz; lastLog = std::log2 (juce::jmax (1.0e-3f, hz)); } return lastLog; }
    void snap (float hz) noexcept { o.snap (log (hz)); }
    bool moving (float hz) noexcept { return o.moving (log (hz)); }
    float now (float hz) noexcept { return moving (hz) ? std::exp2 (o.v) : hz; }
    float next (float hz, float a) noexcept { o.next (log (hz), a); return now (hz); }
};
inline float smoothStep (float x) noexcept { return x * x * (3.0f - 2.0f * x); }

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

#include "FxMore.h"

//------------------------------------------------------------------------------
class Eq
{
public:
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte
    struct P { int t1 = 0; float f1 = 110, g1 = 0, q1 = 0.71f, f2 = 1000, g2 = 0, q2 = 1.2f; int t3 = 0; float f3 = 6500, g3 = 0, q3 = 0.71f, outDb = 0; };
    static Biquad::Kind kind1 (int t) { return t == 0 ? Biquad::LowShelf : t == 1 ? Biquad::Peak : Biquad::HighPass; }
    static Biquad::Kind kind3 (int t) { return t == 0 ? Biquad::HighShelf : t == 1 ? Biquad::Peak : Biquad::LowPass; }

    void prepare (double sr) { fs = sr; reset(); }
    void reset() { for (auto& b : bq) b.reset(); fresh = true; outGain = 1.0f; }
    void process (float* L, float* R, int n, const P& p)
    {
        const float hz[3] { p.f1, p.f2, p.f3 }, gain[3] { p.g1, p.g2, p.g3 }, q[3] { p.q1, p.q2, p.q3 };
        const Biquad::Kind kinds[3] { kind1 (p.t1), Biquad::Peak, kind3 (p.t3) };
        auto setBand = [&] (int b) { bq[b].set (kinds[b], fs, sf[b].now (hz[b]), sg[b].v, sq[b].now (q[b])); };
        bool moves[3] {};
        for (int b = 0; b < 3; ++b)
        {
            if (fresh) { sf[b].snap (hz[b]); sg[b].snap (gain[b]); sq[b].snap (q[b]); }
            moves[b] = sf[b].moving (hz[b]) || sg[b].moving (gain[b]) || sq[b].moving (q[b]);
            if (fresh || kinds[b] != lastKind[b]) setBand (b);
            lastKind[b] = kinds[b];
        }
        const float target = juce::Decibels::decibelsToGain (p.outDb);
        if (fresh) sOut.snap (target);
        fresh = false;
        const float a = smoothCoef (fs, fast ? 0.003 : 0.012);
        for (int i = 0; i < n; ++i)
        {
            for (int b = 0; b < 3; ++b)
                if (moves[b])
                {
                    sf[b].next (hz[b], a); sg[b].next (gain[b], a); sq[b].next (q[b], a);
                    setBand (b);
                    moves[b] = sf[b].moving (hz[b]) || sg[b].moving (gain[b]) || sq[b].moving (q[b]);
                }
            outGain += (sOut.next (target, a) - outGain) * 0.002f;
            float l = L[i], r = R[i];
            for (auto& b : bq) { l = b.process (l, 0); r = b.process (r, 1); }
            L[i] = l * outGain; R[i] = r * outGain;
        }
    }
private:
    double fs = 48000.0;
    Biquad bq[3];
    SmoothHz sf[3], sq[3];
    Smooth sg[3], sOut;
    Biquad::Kind lastKind[3] {};
    bool fresh = true;
    float outGain = 1.0f;
};

//------------------------------------------------------------------------------
class Chorus
{
public:
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte
    struct P { int voices = 3; float rate = 0.6f, depth = 0.45f, delayMs = 9, spread = 0.8f, fb = 0.1f, send = 1, mix = 0.4f, lowHz = 150; };
    void prepare (double sr) { fs = sr; line.prepare ((int) (sr * 0.08)); reset(); }
    void reset() { line.reset(); split.reset(); ph = 0.0; fresh = true; }
    // gate (facultatif) : ouvre / ferme l'ecriture dans la ligne quand l'effet s'allume ou change de choix
    void process (float* L, float* R, int n, const P& p, const float* gate = nullptr)
    {
        if (fresh)
        {
            sDelay.snap (p.delayMs); sDepth.snap (p.depth); sSpread.snap (p.spread); sFb.snap (p.fb); sSend.snap (p.send); sMix.snap (p.mix); sLow.snap (p.lowHz);
            split.set (Biquad::LowPass, fs, p.lowHz, 0, 0.707);
            fresh = false;
        }
        const float aFast = smoothCoef (fs, fast ? 0.003 : 0.012);   // niveaux
        const float aSlow = smoothCoef (fs, fast ? 0.003 : 0.18);    // retard et profondeur : lents, sinon la hauteur saute
        bool lowMoves = sLow.moving (p.lowHz);
        const int nv = juce::jlimit (2, 4, p.voices);
        const float norm = 1.2f / std::sqrt ((float) nv);
        float gl[4], gr[4];
        auto pans = [&]
        {
            for (int v = 0; v < nv; ++v)
            {
                const float pan = (((float) v / (float) (nv - 1)) * 2.0f - 1.0f) * sSpread.v;
                gl[v] = std::sqrt (0.5f * (1.0f - pan)) * norm;
                gr[v] = std::sqrt (0.5f * (1.0f + pan)) * norm;
            }
        };
        pans();
        const double inc = p.rate / fs;
        const float msToS = (float) fs * 0.001f;
        for (int i = 0; i < n; ++i)
        {
            const float delayMs = sDelay.next (p.delayMs, aSlow), depth = sDepth.next (p.depth, aSlow);
            const float fb = sFb.next (p.fb, aFast), send = sSend.next (p.send, aFast), mix = sMix.next (p.mix, aFast);
            if (sSpread.moving (p.spread)) { sSpread.next (p.spread, aFast); pans(); }
            if (lowMoves) { split.set (Biquad::LowPass, fs, sLow.next (p.lowHz, aFast), 0, 0.707); lowMoves = sLow.moving (p.lowHz); }
            const float dep = depth * juce::jmin (delayMs, 8.0f) * 0.9f;
            const float lowL = split.process (L[i], 0), lowR = split.process (R[i], 1);
            const float hiL = L[i] - lowL, hiR = R[i] - lowR;   // graves gardes nets (separation complementaire)
            const float in = 0.5f * (hiL + hiR) * send;
            float wl = 0.0f, wr = 0.0f, sum = 0.0f;
            for (int v = 0; v < nv; ++v)
            {
                const double pv = ph + (double) v / (double) nv;
                const float s = (float) std::sin (2.0 * kPi * pv);
                const float y = line.read ((delayMs + dep * s) * msToS);
                wl += y * gl[v]; wr += y * gr[v]; sum += y;
            }
            const float x = in + fb * sum / (float) nv;
            line.push (gate != nullptr ? x * gate[i] : x);
            ph += inc; if (ph >= 1.0) ph -= 1.0;
            L[i] = lowL + hiL * (1.0f - mix) + wl * mix;
            R[i] = lowR + hiR * (1.0f - mix) + wr * mix;
        }
    }
private:
    double fs = 48000.0, ph = 0.0;
    bool fresh = true;
    Smooth sDelay, sDepth, sSpread, sFb, sSend, sMix;
    SmoothHz sLow;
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
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte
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
    void reset() { for (auto& d : dl) d.reset(); hp.reset(); lp.reset(); fresh = true; }
    // timeModulated : le temps est pilote par une modulation -> il glisse toujours (effet de bande)
    void process (float* L, float* R, int n, const P& p, const float* gate = nullptr, bool timeModulated = false)
    {
        const float maxS = (float) fs * 2.5f;
        const float tgtL = juce::jlimit (1.0f, maxS, p.tL * (float) fs * 0.001f);
        const float tgtR = juce::jlimit (1.0f, maxS, (p.mode == Haas ? p.haasMs : p.tR) * (float) fs * 0.001f);
        if (fresh)
        {
            headL = { tgtL, tgtL, 1.0f }; headR = { tgtR, tgtR, 1.0f };
            sFb.snap (p.fb); sSend.snap (p.send); sMix.snap (p.mix); sWidth.snap (p.width); sLow.snap (p.lowHz); sHigh.snap (p.highHz);
            hp.set (Biquad::HighPass, fs, p.lowHz, 0, 0.707);
            lp.set (Biquad::LowPass, fs, p.highHz, 0, 0.707);
            fresh = false;
        }
        bool lowMoves = sLow.moving (p.lowHz), highMoves = sHigh.moving (p.highHz);
        const float a = smoothCoef (fs, fast ? 0.003 : 0.012);
        const float k = 1.0f - std::exp (-1.0f / (0.06f * (float) fs));   // petit ecart : le temps glisse
        const float jump = (float) fs * 0.005f;                           // grand ecart : fondu vers la nouvelle tete
        const float xStep = 1.0f / (0.03f * (float) fs);
        auto move = [&] (Head& h, float tgt) noexcept
        {
            if (h.x < 1.0f) h.x = juce::jmin (1.0f, h.x + xStep);
            else if (! timeModulated && std::abs (tgt - h.cur) > jump) h = { tgt, h.cur, 0.0f };
            else h.cur += (tgt - h.cur) * k;
        };
        auto read = [] (const DelayLine& d, const Head& h) noexcept
        {
            const float y = d.read (h.cur);
            if (h.x >= 1.0f) return y;
            const float o = d.read (h.old);
            return o + (y - o) * smoothStep (h.x);
        };
        auto loop = [this] (float y, int ch) noexcept { return lp.process (hp.process (y, ch), ch); };
        for (int i = 0; i < n; ++i)
        {
            move (headL, tgtL); move (headR, tgtR);
            const float fb = sFb.next (p.fb, a), send = sSend.next (p.send, a), mix = sMix.next (p.mix, a), width = sWidth.next (p.width, a);
            if (lowMoves) { hp.set (Biquad::HighPass, fs, sLow.next (p.lowHz, a), 0, 0.707); lowMoves = sLow.moving (p.lowHz); }
            if (highMoves) { lp.set (Biquad::LowPass, fs, sHigh.next (p.highHz, a), 0, 0.707); highMoves = sHigh.moving (p.highHz); }
            const float g = gate != nullptr ? gate[i] : 1.0f;
            const float inL = L[i] * send, inR = R[i] * send;
            float yL = 0.0f, yR = 0.0f;
            switch (p.mode)
            {
                case Stereo:
                    yL = read (dl[0], headL); yR = read (dl[1], headR);
                    dl[0].push (g * (inL + fb * loop (yL, 0))); dl[1].push (g * (inR + fb * loop (yR, 1)));
                    break;
                case PingPong:
                {
                    const float m = 0.5f * (inL + inR);
                    yL = read (dl[0], headL); yR = read (dl[1], headL);
                    dl[0].push (g * (m + fb * loop (yR, 1))); dl[1].push (g * (fb * loop (yL, 0)));
                    break;
                }
                case Cross:
                    yL = read (dl[0], headL); yR = read (dl[1], headR);
                    dl[0].push (g * (inL + fb * loop (yR, 1))); dl[1].push (g * (inR + fb * loop (yL, 0)));
                    break;
                case Mono:
                {
                    const float m = 0.5f * (inL + inR);
                    yL = yR = read (dl[0], headL);
                    dl[0].push (g * (m + fb * loop (yL, 0)));
                    break;
                }
                default:   // Haas : la droite est juste retardee de quelques ms
                    yL = inL; yR = read (dl[1], headR);
                    dl[1].push (g * inR);
                    break;
            }
            if (p.mode != Haas)
            {
                const float mid = 0.5f * (yL + yR), side = 0.5f * (yL - yR) * width;
                yL = mid + side; yR = mid - side;
            }
            tail.add (yL * mix, yR * mix);
            L[i] = L[i] * (1.0f - mix) + yL * mix;
            R[i] = R[i] * (1.0f - mix) + yR * mix;
        }
    }
private:
    struct Head { float cur = 1.0f, old = 1.0f, x = 1.0f; };   // x : fondu de old vers cur (1 = fini)
    double fs = 48000.0;
    DelayLine dl[2];
    Biquad hp, lp;
    Head headL, headR;
    Smooth sFb, sSend, sMix, sWidth;
    SmoothHz sLow, sHigh;
    bool fresh = true;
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
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte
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
        lastModel = -1;
    }

    void process (float* L, float* R, int n, const P& p, const float* gate = nullptr)
    {
        const auto& md = model (p.model);
        const bool fresh = p.model != lastModel;
        const float preS = juce::jmax (1.0f, p.preMs * (float) fs * 0.001f);
        const float rt = juce::jmax (0.1f, p.decay);
        if (fresh)
        {
            build (p); old = geo; geoX = 1.0f;
            preCur = preOld = preS; preX = 1.0f;
            sSend.snap (p.send); sMix.snap (p.mix); sWidth.snap (p.width); sDamp.snap (p.damp); sRt.snap (rt);
            sLow.snap (p.lowHz); sHigh.snap (p.highHz);
            for (int c = 0; c < 2; ++c) { inHp[c].set (Biquad::HighPass, fs, p.lowHz, 0, 0.707); inLp[c].set (Biquad::LowPass, fs, p.highHz, 0, 0.707); }
        }
        else if (p.size != lastSize && geoX >= 1.0f) { old = geo; build (p); geoX = 0.0f; }   // TAILLE : fondu entre deux jeux de longueurs
        const bool plate = p.model == 2;
        const float rtNow = sRt.next (rt, smoothCoef (fs, fast ? 0.003 : 0.02, n));
        // gains de boucle : -60 dB en DECAY secondes, atteints en pente sur le bloc
        float gT[kL] {}, gStep[kL] {};
        if (! plate)
            for (int k = 0; k < kL; ++k)
            {
                gT[k] = std::pow (10.0f, -3.0f * geo.len[k] / (rtNow * (float) fs));
                if (fresh) g[k] = gT[k];
                gStep[k] = (gT[k] - g[k]) / (float) juce::jmax (1, n);
            }
        const float plateT = std::pow (10.0f, -3.0f * geo.loopS / (4.0f * rtNow));   // 4 passages par tour de plaque
        if (fresh) plateG = plateT;
        const float plateStep = (plateT - plateG) / (float) juce::jmax (1, n);
        bool lowMoves = sLow.moving (p.lowHz), highMoves = sHigh.moving (p.highHz);
        const float aSm = smoothCoef (fs, fast ? 0.003 : 0.012), xStep = 1.0f / (0.03f * (float) fs);
        const float twoPi = 6.2831853f;

        for (int i = 0; i < n; ++i)
        {
            const float send = sSend.next (p.send, aSm), mix = sMix.next (p.mix, aSm), width = sWidth.next (p.width, aSm);
            const float a = juce::jlimit (0.0f, 0.9f, sDamp.next (p.damp, aSm) * 0.88f);   // amorti des aigus dans la boucle
            if (lowMoves) { const float f = sLow.next (p.lowHz, aSm); for (auto& b : inHp) b.set (Biquad::HighPass, fs, f, 0, 0.707); lowMoves = sLow.moving (p.lowHz); }
            if (highMoves) { const float f = sHigh.next (p.highHz, aSm); for (auto& b : inLp) b.set (Biquad::LowPass, fs, f, 0, 0.707); highMoves = sHigh.moving (p.highHz); }
            if (geoX < 1.0f) geoX = juce::jmin (1.0f, geoX + xStep);
            const bool fading = geoX < 1.0f;
            const float fade = fading ? smoothStep (geoX) : 1.0f;
            const float in = gate != nullptr ? send * gate[i] : send;
            float xl = inLp[0].process (inHp[0].process (L[i] * in, 0), 0);
            float xr = inLp[1].process (inHp[1].process (R[i] * in, 0), 0);
            pre[0].push (xl); pre[1].push (xr);
            // PRE-DELAY : fondu vers la nouvelle position (pas de saut de lecture)
            if (preX < 1.0f) preX = juce::jmin (1.0f, preX + xStep);
            else if (preS != preCur) { preOld = preCur; preCur = preS; preX = 0.0f; }
            float pdl = pre[0].read (preCur), pdr = pre[1].read (preCur);
            if (preX < 1.0f)
            {
                const float s = smoothStep (preX), ol = pre[0].read (preOld), orr = pre[1].read (preOld);
                pdl = ol + (pdl - ol) * s; pdr = orr + (pdr - orr) * s;
            }
            // premieres reflexions
            float eL = 0.0f, eR = 0.0f;
            for (int t = 0; t < nTaps; ++t)
            {
                float sv = er.readInt (geo.tapS[t]);
                if (fading) { const float o = er.readInt (old.tapS[t]); sv = o + (sv - o) * fade; }
                eL += sv * tapL[t]; eR += sv * tapR[t];
            }
            er.push (0.5f * (pdl + pdr));

            float oL, oR;
            if (plate) { plateG += plateStep; plateSample (0.5f * (pdl + pdr), a, plateG, fade, oL, oR); }
            else
            {
                // diffuseur : 8 canaux, chaque etage = retards au hasard -> Hadamard -> inversions
                float ch[kC];
                for (int c = 0; c < kC; ++c) ch[c] = (c & 1) ? pdr : pdl;
                for (int st = 0; st < nSteps; ++st)
                {
                    for (int c = 0; c < kC; ++c)
                    {
                        diff[st][c].push (ch[c]);
                        float y = diff[st][c].readInt (geo.diffS[st][c]);
                        if (fading) { const float o = diff[st][c].readInt (old.diffS[st][c]); y = o + (y - o) * fade; }
                        ch[c] = y;
                    }
                    hadamard8 (ch);
                    for (int c = 0; c < kC; ++c) if (flip[st][c]) ch[c] = -ch[c];
                }
                // reseau a retour : 16 lignes modulees, amorti, Householder
                float y[kL], sum = 0.0f;
                for (int k = 0; k < kL; ++k)
                {
                    lfoPh[k] += twoPi * lfoRate[k] / (float) fs;
                    if (lfoPh[k] > twoPi) lfoPh[k] -= twoPi;
                    const float m = modS * (1.0f + std::sin (lfoPh[k]));
                    float r = lines[k].readCubic (geo.len[k] + m);
                    if (fading) { const float o = lines[k].readCubic (old.len[k] + m); r = o + (r - o) * fade; }
                    lp[k] += (1.0f - a) * (r - lp[k]);
                    g[k] += gStep[k];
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
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
            wl = mid + side; wr = mid - side;
            if (! quiet) (meter != nullptr ? *meter : tail).add (wl * mix, wr * mix);
            L[i] = L[i] * (1.0f - mix) + wl * mix;
            R[i] = R[i] * (1.0f - mix) + wr * mix;
        }
        if (! plate) for (int k = 0; k < kL; ++k) g[k] = gT[k];
        plateG = plateT;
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
        float lp[2] {}, fbL = 0.0f, fbR = 0.0f, ph = 0.0f;
    } pl;

    // tout ce qui depend de la TAILLE : deux jeux pour passer de l'un a l'autre en fondu
    struct Geo
    {
        int diffS[kSteps][kC] {}, tapS[kMaxTaps] {};
        float len[kL] {};
        int inS[4] {}, apS[2] {}, dlS[4] {}, plTap[14] {};
        float modS[2] {}, exc = 16.0f, loopS = 0.7f;
    };
    Geo geo, old;
    float geoX = 1.0f;

    void plateSample (float x, float a, float gdec, float fade, float& outL, float& outR) noexcept
    {
        auto& q = pl;
        const bool fading = fade < 1.0f;
        auto ri = [fading, fade] (const Ring& r, int d, int dOld) noexcept
        {
            const float y = r.readInt (d);
            if (! fading) return y;
            const float o = r.readInt (dOld);
            return o + (y - o) * fade;
        };
        auto allpass = [&ri] (Ap& ap, float in, int d, int dOld, float gain) noexcept
        {
            const float z = ri (ap.r, d, dOld);
            const float v = in - gain * z;
            ap.r.push (v);
            return z + gain * v;
        };
        auto modAllpass = [fading, fade] (Ap& ap, float in, float d, float dOld, float gain) noexcept
        {
            float z = ap.r.readCubic (d);
            if (fading) { const float o = ap.r.readCubic (dOld); z = o + (z - o) * fade; }
            const float v = in - gain * z;
            ap.r.push (v);
            return z + gain * v;
        };
        static const float inG[4] { 0.75f, 0.75f, 0.625f, 0.625f };
        for (int k = 0; k < 4; ++k) x = allpass (q.in[k], x, geo.inS[k], old.inS[k], inG[k]);
        q.ph += 6.2831853f * 0.9f / (float) fs;
        if (q.ph > 6.2831853f) q.ph -= 6.2831853f;
        const float s0 = 1.0f + std::sin (q.ph), s1 = 1.0f + std::cos (q.ph * 1.13f);
        const float dd2 = juce::jlimit (0.25f, 0.5f, gdec + 0.15f);
        // branche gauche
        float l = modAllpass (q.mod[0], x + q.fbR, geo.modS[0] + geo.exc * s0, old.modS[0] + old.exc * s0, -0.70f);
        q.dl[0].push (l); l = ri (q.dl[0], geo.dlS[0], old.dlS[0]);
        q.lp[0] += (1.0f - a) * (l - q.lp[0]); l = q.lp[0] * gdec;
        l = allpass (q.ap[0], l, geo.apS[0], old.apS[0], dd2);
        q.dl[1].push (l); l = ri (q.dl[1], geo.dlS[1], old.dlS[1]) * gdec;
        // branche droite
        float r = modAllpass (q.mod[1], x + q.fbL, geo.modS[1] + geo.exc * s1, old.modS[1] + old.exc * s1, -0.70f);
        q.dl[2].push (r); r = ri (q.dl[2], geo.dlS[2], old.dlS[2]);
        q.lp[1] += (1.0f - a) * (r - q.lp[1]); r = q.lp[1] * gdec;
        r = allpass (q.ap[1], r, geo.apS[1], old.apS[1], dd2);
        q.dl[3].push (r); r = ri (q.dl[3], geo.dlS[3], old.dlS[3]) * gdec;
        q.fbL = l; q.fbR = r;
        // sorties : prises de Dattorro (dl[0]=4453, ap[0]=1800, dl[1]=3720, dl[2]=4217, ap[1]=2656, dl[3]=3163)
        auto t = [&] (const Ring& ring, int k) noexcept { return ri (ring, geo.plTap[k], old.plTap[k]); };
        outL = 0.6f * ( t (q.dl[2], 0) + t (q.dl[2], 1) - t (q.ap[1].r, 2) + t (q.dl[3], 3)
                       - t (q.dl[0], 4) - t (q.ap[0].r, 5) - t (q.dl[1], 6));
        outR = 0.6f * ( t (q.dl[0], 7) + t (q.dl[0], 8) - t (q.ap[0].r, 9) + t (q.dl[1], 10)
                       - t (q.dl[2], 11) - t (q.ap[1].r, 12) - t (q.dl[3], 13));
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
                geo.diffS[st][c] = juce::jlimit (1, (int) (fs * 0.055), (int) (stepLen * ms * ((float) c + diffJit[st][c]) / (float) kC) + 1);
        // lignes : reparties en exponentielle entre lMin et lMax, decalees au hasard (pas de longueurs regulieres)
        for (int k = 0; k < kL; ++k)
        {
            const float u = ((float) k + lineJit[k]) / (float) kL;
            geo.len[k] = juce::jmin ((float) fs * 0.29f, md.lMinMs * sc * std::pow (md.lMaxMs / juce::jmax (1.0f, md.lMinMs), u) * ms);
        }
        modS = md.modMs * ms;
        // plaque
        const float r = (float) fs / 29761.0f * (0.6f + 0.6f * p.size);
        static const int inL[4] { 142, 107, 379, 277 }, dlL[4] { 4453, 3720, 4217, 3163 }, apL[2] { 1800, 2656 }, modL[2] { 672, 908 };
        static const int tp[14] { 266, 2974, 1913, 1996, 1990, 187, 1066, 353, 3627, 1228, 2673, 2111, 335, 121 };
        for (int k = 0; k < 4; ++k) { geo.inS[k] = juce::jmax (1, (int) (inL[k] * r)); geo.dlS[k] = juce::jmax (1, (int) (dlL[k] * r)); }
        for (int k = 0; k < 2; ++k) { geo.apS[k] = juce::jmax (1, (int) (apL[k] * r)); geo.modS[k] = (float) modL[k] * r; }
        for (int k = 0; k < 14; ++k) geo.plTap[k] = juce::jmax (1, (int) (tp[k] * r));
        geo.exc = 16.0f * r;
        geo.loopS = (float) (dlL[0] + dlL[1] + dlL[2] + dlL[3] + apL[0] + apL[1] + modL[0] + modL[1]) * r / (float) fs;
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
            geo.tapS[i] = juce::jlimit (1, er.mask - 4, (int) (t * span) + 1);
            tapL[i] = gain * std::sqrt (0.5f * (1.0f - pan)) * 0.6f;
            tapR[i] = gain * std::sqrt (0.5f * (1.0f + pan)) * 0.6f;
        }
    }

    double fs = 48000.0;
    DelayLine pre[2], er;
    Ring diff[kSteps][kC], lines[kL];
    Biquad inHp[2], inLp[2];
    float lp[kL] {}, g[kL] {}, plateG = 0.0f, lineJit[kL] {}, lfoRate[kL] {}, lfoPh[kL] {}, diffJit[kSteps][kC] {}, modS = 0.0f;
    bool flip[kSteps][kC] {};
    int nSteps = 0, nTaps = 0, lastModel = -1;
    float tapL[kMaxTaps] {}, tapR[kMaxTaps] {}, lastSize = -1.0f;
    float preCur = 1.0f, preOld = 1.0f, preX = 1.0f;
    Smooth sSend, sMix, sWidth, sDamp, sRt;
    SmoothHz sLow, sHigh;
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
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte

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
            case 5:   // Wavefolder (1.1.70) : au-dela du plafond le signal se replie sur lui-meme (sinus)
                return std::sin (juce::jlimit (-64.0f, 64.0f, x * g) * 1.5707963f);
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
        dpos = 0; first = true; lastOs = -1;
        lmL.reset(); lmR.reset();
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
        const float g = juce::Decibels::decibelsToGain (p.driveDb, -200.0f);
        const float lvl = juce::Decibels::decibelsToGain (p.levelDb, -200.0f);
        const float mix = juce::jlimit (0.0f, 1.0f, p.mix);
        lmL.setRate (sr); lmR.setRate (sr);
        if (std::abs (gS / juce::jmax (1.0e-6f, g) - 1.0f) > 0.12f) { lmL.rewarm(); lmR.rewarm(); }   // DRIVE saute : le niveau suit tout de suite
        if (first) { gS = g; lvlS = lvl; mixS = mix; sTone.snap (tone); lp.set (Biquad::LowPass, sr, tone, 0.0, 0.70710678); first = false; }
        bool toneMoves = sTone.moving (tone);
        const float aTone = smoothCoef (sr, fast ? 0.003 : 0.012);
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
            if (toneMoves) { lp.set (Biquad::LowPass, sr, sTone.next (tone, aTone), 0.0, 0.70710678); toneMoves = sTone.moving (tone); }
            // 1.1.85 : le son distordu est ramene au niveau du son direct (RMS), quel que soit le DRIVE
            const float pl = lp.process (L[i], 0), pr = lp.process (R[i], 1);
            const float wl = pl * lmL.step (dl, pl) * lv, wr = pr * lmR.step (dr, pr) * lv;
            L[i] = dl + (wl - dl) * mx;
            R[i] = dr + (wr - dr) * mx;
        }
        lvlS = lvl; mixS = mix;
    }

    double sr = 48000.0;
    int maxBlock = 8192, lastOs = -1, dpos = 0;
    float gS = 1.0f, lvlS = 1.0f, mixS = 1.0f;
    SmoothHz sTone;
    bool first = true;
    LoudnessMatch lmL, lmR;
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
    bool fast = false;   // un reglage est module : lissage tres court, la modulation reste intacte
    struct P { int ratio, character; float input, attack, release, knee, expand, output, mix; bool hp; float hpf; bool bell; float bellf, bellg; bool link; };
    std::atomic<float> meterDb { 0.0f };   // > 0 : reduction, < 0 : expansion (jamais les deux)

    void prepare (double rate) { fs = rate; for (auto& c : comp) c.prepare (rate); mixS = -1.0f; fresh = true; meterDb.store (0.0f); }
    void reset() { for (auto& c : comp) c.reset(); fresh = true; meterDb.store (0.0f); }

    void process (float* L, float* R, int n, const P& p)
    {
        static constexpr float ratios[7] { 2.0f, 3.0f, 4.0f, 6.0f, 10.0f, 20.0f, 100.0f };
        const int ri = juce::jlimit (0, 6, p.ratio);
        const float colour = ri == 6 ? 30.0f : 0.0f;
        if (fresh) { sIn.snap (p.input); sOut.snap (p.output); fresh = false; }
        bool gainMoves = sIn.moving (p.input) || sOut.moving (p.output);
        const float a = smoothCoef (fs, fast ? 0.003 : 0.012);
        for (auto& c : comp)
        {
            c.setInputDriveDb (sIn.v);
            c.setRatio (ratios[ri]);
            c.setKneeDb (p.knee);
            c.setAttackMs (p.attack);
            c.setReleaseMs (p.release);
            c.setOutputDb (sOut.v);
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
            if (gainMoves)
            {
                sIn.next (p.input, a); sOut.next (p.output, a);
                for (auto& c : comp) { c.setInputDriveDb (sIn.v); c.setOutputDb (sOut.v); }
                gainMoves = sIn.moving (p.input) || sOut.moving (p.output);
            }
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
    Smooth sIn, sOut;
    double fs = 48000.0;
    bool fresh = true;
    float mixS = -1.0f;
};

//------------------------------------------------------------------------------
// 1.1.75 : routage libre (vue PATCH). Sans routage libre (custom = false), la chaine joue
// comme avant, au bit pres. Avec : les sources (0 osc1, 1 osc2, 2 sub, 3 noise, 4 F1, 5 F2)
// arrivent sur des bus separes (un bus par module qui les recoit), puis les operations
// s'enchainent dans l'ordre (tri topologique fait sur le fil de messages).
// Codes d'entree : 0..kMaxBus-1 = bus, kOpBase + i = sortie de l'operation i.
struct Plan
{
    static constexpr int kSrc = 6, kMaxBus = 6, kMaxOps = 48, kMaxIn = 22, kOpBase = 64;
    enum Kind : juce::int8 { Pedal, Biband, SplitA, SplitB, SplitOut, Out, ConIn, ConMix, ConOut };   // 1.1.85 : Console
    struct Op
    {
        Kind kind = Out;
        juce::int8 id = 0, link = -1, nIn = 0, port = 0;   // port : prise de la Console ; link : SplitB -> son SplitA, SplitOut -> son SplitB
        juce::int8 in[kMaxIn] {};                 // Pedal, Biband, Out, SplitA : entree ; SplitB : retour A ; SplitOut : retour B
        bool exact = false;                       // Biband nourri par un seul bus : les graves mono du moteur (exacts)
    };
    bool custom = false;
    int nBus = 1;
    juce::int8 srcBus[kSrc] {};
    bool busBiband[kMaxBus] { true };             // moteur : graves mono sur ce bus (si actives)
    int nOps = 0;
    Op ops[kMaxOps];
};

//------------------------------------------------------------------------------
// La chaine : lit les parametres, applique les effets dans l'ordre choisi.
class Chain
{
public:
    // effet de la case 1..6 (1.1.70 : 6 bits par case, identifiants 0..kIds-1)
    std::atomic<juce::uint64> orderPacked { (juce::uint64) (1 << 6 | 2 << 12 | 3 << 18 | 4 << 24) | ((juce::uint64) 5 << 30) };
    static int unpack (juce::uint64 packed, int slot) { return (int) ((packed >> (slot * 6)) & 63u); }
    static juce::uint64 pack (const int* o) { juce::uint64 v = 0; for (int i = 0; i < kSlots; ++i) v |= (juce::uint64) (o[i] & 63) << (i * 6); return v; }

    // 1.1.75 : routage libre. setPlan (fil de messages) ; le plan joue le rejoint en fondu de 20 ms.
    void setPlan (const Plan& p)
    {
        const juce::SpinLock::ScopedLockType sl (planLock);
        pendingPlan = p;
        planVersion.fetch_add (1, std::memory_order_release);
    }
    const Plan& playingPlan() const noexcept { return curPlan; }   // fil audio (le moteur lit ses bus ici)
    // fil audio, avant le moteur : le plan voulu (copie sans attendre : si le fil de messages
    // ecrit, on reessaie au bloc suivant). Au premier bloc, il est joue tout de suite.
    void beginBlock()
    {
        if (const auto v = planVersion.load (std::memory_order_acquire); v != wantVersion)
        {
            const juce::SpinLock::ScopedTryLockType tl (planLock);
            if (tl.isLocked()) { wantPlan = pendingPlan; wantVersion = planVersion.load (std::memory_order_relaxed); }
        }
        if (! started) { curPlan = wantPlan; curVersion = wantVersion; }
    }
    float bbCut = 150.0f;      // Biband deplace : coupure et marche (recopiees du moteur a chaque bloc)
    bool bbMono = false;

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
        for (int t = kFirstMore; t < kCount; ++t)   // 1.1.70 : les pedales decrites par FxMore.h
        {
            const auto& d = moreDef (t);
            auto rx = [&s, k, &d] (const char* key) { const auto id = pid (juce::String (d.prefix) + "_" + key, k); return MP { s.getRawParameterValue (id), s.getParameter (id), Params::modTargetIndex (id) }; };
            q.more[t - kFirstMore].mode = rx ("mode");
            for (int i = 0; i < d.nKnobs; ++i) q.more[t - kFirstMore].knob[i] = rx (d.knobs[i].key);
        }
        }
    }

    // 1.1.80 : vide filtres, retards et queues (valeur aberrante : elle y tournerait sans fin)
    void panic() noexcept
    {
        for (int k = 0; k < kInst; ++k)
        {
            eq[k].reset(); cho[k].reset(); dly[k].reset(); dist[k].reset(); cmp[k].reset();
            rev[k][0].reset(); rev[k][1].reset(); revModel[k] = -1; revFade[k] = 1.0f;
            for (auto& u : more[k]) if (u != nullptr) u->reset();
        }
        bbM.reset(); bbW.reset();
    }
    void prepare (double sr, int block)
    {
        for (int k = 0; k < kInst; ++k)
        {
            eq[k].prepare (sr); cho[k].prepare (sr); dly[k].prepare (sr); dist[k].prepare (sr, block); cmp[k].prepare (sr);
            rev[k][0].prepare (sr); rev[k][1].prepare (sr);
            rev[k][1].meter = &rev[k][0].tail;
            for (int t = kFirstMore; t < kCount; ++t)
            {
                auto& u = more[k][t - kFirstMore];
                if (u == nullptr) u = makeMore (t);
                if (u != nullptr) u->prepare (sr);
            }
            splitFresh[k] = true;
            for (auto& cg : conG[k]) cg = -1.0f;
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
        gateBuf.assign (tmpL.size(), 0.0f);
        revGate.assign (tmpL.size(), 0.0f);
        spGate.assign (tmpL.size(), 0.0f);
        for (auto* b : { &spInL, &spInR, &spAL, &spAR }) b->assign (tmpL.size(), 0.0f);
        started = false;
        for (auto& s : soft) s = false;
        orderAmt = 1.0f;
        for (auto* b : { &dryL, &dryR, &orderGate, &bothGate }) b->assign (tmpL.size(), 0.0f);
        for (auto* b : { &pDryL, &pDryR, &pGate }) b->assign (tmpL.size(), 0.0f);
        cap = tmpL.size();
        gbuf.assign ((size_t) Plan::kMaxOps * 2 * cap, 0.0f);
        spBuf.assign ((size_t) kInst * 4 * cap, 0.0f);
        spGateK.assign ((size_t) kInst * cap, 0.0f);
        juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (1, block), 2 };
        bbM.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
        bbW.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
        bbM.prepare (spec); bbW.prepare (spec);
        bbM.setCutoffFrequency (bbCut); bbW.setCutoffFrequency (bbCut); bbCutSet = bbCut;
        planAmt = 1.0f;
        chainGate = nullptr;
        rampStep = 1.0f / (0.02f * (float) sr);
        for (auto& w : amt) w = 0.0f;
    }

    // busL / busR : bus 1.. du moteur (le bus 0 est L / R), seulement en routage libre
    void process (float* L, float* R, int n, double bpm, float* const* busL = nullptr, float* const* busR = nullptr)
    {
        if ((int) tmpL.size() < n)   // secours seulement
        {
            for (auto* b : { &tmpL, &tmpR, &xfL, &xfR, &gateBuf, &revGate, &spGate, &spInL, &spInR, &spAL, &spAR, &dryL, &dryR, &orderGate, &bothGate, &pDryL, &pDryR, &pGate }) b->resize ((size_t) n);
            cap = (size_t) n;
            gbuf.assign ((size_t) Plan::kMaxOps * 2 * cap, 0.0f);
            spBuf.assign ((size_t) kInst * 4 * cap, 0.0f);
            spGateK.assign ((size_t) kInst * cap, 0.0f);
        }
        if (bbCut != bbCutSet) { bbM.setCutoffFrequency (bbCut); bbW.setCutoffFrequency (bbCut); bbCutSet = bbCut; }
        const bool leaving = curVersion != wantVersion;
        const bool moving = leaving || planAmt < 1.0f;
        if (moving)
        {
            // le son sans effets : la somme des bus
            std::copy (L, L + n, pDryL.data()); std::copy (R, R + n, pDryR.data());
            if (curPlan.custom && busL != nullptr)
                for (int b = 1; b < curPlan.nBus; ++b)
                    for (int i = 0; i < n; ++i) { pDryL[(size_t) i] += busL[b][i]; pDryR[(size_t) i] += busR[b][i]; }
            for (int i = 0; i < n; ++i)
            {
                planAmt = leaving ? juce::jmax (0.0f, planAmt - rampStep) : juce::jmin (1.0f, planAmt + rampStep);
                pGate[(size_t) i] = smoothStep (planAmt);
            }
        }
        if (curPlan.custom && busL != nullptr) processGraph (curPlan, L, R, busL, busR, n, bpm, moving ? pGate.data() : nullptr);
        else processLegacy (L, R, n, bpm, moving ? pGate.data() : nullptr);
        if (moving)
        {
            for (int i = 0; i < n; ++i)
            {
                const float g = pGate[(size_t) i];
                L[i] = pDryL[(size_t) i] + (L[i] - pDryL[(size_t) i]) * g;
                R[i] = pDryR[(size_t) i] + (R[i] - pDryR[(size_t) i]) * g;
            }
            if (leaving && planAmt <= 0.0f) { curPlan = wantPlan; curVersion = wantVersion; }
        }
        started = true;
    }

private:
    // la chaine d'avant 1.1.75 (inchangee) ; outer : fondu du changement de plan
    void processLegacy (float* L, float* R, int n, double bpm, const float* outer)
    {
        // 1.1.71 : deplacer, retirer ou ajouter une pedale changeait le chemin du son d'un coup (clic).
        // La chaine s'efface en 20 ms, prend le nouvel ordre, puis revient.
        const auto wantOrder = orderPacked.load (std::memory_order_relaxed);
        if (! started) curOrder = wantOrder;
        if (outer != nullptr && wantOrder == curOrder && orderAmt >= 1.0f) chainGate = outer;
        const bool moving = wantOrder != curOrder || orderAmt < 1.0f;
        const bool leaving = wantOrder != curOrder;
        if (moving)
        {
            std::copy (L, L + n, dryL.data()); std::copy (R, R + n, dryR.data());
            for (int i = 0; i < n; ++i)
            {
                orderAmt = leaving ? juce::jmax (0.0f, orderAmt - rampStep) : juce::jmin (1.0f, orderAmt + rampStep);
                orderGate[(size_t) i] = smoothStep (orderAmt);
            }
        }
        if (moving) chainGate = orderGate.data();   // les lignes a retard se ferment avec la chaine
        else if (outer == nullptr) chainGate = nullptr;
        const auto packed = curOrder;
        for (int slot = 0; slot < kSlots; ++slot)
        {
            const int id = unpack (packed, slot);
            if (id < 0 || id >= kIds) continue;
            if (typeOf (id) == SPLIT) slot = runSplit (slot, id, packed, L, R, n, bpm);
            else runSlot (id, L, R, n, bpm);
        }
        if (moving)
        {
            for (int i = 0; i < n; ++i)
            {
                const float g = orderGate[(size_t) i];
                L[i] = dryL[(size_t) i] + (L[i] - dryL[(size_t) i]) * g;
                R[i] = dryR[(size_t) i] + (R[i] - dryR[(size_t) i]) * g;
            }
            if (leaving && orderAmt <= 0.0f) curOrder = wantOrder;
        }
        chainGate = nullptr;
    }

    float* gL (int op) noexcept { return gbuf.data() + (size_t) op * 2 * cap; }
    float* gR (int op) noexcept { return gbuf.data() + ((size_t) op * 2 + 1) * cap; }
    float* spB (int k, int j) noexcept { return spBuf.data() + ((size_t) k * 4 + (size_t) j) * cap; }   // 0,1 entree ; 2,3 retour A

    // 1.1.75 : le graphe. Bus 0 = L / R (lus jusqu'a la fin), bus b = busL[b] / busR[b].
    void processGraph (const Plan& P, float* L, float* R, float* const* busL, float* const* busR, int n, double bpm, const float* outer)
    {
        curOrder = orderPacked.load (std::memory_order_relaxed);   // au retour a la chaine : pas de fondu d'ordre
        orderAmt = 1.0f;
        chainGate = outer;
        auto srcL = [&] (int c) noexcept -> const float* { return c >= Plan::kOpBase ? gL (c - Plan::kOpBase) : c == 0 ? L : busL[c]; };
        auto srcR = [&] (int c) noexcept -> const float* { return c >= Plan::kOpBase ? gR (c - Plan::kOpBase) : c == 0 ? R : busR[c]; };
        // somme des entrees ; sans entree : `fallback` (op) ou silence
        auto gather = [&] (const Plan::Op& op, float* oL, float* oR, int fallback)
        {
            if (op.nIn == 0)
            {
                if (fallback >= 0) { std::copy (gL (fallback), gL (fallback) + n, oL); std::copy (gR (fallback), gR (fallback) + n, oR); }
                else { std::fill (oL, oL + n, 0.0f); std::fill (oR, oR + n, 0.0f); }
                return;
            }
            std::copy (srcL (op.in[0]), srcL (op.in[0]) + n, oL);
            std::copy (srcR (op.in[0]), srcR (op.in[0]) + n, oR);
            for (int j = 1; j < op.nIn; ++j)
            {
                const float* a = srcL (op.in[j]); const float* b = srcR (op.in[j]);
                for (int i = 0; i < n; ++i) { oL[i] += a[i]; oR[i] += b[i]; }
            }
        };
        for (int o = 0; o < P.nOps; ++o)
        {
            const auto& op = P.ops[o];
            float* oL = gL (o); float* oR = gR (o);
            const int id = op.id, k = instOf (id);
            switch (op.kind)
            {
                case Plan::Pedal:
                    gather (op, oL, oR, -1);
                    runSlot (id, oL, oR, n, bpm);
                    break;
                case Plan::Biband:
                    gather (op, oL, oR, -1);
                    if (! op.exact && bbMono)
                        for (int i = 0; i < n; ++i)
                        {
                            // meme separation que le moteur : graves du mono + (stereo - ses graves)
                            const float m = bbM.processSample (0, 0.5f * (oL[i] + oR[i]));
                            const float a = oL[i] - bbW.processSample (0, oL[i]);
                            const float b = oR[i] - bbW.processSample (1, oR[i]);
                            oL[i] = m + a; oR[i] = m + b;
                        }
                    break;
                case Plan::SplitA:   // entree -> voie A (M / S : le centre)
                {
                    gather (op, oL, oR, -1);
                    float* g = spGateK.data() + (size_t) k * cap;
                    spStage[k] = advance (id, n, g);
                    std::copy (oL, oL + n, spB (k, 0)); std::copy (oR, oR + n, spB (k, 1));
                    if (spStage[k] != Stage::Off && sw[id].a == 1)
                        for (int i = 0; i < n; ++i)
                        {
                            const float s = spStage[k] == Stage::Full ? 1.0f : g[i], m = 0.5f * (oL[i] + oR[i]);
                            oL[i] += (m - oL[i]) * s; oR[i] += (m - oR[i]) * s;
                        }
                    break;
                }
                case Plan::SplitB:   // retour A -> voie B (eteint : en serie apres A)
                {
                    float* aL = spB (k, 2); float* aR = spB (k, 3);
                    gather (op, aL, aR, op.link);
                    std::copy (aL, aL + n, oL); std::copy (aR, aR + n, oR);
                    if (spStage[k] == Stage::Off) break;
                    const float* g = spGateK.data() + (size_t) k * cap;
                    const bool ms = sw[id].a == 1;
                    const float* iL = spB (k, 0); const float* iR = spB (k, 1);
                    for (int i = 0; i < n; ++i)
                    {
                        float bl = iL[i], br = iR[i];
                        if (ms) { bl = 0.5f * (bl - br); br = bl; }
                        const float s = spStage[k] == Stage::Full ? 1.0f : g[i];
                        oL[i] += (bl - oL[i]) * s; oR[i] += (br - oR[i]) * s;
                    }
                    break;
                }
                case Plan::SplitOut:   // retour B + retour A -> melange (eteint : la voie B)
                {
                    gather (op, oL, oR, op.link);
                    if (spStage[k] == Stage::Off) break;
                    mergeSplit (id, spB (k, 2), spB (k, 3), oL, oR, n, spStage[k] == Stage::Full ? nullptr : spGateK.data() + (size_t) k * cap);
                    break;
                }
                case Plan::ConIn:    // Console : une entree (somme de ses cables) x son niveau
                    gather (op, oL, oR, -1);
                    conGain (id, 2 + op.port, oL, oR, n);
                    break;
                case Plan::ConMix:   // Console : la somme des entrees
                    gather (op, oL, oR, -1);
                    break;
                case Plan::ConOut:   // Console : le melange x le niveau de la sortie
                    gather (op, oL, oR, -1);
                    conGain (id, 10 + op.port, oL, oR, n);
                    break;
                case Plan::Out:
                    gather (op, oL, oR, -1);
                    std::copy (oL, oL + n, L); std::copy (oR, oR + n, R);
                    break;
                default: break;
            }
        }
        if (P.nOps == 0 || P.ops[P.nOps - 1].kind != Plan::Out) { std::fill (L, L + n, 0.0f); std::fill (R, R + n, 0.0f); }
        chainGate = nullptr;
    }

    // niveau d'une prise de la Console (knob = 2 + entree, 10 + sortie), lisse sur le bloc : aucun saut.
    // Console eteinte : niveau 1 (un simple melangeur / repartiteur).
    void conGain (int id, int knobIdx, float* L, float* R, int n) noexcept
    {
        const int k = instOf (id);
        const auto& m = par[k].more[CONSOLE - kFirstMore];
        const auto& x = m.knob[knobIdx];
        float target = 1.0f;
        if (x.raw != nullptr && on[id] != nullptr && on[id]->load() > 0.5f)
        {
            float d = x.raw->load();
            if (mods != nullptr && x.t >= 0 && x.p != nullptr && mods[x.t] != 0.0f)
                d = x.p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, x.p->getValue() + mods[x.t]));
            target = d <= -59.5f ? 0.0f : juce::Decibels::decibelsToGain (d);
        }
        float& s = conG[k][knobIdx - 2];
        if (s < 0.0f) s = target;
        const float g0 = s, dg = (target - s) / (float) juce::jmax (1, n);
        if (g0 != target || target != 1.0f)
            for (int i = 0; i < n; ++i) { const float g = g0 + dg * (float) (i + 1); L[i] *= g; R[i] *= g; }
        s = target;
    }

    // melange des deux voies du Splitter (memes calculs que runSplit) ; gate nullptr : ouvert
    void mergeSplit (int id, const float* aL, const float* aR, float* L, float* R, int n, const float* gate)
    {
        const int k = instOf (id);
        const bool midSide = sw[id].a == 1;
        const auto& m = par[k].more[SPLIT - kFirstMore];
        auto val = [this] (const MP& x)
        {
            if (x.raw == nullptr) return 0.0f;
            if (mods != nullptr && x.t >= 0 && x.p != nullptr && mods[x.t] != 0.0f)
                return x.p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, x.p->getValue() + mods[x.t]));
            return x.raw->load();
        };
        const float ga = More::db (val (m.knob[2])), gb = More::db (val (m.knob[3])), pa = val (m.knob[4]), pb = val (m.knob[5]);
        const float target[4] { ga * juce::jmin (1.0f, 1.0f - pa), ga * juce::jmin (1.0f, 1.0f + pa), gb * juce::jmin (1.0f, 1.0f - pb), gb * juce::jmin (1.0f, 1.0f + pb) };
        const float msTarget[2] { ga, gb };
        if (splitFresh[k])
        {
            for (int j = 0; j < 4; ++j) spPan[k][j].snap (target[j]);
            for (int j = 0; j < 2; ++j) spMs[k][j].snap (msTarget[j]);
            splitFresh[k] = false;
        }
        const float a = smoothCoef (1.0 / rampStep / 0.02, 0.012);
        for (int i = 0; i < n; ++i)
        {
            const float al = spPan[k][0].next (target[0], a), ar = spPan[k][1].next (target[1], a);
            const float bl = spPan[k][2].next (target[2], a), br = spPan[k][3].next (target[3], a);
            const float gm = spMs[k][0].next (msTarget[0], a), gs = spMs[k][1].next (msTarget[1], a);
            float outL, outR;
            if (midSide)
            {
                const float mid = 0.5f * (aL[i] + aR[i]) * gm, side = 0.5f * (L[i] + R[i]) * gs;
                outL = mid + side; outR = mid - side;
            }
            else
            {
                outL = 0.5f * (aL[i] * al + L[i] * bl);
                outR = 0.5f * (aR[i] * ar + R[i] * br);
            }
            const float s = gate != nullptr ? gate[i] : 1.0f;
            L[i] += (outL - L[i]) * s; R[i] += (outR - R[i]) * s;
        }
    }

    enum class Stage { Off, Full, Fading };
    // marche / arret d'une pedale ; en fondu, remplit gate avec l'ouverture echantillon par echantillon
    Stage advance (int id, int n, float* gate)
    {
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
        if (target == 0.0f && amt[id] <= 0.0f) return Stage::Off;
        if (amt[id] <= 0.0f)                                        // rallume : on repart d'un effet vide
        {
            soft[id] = started;   // 1.1.69 : au tout premier bloc, la rampe d'origine ; ensuite en douceur
            if (! dip[id])
            {
                if (ty == EQ) eq[k].reset(); else if (ty == CHORUS) cho[k].reset(); else if (ty == DELAY) dly[k].reset(); else if (ty == DISTORTION) dist[k].reset(); else if (ty == COMP) cmp[k].reset();
                else if (ty == REVERB) { rev[k][0].reset(); rev[k][1].reset(); revModel[k] = -1; revFade[k] = 1.0f; }
                else if (ty == SPLIT) splitFresh[k] = true;
                else if (auto& u = more[k][ty - kFirstMore]; u != nullptr) u->reset();
            }
            dip[id] = false;
        }
        if (target == 1.0f && amt[id] >= 1.0f) { soft[id] = true; return Stage::Full; }
        for (int i = 0; i < n; ++i)
        {
            // arrive a la cible, il y reste (avant : il oscillait entre 100 % et 99,9 % a chaque echantillon)
            if (target > amt[id]) amt[id] = juce::jmin (1.0f, amt[id] + rampStep);
            else if (target < amt[id]) amt[id] = juce::jmax (0.0f, amt[id] - rampStep);
            gate[i] = soft[id] ? smoothStep (amt[id]) : amt[id];
        }
        return Stage::Fading;
    }

    void runSlot (int id, float* L, float* R, int n, double bpm)
    {
        const int ty = typeOf (id), k = instOf (id);
        const Stage st = advance (id, n, gateBuf.data());
        if (st == Stage::Off)                                       // eteint : le son passe tel quel
        {
            if (ty == DELAY) dly[k].tail.addSilence (n); else if (ty == REVERB) rev[k][0].tail.addSilence (n); else if (ty == COMP) cmp[k].meterDb.store (0.0f);
            return;
        }
        if (st == Stage::Full) { run (id, L, R, n, bpm, chainGate); return; }
        std::copy (L, L + n, tmpL.data()); std::copy (R, R + n, tmpR.data());
        // l'effet ouvre ou ferme aussi l'ecriture de ses lignes a retard
        const float* lines = soft[id] ? gateBuf.data() : chainGate;
        if (soft[id] && chainGate != nullptr)
        {
            for (int i = 0; i < n; ++i) bothGate[(size_t) i] = gateBuf[(size_t) i] * chainGate[i];
            lines = bothGate.data();
        }
        run (id, tmpL.data(), tmpR.data(), n, bpm, lines);
        for (int i = 0; i < n; ++i)
        {
            L[i] += (tmpL[(size_t) i] - L[i]) * gateBuf[(size_t) i];
            R[i] += (tmpR[(size_t) i] - R[i]) * gateBuf[(size_t) i];
        }
    }

    // 1.1.70 : Splitter. Les NA pedales suivantes forment la voie A, les NB d'apres la voie B.
    // "Deux chaines" : les deux recoivent le meme son, puis on les melange.
    // "M / S" : A traite le centre, B traite les cotes. Eteint : tout reste en serie.
    // s = ouverture du splitter (0 = serie, 1 = separe) : le passage de l'un a l'autre est continu.
    int runSplit (int slot, int id, juce::uint64 packed, float* L, float* R, int n, double bpm)
    {
        const int k = instOf (id);
        const Stage st = advance (id, n, spGate.data());
        if (st == Stage::Off) return slot;
        const bool midSide = sw[id].a == 1;
        const int na = juce::jmin (sw[id].b / 8, kSlots - 1 - slot);
        const int nb = juce::jmin (sw[id].b % 8, kSlots - 1 - slot - na);
        auto open = [&] (int i) noexcept { return st == Stage::Full ? 1.0f : spGate[(size_t) i]; };
        // entree de la voie A
        for (int i = 0; i < n; ++i)
        {
            spInL[(size_t) i] = L[i]; spInR[(size_t) i] = R[i];
            if (midSide) { const float m = 0.5f * (L[i] + R[i]), s = open (i); L[i] += (m - L[i]) * s; R[i] += (m - R[i]) * s; }
        }
        auto lane = [&] (int first, int count)
        {
            for (int j = first; j < first + count; ++j)
            {
                const int other = unpack (packed, j);
                if (other >= 0 && other < kIds && typeOf (other) != SPLIT) runSlot (other, L, R, n, bpm);
            }
        };
        lane (slot + 1, na);
        for (int i = 0; i < n; ++i)
        {
            spAL[(size_t) i] = L[i]; spAR[(size_t) i] = R[i];
            float bl = spInL[(size_t) i], br = spInR[(size_t) i];
            if (midSide) { bl = 0.5f * (bl - br); br = bl; }
            const float s = open (i);
            L[i] += (bl - L[i]) * s; R[i] += (br - R[i]) * s;
        }
        lane (slot + 1 + na, nb);
        // melange des deux voies
        const auto& m = par[k].more[SPLIT - kFirstMore];
        auto val = [this] (const MP& x)
        {
            if (x.raw == nullptr) return 0.0f;
            if (mods != nullptr && x.t >= 0 && x.p != nullptr && mods[x.t] != 0.0f)
                return x.p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, x.p->getValue() + mods[x.t]));
            return x.raw->load();
        };
        const float ga = More::db (val (m.knob[2])), gb = More::db (val (m.knob[3])), pa = val (m.knob[4]), pb = val (m.knob[5]);
        const float target[4] { ga * juce::jmin (1.0f, 1.0f - pa), ga * juce::jmin (1.0f, 1.0f + pa), gb * juce::jmin (1.0f, 1.0f - pb), gb * juce::jmin (1.0f, 1.0f + pb) };
        const float msTarget[2] { ga, gb };
        if (splitFresh[k])
        {
            for (int j = 0; j < 4; ++j) spPan[k][j].snap (target[j]);
            for (int j = 0; j < 2; ++j) spMs[k][j].snap (msTarget[j]);
            splitFresh[k] = false;
        }
        const float a = smoothCoef (1.0 / rampStep / 0.02, 0.012);
        for (int i = 0; i < n; ++i)
        {
            const float al = spPan[k][0].next (target[0], a), ar = spPan[k][1].next (target[1], a);
            const float bl = spPan[k][2].next (target[2], a), br = spPan[k][3].next (target[3], a);
            const float gm = spMs[k][0].next (msTarget[0], a), gs = spMs[k][1].next (msTarget[1], a);
            float outL, outR;
            if (midSide)
            {
                const float mid = 0.5f * (spAL[(size_t) i] + spAR[(size_t) i]) * gm, side = 0.5f * (L[i] + R[i]) * gs;
                outL = mid + side; outR = mid - side;
            }
            else
            {
                outL = 0.5f * (spAL[(size_t) i] * al + L[i] * bl);
                outR = 0.5f * (spAR[(size_t) i] * ar + R[i] * br);
            }
            const float s = open (i);
            L[i] += (outL - L[i]) * s; R[i] += (outR - R[i]) * s;
        }
        return slot + na + nb;
    }

private:
    void run (int fullId, float* L, float* R, int n, double bpm, const float* gate)
    {
        const int id = typeOf (fullId), k = instOf (fullId);
        const auto& q = par[k];
        // valeur du reglage avec ses modulations ; sans modulation : la valeur brute, exactement comme avant
        bool modded = false;
        auto v = [this, &modded] (const MP& m, float d = 0.0f)
        {
            if (m.raw == nullptr) return d;
            if (mods != nullptr && m.t >= 0 && m.p != nullptr && mods[m.t] != 0.0f)
            {
                modded = true;
                return m.p->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, m.p->getValue() + mods[m.t]));
            }
            return m.raw->load();
        };
        if (id == EQ)
        {
            Eq::P p { sw[fullId].a, v (q.eqF1), v (q.eqG1), v (q.eqQ1), v (q.eqF2), v (q.eqG2), v (q.eqQ2), sw[fullId].b, v (q.eqF3), v (q.eqG3), v (q.eqQ3), v (q.eqOut) };
            eq[k].fast = modded;
            eq[k].process (L, R, n, p);
        }
        else if (id == CHORUS)
        {
            Chorus::P p { 2 + sw[fullId].a, v (q.chRate), v (q.chDepth), v (q.chDelay), v (q.chSpread), v (q.chFb), v (q.chSend), v (q.chMix), v (q.chLow) };
            cho[k].fast = modded;
            cho[k].process (L, R, n, p, gate);
        }
        else if (id == DELAY)
        {
            const bool sync = v (q.dlSync) > 0.5f, link = v (q.dlLink) > 0.5f;
            const double beatMs = 60000.0 / juce::jlimit (20.0, 400.0, bpm > 0.0 ? bpm : 120.0);
            const auto& nv = noteValues();
            const float tl = sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) v (q.dlNl))].second * beatMs) : v (q.dlTl);
            const float tr = link ? tl : (sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) v (q.dlNr))].second * beatMs) : v (q.dlTr));
            Delay::P p { sw[fullId].a, tl, tr, v (q.dlFb), v (q.dlSend), v (q.dlMix), v (q.dlWidth), v (q.dlLow), v (q.dlHigh), v (q.dlHaas) };
            auto modulated = [this] (const MP& m) { return mods != nullptr && m.t >= 0 && mods[m.t] != 0.0f; };
            dly[k].fast = modded;
            dly[k].process (L, R, n, p, gate, modulated (q.dlTl) || modulated (q.dlTr) || modulated (q.dlHaas));
        }
        else if (id == DISTORTION)
        {
            Distortion::P p { sw[fullId].a, v (q.dsDrive), v (q.dsTone, 20000.0f), v (q.dsLevel), v (q.dsMix, 1.0f), sw[fullId].b };
            dist[k].fast = modded;
            dist[k].process (L, R, n, p);
        }
        else if (id == COMP)
        {
            Compressor::P p { sw[fullId].a, sw[fullId].b, v (q.cpInput), v (q.cpAttack, 5.6f), v (q.cpRelease, 260.0f), v (q.cpKnee, 9.0f),
                              v (q.cpExpand), v (q.cpOutput), v (q.cpMix, 1.0f), v (q.cpHp) > 0.5f, v (q.cpHpf, 100.0f), v (q.cpBell) > 0.5f, v (q.cpBellf, 650.0f),
                              v (q.cpBellg, 6.0f), v (q.cpLink, 1.0f) > 0.5f };
            cmp[k].fast = modded;
            cmp[k].process (L, R, n, p);
        }
        else if (id >= kFirstMore)
        {
            const auto& d = moreDef (id);
            const auto& m = q.more[id - kFirstMore];
            float val[kMaxKnobs] {};
            for (int i = 0; i < d.nKnobs; ++i) val[i] = v (m.knob[i], d.knobs[i].def);
            if (auto& u = more[k][id - kFirstMore]; u != nullptr)
            {
                u->fast = modded;
                u->process (L, R, n, val, d.nKnobs, sw[fullId].a, gate);
            }
        }
        else
        {
            Reverb::P p { (int) v (q.rvModel), v (q.rvSend), v (q.rvMix), v (q.rvSize), v (q.rvDecay), v (q.rvPre), v (q.rvDamp), v (q.rvWidth), v (q.rvLow), v (q.rvHigh) };
            rev[k][0].fast = rev[k][1].fast = modded;
            runReverb (k, L, R, n, p, gate);
        }
    }

    // 1.1.64 : changer de modele de reverb = fondu de 120 ms entre deux moteurs : l'ancien
    // continue sa queue pendant que le nouveau demarre
    void runReverb (int k, float* L, float* R, int n, Reverb::P p, const float* gate)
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
        if (revFade[k] >= 1.0f) { now.process (L, R, n, p, gate); return; }
        // le nouveau moteur part vide : son entree s'ouvre en 20 ms
        float f = revFade[k];
        for (int i = 0; i < n; ++i)
        {
            f = juce::jmin (1.0f, f + revStep);
            revGate[(size_t) i] = smoothStep (juce::jmin (1.0f, f * 6.0f)) * (gate != nullptr ? gate[i] : 1.0f);
        }
        auto& old = rev[k][revCur[k] ^ 1];
        old.quiet = true;
        std::copy (L, L + n, xfL.data());
        std::copy (R, R + n, xfR.data());
        old.process (xfL.data(), xfR.data(), n, revOld[k], gate);
        now.process (L, R, n, p, revGate.data());
        for (int i = 0; i < n; ++i)
        {
            revFade[k] = juce::jmin (1.0f, revFade[k] + revStep);
            const float s = smoothStep (revFade[k]);
            L[i] = xfL[(size_t) i] + s * (L[i] - xfL[(size_t) i]);
            R[i] = xfR[(size_t) i] + s * (R[i] - xfR[(size_t) i]);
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
            case COMP:       return { c (q.cpRatio), c (q.cpChar) };
            case SPLIT:      { const auto& m = q.more[SPLIT - kFirstMore]; if (curPlan.custom) return { c (m.mode), 0 }; return { c (m.mode), juce::roundToInt (m.knob[0].raw != nullptr ? m.knob[0].raw->load() : 0.0f) * 8
                                                                                   + juce::roundToInt (m.knob[1].raw != nullptr ? m.knob[1].raw->load() : 0.0f) }; }
            default:         return typeOf (id) >= kFirstMore ? Sw { c (q.more[typeOf (id) - kFirstMore].mode), 0 } : Sw {};
        }
    }
    Sw sw[kIds] {};
    bool dip[kIds] {}, soft[kIds] {}, started = false;
    // 1.1.75 : routage libre
    juce::SpinLock planLock;
    Plan pendingPlan, wantPlan, curPlan;
    std::atomic<int> planVersion { 0 };
    int wantVersion = 0, curVersion = 0;
    float planAmt = 1.0f, bbCutSet = 0.0f;
    std::vector<float> pDryL, pDryR, pGate, gbuf, spBuf, spGateK;
    size_t cap = 0;
    Stage spStage[kInst] {};
    juce::dsp::LinkwitzRileyFilter<float> bbM, bbW;
    std::vector<float> gateBuf, revGate, spGate, spInL, spInR, spAL, spAR, dryL, dryR;
    std::vector<float> orderGate, bothGate;
    const float* chainGate = nullptr;
    juce::uint64 curOrder = 0;   // l'ordre joue (rejoint orderPacked en fondu)
    float orderAmt = 1.0f;
    std::unique_ptr<More> more[kInst][kCount - kFirstMore];
    Smooth spPan[kInst][4], spMs[kInst][2];
    float conG[kInst][16];   // niveaux lisses des prises des Consoles (-1 : pas encore pose)
    bool splitFresh[kInst] {};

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
    struct Extra { MP mode {}; MP knob[kMaxKnobs] {}; } more[kCount - kFirstMore];
    };
    Par par[kInst];
};
} // namespace Fx
