#pragma once
#include <JuceHeader.h>
#include <vector>
#include <map>
#include <cmath>
#include "Lang.h"

// Studio de tables (1.1.60) : moteur de generation. Une table = des segments cote a cote ;
// chaque segment empile jusqu'a 4 calques de formes "multiples" (COMPTE copies par cycle,
// LARGEUR occupee par chaque copie, un reglage propre a la forme), melanges de haut en bas
// (+, x, min, max, AM). Chaque reglage a une valeur de debut et une de fin de segment.
// Tout ici est du calcul pur (fil de messages), sans dependance a l'interface.
namespace Studio
{
    constexpr int kMaxLayers = 4, kMaxSegs = 4, kFamilies = 8;
    enum Mode { M_ADD = 0, M_MUL, M_MIN, M_MAX, M_AM };

    enum ShapeId { k_sin, k_tri, k_saw, k_sawup, k_sqr, k_pul, k_trap, k_half, k_rect, k_para, k_asaw, k_asqr, k_apul, k_fm, k_fm2, k_fm3, k_pd, k_sync, k_syncs, k_fold, k_foldt, k_ring, k_am, k_add, k_oddev, k_harm, k_form, k_gau, k_sinc, k_imp, k_shark, k_scurve, k_expo, k_dbump, k_peak, k_ripple, k_stairs, k_crush, k_noise, k_snoise, k_chirp, k_lor, k_ros, k_log, k_lissa, k_rose, k_spiral, k_draw, k_expr, k_wav };

    struct Shape { const char* id; const char* name; int fam; const char* pname; float pa, pb, pd; };

    inline const char* familyName (int f)
    {
        static const char* n[] { "Classiques", "Analogiques", "Synth\xc3\xa8se", "Bosses et pics", "Num\xc3\xa9rique", "Chaos", "G\xc3\xa9om\xc3\xa9triques", "\xc3\x80 toi" };
        return n[juce::jlimit (0, kFamilies - 1, f)];
    }

