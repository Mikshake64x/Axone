#include "Wavetable.h"
#include "Params.h"
#include "Lang.h"
#include <map>
#include <mutex>

std::unique_ptr<Wavetable> Wavetable::fromFrames (const std::vector<float>& frames, int numFrames,
                                                  const juce::String& name, const juce::String& source)
{
    numFrames = juce::jlimit (1, MAX_FRAMES, numFrames);
    auto t = std::make_unique<Wavetable>();
    t->name = name;
    t->source = source;
    t->numFrames = numFrames;
    t->raw.assign ((size_t) numFrames * N, 0.0f);
    t->mip.assign ((size_t) numFrames * LEVELS * (N + 1), 0.0f);

    juce::dsp::FFT fft (11);   // 2048
    using C = juce::dsp::Complex<float>;
    std::vector<C> spec ((size_t) N), tmp ((size_t) N), out ((size_t) N);

    // 1) retire le continu de chaque frame, normalise la table entiere
    std::vector<float> clean ((size_t) numFrames * N);
    float peak = 0.0f;
    for (int f = 0; f < numFrames; ++f)
    {
        const float* src = frames.data() + (size_t) f * N;
        double mean = 0.0;
        for (int i = 0; i < N; ++i) mean += src[i];
        mean /= N;
        for (int i = 0; i < N; ++i)
        {
            const float v = src[i] - (float) mean;
            clean[(size_t) f * N + (size_t) i] = v;
            peak = juce::jmax (peak, std::abs (v));
        }
    }
    const float norm = peak > 1.0e-6f ? 1.0f / peak : 1.0f;
    for (auto& v : clean) v *= norm;
    std::copy (clean.begin(), clean.end(), t->raw.begin());

    // 2) facteur d'echelle de l'IFFT (selon le moteur FFT, 1 ou 1/N)
    float ifftScale = 1.0f;
    {
        for (int i = 0; i < N; ++i) tmp[(size_t) i] = C (std::sin (juce::MathConstants<float>::twoPi * (float) i / N), 0.0f);
        fft.perform (tmp.data(), spec.data(), false);
        fft.perform (spec.data(), out.data(), true);
        const float ref = std::abs (out[(size_t) N / 4].real());
        ifftScale = ref > 1.0e-9f ? 1.0f / ref : 1.0f;
    }

    // 3) mipmaps
    for (int f = 0; f < numFrames; ++f)
    {
        for (int i = 0; i < N; ++i) tmp[(size_t) i] = C (clean[(size_t) f * N + (size_t) i], 0.0f);
        fft.perform (tmp.data(), spec.data(), false);
        for (int l = 0; l < LEVELS; ++l)
        {
            const int maxH = 1024 >> l;
            for (int k = 0; k < N; ++k)
            {
                const int h = k <= N / 2 ? k : N - k;
                tmp[(size_t) k] = (h == 0 || h > maxH || (h == N / 2)) ? C (0.0f, 0.0f) : spec[(size_t) k];
            }
            fft.perform (tmp.data(), out.data(), true);
            float* dst = t->mip.data() + ((size_t) f * LEVELS + (size_t) l) * (N + 1);
            for (int i = 0; i < N; ++i) dst[i] = out[(size_t) i].real() * ifftScale;
            dst[N] = dst[0];
        }
    }
    return t;
}

juce::StringArray Wavetable::builtinNames()
{
    // l'index est enregistre dans les sons ("builtin:<i>") : on n'ajoute qu'a la fin
    juce::StringArray names { "Basic Shapes", "Harmonic Sweep", "PWM", "Formants", "Sync Saw", "FM Bells", "Organ", "Growl", "Chip", "Basic Shapes 2",
             // 1.1.57 : formes d'oscillateurs analogiques (dossier "Analogiques" du menu)
             "Acid Saw", "Acid Square", "Hyper Saw", "VCO Poly", "DCO Poly", "CEM Poly", "Mono Saw", "Mono Square",
             // 1.1.76 : synthese FM numerique (dossier "FM" du menu)
             "FM Piano", "FM Cristal", "FM Cordes", "FM Voix" };
    for (auto& x : names) x = TR (x);
    return names;
}

