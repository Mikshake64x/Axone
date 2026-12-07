#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <array>

//==============================================================================
// Etat de l'oscilloscope de sortie (repris de Wavecheck / Merlin Alpha) :
// anneau audio sans verrou + reglages de l'affichage. Le code GPU de
// Wavecheck (GpuOscilloscope, GpuModule, WaveOptions) lit cet objet a la
// place du processeur de Wavecheck.
//==============================================================================
class ScopeHost
{
public:
    static constexpr int SCOPE_SIZE     = 131072;            // puissance de 2 (2,7 s a 48 kHz)
    static constexpr int SCOPE_MAX_READ = SCOPE_SIZE - 4096; // marge : l'audio ecrit pendant la lecture

    // thread audio
    void push (const float* L, const float* R, int n) noexcept
    {
        auto& sb = *scopeBuf;
        int wp = sb.writePos;
        for (int s = 0; s < n; ++s)
        {
            sb.L[wp] = L[s];
            sb.R[wp] = R[s];
            wp = (wp + 1) & (SCOPE_SIZE - 1);
        }
        sb.writePos = wp;
        scopeTotal.store (scopeTotal.load (std::memory_order_relaxed) + (juce::uint64) n, std::memory_order_release);
    }
    void setSampleRate (double sr)
    {
        const bool first = currentSampleRate.load() <= 0.0;
        currentSampleRate = sr;
        if (first && ! timeDivFromState) oscTimeDiv = oscDefaultWindow();
    }

    juce::uint64 getScopeData (float* outL, float* outR, int n) const
    {
        n = juce::jlimit (0, SCOPE_MAX_READ, n);
        const juce::uint64 total = scopeTotal.load (std::memory_order_acquire);
        const auto& sb = *scopeBuf;
        int rd = (int) ((total - (juce::uint64) n) & (juce::uint64) (SCOPE_SIZE - 1));
        for (int i = 0; i < n; ++i)
        {
            outL[i] = sb.L[rd]; outR[i] = sb.R[rd];
            rd = (rd + 1) & (SCOPE_SIZE - 1);
        }
        return total;
    }

    double getCurrentSampleRate() const { return currentSampleRate.load(); }

    // Lot 4 (audit) : un echantillon non nul est-il arrive depuis `cursor` ? (lecture seule, sans
    // verrou, hors thread audio). `cursor` avance jusqu'au dernier echantillon ecrit.
    bool soundSince (juce::uint64& cursor) const noexcept
    {
        const juce::uint64 total = scopeTotal.load (std::memory_order_acquire);
        const juce::uint64 oldest = total > (juce::uint64) SCOPE_MAX_READ ? total - (juce::uint64) SCOPE_MAX_READ : 0;
        const juce::uint64 from = juce::jmax (cursor, oldest);
        cursor = total;
        const auto& sb = *scopeBuf;
        for (juce::uint64 i = from; i < total; ++i)
        {
            const int k = (int) (i & (juce::uint64) (SCOPE_SIZE - 1));
            if (sb.L[k] != 0.0f || sb.R[k] != 0.0f) return true;
        }
        return false;
    }

    // Axone : fenetre par defaut 30 ms (sons brefs et basses lisibles)
    int   oscTimeDiv   { 1440 };
    int   oscDefaultWindow() const { const double sr = getCurrentSampleRate(); return juce::roundToInt (0.030 * (sr > 0.0 ? sr : 48000.0)); }
    bool  timeDivFromState { false };
    float oscAmpVal    { 1.0f };
    bool  oscMono      { false };
    bool  oscSplit     { false };
    bool  oscMS        { false };
    static constexpr int kPalSize = 7;
    using Palette = std::array<std::array<juce::uint32, kPalSize>, 4>;
    static Palette defaultPalette()
    {
        return { { { 0xFF02121A, 0x295ADCFF, 0xFF8FF6FF, 0xFF4AA3FF, 0xFF8FF6FF, 0xFFFFB454, 0xFF8FF6FF },     // tube
                   { 0xFF050607, 0x48C8C8C8, 0xFF00E5FF, 0xFFFF4FD8, 0xFF00E5FF, 0xFFFFB454, 0xFF00E5FF },     // numerique
                   { 0xFF030B09, 0x2178FFD2, 0xFF7DFFD8, 0xFF5FD3FF, 0xFF7DFFD8, 0xFFFFB454, 0xFF7DFFD8 },     // vintage
                   { 0xFF04090D, 0x1F78B4DC, 0xFF22E0FF, 0xFF3D8BFF, 0xFF22E0FF, 0xFFFFB454, 0xFF22E0FF } } }; // rempli
    }
    Palette oscPal = defaultPalette();
    void resetPalette (int style) { const auto d = defaultPalette(); const int s = juce::jlimit (0, 3, style); oscPal[(size_t) s] = d[(size_t) s]; }
    int   oscStyle     { 0 };
    int   oscFps       { 60 };
    int   oscPersistAmt  { 35 };    // Axone : remanence 100 ms par defaut (curseur 35)
    int   oscSkin        { 0 };
    bool  oscClipRed     { true };
    int   oscDesign      { 1 };
    bool  oscUltra       { false };
    int   ultTrig        { 0 };
    int   ultHd          { 0 };
    bool  ultDens        { false };
    int   densLook       { 0 };
    static float persistMs (int amt) { return amt <= 0 ? 0.f : 20.f * std::pow (100.f, (float) juce::jlimit (0, 100, amt) / 100.f); }
    int   oscLineWidth { 50 };    // Axone : trait a 50 par defaut
    int   oscTraceMode { 0 };
    int   oscRefreshHz { 60 };
    bool  oscPrecision { true };
    int  gpuMsaa   { 4 };
    bool gpuVsync  { true };
    int  language  { -1 };