    // pname nul : pas de reglage propre ; pd : valeur de l'icone et du debut quand on la choisit
    inline const std::vector<Shape>& shapes()
    {
        static const std::vector<Shape> s {
            { "sin", "Sinus", 0, nullptr, 0, 1, 0 }, { "tri", "Triangle", 0, nullptr, 0, 1, 0 }, { "saw", "Scie", 0, nullptr, 0, 1, 0 },
            { "sawup", "Scie montante", 0, nullptr, 0, 1, 0 }, { "sqr", "Carr\xc3\xa9", 0, nullptr, 0, 1, 0 },
            { "pul", "Pulse", 0, "DUTY", 0.02f, 0.98f, 0.3f }, { "trap", "Trap\xc3\xa8ze", 0, "FRONTS", 0.01f, 0.25f, 0.08f },
            { "half", "Demi-sinus", 0, nullptr, 0, 1, 0 }, { "rect", "Sinus redress\xc3\xa9", 0, nullptr, 0, 1, 0 }, { "para", "Parabole", 0, nullptr, 0, 1, 0 },
            { "asaw", "Scie analogique", 1, "COURBURE", 0, 1, 0.6f }, { "asqr", "Carr\xc3\xa9 analogique", 1, "AFFAISSEMENT", 0, 1, 0.6f },
            { "apul", "Pulse analogique", 1, "DUTY", 0.05f, 0.95f, 0.3f },
            { "fm", "FM 1:1", 2, "INDEX", 0, 15, 3 }, { "fm2", "FM 2:1", 2, "INDEX", 0, 15, 3 }, { "fm3", "FM 3:1", 2, "INDEX", 0, 15, 2 },
            { "pd", "Phase distortion", 2, "R\xc3\x89SONANCE", 1, 12, 4 }, { "sync", "Sync scie", 2, "RATIO", 1, 12, 2.5f },
            { "syncs", "Sync sinus", 2, "RATIO", 1, 12, 2.5f }, { "fold", "Fold", 2, "PLIS", 1, 8, 3 }, { "foldt", "Fold triangle", 2, "PLIS", 1, 8, 3 },
            { "ring", "Ring", 2, "RATIO", 1, 16, 5 }, { "am", "AM", 2, "RATIO", 1, 16, 6 }, { "add", "Additif", 2, "PENTE", 0.3f, 3, 1 },
            { "oddev", "Pairs / impairs", 2, "\xc3\x89QUILIBRE", 0, 1, 0.2f }, { "harm", "Harmonique seule", 2, "RANG", 1, 16, 3 },
            { "form", "Formant", 2, "VOYELLE", 1, 12, 5 },
            { "gau", "Gauss", 3, "LARGEUR", 0.03f, 0.4f, 0.12f }, { "sinc", "Sinc", 3, "LOBES", 1, 8, 3 }, { "imp", "Impulsion", 3, "LARGEUR", 0.005f, 0.2f, 0.04f },
            { "shark", "Aileron", 3, "PENTE", 0.05f, 0.95f, 0.7f }, { "scurve", "Courbe S", 3, "DURET\xc3\x89", 1, 20, 4 },
            { "expo", "Exponentielle", 3, "COURBE", 1, 10, 4 }, { "dbump", "Double bosse", 3, "\xc3\x89" "CART", 0.1f, 0.45f, 0.3f },
            { "peak", "Pic / creux", 3, "POINTE", 0.2f, 4, 0.4f }, { "ripple", "Vaguelettes", 3, "NOMBRE", 2, 16, 8 },
            { "stairs", "Escalier", 4, "MARCHES", 2, 16, 4 }, { "crush", "Bitcrush", 4, "BITS", 1, 8, 2 }, { "noise", "Bruit", 4, "GRAINE", 0, 100, 7 },
            { "snoise", "Bruit liss\xc3\xa9", 4, "GRAINE", 0, 100, 7 }, { "chirp", "Chirp", 4, "VITESSE", 1, 10, 4 },
            { "lor", "Lorenz", 5, "GRAINE", 0, 1, 0.3f }, { "ros", "R\xc3\xb6ssler", 5, "GRAINE", 0, 1, 0.3f }, { "log", "Logistique", 5, "R", 3.5f, 4, 3.9f },
            { "lissa", "Lissajous", 6, "RAPPORT", 1, 8, 3 }, { "rose", "Rosace", 6, "P\xc3\x89TALES", 2, 12, 5 }, { "spiral", "Spirale", 6, "TOURS", 1, 12, 5 },
            { "draw", "Dessin \xc3\xa0 la main", 7, nullptr, 0, 1, 0 }, { "expr", "Formule", 7, nullptr, 0, 1, 0 }, { "wav", "Depuis un .wav", 7, nullptr, 0, 1, 0 } };
        return s;
    }
    inline int shapeIndex (const char* id)
    {
        const auto& s = shapes();
        for (int i = 0; i < (int) s.size(); ++i) if (std::strcmp (s[(size_t) i].id, id) == 0) return i;
        return 0;
    }

    struct Layer
    {
        bool on = true;
        int shape = 0, mode = M_ADD;
        float c0 = 1, c1 = 1, w0 = 1, w1 = 1, x0 = 0, x1 = 0, gain = 1;
    };
    struct Segment
    {
        juce::String name;
        float share = 1.0f;
        int dir = 0;      // 0 avant, 1 arriere, 2 aller-retour
        int trans = 1;    // passage d'un COMPTE entier a l'autre : 0 glisse, 1 fondu, 2 compresse
        float phase = 0, motion = 0;
        bool inv = false, mir = false;
        std::vector<Layer> layers;
    };
    struct Model
    {
        std::vector<Segment> segs;
        int frames = 64;
        float fold = 0, bend = 0, crush = 16, xf = 0.15f;   // sur toute la table
        // 1.1.70 : HYPERCOMB (sur toute la table) : dosage, ecart entre les dents (en harmoniques),
        // nombre de peignes empiles, balayage des dents d'une image a l'autre
        float comb = 0, combTeeth = 6, combStack = 2, combMove = 0.5f;
        juce::String name { TR ("Ma table 01") };