//==============================================================================
// 1.1.57 : tables d'oscillateurs analogiques. Chaque image est un cycle dessine comme
// la forme de la machine (rampe, reset, ecretage, couplage capacitif), puis passe dans
// les filtres du circuit en regime etabli (plusieurs cycles, on garde le dernier).
// fromFrames retire ensuite le continu et fabrique les versions sans repliement.
namespace
{
    constexpr int kN = Wavetable::N;

    // un cycle passe en boucle dans un passe-bas puis un passe-haut a un pole (regime etabli) ;
    // frequences en harmoniques du cycle (lp = arrondi des fronts, hp = affaissement du couplage)
    void circuit (float* d, float lpHarm, float hpHarm)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;
        const float aL = lpHarm > 0.0f ? 1.0f - std::exp (-twoPi * lpHarm / (float) kN) : 1.0f;
        const float aH = hpHarm > 0.0f ? 1.0f - std::exp (-twoPi * hpHarm / (float) kN) : 0.0f;
        std::vector<float> src (d, d + kN);
        float lp = 0.0f, hl = 0.0f;
        for (int pass = 0; pass < 6; ++pass)
            for (int i = 0; i < kN; ++i)
            {
                lp += aL * (src[(size_t) i] - lp);
                hl += aH * (lp - hl);
                if (pass == 5) d[i] = lp - hl;
            }
    }

    // rampe montante d'oscillateur : courbure exponentielle (fuite du condensateur, k = 0 : droite),
    // reset sur une fraction r du cycle
    float ramp (float x, float k, float r)
    {
        if (x >= 1.0f - r)   // reset : redescend en ligne droite
        {
            const float u = (x - (1.0f - r)) / r;
            return 1.0f - 2.0f * u;
        }
        const float u = x / (1.0f - r);
        const float c = k > 0.001f ? (1.0f - std::exp (-k * u)) / (1.0f - std::exp (-k)) : u;
        return -1.0f + 2.0f * c;
    }

    float pulse (float x, float width) { return x < width ? 1.0f : -1.0f; }

    float tri (float x) { return 1.0f - 4.0f * std::abs (x - 0.5f); }   // -1 en 0, +1 au milieu

    void analogFrame (int index, float t, float* d)
    {
        auto seg = [t] (float a, float b) { return juce::jlimit (0.0f, 1.0f, (t - a) / (b - a)); };
        switch (index)
        {
            case 10:   // Acid Saw : la scie du 303 (rampe d'un integrateur qui fuit), courbure des notes graves -> aigues
            {
                const float k = 0.12f + 0.75f * t;
                for (int i = 0; i < kN; ++i) d[i] = ramp ((float) i / kN, k, 0.012f);
                circuit (d, 170.0f - 70.0f * t, 0.12f);
                break;
            }
            case 11:   // Acid Square : la scie passe dans le transistor qui la met en forme : haut penche, fronts arrondis
            {
                const float k = 0.3f + 0.6f * t, bias = 0.03f - 0.10f * t, gain = 22.0f + 22.0f * t;
                for (int i = 0; i < kN; ++i)
                {
                    const float s = ramp ((float) i / kN, k, 0.012f);
                    d[i] = std::tanh (gain * (s - bias));
                }
                circuit (d, 90.0f + 60.0f * t, 0.22f);   // couplage : le haut s'affaisse (penche)
                break;
            }
            case 12:   // Hyper Saw : 7 scies empilees, leurs phases glissent comme des scies desaccordees
            {
                static const float drift[7] { 0.0f, 1.0f, -1.0f, 2.13f, -2.07f, 3.31f, -3.19f };
                static const float lvl[7] { 1.0f, 0.78f, 0.78f, 0.62f, 0.62f, 0.5f, 0.5f };
                for (int i = 0; i < kN; ++i)
                {
                    const float x = (float) i / kN;
                    float v = 0.0f;
                    for (int j = 0; j < 7; ++j)
                    {
                        float ph = x + drift[j] * t + 0.137f * (float) j;
                        ph -= std::floor (ph);
                        v += lvl[j] * (2.0f * ph - 1.0f);
                    }
                    d[i] = v;
                }
                break;   // numerique : pas de circuit
            }
            case 13:   // VCO Poly (Jupiter-8) : scie -> carre -> impulsion qui s'affine, fronts nets
            {
                for (int i = 0; i < kN; ++i)
                {
                    const float x = (float) i / kN;
                    const float sw = ramp (x, 0.08f, 0.006f);
                    const float sq = pulse (x, 0.5f);
                    if (t < 0.30f)      d[i] = sw;
                    else if (t < 0.45f) d[i] = sw + (sq - sw) * seg (0.30f, 0.45f);
                    else                d[i] = pulse (x, 0.5f - 0.42f * seg (0.45f, 1.0f));
                }
                circuit (d, 300.0f, 0.06f);
                break;
            }
            case 14:   // DCO Poly (Juno-106) : scie de DCO tres propre, scie + impulsion, puis PWM jusqu'a l'impulsion fine
            {
                for (int i = 0; i < kN; ++i)
                {
                    const float x = (float) i / kN;
                    const float sw = 2.0f * x - 1.0f;
                    if (t < 0.25f)      d[i] = sw;
                    else if (t < 0.40f) d[i] = sw + 0.8f * pulse (x, 0.5f) * seg (0.25f, 0.40f);
                    else                d[i] = sw + 0.8f * pulse (x, 0.5f - 0.45f * seg (0.40f, 1.0f));
                }
                circuit (d, 260.0f, 0.05f);
                break;
            }
            case 15:   // CEM Poly (Prophet-5) : triangle -> scie -> scie + impulsion -> PWM, un peu de rondeur du CEM3340
            {
                for (int i = 0; i < kN; ++i)
                {
                    const float x = (float) i / kN;
                    const float sw = ramp (x, 0.25f, 0.01f);
                    float v;
                    if (t < 0.20f)      v = tri (x) + (sw - tri (x)) * seg (0.08f, 0.20f);
                    else if (t < 0.45f) v = sw + 0.75f * pulse (x, 0.5f) * seg (0.25f, 0.45f);
                    else                v = sw + 0.75f * pulse (x, 0.5f - 0.40f * seg (0.45f, 1.0f));
                    d[i] = std::tanh (0.9f * v) / std::tanh (0.9f);
                }
                circuit (d, 180.0f, 0.1f);
                break;
            }
            case 16:   // Mono Saw (Minimoog) : triangle -> triangle-scie (aileron : montee courbe, descente droite) -> scie
            {
                const float p = 0.5f + 0.485f * seg (0.05f, 0.90f);                          // sommet qui glisse vers la fin
                const float k = 3.0f * juce::jmin (1.0f, t / 0.4f) * (1.0f - seg (0.60f, 0.95f)) + 0.18f;   // courbure de la montee
                for (int i = 0; i < kN; ++i)
                {
                    const float x = (float) i / kN;
                    if (x < p)
                    {
                        const float u = x / p;
                        d[i] = -1.0f + 2.0f * (1.0f - std::exp (-k * u)) / (1.0f - std::exp (-k));
                    }
                    else d[i] = 1.0f - 2.0f * (x - p) / (1.0f - p);
                }
                circuit (d, 120.0f, 0.08f);
                break;
            }
            default:   // 17, Mono Square (Minimoog) : carre -> rectangle large -> rectangle etroit, affaissement du couplage
            {
                const float w = t < 0.45f ? 0.5f - 0.2f * seg (0.15f, 0.45f) : 0.3f - 0.2f * seg (0.55f, 0.9f);
                for (int i = 0; i < kN; ++i) d[i] = pulse ((float) i / kN, w);
                circuit (d, 110.0f, 0.3f);
                break;
            }
        }
    }

    // 1.1.76 : tables FM. Operateurs sinus a rapports entiers (le cycle boucle sans saut) ;
    // POSITION = indice de modulation, comme l'enveloppe d'un operateur modulateur.
    void fmFrame (int index, float t, float* d)
    {
        const float step = juce::MathConstants<float>::twoPi / (float) kN;
        switch (index)
        {
            case 18:   // FM Piano : un corps rond (rapport 1) et la lamelle brillante (rapport 14)
            {
                for (int i = 0; i < kN; ++i)
                {
                    const float w = step * (float) i;
                    const float body = std::sin (w + (0.2f + 1.8f * t) * std::sin (w));
                    const float tine = std::sin (w + (0.1f + 1.1f * t) * std::sin (14.0f * w));
                    d[i] = 0.76f * body + 0.24f * tine;
                }
                break;
            }
            case 19:   // FM Cristal : verre, partiels ecartes (rapports 4 et 7)
            {
                for (int i = 0; i < kN; ++i)
                {
                    const float w = step * (float) i;
                    const float a = std::sin (w + (0.15f + 1.9f * t) * std::sin (4.0f * w));
                    const float b = std::sin (2.0f * w + (0.1f + 1.3f * t) * std::sin (7.0f * w));
                    d[i] = 0.45f * std::sin (w) + 0.38f * a + 0.17f * b;
                }
                break;
            }
            case 20:   // FM Cordes : operateur reboucle sur lui-meme (presque une scie, mais soyeuse)
            {
                const float beta = 0.35f + 0.85f * t;
                float y1 = 0.0f, y2 = 0.0f;
                for (int pass = 0; pass < 4; ++pass)
                    for (int i = 0; i < kN; ++i)
                    {
                        const float w = step * (float) i;
                        const float y = std::sin (w + beta * 0.5f * (y1 + y2));
                        y2 = y1; y1 = y;
                        if (pass == 3) d[i] = 0.82f * y + 0.18f * std::sin (2.0f * w + (0.3f + 1.2f * t) * std::sin (w));
                    }
                break;
            }
            default:   // 21, FM Voix : deux formants qui montent (porteuses sur des harmoniques, modulees par la fondamentale)
            {
                const float f1 = 3.0f + 4.0f * t, f2 = 9.0f + 5.0f * t;
                for (int i = 0; i < kN; ++i)
                {
                    const float w = step * (float) i;
                    const float m = std::sin (w);
                    auto formant = [w, m] (float f, float depth)
                    {
                        const float n = std::floor (f), a = f - n;
                        return (1.0f - a) * std::sin (n * w + depth * m) + a * std::sin ((n + 1.0f) * w + depth * m);
                    };
                    d[i] = 0.62f * std::sin (w + 0.6f * m) + 0.27f * formant (f1, 1.1f) + 0.11f * formant (f2, 0.8f);
                }
                break;
            }
        }
    }
}

