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