        static Layer layer (const char* id, float c0, float c1, float w0, float w1, float x0, float x1, float gain, int mode)
        {
            Layer l; l.shape = shapeIndex (id); l.c0 = c0; l.c1 = c1; l.w0 = w0; l.w1 = w1; l.x0 = x0; l.x1 = x1; l.gain = gain; l.mode = mode;
            return l;
        }
        // exemple de depart : Scie + Carre, puis Fold x Pulse
        static Model makeDefault()
        {
            Model m;
            Segment a; a.name = TR ("Corps"); a.share = 0.55f;
            a.layers = { layer ("saw", 1, 4, 1, 1, 0, 0, 1, M_ADD), layer ("sqr", 1, 2, 1, 0.55f, 0, 0, 0.6f, M_ADD) };
            Segment b; b.name = TR ("Morsure"); b.share = 0.45f; b.motion = 0.5f;
            b.layers = { layer ("fold", 1, 3, 1, 1, 1, 6, 1, M_ADD), layer ("pul", 2, 8, 1, 0.6f, 0.5f, 0.15f, 0.8f, M_MUL) };
            m.segs = { a, b };
            return m;
        }
    };

    //==========================================================================
    // suites chaotiques et bruits : 256 points calcules une fois par reglage, rendus periodiques
    inline const std::vector<float>& series (int kind, float p)
    {
        static std::map<juce::int64, std::vector<float>> cache;
        const juce::int64 key = ((juce::int64) kind << 32) ^ (juce::int64) juce::roundToInt (p * 200.0f);
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        constexpr int N = 256;
        std::vector<double> o (N, 0.0);
        auto hash = [p] (int i) { const double v = std::sin (i * 12.9898 + p * 78.233) * 43758.5453; return (v - std::floor (v)) * 2.0 - 1.0; };
        auto smooth = [&] (int m)
        {
            std::vector<double> t (o.begin(), o.begin() + m);
            for (int i = 0; i < N; ++i)
            {
                const double f = (double) i / N * m; const int a = (int) f, b = (a + 1) % m;
                const double w = (1.0 - std::cos ((f - a) * juce::MathConstants<double>::pi)) * 0.5;
                o[(size_t) i] = t[(size_t) a] * (1.0 - w) + t[(size_t) b] * w;
            }
        };
        if (kind == 0) { for (int i = 0; i < N; ++i) o[(size_t) i] = hash (i / 4); }                 // bruit
        else if (kind == 1) { for (int i = 0; i < 12; ++i) o[(size_t) i] = hash (i); smooth (12); }   // bruit lisse
        else if (kind == 2)                                                                            // logistique
        {
            double x = 0.31;
            for (int i = 0; i < 300; ++i) x = p * x * (1.0 - x);
            for (int i = 0; i < 48; ++i) { x = p * x * (1.0 - x); o[(size_t) i] = x; }
            smooth (48);
        }
        else                                                                                           // Lorenz (3), Rossler (4)
        {
            double x = 1.0 + p, y = 1.0, z = 1.0 + 2.0 * p;
            const bool lor = kind == 3; const double dt = lor ? 0.01 : 0.04;
            auto step = [&]
            {
                double dx, dy, dz;
                if (lor) { dx = 10.0 * (y - x); dy = x * (28.0 - z) - y; dz = x * y - 8.0 / 3.0 * z; }
                else { dx = -y - z; dy = x + 0.2 * y; dz = 0.2 + z * (x - 5.7); }
                x += dx * dt; y += dy * dt; z += dz * dt;
            };
            for (int i = 0; i < 3000; ++i) step();
            for (int i = 0; i < N; ++i) { for (int k = 0; k < (lor ? 3 : 4); ++k) step(); o[(size_t) i] = x; }
        }
        const double dd = o[N - 1] - o[0];
        for (int i = 0; i < N; ++i) o[(size_t) i] -= dd * i / N;
        double lo = 1e9, hi = -1e9;
        for (auto v : o) { lo = std::min (lo, v); hi = std::max (hi, v); }
        std::vector<float> out (N);
        for (int i = 0; i < N; ++i) out[(size_t) i] = hi - lo > 1e-9 ? (float) ((o[(size_t) i] - lo) / (hi - lo) * 2.0 - 1.0) : 0.0f;
        return cache[key] = out;
    }
    inline float readSeries (const std::vector<float>& o, double u)
    {
        const double f = u * (double) o.size();
        const int a = ((int) f) % (int) o.size(), b = (a + 1) % (int) o.size();
        const float w = (float) (f - std::floor (f));
        return o[(size_t) a] * (1.0f - w) + o[(size_t) b] * w;
    }