std::unique_ptr<Wavetable> Wavetable::builtin (int index)
{
    const auto names = builtinNames();
    index = juce::jlimit (0, names.size() - 1, index);
    const int F = 64;
    std::vector<float> fr ((size_t) F * N);
    const float twoPi = juce::MathConstants<float>::twoPi;
    if (index >= 18)   // 1.1.76 : tables FM
    {
        for (int f = 0; f < F; ++f) fmFrame (index, (float) f / (float) (F - 1), fr.data() + (size_t) f * N);
        return fromFrames (fr, F, names[index], "builtin:" + juce::String (index));
    }
    if (index >= 10)   // 1.1.57 : tables analogiques
    {
        for (int f = 0; f < F; ++f) analogFrame (index, (float) f / (float) (F - 1), fr.data() + (size_t) f * N);
        return fromFrames (fr, F, names[index], "builtin:" + juce::String (index));
    }

    // sinus precalcules : sin (2 pi h i / N) = sinTab[(h * i) % N] (1.1.25 : ~20 fois plus rapide)
    static const std::vector<float> sinTab = []
    {
        std::vector<float> v ((size_t) N);
        for (int i = 0; i < N; ++i) v[(size_t) i] = std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        return v;
    }();
    auto sn = [] (int h, int i) noexcept { return sinTab[(size_t) ((h * i) & (N - 1))]; };

    for (int f = 0; f < F; ++f)
    {
        const float t = (float) f / (float) (F - 1);
        float* d = fr.data() + (size_t) f * N;
        // amplitudes des harmoniques : ne dependent que de la frame
        float amp[49] {};
        if (index == 3)
        {
            const float f1 = 2.0f + t * 10.0f, f2 = 8.0f + t * 22.0f;
            for (int h = 1; h <= 48; ++h)
                amp[h] = std::exp (-0.5f * std::pow (((float) h - f1) / 1.6f, 2.0f))
                       + 0.6f * std::exp (-0.5f * std::pow (((float) h - f2) / 2.5f, 2.0f))
                       + 0.25f / (float) h;
        }
        for (int i = 0; i < N; ++i)
        {
            const float x = (float) i / (float) N;
            float v = 0.0f;
            switch (index)
            {
                case 0: // sinus -> triangle -> scie -> carre
                {
                    const float s = std::sin (twoPi * x);
                    const float tr = 1.0f - 4.0f * std::abs (std::fmod (x + 0.25f, 1.0f) - 0.5f);
                    const float sw = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f;
                    const float sq = x < 0.5f ? 1.0f : -1.0f;
                    const float k = t * 3.0f;
                    if (k < 1.0f)      v = s + (tr - s) * k;
                    else if (k < 2.0f) v = tr + (sw - tr) * (k - 1.0f);
                    else               v = sw + (sq - sw) * juce::jmin (1.0f, k - 2.0f);
                    break;
                }
                case 1: // harmoniques ajoutees une a une
                {
                    const int hmax = 1 + (int) (t * 47.0f);
                    for (int h = 1; h <= hmax; ++h) v += sn (h, i) / (float) h;
                    break;
                }
                case 2: // impulsion, largeur 50 % -> 3 %
                {
                    const float w = 0.5f - t * 0.47f;
                    v = x < w ? 1.0f : -1.0f;
                    break;
                }
                case 3: // deux formants qui glissent
                {
                    for (int h = 1; h <= 48; ++h) v += amp[h] * sn (h, i);
                    break;
                }
                case 5: // FM : indice 0 -> 6, rapport 3,5
                    v = std::sin (twoPi * x + t * 6.0f * std::sin (twoPi * 3.5f * x));
                    break;
                case 6: // orgue : tirettes qui s'ouvrent une a une
                {
                    static const int hs[] { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
                    const float open = 1.0f + t * 8.0f;
                    for (int d = 0; d < 9; ++d)
                    {
                        const float a = juce::jlimit (0.0f, 1.0f, open - (float) d);
                        v += a * sn (hs[d], i) / (1.0f + (float) d * 0.35f);
                    }
                    break;
                }
                case 7: // growl : scie repliee de plus en plus
                {
                    const float sw = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f;
                    const float drive = 1.0f + t * 7.0f;
                    v = std::sin (sw * drive * 1.6f) * 0.9f + 0.25f * std::sin (twoPi * 2.0f * x + t * 3.0f);
                    break;
                }
                case 8: // chip : carre a paliers, de plus en plus de marches
                {
                    const float steps = 2.0f + std::floor (t * 14.0f);
                    v = std::floor (std::sin (twoPi * x) * steps) / steps;
                    break;
                }
                case 9: // Basic Shapes 2 : sinus, triangle, scie, carre purs (paliers nets) et passages propres
                {
                    auto seg = [t] (float a, float b) { return juce::jlimit (0.0f, 1.0f, (t - a) / (b - a)); };
                    const float s = std::sin (twoPi * x);
                    if (t < 0.30f)          // sinus pur, puis fondu vers le triangle
                    {
                        const float tr = 1.0f - 4.0f * std::abs (std::fmod (x + 0.25f, 1.0f) - 0.5f);
                        v = s + (tr - s) * seg (0.08f, 0.30f);
                    }
                    else if (t < 0.70f)     // triangle pur, puis la pointe glisse jusqu'au saut de la scie
                    {
                        const float p = 0.25f + 0.25f * seg (0.38f, 0.62f);   // position du sommet
                        if (p >= 0.4999f)       v = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f;
                        else if (x < p)         v = x / p;
                        else if (x < 1.0f - p)  v = 1.0f - 2.0f * (x - p) / (1.0f - 2.0f * p);
                        else                    v = -1.0f + (x - (1.0f - p)) / p;
                    }
                    else                    // scie pure, puis les rampes s'aplatissent en carre
                    {
                        const float m = seg (0.70f, 0.92f);
                        const float sw = x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f;
                        const float sq = x < 0.5f ? 1.0f : -1.0f;
                        v = sw + (sq - sw) * m;
                    }
                    break;
                }
                default: // scie synchronisee (rapport 1 -> 6)
                {
                    const float ratio = 1.0f + t * 5.0f;
                    const float ph = std::fmod (x * ratio, 1.0f);
                    v = (1.0f - 2.0f * ph) * (1.0f - x * 0.3f);
                    break;
                }
            }
            d[i] = v;
        }
    }
    return fromFrames (fr, F, names[index], "builtin:" + juce::String (index));
}

int Wavetable::clmFrameLength (const void* data, size_t size)
{
    const auto* b = static_cast<const char*> (data);
    for (size_t i = 0; i + 16 < size; ++i)
        if (b[i] == 'c' && b[i + 1] == 'l' && b[i + 2] == 'm' && b[i + 3] == ' ')
        {
            for (size_t j = i + 8; j + 4 < juce::jmin (size, i + 64); ++j)
                if (b[j] == '<' && b[j + 1] == '!' && b[j + 2] == '>')
                {
                    int v = 0;
                    for (size_t k = j + 3; k < size && b[k] >= '0' && b[k] <= '9'; ++k) v = v * 10 + (b[k] - '0');
                    return (v >= 32 && v <= 8192) ? v : 0;
                }
            return 0;
        }
    return 0;
}

std::unique_ptr<Wavetable> Wavetable::loadWav (const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr) { error = TR ("Fichier illisible"); return nullptr; }
    // debut du fichier : bloc "clm " eventuel (taille des cycles des tables Serum / Wavefield)
    int clm = 0;
    if (auto in = file.createInputStream())
    {
        juce::MemoryBlock mb;
        in->readIntoMemoryBlock (mb, 16384);
        clm = clmFrameLength (mb.getData(), mb.getSize());
    }
    return fromReader (*reader, clm, file.getFileNameWithoutExtension(), file.getFullPathName(), error);
}

