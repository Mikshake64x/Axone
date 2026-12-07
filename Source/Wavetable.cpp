#include "Wavetable.h"
#include "Params.h"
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
    return { "Basic Shapes", "Harmonic Sweep", "PWM", "Formants", "Sync Saw", "FM Bells", "Organ", "Growl", "Chip", "Basic Shapes 2" };
}

std::unique_ptr<Wavetable> Wavetable::builtin (int index)
{
    const auto names = builtinNames();
    index = juce::jlimit (0, names.size() - 1, index);
    const int F = 64;
    std::vector<float> fr ((size_t) F * N);
    const float twoPi = juce::MathConstants<float>::twoPi;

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
    if (reader == nullptr) { error = "Fichier illisible"; return nullptr; }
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
    if (len < 8) { error = "Fichier trop court"; return nullptr; }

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
        { "OctoSaw.wav", "OctoSaw" }, { "Quadsync.wav", "Quadsync" }, { "Triplepulse.wav", "Triplepulse" } };
}

juce::StringArray Wavetable::premiumNames()
{
    juce::StringArray a;
    for (auto& p : kPremium) a.add (juce::String::fromUTF8 (p.name));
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
    const bool isBuiltin = source.startsWith ("builtin:") || source.startsWith ("premium:");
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
        auto isFile = [] (const juce::String& k) { return ! k.startsWith ("builtin:") && ! k.startsWith ("premium:"); };
        for (auto& e : cache) if (isFile (e.first)) ++files;
        if (files >= 8)   // pas plus de 8 fichiers gardes
            for (auto it = cache.begin(); it != cache.end(); ++it)
                if (isFile (it->first)) { cache.erase (it); break; }
    }
    cache[source] = { stamp, t };
    return t;
}

std::unique_ptr<Wavetable> Wavetable::fromSource (const juce::String& source)
{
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
