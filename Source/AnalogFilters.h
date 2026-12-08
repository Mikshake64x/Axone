#pragma once
#include <JuceHeader.h>
#include <complex>

//==============================================================================
// 1.1.55 : filtres analogiques du filtre de voix. Chaque modele suit le montage de
// l'appareil de reference (pente, point de saturation, forme et plafond de la
// resonance), sans reglages extremes : la resonance s'arrete la ou l'original
// s'arrete. Noms techniques (pas de marques) :
//   MOG 24     echelle a transistors 4 poles (minimoog)       : auto-oscillation en butee, graves qui baissent un peu
//   MOG 12     la meme echelle, sortie au 2e pole              : plus ouvert
//   (MOG, index 5 : l'ancien filtre du moteur, garde tel quel pour les sons existants)
//   DIODE 18   echelle a diodes couplee (TB-303)               : 18 dB/oct autour de la coupure, resonance pincee, s'arrete avant l'auto-oscillation
//   SALLEN 35  Sallen-Key a contre-reaction (Korg 35, MS-20)   : 12 dB, resonance qui crie, sature dans la boucle
//   OTA 12     Sallen-Key a OTA (MS-20 recent)                 : 12 dB, sature aussi a l'entree, plus mordant
//   STATE 12   variable d'etat 2 poles (SEM)                   : doux, jamais d'auto-oscillation
//   DIODE SK   Sallen-Key a diodes (Steiner-Parker)            : 12 dB, ecretage plus dur, tranchant
//   CMOS 12    variable d'etat a inverseurs CMOS (Wasp)        : saturation asymetrique, rugueux
//   CASCADE 24 cascade de 4 OTA (CEM3320, Prophet-5 rev3)      : chaque etage sature, garde ses graves
//   OTA 24     cascade de 4 OTA propres (IR3109, Jupiter-8)    : net et brillant, resonance precise
// Montages lineaires resolus sans retard (TPT / trapezes, Zavalishin ; Korg 35 d'apres
// W. Pirkle). Echelle a diodes : 4 condensateurs relies en chaine (chacun charge le
// suivant), denominateur s4 + 7 s3 + 15 s2 + 10 s + 1 (analyse du 303 de T. Stinchcombe),
// resonance calee sur la coupure, auto-oscillation a k = 18,39 : plafond a 95 %.
// Saturations par tanh rapide. Etat : 8 floats par canal.
//==============================================================================
namespace AFilt
{
// 1.1.56 : MOG (index 5) reste l'ancien filtre du moteur (les sons qui l'utilisent ne changent pas),
// LADDER 24 est ajoute a la fin.
enum Type { LP24 = 0, LP12, HP12, BP12, NOTCH, MOG, FORMANT, LADDER12, DIODE18, SALLEN35, OTA12,
            STATE12, DIODESK, CMOS12, CASCADE24, OTA24, LADDER24, kNumTypes };

inline bool isModel (int t) noexcept { return t >= LADDER12 && t < kNumTypes; }

// tanh rapide (approximation rationnelle, exacte a 0 et plafonnee a +-1)
inline float ftanh (float x) noexcept
{
    x = juce::jlimit (-3.0f, 3.0f, x);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// echelle a diodes normalisee : la phase passe -180 degres a w = 1,1952 (gain 1 / 18,387)
constexpr float kDiodeW180 = 1.1952f, kDiodeCrit = 18.387f;

// resonance du reglage (0..1) -> grandeur du montage, plafonnee comme l'original
inline float resAmount (int t, float res) noexcept
{
    res = juce::jlimit (0.0f, 1.0f, res);
    switch (t)
    {
        case LADDER24: case LADDER12: return 4.15f * res;                // seuil a 4 : en butee, le minimoog oscille (sinus)
        case CASCADE24:               return 4.05f * res;                // CEM3320 : oscille juste en butee
        case OTA24:                   return 4.1f * res;                 // IR3109 : oscille franchement en butee
        case DIODE18:                 return 0.95f * kDiodeCrit * res;   // 303 : se pince sans partir franchement
        case SALLEN35: case OTA12:    return 0.01f + 2.04f * res;        // seuil a 2 : le MS-20 crie puis oscille en butee
        case DIODESK:                 return 0.01f + 2.02f * res;        // oscille en butee, comme l'original
        case STATE12:                 return 1.0f - 0.95f * std::pow (res, 0.8f);   // amortissement R : jamais sous 0,05
        case CMOS12:                  return 1.0f - 1.02f * std::pow (res, 0.8f);   // Wasp : oscille en butee (amortissement < 0, borne par la saturation)
        default:                      return res;
    }
}

struct Coef
{
    int type = LADDER24;
    float g = 0.0f, G = 0.0f, k = 0.0f, comp = 1.0f;
    // echelle a diodes : M = (I - g A)^-1 (4 x 4), w = derniere ligne de M
    float M[16] {};
    // Korg 35
    float lpBeta = 0.0f, hpBeta = 0.0f, alpha0 = 1.0f;
};

inline Coef make (int t, float cut, float res, double sr) noexcept
{
    Coef c;
    c.type = t;
    const float g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (10.0f, (float) sr * 0.45f, cut) / (float) sr);
    c.g = g;
    c.G = g / (1.0f + g);
    c.k = resAmount (t, res);
    switch (t)
    {
        case LADDER24: case LADDER12: c.comp = 1.0f + 0.5f * c.k; break;   // le minimoog perd un peu de graves
        case CASCADE24:               c.comp = 1.0f + 0.7f * c.k; break;
        case OTA24:                   c.comp = 1.0f + 0.85f * c.k; break;
        case DIODE18:
        {
            // y' = w0 (A y + B u), A = chaine chargee ; trapezes : y = M (s + g B u), M = (I - g A)^-1
            const float gd = g / kDiodeW180;   // la resonance tombe sur la coupure
            double m[4][8] {};
            const double A[4][4] { { -2, 1, 0, 0 }, { 1, -2, 1, 0 }, { 0, 1, -2, 1 }, { 0, 0, 1, -1 } };
            for (int r = 0; r < 4; ++r) { for (int q = 0; q < 4; ++q) m[r][q] = (r == q ? 1.0 : 0.0) - gd * A[r][q]; m[r][4 + r] = 1.0; }
            for (int col = 0; col < 4; ++col)   // Gauss-Jordan (matrice bien conditionnee, pas de pivot utile)
            {
                const double piv = m[col][col];
                for (int q = 0; q < 8; ++q) m[col][q] /= piv;
                for (int r = 0; r < 4; ++r)
                    if (r != col) { const double f = m[r][col]; for (int q = 0; q < 8; ++q) m[r][q] -= f * m[col][q]; }
            }
            for (int r = 0; r < 4; ++r) for (int q = 0; q < 4; ++q) c.M[r * 4 + q] = (float) m[r][4 + q];
            c.G = gd;
            c.comp = 1.0f + 0.5f * c.k;   // le 303 perd un peu de graves quand la resonance monte
            break;
        }
        case SALLEN35: case OTA12: case DIODESK:
            c.lpBeta = (c.k - c.k * c.G) / (1.0f + g);
            c.hpBeta = -1.0f / (1.0f + g);
            c.alpha0 = 1.0f / (1.0f - c.k * c.G + c.k * c.G * c.G);
            break;
        default: break;
    }
    return c;
}

namespace detail
{
    // echelle 4 poles TPT : sortie du 4e pole predite sans retard, puis saturation a l'entree
    // (et a chaque etage pour la cascade CEM3320). Rend la sortie du 2e ou du 4e pole.
    inline float ladder (const Coef& c, float x, float* s, float inSat, bool stageSat, bool tap2) noexcept
    {
        const float G = c.G, a = 1.0f - G;
        const float S = a * (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]);
        float u = (x - c.k * S) / (1.0f + c.k * G * G * G * G);
        u = ftanh (u * inSat) / inSat;
        float in = u, y2 = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float v = (in - s[i]) * G;
            float y = v + s[i];
            s[i] = y + v;
            if (stageSat) y = ftanh (y);
            if (i == 1) y2 = y;
            in = y;
        }
        return (tap2 ? y2 : in) * c.comp;
    }

    // echelle a diodes : 4 etats s[0..3] (forme TPT : y = M (s + g B u), s <- 2 y - s)
    inline float diode (const Coef& c, float x, float* s) noexcept
    {
        const float* M = c.M;
        const float* w = M + 12;                              // y4 = w . (s + g B u)
        const float y4s = w[0] * s[0] + w[1] * s[1] + w[2] * s[2] + w[3] * s[3];
        float u = (x - c.k * y4s) / (1.0f + c.k * c.G * w[0]);   // la compensation de niveau vient APRES (sinon elle sature l'entree)
        u = ftanh (u);                                        // paire differentielle d'entree
        const float r0 = s[0] + c.G * u;
        float y[4];
        for (int i = 0; i < 4; ++i) y[i] = M[i * 4] * r0 + M[i * 4 + 1] * s[1] + M[i * 4 + 2] * s[2] + M[i * 4 + 3] * s[3];
        for (int i = 0; i < 4; ++i) s[i] = 2.0f * y[i] - s[i];
        return y[3] * c.comp;
    }

    // Sallen-Key a contre-reaction (Korg 35, d'apres W. Pirkle) : s[0] LPF1, s[1] LPF2, s[2] HPF
    template <typename Sat>
    inline float sallen (const Coef& c, float x, float* s, float inSat, Sat sat) noexcept
    {
        const float G = c.G;
        if (inSat > 0.0f) x = ftanh (x * inSat) / inSat;               // OTA : l'entree sature aussi
        float v = (x - s[0]) * G; const float y1 = v + s[0]; s[0] = y1 + v;
        const float S35 = s[2] * c.hpBeta + s[1] * c.lpBeta;
        const float u = sat (c.alpha0 * (y1 + S35));               // les diodes de la boucle bornent le signal (sinon il diverge en butee)
        v = (u - s[1]) * G; const float lp = v + s[1]; s[1] = lp + v;
        const float y = sat (c.k * lp);
        v = (y - s[2]) * G; const float hl = v + s[2]; s[2] = hl + v;   // passe-haut de la boucle (seul son etat compte)
        return y / c.k;
    }

    // variable d'etat 2 poles TPT : s[0] passe-bande, s[1] passe-bas ; R = amortissement
    template <typename Sat>
    inline float svf (const Coef& c, float x, float* s, float drive, Sat sat) noexcept
    {
        const float g = c.g, R = c.k;
        x = sat (x * drive) / drive;
        const float hp = (x - (2.0f * R + g) * s[0] - s[1]) / (1.0f + 2.0f * R * g + g * g);
        const float bp = g * hp + s[0];
        s[0] = sat (g * hp + bp);                 // l'integrateur sature (resonance qui s'arrondit)
        const float lp = g * bp + s[1];
        s[1] = g * bp + lp;
        return lp;
    }
}