std::unique_ptr<Wavetable> Wavetable::fromReader (juce::AudioFormatReader& rd, int clm, const juce::String& name,
                                                  const juce::String& source, juce::String& error)
{
    auto* reader = &rd;
    const auto len = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) N * MAX_FRAMES);
    if (len < 8) { error = TR ("Fichier trop court"); return nullptr; }

    juce::AudioBuffer<float> buf ((int) reader->numChannels, len);
    reader->read (&buf, 0, len, 0, true, true);
    std::vector<float> mono ((size_t) len);
    for (int i = 0; i < len; ++i)
    {
        float s = 0.0f;
        for (int c = 0; c < buf.getNumChannels(); ++c) s += buf.getSample (c, i);
        mono[(size_t) i] = s / (float) juce::jmax (1, buf.getNumChannels());
    }

    // Taille de frame : celle du bloc "clm " si le fichier l'annonce (Serum, Wavefield : 1024...),
    // sinon 2048 (Serum, Vital...) si la longueur s'y prete, sinon un seul cycle reechantillonne a 2048.
    int frameLen = N;
    if (clm > 0 && len % clm == 0 && len / clm <= MAX_FRAMES) frameLen = clm;
    else if (len % N != 0)
    {
        for (int cand : { 1024, 512, 256 })
            if (len % cand == 0 && len / cand <= MAX_FRAMES) { frameLen = cand; break; }
        if (len % frameLen != 0) frameLen = len < N ? len : N;
    }
    const int frames = juce::jlimit (1, MAX_FRAMES, len / frameLen);

    std::vector<float> fr ((size_t) frames * N);
    for (int f = 0; f < frames; ++f)
        for (int i = 0; i < N; ++i)
        {
            const double p = (double) i * frameLen / N;
            const int i0 = (int) p;
            const float a = (float) (p - i0);
            const float s0 = mono[(size_t) juce::jmin (len - 1, f * frameLen + i0)];
            const float s1 = mono[(size_t) juce::jmin (len - 1, f * frameLen + (i0 + 1) % frameLen)];
            fr[(size_t) f * N + (size_t) i] = s0 + (s1 - s0) * a;
        }

    return fromFrames (fr, frames, name, source);
}

