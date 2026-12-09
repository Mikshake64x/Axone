#pragma once
#include <JuceHeader.h>
#include <vector>
#include <memory>

// Table d'onde : N echantillons par frame, jusqu'a 256 frames, avec une
// version a bande limitee par octave (mipmaps) pour eviter le repliement.
struct Wavetable
{
    static constexpr int N = 2048;
    static constexpr int LEVELS = 11;          // niveau l : harmoniques <= 1024 >> l
    static constexpr int MAX_FRAMES = 256;

    juce::String name;    // affiche
    juce::String source;  // "builtin:<i>" ou chemin du .wav
    int numFrames = 0;
    // 1.1.63 : >= 0 : OSCILLATEUR ANALOGIQUE (vrai signal calcule a chaque echantillon par le
    // moteur, source "analog:<i>") ; ses images ne servent qu'a l'affichage. -1 : vraie table.
    int analog = -1;
    enum AnalogShape { aSine = 0, aTri, aShark, aSaw, aSquare, aPulse, kAnalogShapes };
    // forme sans correction de front (affichage, et base du moteur) ; shp = POSITION (0..1)
    static float analogPw (int shape, float shp) noexcept { return shape == aSquare ? 0.5f - 0.45f * shp : 0.25f - 0.22f * shp; }
    static float analogNaive (int shape, float shp, float x) noexcept
    {
        constexpr float twoPi = 6.2831853f;
        switch (shape)
        {
            case aSine: return std::sin (twoPi * x);
            case aTri:   // POSITION : symetrie (triangle -> rampe)
            {
                const float pk = 0.5f - 0.45f * shp;
                return x < pk ? -1.0f + 2.0f * x / pk : 1.0f - 2.0f * (x - pk) / (1.0f - pk);
            }
            case aShark:   // "requin" Moog : montee bombee (charge), descente droite
            {
                const float pk = 0.85f - 0.3f * shp;
                float y;
                if (x < pk) { const float u = 1.0f - x / pk; y = 1.0f - 2.0f * u * u; }
                else y = 1.0f - 2.0f * (x - pk) / (1.0f - pk);
                const float dc = pk / 3.0f;
                return (y - dc) / (1.0f + dc);
            }
            case aSaw:   // rampe tres legerement bombee, retour brutal
                return 2.0f * x - 1.0f + 0.4f * x * (1.0f - x) - 0.0667f;   // bombe 0,1 (parabole), sans continu
            default:     // carre / pulse : leger affaissement des paliers (couplage)
            {
                const float pw = analogPw (shape, shp), d = 0.06f;
                const float y = x < pw ? 1.0f - d * (x / pw) : -1.0f + d * ((x - pw) / (1.0f - pw));
                return (y - (2.0f * pw - 1.0f)) / (2.0f - 2.0f * pw);
            }
        }
    }
    static juce::StringArray analogNames();
    static std::unique_ptr<Wavetable> analogOsc (int shape);

    // lecture (avec un echantillon de garde en fin de frame)
    const float* get (int frame, int level) const noexcept
    {
        return mip.data() + ((size_t) frame * LEVELS + (size_t) level) * (size_t) (N + 1);
    }
    // forme brute normalisee (affichage)
    const float* rawFrame (int frame) const noexcept { return raw.data() + (size_t) frame * N; }

    // niveau de mipmap pour un increment de phase (cycles / echantillon)
    static int levelFor (double inc) noexcept
    {
        if (inc <= 0.0) return 0;
        const double maxH = 0.5 / inc;                    // harmonique max sans repliement
        if (maxH >= 1024.0) return 0;
        const int l = (int) std::ceil (std::log2 (1024.0 / juce::jmax (1.0, maxH)));
        return juce::jlimit (0, LEVELS - 1, l);
    }

    static std::unique_ptr<Wavetable> fromFrames (const std::vector<float>& frames, int numFrames,
                                                  const juce::String& name, const juce::String& source);
    static std::unique_ptr<Wavetable> builtin (int index);
    static juce::StringArray builtinNames();
    static std::unique_ptr<Wavetable> loadWav (const juce::File& f, juce::String& error);
    // tables Premium, integrees au plugin (source "premium:<fichier>")
    static juce::StringArray premiumNames();
    static juce::String premiumFile (int index);
    static std::unique_ptr<Wavetable> premium (const juce::String& file);
    // longueur de cycle annoncee par le bloc "clm " (Serum, Wavefield : "<!>1024 ...") ; 0 si absent
    static int clmFrameLength (const void* data, size_t size);
    static std::unique_ptr<Wavetable> fromReader (juce::AudioFormatReader& reader, int clmFrame, const juce::String& name,
                                                  const juce::String& source, juce::String& error);
    static std::unique_ptr<Wavetable> fromSource (const juce::String& source);   // builtin ou fichier ; nullptr si echec
    static std::shared_ptr<Wavetable> shared (const juce::String& source);       // idem, gardee en memoire (rapide)

    static juce::File userFolder();   // %APPDATA%\SideKeySystem\Axone\Tables

private:
    std::vector<float> mip;
    std::vector<float> raw;
};
