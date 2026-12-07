#pragma once
#include <JuceHeader.h>
#include "MerlinHost.h"

//==============================================================================
// PsdLogMap — 160 points log 20 Hz–20 kHz lus dans la PSD 4096 points du
// processeur (max des bins couverts dans les aigus, interpolation dans les
// graves). Même correspondance que les spectrogrammes.
//==============================================================================
struct PsdLogMap
{
    static constexpr int N = 160;
    // remplit outDb[N] ; false tant que la fréquence d'échantillonnage est inconnue
    bool read(MerlinHost&, float* outDb);
    // même chose pour la PSD à l'instant timeMs (voir MerlinHost::getPSDAt) ;
    // repli sur la dernière trame tant qu'il n'y a pas d'historique daté
    bool readAt(MerlinHost&, double timeMs, float* outDb);
    static float freqAt(float u) { return 20.f*std::pow(1000.f, u); }   // u 0..1 (axe 20 Hz–20 kHz)

    // Axe étendu (spectrogrammes, Dot Spectrum) : jusqu'à la moitié de la
    // fréquence d'échantillonnage (44,1 kHz -> 22,05 kHz, 48 kHz -> 24 kHz,
    // 96 kHz -> 48 kHz), 20 kHz tant qu'elle est inconnue. Sans axe étendu :
    // toujours 20 Hz–20 kHz.
    static float topHz(double sampleRate) { return sampleRate>0.0 ? (float)(sampleRate*0.5) : 20000.f; }
    void setExtendedAxis(bool b) { if(b!=extendedAxis){ extendedAxis=b; mappedSampleRate=0.0; } }
    // change quand l'axe est refait : l'historique tracé sur l'ancien n'a plus de sens
    int axisVersion() const { return axisVersionCount; }

private:
    void rebuild(double sampleRate);
    int    binLo[N] {}, binHi[N] {};
    float  binFrac[N] {};
    bool   extendedAxis { false };
    double mappedSampleRate { 0.0 };
    int    axisVersionCount { 0 };
    float  psd[MerlinHost::PSD_NUM_BINS] {};
};