//==============================================================================
// Tables Premium : fichiers .wav integres au plugin (BinaryData), lus comme un import
namespace
{
    struct PremiumTable { const char* file; const char* name; };
    const PremiumTable kPremium[] {
        { "Harmonicsqueeze.wav", "Harmonicsqueeze" }, { "M83.wav", "M83" }, { "Multi Trough.wav", "Multi Trough" },
        { "MultiFM.wav", "MultiFM" }, { "MultiRamp.wav", "MultiRamp" }, { "MultiRipples.wav", "MultiRipples" },
        { "ShapeEvolution.wav", "ShapeEvolution" }, { "Stairwave.wav", "Stairwave" }, { "Voie Lactee.wav", "Voie Lact\xc3\xa9" "e" },
        { "DoubleSaw.wav", "DoubleSaw" }, { "Doublepeak.wav", "Doublepeak" }, { "M84.wav", "M84" },
        { "OctoSaw.wav", "OctoSaw" }, { "Quadsync.wav", "Quadsync" }, { "Triplepulse.wav", "Triplepulse" },
        { "Cyber.wav", "Cyber" }, { "Side to square.wav", "Side to square" } };   // 1.1.62 : faites au Studio de tables
}

juce::StringArray Wavetable::premiumNames()
{
    juce::StringArray a;
    for (auto& p : kPremium) a.add (TR (juce::String::fromUTF8 (p.name)));
    return a;
}