    // une copie de la forme, u dans [0, 1)
    inline float fn (int shape, double u, float p)
    {
        constexpr double T = juce::MathConstants<double>::twoPi, PI = juce::MathConstants<double>::pi;
        auto tri = [] (double x) { return 1.0 - 4.0 * std::abs (std::fmod (x + 0.25, 1.0) - 0.5); };
        const int id = juce::jlimit (0, (int) shapes().size() - 1, shape);
        double v = 0.0;
        if (id == k_sin) v = std::sin (T * u);
        else if (id == k_tri) v = tri (u);
        else if (id == k_saw) v = 1.0 - 2.0 * u;
        else if (id == k_sawup) v = 2.0 * u - 1.0;
        else if (id == k_sqr) v = u < 0.5 ? 1.0 : -1.0;
        else if (id == k_pul) v = u < p ? 1.0 : -1.0;
        else if (id == k_trap) v = juce::jlimit (-1.0, 1.0, tri (u) / (4.0 * p));
        else if (id == k_half) v = std::max (0.0, std::sin (T * u)) * 2.0 - 1.0;
        else if (id == k_rect) v = std::abs (std::sin (PI * u)) * 2.0 - 1.0;
        else if (id == k_para) v = u < 0.5 ? 1.0 - 16.0 * (u - 0.25) * (u - 0.25) : -(1.0 - 16.0 * (u - 0.75) * (u - 0.75));
        else if (id == k_asaw) { const double c = 0.01 + p * 6.0; v = 1.0 - 2.0 * (1.0 - std::exp (-c * u)) / (1.0 - std::exp (-c)); }
        else if (id == k_asqr) v = u < 0.5 ? std::exp (-p * 5.0 * u) : -std::exp (-p * 5.0 * (u - 0.5));
        else if (id == k_apul) v = u < p ? std::exp (-2.5 * u) : -std::exp (-2.5 * (u - p));
        else if (id == k_fm) v = std::sin (T * u + p * std::sin (T * u));
        else if (id == k_fm2) v = std::sin (T * u + p * std::sin (2.0 * T * u));
        else if (id == k_fm3) v = std::sin (T * u + p * std::sin (3.0 * T * u));
        else if (id == k_pd) v = (1.0 - u) * std::cos (T * p * u) * 2.0 - (1.0 - u);
        else if (id == k_sync) v = 1.0 - 2.0 * std::fmod (u * p, 1.0);
        else if (id == k_syncs) v = std::sin (T * u * p);
        else if (id == k_fold) v = std::sin (p * std::sin (T * u) * PI * 0.5);
        else if (id == k_foldt) v = std::asin (std::sin (p * std::sin (T * u) * PI * 0.5)) * 2.0 / PI;
        else if (id == k_ring) v = std::sin (T * u) * std::sin (T * u * std::round (p));
        else if (id == k_am) v = std::sin (T * u) * (0.5 + 0.5 * std::sin (T * u * std::round (p)));
        else if (id == k_add) { for (int h = 1; h <= 24; ++h) v += std::sin (T * h * u) / std::pow ((double) h, (double) p); }
        else if (id == k_oddev) { for (int h = 1; h <= 16; ++h) v += ((h & 1) ? 1.0 - p : p) * std::sin (T * h * u) / h; }
        else if (id == k_harm) v = std::sin (T * u * std::round (p));
        else if (id == k_form) v = std::sin (T * u * p) * (0.5 - 0.5 * std::cos (T * u));
        else if (id == k_gau) v = 2.0 * std::exp (-std::pow ((u - 0.5) / p, 2.0)) - 1.0;
        else if (id == k_sinc) { const double x = (u - 0.5) * 2.0 * p * PI; v = std::abs (x) < 1e-6 ? 1.0 : std::sin (x) / x; }
        else if (id == k_imp) v = std::exp (-std::abs (u - 0.5) / p) * 2.0 - 1.0;
        else if (id == k_shark) v = (u < p ? 1.0 - std::exp (-4.0 * u / p) : std::exp (-4.0 * (u - p) / (1.0 - p)) * (1.0 - std::exp (-4.0))) * 2.0 - 1.0;
        else if (id == k_scurve) v = std::tanh (p * std::sin (T * u)) / std::tanh ((double) p);
        else if (id == k_expo) v = (std::exp (p * u) - 1.0) / (std::exp ((double) p) - 1.0) * 2.0 - 1.0;
        else if (id == k_dbump) v = std::exp (-std::pow ((u - 0.5 + p * 0.5) / 0.07, 2.0)) + 0.8 * std::exp (-std::pow ((u - 0.5 - p * 0.5) / 0.07, 2.0)) - 0.5;
        else if (id == k_peak) { const double s = std::sin (T * u); v = (s < 0 ? -1.0 : 1.0) * std::pow (std::abs (s), (double) p); }
        else if (id == k_ripple) v = std::sin (T * u) * 0.7 + 0.3 * std::sin (T * u * std::round (p)) * (1.0 - u);
        else if (id == k_stairs) { const double n = std::round (p); v = std::round (std::sin (T * u) * n) / n; }
        else if (id == k_crush) { const double q = std::pow (2.0, std::round (p)); v = std::round (std::sin (T * u) * q) / q; }
        else if (id == k_noise) v = readSeries (series (0, std::round (p)), u);
        else if (id == k_snoise) v = readSeries (series (1, std::round (p)), u);
        else if (id == k_chirp) v = std::sin (T * (u + p * u * u));
        else if (id == k_lor) v = readSeries (series (3, p), u);
        else if (id == k_ros) v = readSeries (series (4, p), u);
        else if (id == k_log) v = readSeries (series (2, p), u);
        else if (id == k_lissa) v = std::sin (T * u) * 0.6 + 0.6 * std::sin (T * u * std::round (p) + PI * 0.25);
        else if (id == k_rose) v = std::cos (std::round (p) * T * u) * std::sin (T * u);
        else if (id == k_spiral) v = (1.0 - 2.0 * std::abs (u - 0.5)) * std::sin (T * p * u);
        else if (id == k_draw)
        {   // exemple de trace a la main (l'editeur de dessin viendra plus tard)
            static const double D[] { 0, 0.55, 0.9, 0.7, 0.2, 0.35, 0.8, 0.15, -0.5, -0.95, -0.4, -0.7, -0.2, 0 };
            const double f = u * 13.0; const int a = juce::jlimit (0, 12, (int) f);
            v = D[a] + (D[a + 1] - D[a]) * (f - a);
        }
        else if (id == k_expr) v = std::sin (T * u) * (2.0 * u) - u;   // exemple : sin(2 pi t) * 2t
        else if (id == k_wav) v = 0.6 * std::sin (T * u) + 0.3 * std::sin (3.0 * T * u + 1.0) + 0.25 * std::sin (7.0 * T * u) * (0.5 - 0.5 * std::cos (T * u)) + 0.15 * std::sin (11.0 * T * u + 2.0);
        return std::isfinite (v) ? (float) v : 0.0f;
    }