    // sauvegarde dans l'etat du plugin
    void save (juce::XmlElement& xml) const
    {
        xml.setAttribute ("oscTimeDiv", oscTimeDiv);
        xml.setAttribute ("oscAmpVal", (double) oscAmpVal);
        xml.setAttribute ("oscMono", oscMono);
        xml.setAttribute ("oscSplit", oscSplit);
        xml.setAttribute ("oscMS", oscMS);
        juce::StringArray t;
        for (auto& st : oscPal) for (auto c : st) t.add (juce::String::toHexString ((juce::int64) c).paddedLeft ('0', 8));
        xml.setAttribute ("oscPal", t.joinIntoString (" "));
        xml.setAttribute ("oscStyle", oscStyle);
        xml.setAttribute ("oscLineW", oscLineWidth);
        xml.setAttribute ("oscPersist", oscPersistAmt);
        xml.setAttribute ("oscSkin", oscSkin);
        xml.setAttribute ("oscClipRed", oscClipRed);
        xml.setAttribute ("oscDesign", oscDesign);
        xml.setAttribute ("densLook", densLook);
        xml.setAttribute ("language", language);
    }
    void load (const juce::XmlElement& xml)
    {
        if (xml.hasAttribute ("oscTimeDiv")) { oscTimeDiv = juce::jmax (64, xml.getIntAttribute ("oscTimeDiv")); timeDivFromState = true; }
        oscAmpVal  = (float) juce::jlimit (0.25, 6.0, xml.getDoubleAttribute ("oscAmpVal", 1.0));
        oscMono    = xml.getBoolAttribute ("oscMono", false);
        oscSplit   = xml.getBoolAttribute ("oscSplit", false);
        oscMS      = xml.getBoolAttribute ("oscMS", false) && ! oscMono;
        oscPal = defaultPalette();
        const auto t = juce::StringArray::fromTokens (xml.getStringAttribute ("oscPal"), " ", "");
        if (t.size() == 4 * kPalSize)
            for (int i = 0; i < t.size(); ++i)
                oscPal[(size_t) (i / kPalSize)][(size_t) (i % kPalSize)] = (juce::uint32) t[i].getHexValue64();
        oscStyle      = juce::jlimit (0, 3, xml.getIntAttribute ("oscStyle", 0));
        oscLineWidth  = juce::jlimit (0, 100, xml.getIntAttribute ("oscLineW", 50));
        oscPersistAmt = juce::jlimit (0, 100, xml.getIntAttribute ("oscPersist", 35));
        oscSkin       = xml.getIntAttribute ("oscSkin", 0) == 1 ? 1 : 0;
        oscClipRed    = xml.getBoolAttribute ("oscClipRed", true);
        oscDesign     = juce::jlimit (0, 4, xml.getIntAttribute ("oscDesign", 1));
        densLook      = juce::jlimit (0, 3, xml.getIntAttribute ("densLook", 0));
        language      = xml.getIntAttribute ("language", -1);
    }

private:
    struct ScopeData
    {
        float L[SCOPE_SIZE] {};
        float R[SCOPE_SIZE] {};
        int   writePos { 0 };
    };
    std::unique_ptr<ScopeData> scopeBuf { std::make_unique<ScopeData>() };
    std::atomic<juce::uint64> scopeTotal { 0 };
    std::atomic<double> currentSampleRate { 0.0 };
};