juce::String Wavetable::premiumFile (int index)
{
    return index >= 0 && index < (int) std::size (kPremium) ? juce::String (kPremium[index].file) : juce::String();
}

std::unique_ptr<Wavetable> Wavetable::premium (const juce::String& file)
{
    const char* display = nullptr;
    for (auto& p : kPremium) if (file == p.file) display = p.name;
    if (display == nullptr) return nullptr;
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (file == BinaryData::originalFilenames[i])
        {
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            if (data == nullptr || size <= 0) return nullptr;
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true));
            if (reader == nullptr) return nullptr;
            juce::String err;
            return fromReader (*reader, clmFrameLength (data, (size_t) juce::jmin (size, 16384)), juce::String::fromUTF8 (display), "premium:" + file, err);
        }
    return nullptr;
}

// Tables gardees en memoire : une table d'usine n'est calculee qu'une fois (pour toutes
// les instances) ; un .wav reste en cache tant que le fichier n'a pas change.
std::shared_ptr<Wavetable> Wavetable::shared (const juce::String& source)
{
    static std::mutex m;
    static std::map<juce::String, std::pair<juce::int64, std::shared_ptr<Wavetable>>> cache;
    const bool isBuiltin = source.startsWith ("builtin:") || source.startsWith ("premium:") || source.startsWith ("analog:");
    const juce::int64 stamp = isBuiltin ? 0 : juce::File (source).getLastModificationTime().toMilliseconds();
    {
        const std::lock_guard<std::mutex> l (m);
        auto it = cache.find (source);
        if (it != cache.end() && it->second.first == stamp) return it->second.second;
    }
    std::shared_ptr<Wavetable> t (fromSource (source).release());
    if (t == nullptr) return nullptr;
    const std::lock_guard<std::mutex> l (m);
    if (! isBuiltin)
    {
        int files = 0;
        auto isFile = [] (const juce::String& k) { return ! k.startsWith ("builtin:") && ! k.startsWith ("premium:") && ! k.startsWith ("analog:"); };
        for (auto& e : cache) if (isFile (e.first)) ++files;
        if (files >= 8)   // pas plus de 8 fichiers gardes
            for (auto it = cache.begin(); it != cache.end(); ++it)
                if (isFile (it->first)) { cache.erase (it); break; }
    }
    cache[source] = { stamp, t };
    return t;
}