    // forme multiple : n copies par cycle, chacune sur la fraction w de sa case (reste a 0)
    inline float multi (int shape, double x, float n, float w, float p, int trans)
    {
        w = juce::jlimit (0.02f, 1.0f, w);
        auto one = [&] (double k, float ww)
        {
            const double loc = std::fmod (x * k, 1.0);
            return loc > ww ? 0.0f : fn (shape, juce::jmin (0.999999, loc / ww), p);
        };
        n = juce::jmax (1.0f, n);
        if (trans == 0) return one (n, w);
        if (trans == 1)
        {
            const float n0 = std::floor (n), f = n - n0;
            return f < 0.001f ? one (n0, w) : (1.0f - f) * one (n0, w) + f * one (n0 + 1.0f, w);
        }
        const int k = juce::jmax (1, (int) std::ceil (n - 0.001f)), idx = (int) (x * k);
        return one (k, idx == k - 1 ? w * juce::jmax (0.05f, n - (float) (k - 1)) : w);
    }

    inline float lerp (float a, float b, float t) { return a + (b - a) * t; }

    inline float layerValue (const Layer& l, double x, float t, int trans, bool withGain = true)
    {
        const auto& S = shapes()[(size_t) l.shape];
        return (withGain ? l.gain : 1.0f) * multi (l.shape, x, lerp (l.c0, l.c1, t), lerp (l.w0, l.w1, t), S.pname != nullptr ? lerp (l.x0, l.x1, t) : 0.0f, trans);
    }