inline float process (const Coef& c, float x, float* s) noexcept
{
    switch (c.type)
    {
        case LADDER24:  return detail::ladder (c, x, s, 1.0f, false, false);
        case LADDER12:  return detail::ladder (c, x, s, 1.0f, false, true);
        case CASCADE24: return detail::ladder (c, x, s, 1.0f, true, false);
        case OTA24:     return detail::ladder (c, x, s, 0.6f, false, false);   // plus de marge : reste net
        case DIODE18:   return detail::diode (c, x, s);
        case SALLEN35:  return detail::sallen (c, x, s, 0.0f, [] (float v) { return ftanh (v); });
        case OTA12:     return detail::sallen (c, x, s, 1.2f, [] (float v) { return ftanh (v * 1.2f) / 1.2f; });
        case DIODESK:   return detail::sallen (c, x, s, 0.0f, [] (float v) { return 1.15f * v / (1.0f + std::abs (v)); });   // diodes : coude plus dur
        case STATE12:   return detail::svf (c, x, s, 0.5f, [] (float v) { return 2.0f * ftanh (0.5f * v); });
        case CMOS12:    return detail::svf (c, x, s, 1.0f, [] (float v) { return v >= 0.0f ? ftanh (v) : ftanh (1.4f * v) / 1.4f; });   // inverseurs CMOS : asymetrique
        default:        return x;
    }
}