// 1.1.63 : oscillateurs analogiques. Le son est calcule par le moteur (vrai signal) ; ces images
// (forme selon POSITION) servent seulement aux ecrans.
juce::StringArray Wavetable::analogNames()
{
    juce::StringArray n { "Sinus", "Triangle", "Requin", "Scie", U8 ("Carr\xc3\xa9"), "Pulse" };
    for (auto& x : n) x = TR (x);
    return n;
}

std::unique_ptr<Wavetable> Wavetable::analogOsc (int shape)
{
    shape = juce::jlimit (0, (int) kAnalogShapes - 1, shape);
    constexpr int F = 33;
    std::vector<float> fr ((size_t) F * N);
    for (int f = 0; f < F; ++f)
        for (int i = 0; i < N; ++i)
            fr[(size_t) f * N + (size_t) i] = analogNaive (shape, (float) f / (float) (F - 1), (float) i / (float) N);
    auto t = fromFrames (fr, F, analogNames()[shape], "analog:" + juce::String (shape));
    if (t != nullptr) t->analog = shape;
    return t;
}

std::unique_ptr<Wavetable> Wavetable::fromSource (const juce::String& source)
{
    if (source.startsWith ("analog:"))
        return analogOsc (source.fromFirstOccurrenceOf (":", false, false).getIntValue());
    if (source.startsWith ("builtin:"))
        return builtin (source.fromFirstOccurrenceOf (":", false, false).getIntValue());
    if (source.startsWith ("premium:"))
        return premium (source.fromFirstOccurrenceOf (":", false, false));
    juce::File f (source);
    if (! f.existsAsFile()) return nullptr;
    juce::String err;
    return loadWav (f, err);
}

juce::File Wavetable::userFolder()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("SideKeySystem").getChildFile ("Axone").getChildFile ("Tables");
    d.createDirectory();
    return d;
}