    inline float segmentValue (const Model& m, const Segment& s, double x, float t)
    {
        double xx = s.mir ? 1.0 - x : x;
        xx = std::fmod (std::fmod (xx + s.phase + s.motion * t, 1.0) + 1.0, 1.0);
        if (m.bend > 0.001f) xx = std::pow (xx, 1.0 + m.bend * 3.0);
        else if (m.bend < -0.001f) xx = 1.0 - std::pow (1.0 - xx, 1.0 - m.bend * 3.0);
        bool any = false; float acc = 0.0f;
        for (auto& l : s.layers)
        {
            if (! l.on) continue;
            const float v = layerValue (l, xx, t, s.trans);
            if (! any) { acc = v; any = true; continue; }
            switch (l.mode)
            {
                case M_MUL: acc *= v; break;
                case M_MIN: acc = juce::jmin (acc, v); break;
                case M_MAX: acc = juce::jmax (acc, v); break;
                case M_AM:  acc = acc * (1.0f + v) * 0.5f; break;
                default:  acc += v; break;
            }
        }
        return s.inv ? -acc : acc;
    }

    // segment et position dans le segment (0..1) pour une position t (0..1) de la table
    inline void locate (const Model& m, float t, int& seg, float& lt)
    {
        float total = 0.0f;
        for (auto& s : m.segs) total += s.share;
        total = juce::jmax (1e-6f, total);
        float a = 0.0f;
        for (int i = 0; i < (int) m.segs.size(); ++i)
        {
            const float b = a + m.segs[(size_t) i].share / total;
            if (t <= b + 1e-6f || i == (int) m.segs.size() - 1)
            {
                seg = i;
                lt = juce::jlimit (0.0f, 1.0f, (t - a) / juce::jmax (1e-6f, b - a));
                return;
            }
            a = b;
        }
        seg = 0; lt = 0.0f;
    }
    inline float dirT (const Segment& s, float t) { return s.dir == 1 ? 1.0f - t : s.dir == 2 ? (t < 0.5f ? 2.0f * t : 2.0f - 2.0f * t) : t; }