// reponse lineaire (petits signaux) pour le graphique ; s = j f / coupure
inline std::complex<float> response (int t, std::complex<float> s, float res) noexcept
{
    const float k = resAmount (t, res);
    const std::complex<float> one (1.0f, 0.0f);
    const auto G = one / (one + s);
    const auto G2 = G * G, G4 = G2 * G2;
    switch (t)
    {
        case LADDER24:  return (1.0f + 0.5f * k) * G4 / (one + k * G4);
        case LADDER12:  return (1.0f + 0.5f * k) * G2 / (one + k * G4);
        case CASCADE24: return (1.0f + 0.7f * k) * G4 / (one + k * G4);
        case OTA24:     return (1.0f + 0.85f * k) * G4 / (one + k * G4);
        case DIODE18:
        {
            const auto z = s * kDiodeW180;                   // chaine chargee : s4 + 7 s3 + 15 s2 + 10 s + 1
            const auto H = one / ((((z + 7.0f) * z + 15.0f) * z + 10.0f) * z + one);
            return (1.0f + 0.5f * k) * H / (one + k * H);
        }
        case SALLEN35: case OTA12: case DIODESK:
            return one / (s * s + (2.0f - k) * s + one);
        case STATE12: case CMOS12:
            return one / (s * s + 2.0f * k * s + one);
        default: return one;
    }
}
} // namespace AFilt