    // une image de la table, ns echantillons, sans continu, crete a 0.98
    inline void renderFrame (const Model& m, int frame, int ns, float* out)
    {
        if (m.segs.empty()) { std::fill (out, out + ns, 0.0f); return; }
        const int N = juce::jmax (1, m.frames);
        const float t = N > 1 ? (float) frame / (float) (N - 1) : 0.0f;
        int si = 0; float lt = 0.0f;
        locate (m, t, si, lt);
        const auto& s = m.segs[(size_t) si];
        const Segment* nx = si + 1 < (int) m.segs.size() ? &m.segs[(size_t) si + 1] : nullptr;
        float wn = 0.0f;   // FONDU SEG. : la fin du segment glisse vers le debut du suivant
        if (nx != nullptr && m.xf > 0.001f && lt > 1.0f - m.xf) wn = 0.5f * (lt - (1.0f - m.xf)) / m.xf;
        const float tt = dirT (s, lt), tn = nx != nullptr ? dirT (*nx, 0.0f) : 0.0f;
        double mean = 0.0;
        for (int k = 0; k < ns; ++k)
        {
            const double x = (double) k / ns;
            float v = segmentValue (m, s, x, tt);
            if (wn > 0.0f) v = (1.0f - wn) * v + wn * segmentValue (m, *nx, x, tn);
            out[k] = v; mean += v;
        }
        if (m.comb > 0.001f)
        {
            // chaque peigne retire a l'onde une copie d'elle-meme decalee : des creux reguliers
            // dans les harmoniques ; les peignes suivants sont plus serres
            std::vector<float> src ((size_t) ns);
            const int stacks = juce::jlimit (1, 4, juce::roundToInt (m.combStack));
            double off = (1.0 + 2.0 * m.combMove * t) / juce::jmax (2.0f, m.combTeeth);
            for (int c = 0; c < stacks; ++c, off *= 0.618)
            {
                std::copy (out, out + ns, src.begin());
                const double shift = off * ns;
                for (int k = 0; k < ns; ++k)
                {
                    double at = k + shift;
                    at -= ns * std::floor (at / ns);
                    const int a = (int) at % ns;
                    const float f = (float) (at - std::floor (at));
                    out[k] = src[(size_t) k] - m.comb * (src[(size_t) a] * (1.0f - f) + src[(size_t) ((a + 1) % ns)] * f);
                }
            }
            mean = 0.0;
            for (int k = 0; k < ns; ++k) mean += out[k];
        }
        mean /= ns;
        float pk = 1e-9f;
        for (int k = 0; k < ns; ++k) { out[k] -= (float) mean; pk = juce::jmax (pk, std::abs (out[k])); }
        const float q = m.crush < 15.5f ? std::pow (2.0f, std::round (m.crush) - 1.0f) : 0.0f;
        for (int k = 0; k < ns; ++k)
        {
            float y = out[k] / pk * 0.98f;
            if (m.fold > 0.001f) y = std::sin (y * (1.0f + m.fold * 5.0f) * juce::MathConstants<float>::halfPi);
            if (q > 0.0f) y = std::round (y * q) / q;
            out[k] = y;
        }
    }

    // fichier .wav de la table : flottant 32 bits mono 44,1 kHz + bloc "clm " (taille des cycles,
    // lu par Axone, Serum, Vital...)
    inline bool writeWav (const juce::File& f, const std::vector<float>& data, int frameLen)
    {
        juce::MemoryOutputStream o;
        auto u32 = [&o] (juce::uint32 v) { o.writeInt ((int) v); };
        auto u16 = [&o] (juce::uint16 v) { o.writeShort ((short) v); };
        const juce::String clmText = "<!>" + juce::String (frameLen) + " 00000000 Axone Studio de tables";
        const auto clm = clmText.toStdString();
        const juce::uint32 clmSize = (juce::uint32) clm.size() + ((clm.size() & 1) ? 1u : 0u);
        const juce::uint32 dataSize = (juce::uint32) (data.size() * 4);
        o.write ("RIFF", 4); u32 (4 + (8 + 16) + (8 + clmSize) + (8 + dataSize)); o.write ("WAVE", 4);
        o.write ("fmt ", 4); u32 (16); u16 (3); u16 (1); u32 (44100); u32 (44100 * 4); u16 (4); u16 (32);
        o.write ("clm ", 4); u32 ((juce::uint32) clm.size()); o.write (clm.data(), clm.size()); if (clm.size() & 1) o.writeByte (0);
        o.write ("data", 4); u32 (dataSize);
        for (float v : data) o.writeFloat (v);
        f.getParentDirectory().createDirectory();
        return f.replaceWithData (o.getData(), o.getDataSize());
    }
}
