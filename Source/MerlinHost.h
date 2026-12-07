#pragma once
#include <JuceHeader.h>
#include "AppMode.h"
class ScopeHost;
#include <map>
#include <atomic>
#include <cstdint>

// Moteur d'analyse de Merlin Alpha (spectre par bandes, PSD, stereo, vecteurs),
// sans la partie plugin : nourri par Axone seulement quand un module Merlin est affiche.
class MerlinHost
{
public:
    // résolution 15/31/62 bandes (20 Hz–20 kHz), plus des bandes ultrasoniques
    // ajoutées tant que la moitié de la fréquence d'échantillonnage le permet
    static constexpr int N_BANDS_15 = 15;
    static constexpr int N_BANDS_31 = 31;
    static constexpr int N_BANDS_62 = 62;
    static constexpr int N_EXTRA_15 = 3, N_EXTRA_31 = 6, N_EXTRA_62 = 12;
    static constexpr int N_BANDS    = N_BANDS_62 + N_EXTRA_62;
    // bit d'une bande dans les masques de sélection (64 bandes au plus)
    static constexpr uint64_t bandBit(int b) { return b>=0 && b<64 ? (1ULL<<(unsigned)b) : 0ULL; }

    enum class AnalysisMode { Stereo, Mid, Side, MS };

    // ── Système de slots : chaque slot peut accueillir n'importe quel module ──
    enum class ModuleID : int {
        Empty           = 0,
        Vectorscope     = 1,
        Oscilloscope    = 2,
        Transient       = 3,
        Loudness        = 4,
        VuMeter         = 5,
        Spectrum        = 6,
        MultibandCorr   = 7,
        Multipanorama   = 8,
        Resonance       = 9,
        SpectralDensity = 10,
        Masking         = 11,
        NeedleVU        = 12,
        MultibandVectorscope = 13,
        Spectrogram3DPeaks   = 14,
        Spectrogram3DSurface = 15,
        // spectrogrammes 3D rendus par la carte graphique (OpenGL)
        GpuSpectroTerrain    = 16,
        GpuSpectroNeon       = 17,
        GpuSpectroCrystal    = 18,
        // spectre en nuage de points (GPU), façon ChromaVerb
        DotSpectrumChroma    = 19,
        DotSpectrumNebula    = 20,
        DotPanoramaChroma    = 21,
        // vectorscopes GPU
        VectorscopePhosphor  = 22,
        VectorscopeDensity   = 23,
        PanoramaLed          = 24,
        // même rendu que le Spectrogram 3D Surface, tracé par la carte graphique
        GpuSpectroSurface    = 25,
        // spectrogrammes d'ambiance GPU (v1.81.37, GpuSpectroFx)
        GpuSpectroBars       = 26,
        GpuSpectroLed        = 27,
        GpuSpectroRibbons    = 28,
        GpuSpectroMatrix     = 29,
        GpuSpectroSplash     = 30,
        // bits de l'échelle entière 32 bits (v1.81.50)
        BitMeter             = 31,
        // accordeur : fûts, basse, guitare (v1.81.51)
        Tuner                = 32,
        // Crystal lissé : maillage fin interpolé, sommets arrondis (v1.81.52)
        GpuSpectroCrystal2   = 33,
        // position stéréo dans le temps, en relief (v1.81.66)
        GpuStereogram        = 34,
        // vumètre pour le fun, repris de Merlin Familiar (v1.81.73)
        Buttmeter            = 35,
        // le pendant du Buttmeter, repris de Merlin Familiar (v1.81.74)
        Pecmeter             = 36,
        // mix immersif 7.1.4 : salle 3D ou dôme autour d'une tête (v1.81.82, plugin sur bus Atmos)
        Atmos                = 37,
        // pin-up vue de face, pendant du Buttmeter (v1.81.93)
        Boobsmeter           = 38
    };
    static constexpr int NUM_SLOTS = 6;
    // Assignation par défaut : Vectorscope, Multiband Corr, VU à aiguille, Loudness, Spectrum, VuMeter
    // disposition d'ouverture (v1.81.45, capture du user) : Needle VU, Multiband
    // Correlator, Oscilloscope, Loudness, Spectrogram GPU Crystal, VU master
    int slotModule[NUM_SLOTS] { 12, 7, 2, 4, 33, 5 };

    // Taille des ring-buffers oscilloscope / vectorscope
    // anneau de l'oscilloscope : 16384 échantillons (170 ms à 96 kHz, de quoi
    // trouver une période de basse et afficher jusqu'à 8192 échantillons)
    static constexpr int SCOPE_SIZE   = 131072;  // puissance de 2 (2,7 s à 48 kHz)
    static constexpr int SCOPE_MAX_READ = SCOPE_SIZE - 4096;   // marge : l'audio écrit pendant la lecture
    static constexpr int VECTOR_SIZE  = 4096;

    explicit MerlinHost (ScopeHost& s);
    ~MerlinHost();
    ScopeHost& scopeHostRef() { return scopeHostR; }
    // Axone : appele par le processeur, seulement si un module Merlin est affiche
    void process (const float* L, const float* R, int n);
    std::atomic<bool> wanted { false };

    void prepareToPlay  (double sampleRate, int samplesPerBlock);
    void releaseResources();
    void processBlock   (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    // mono ou stéréo, autant de sorties que d'entrées (le signal ressort intact)
    // v1.81.82 : aussi les bus surround / Atmos jusqu'à 12 canaux (7.1.4), pour
    // le module Atmos ; les autres modules lisent toujours L et R (canaux 0 et 1)

    // ── Module Atmos (v1.81.82) : niveau de chaque enceinte 7.1.4 ───────────
    // ordre : L R C LFE Ls Rs Lrs Rrs Ltf Rtf Ltr Rtr ; un canal absent du bus
    // (stéréo, 5.1…) reste éteint, rien n'est déduit des autres
    static constexpr int kAtmosCh = 12;
    struct AtmosData {
        float peakDb[kAtmosCh];   // crête depuis la lecture précédente
        float rmsDb [kAtmosCh];   // efficace sur ~300 ms
        int   present { 0 };      // bit k : l'enceinte k existe dans le bus
        int   busChannels { 2 };
        juce::String layout;      // « 7.1.4 », « Stéréo »…
    };
    void getAtmosData(AtmosData&);
    int atmosStyle { 0 };         // 0 salle 3D, 1 dôme d'énergie






    int editorWidth  { 1100 };
    int editorHeight { 620  };
    // Couleurs de l'interface — 5 rôles éditables (menu Settings), les autres
    // teintes (gridCtr/border/panel/textMid/knobDim) en sont dérivées par
    // Theme::applyCustom(). Défauts = palette TEAL d'origine.
    uint32_t customAccentColor { 0xFF00FFB2 };
    uint32_t customGridColor   { 0xFF0B3030 };
    uint32_t customBgColor     { 0xFF030A0A };
    uint32_t customTextColor   { 0xFFC8FFE8 };
    uint32_t customSideColor   { 0xFFB266FF };
    uint32_t customSpectroLowColor  { 0xFF333333 };  // dégradé spectrogramme 3D — creux
    uint32_t customSpectroMidColor  { 0xFFB0B0B0 };  // dégradé spectrogramme 3D — milieu (indépendant de l'accent général)
    uint32_t customSpectroHighColor { 0xFF470000 };  // dégradé spectrogramme 3D — pics
    bool lightCpuMode { false };   // 30fps sur toutes les analyses au lieu de 60fps
    // Options > Image : cadence des analyses (30 = mode CPU léger), anticrénelage
    // et synchro verticale des spectrogrammes GPU
    int  uiFps    { 60 };
    int  gpuMsaa  { 4 };      // 0, 2, 4 ou 8 échantillons
    bool gpuVsync { true };
    // Options > Langue : indice Lang::Id (propre au poste, hors presets) ;
    // -1 = pas encore choisi -> langue de Windows au premier lancement
    int  language { -1 };

    // Thème : teinte claire/sombre (interrupteur lune de l'en-tête) et contraste
    bool lightTint    { false };
    bool highContrast { true };   // toujours actif depuis la v1.51 (demande du user)
    bool showTips     { false };   // infobulles (pastille « i » de l'en-tête, v1.81.90)
    bool modules3D    { false };   // modules en 3D (interrupteur cube) — Spectrum : Blocks 3D
    bool largeText    { true };    // textes agrandis (Options › Affichage) — activé à chaque ouverture
    int  uiScale      { 0 };       // Options › Affichage › Taille de l'interface : 0 automatique (selon l'écran), sinon 100..200 %
    int  plateTint    { 1 };       // thème sombre : 0 gris d'origine, 1 ardoise (design de Sunny, v1.73)
    int  colorBlind { 0 };         // mode daltonien (v1.81.81) : 0 off, 1 rouge-vert, 2 deutéranopie, 3 protanopie, 4 tritanopie
    int  colorSat { 0 };           // saturation des couleurs des modules, 0..100 % (v1.81.65 ; ancien Vif = 50, Très vif = 100)
    int  lightScreens { 1 };       // thème clair : 1 écrans des modules « Papier » (v1.75), 0 écrans noirs
    int  titleStyle   { 1 };       // titres des modules (à l'essai) : 0 sans, 1 filet d'accent, 2 bandeau
    int  logoColour   { 0 };       // lettres du logo de Sunny (à l'essai) : 0 gris gravé, 1 vert de Sunny
    int  corrStyle    { 1 };       // corrélation des vectorscopes (à l'essai) : 0 barre, 1 curseur sur le cerclage, 2 cerclage gradué
    bool masterConsole{ false };   // section master : false = A "Instrument", true = C "Console mastering"

    // Sens de défilement du spectrogramme 3D (indépendant par module) —
    // false = ancré à droite, défile vers la gauche (défaut) ; true = inverse.
    bool spectro3dPeaksReverse   { false };
    bool spectro3dSurfaceReverse { false };
    // Perspective 3D réglable au clic-glisser (indépendante par module) —
    // tilt=intensité du recul/rétrécissement, skew=inclinaison latérale.
    float spectro3dPeaksTilt   { 0.3f };
    float spectro3dPeaksSkew   { 0.f };
    float spectro3dSurfaceTilt { 0.3f };
    float spectro3dSurfaceSkew { 0.f };
    // TIME des spectrogrammes : durée de défilement fond -> avant (secondes)
    float spectro3dPeaksTimeSec { 2.1f }, spectro3dSurfaceTimeSec { 2.1f };
    // Spectrogram Surface GPU : mêmes réglages que le 3D Surface, gardés à part
    bool  gpuSurfaceReverse { false };
    float gpuSurfaceTilt { 0.3f }, gpuSurfaceSkew { 0.f }, gpuSurfaceTimeSec { 2.1f };
    float gpuTerrainTimeSec { 2.1f }, gpuNeonTimeSec { 2.1f }, gpuCrystalTimeSec { 9.2f };
    // vue 3D des spectrogrammes GPU (orbite souris), mémorisée
    float gpuTerrainYaw { 0.f }, gpuTerrainPitch { 1.018f };
    float gpuNeonYaw    { 0.f }, gpuNeonPitch    { 1.018f };
    float gpuCrystalYaw { 0.f }, gpuCrystalPitch { 1.018f };
    float gpuCrystal2Yaw { 0.f }, gpuCrystal2Pitch { 1.018f }, gpuCrystal2Zoom { 0.f }, gpuCrystal2TimeSec { 9.2f };   // Crystal 2 (v1.81.52)
    float gpuStereoYaw { 1.5707964f }, gpuStereoPitch { 1.018f }, gpuStereoZoom { 0.f }, gpuStereoTimeSec { 10.f };   // Stereogram 3D (v1.81.66)
    bool  gpuCrystal2Hd { false };   // Crystal 2 : rendu HD (ombres, occlusion, reflets, lueur HDR), v1.81.54
    float gpuTerrainZoom { 0.f }, gpuNeonZoom { 0.f }, gpuCrystalZoom { 0.f };
    // spectrogrammes d'ambiance (GpuSpectroFx : 0 Bars, 1 LED, 2 Ribbons, 3 Matrix, 4 Splash) :
    // TIME (s), vue (écarts de rotation / inclinaison à la vue d'origine), zoom molette
    float fxTimeSec[5] { 1.f, 1.f, 1.5f, 2.f, 2.f };
    float fxYaw[5] {}, fxPitch[5] {}, fxZoom[5] {};   // zoom molette, -0,25..0,25

    // ── Presets utilisateur (menu PRESET) ───────────────────────────────────
    static juce::File getPresetFolder();   // %APPDATA%\Side Key System\Merlin Alpha Presets
    static juce::File presetFile(const juce::String& name);
    juce::StringArray getUserPresetNames() const;
    bool saveUserPreset  (const juce::String& name);   // disposition + réglages des modules + apparence
    bool loadUserPreset  (const juce::String& name);   // l'éditeur relit ensuite l'état (reloadFromProcessor)
    bool deleteUserPreset(const juce::String& name);
    bool loadFactorySoundDesign();                      // preset usine complet "Sound Design" (idem)
    bool loadFactoryTV();                               // preset usine complet "TV" (idem)
    bool applyPresetXml(const juce::XmlElement&);       // état courant + attributs du preset (hors réglages du poste)
    juce::String currentPresetName;   // dernier preset utilisateur chargé / enregistré

    // ── État persisté de la barre de contrôles et de quelques modules ──────────
    bool  peakHoldOn      { true };
    int   peakHoldIdx     { 2 };      // index dans {0.5,1,2,3,5,inf} → "2 s" par défaut
    bool  crestMode       { false };  // Spectrum : bouton CREST (crête − RMS par bande, v1.81.68)
    std::atomic<float> crestWindowSec { 3.f };   // durée de mesure du CREST, 0,5 à 30 s
    float dbRangeVal      { 50.f };   // plage affichée du Spectrum, en dB (défaut -50dB)
    float spectrumReleaseSec { 0.4f };   // RELEASE local — module Spectrum
    float dotChromaReleaseSec { 0.4f };  // RELEASE — Dot Spectrum Chroma (même réglage que le Spectrum)
    float dotNebulaReleaseSec { 0.4f };  // RELEASE — Dot Spectrum Nebula
    float corrReleaseSec     { 0.4f };   // RELEASE local — module Multiband Corr
    float panoReleaseSec     { 0.4f };   // RELEASE local — module Panorama
    // fenêtre de l'oscilloscope (TIME), en ms depuis la v1.81.72 : avant, en
    // échantillons, 25 ms réglés à 44,1 kHz revenaient en 23,3 ms à 48 kHz
    float oscTimeMs       { 25.f };
    static constexpr float oscTimeMinMs = 2.5f, oscTimeMaxMs = 1365.f;   // fader TIME (1365 ms = 65536 éch. à 48 kHz)
    float oscAmpVal       { 1.0f };   // amplitude verticale de l'oscilloscope
    bool  oscMono         { false };  // oscilloscope : une trace (L+R)/2 au lieu de L et R
    bool  oscSplit        { false };  // oscilloscope, en stéréo : L et R l'une au-dessus de l'autre (sinon superposées)
    int   oscStyle        { 0 };      // oscilloscope : 0 tube cathodique, 1 numérique, 2 vintage, 3 rempli
    int   oscFps          { 60 };     // oscilloscope : images/s (24, 30 ou 60), 60 par défaut depuis la v1.81.49
    int   oscRefreshHz    { 60 };     // oscilloscope : nouvelles traces par seconde, 30 / 40 / 50 / 60 (60 = chaque image), v1.81.79 repris de Wavecheck
    // oscilloscope : rémanence à phosphore, curseur 0..100 (0 = Off, 50 = 200 ms,
    // 100 = 2 s) et passages à 0 dBFS en rouge (v1.81.70, repris de Wavecheck)
    int   oscPersistAmt   { 50 };
    bool  oscClipRed      { true };
    static float persistMs (int amt) { return amt <= 0 ? 0.f : 20.f * std::pow (100.f, (float) juce::jlimit (0, 100, amt) / 100.f); }
    int   oscLineWidth    { 20 };     // oscilloscope : épaisseur du trait, curseur 0..100 (0 = le plus fin)
    int   oscTraceMode    { 0 };      // oscilloscope : 0 précis (tous les échantillons), 1 classique (enveloppe min / max)
    float vecReleaseAlpha { 0.72f };  // persistance du trail du Vectorscope
    float mbVecReleaseAlpha { 0.90f };  // persistance du trail du Vectorscope multi-bande
    bool  vecLineMode     { true };   // Vectorscope : LINE (true) ou POINT (false)
    int   needleModeSel   { 0 };      // VU-mètre à aiguille : 0=LR 1=L 2=R
    float needleCalibRef  { -10.f };  // VU-mètre à aiguille : calibration 0VU en dBFS (-4 à -30)
    int   tunerMode       { 0 };      // accordeur : 0 aiguille, 1 tracé + coups (v1.81.51)
    float tunerA4         { 440.f };
    int   boobStyle       { 0 };      // Boobsmeter : 0 comics, 1 néon, 2 silhouette, 3 burlesque (v1.81.93)
    int   pecStyle        { 0 };      // Pecmeter : 0 maître-nageur, 1 néon, 2 pompier (v1.81.74)
    int   buttStyle       { 0 };      // Buttmeter : 0 pin-up, 1 néon, 2 burlesque (v1.81.73)  // accordeur : référence du la 4 (Hz)
    int   needleCalibStep { 2 };      // VU-mètre à aiguille : pas des flèches de calibration (2 ou 4 dB)

    // ── Spectre (identique Keystone) ─────────────────────────────────────
    bool getBandLevels (float* dest, int numBands) const;
    // CREST (v1.81.68) : RMS et crête de chaque bande du Spectrum (signal de la
    // bande, après le filtre), sur les crestWindowSec dernières secondes, en dB
    bool getCrestData  (float* rmsDb, float* peakDb, int numBands) const;
    bool getSideLevels (float* dest, int numBands) const;

    struct VuData {
        float peakL{-120.f},peakR{-120.f};
        float rmsL {-120.f},rmsR {-120.f};
        float peakHoldL{-120.f},peakHoldR{-120.f};
    };
    struct LoudnessData {
        float momentary {-120.f},shortTerm {-120.f};
        float integrated{-120.f};
        float truePeakL {-120.f},truePeakR {-120.f};
        float lra       {  0.f };
    };
    bool getVuData       (VuData&)       const;
    bool getLoudnessData (LoudnessData&) const;
    void resetLoudness();
    std::atomic<int> loudnessResetCount { 0 };   // incrémenté à chaque remise à zéro (affichages TP max)
    // Dépassements true peak (> 0 dBTP) survenus depuis le dernier appel —
    // lus et remis à zéro par l'UI (voyants TP du VU-mètre).
    void consumeTruePeakOvers(bool& overL, bool& overR)
    {
        overL = tpOverL.exchange(false, std::memory_order_relaxed);
        overR = tpOverR.exchange(false, std::memory_order_relaxed);
    }

    double getCurrentSampleRate() const { return currentSampleRate; }
    // taille de la table de fréquences d'un mode (base + toutes les ultrasoniques)
    static int bandTableSize(int mode) { return mode==62 ? N_BANDS_62+N_EXTRA_62 : mode==15 ? N_BANDS_15+N_EXTRA_15 : N_BANDS_31+N_EXTRA_31; }
    // bandes affichées (base + ultrasoniques), jamais plus que la table du mode
    // courant (pendant un changement de mode, les deux valeurs bougent l'une après l'autre)
    int    getNumActiveBands()    const { return juce::jmin(numActiveBands, bandTableSize(bandMode)); }
    int    getBandMode()          const { return bandMode; }         // résolution choisie : 15, 31 ou 62
    void   setNumActiveBands (int mode);
    AnalysisMode getAnalysisMode() const { return analysisMode; }
    void         setAnalysisMode (AnalysisMode m);

    static const float BAND_FREQS_15[N_BANDS_15+N_EXTRA_15];
    static const float BAND_FREQS_31[N_BANDS_31+N_EXTRA_31];
    static const float BAND_FREQS_62[N_BANDS_62+N_EXTRA_62];
    const float* getBandFreqs() const {
        if (bandMode==62) return BAND_FREQS_62;
        if (bandMode==15) return BAND_FREQS_15;
        return BAND_FREQS_31;
    }

    // ── Oscilloscope ─────────────────────────────────────────────────────
    struct ScopeData {
        float L[SCOPE_SIZE] {};
        float R[SCOPE_SIZE] {};
        int   writePos { 0 };
    };
    // les n derniers échantillons (n <= SCOPE_MAX_READ), sans verrou ; renvoie
    juce::uint64 getScopeData (float* outL, float* outR, int n) const;

    // ── Vectorscope ──────────────────────────────────────────────────────
    struct VectorPoint { float m; float s; };
    void getVectorData (VectorPoint* out, int& count) const;
    // points arrivés depuis le dernier appel (cursor : compteur propre à
    // l'appelant) — au plus maxCount, les plus récents ; 0 si verrou occupé
    int  readNewVectorData(juce::uint64& cursor, VectorPoint* out, int maxCount) const;
    static constexpr int VECTOR_EXPORT = 512;

    // ── Vectorscope multi-bande (grave/médium/aigu) ───────────────────────
    // band : 0=grave (<250Hz) 1=médium (250Hz-3kHz) 2=aigu (>3kHz)
    static constexpr int MB_VECTOR_SIZE   = 2048;
    static constexpr int MB_VECTOR_EXPORT = 256;
    static constexpr float MB_XOVER_LO = 250.f, MB_XOVER_HI = 3000.f;
    void getMultibandVectorData(int band, VectorPoint* out, int& count) const;

    // ── Transitoires ─────────────────────────────────────────────────────

    // ── Multiband Corrélation & Panorama ─────────────────────────────────
    // corrélation normalisée [-1,+1] par bande
    bool getBandCorr (float* dest, int numBands) const;
    // position stéréo énergie [-1=gauche, 0=centre, +1=droite] par bande
    bool getBandPan  (float* dest, int numBands) const;

    // ── Densité spectrale de puissance (PSD, moyennage façon Welch) ────────
    // FFT réelle sur le signal mono (L+R)/2, indépendante de la résolution
    // 15/31/62 bandes utilisée par le filterbank du Spectrum.
    static constexpr int PSD_FFT_ORDER = 12;                 // 4096 points
    static constexpr int PSD_FFT_SIZE  = 1 << PSD_FFT_ORDER;
    static constexpr int PSD_NUM_BINS  = PSD_FFT_SIZE/2 + 1;  // DC..Nyquist inclus
    bool  getPSDData    (float* destDb, int numBins) const;
    // PSD à un instant donné (ms, horloge getMillisecondCounterHiRes) : fondu
    // entre les deux trames datées qui l'encadrent (v1.81.57). L'audio arrive
    // par paquets (ex. 960 échantillons) et une trame tombe tous les 1024 : à
    // chaque image 0 à 4 trames neuves. Lire « la dernière » faisait avancer
    // le relief par à-coups ; lu à heure fixe (un peu dans le passé), il avance
    // régulièrement. false : pas encore de trames datées.
    bool  getPSDAt      (double timeMs, float* destDb, int numBins) const;
    static constexpr double PSD_DISPLAY_DELAY_MS = 40.0;   // marge : deux trames encadrent toujours l'instant lu

    // ── Stereogram 3D (v1.81.66) : énergie par position stéréo ─────────────
    // Même FFT 4096 points et même cadence que la PSD, sur L et R séparés.
    // Pour chaque fréquence (20 Hz–20 kHz), l'angle entre Mid et Side donne
    // la position : 0 = centre, 100 % = un seul côté, au-delà = opposition de
    // phase (jusqu'à 150 %). L'énergie est cumulée sur STEREO_BINS positions
    // de 150 % L à 150 % R, lissée comme la PSD, datée comme getPSDAt().
    static constexpr int STEREO_BINS = 160;
    bool getStereoAt(double timeMs, float* destDb) const;   // dB par position ; false avant deux trames
    void noteStereoUse() { stereoUseMs.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed); }
    float getPSDBinFreq (int bin) const { return (float)bin*(float)currentSampleRate/(float)PSD_FFT_SIZE; }


    // bouton marche/arrêt de l'en-tête (v1.81.35) : false = plus aucun calcul,
    // le son passe tel quel (libère le processeur). Pas mémorisé : marche au lancement.
    std::atomic<bool> measuring { true };
    // visite guidée (v1.81.43) : modules placés le temps d'une étape ; la
    // sauvegarde garde la disposition du user (fermeture ou projet enregistré
    // pendant le tour)
    std::atomic<bool> tourLayoutActive { false };
    // Bit Meter (v1.81.50) : OU / ET des échantillons convertis en entiers 32 bits
    // (complément à deux), relevés et remis à zéro par le module à chaque image.
    // Un bit à 1 dans l'OU et à 0 dans le ET a changé. Calculé seulement quand
    // le module est affiché.
    std::atomic<bool>         bitMeterWanted { false };
    std::atomic<juce::uint32> bitOrL { 0u }, bitOrR { 0u }, bitAndL { 0xFFFFFFFFu }, bitAndR { 0xFFFFFFFFu };
    std::atomic<juce::uint64> bitOverCount { 0 };   // échantillons au-dessus de 0 dBFS (L et R)
    // États gardés quand la fenêtre du plugin se ferme et se rouvre (v1.81.46) :
    // HOLD de chaque module (par ModuleID) avec son image figée, valeur retenue
    // du Needle VU, PRÉCISION de l'oscilloscope. En mémoire seulement (pas dans
    // les presets) : une nouvelle session démarre en direct. Thread de messages.
    struct ModuleSnapshot { bool hold { false }; int head { 0 }, rowCount { 0 }, count2 { 0 };
                            float frac { 0.f }, value { 0.f }; std::vector<float> rows, rows2; };
    std::map<int, ModuleSnapshot> moduleSnapshots;
    const ModuleSnapshot* heldSnapshot(int id) const
    { const auto it=moduleSnapshots.find(id); return it!=moduleSnapshots.end() && it->second.hold ? &it->second : nullptr; }
    bool oscPrecision { false };
    // Écoute d'une bande (v1.81.44, repris de Merlin MTR) : clic maintenu sur le
    // Spectrum, le Multiband Correlator ou le Panorama = la bande seule en sortie ;
    // Ctrl+clic / Ctrl+glisser = plusieurs bandes. Plugin seulement (l'appli n'a
    // pas de sortie : elle écoute la carte son).
    void setAuditionBand (int b)          { auditionMask.store(bandBit(b), std::memory_order_relaxed); }
    void setAuditionBands(uint64_t mask)  { auditionMask.store(mask, std::memory_order_relaxed); }
    int tourLayoutSaved[5] {};
private:
    // module Atmos : index du canal de chaque enceinte dans le bus (-1 absente)
    void updateAtmosMap();
    int atmosIdx[kAtmosCh] { 0, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    std::atomic<int> atmosPresent { 3 }, atmosBusCh { 2 };
    std::atomic<float> atmosPeakAcc[kAtmosCh] {};   // crête linéaire, remise à 0 à la lecture
    std::atomic<float> atmosMs[kAtmosCh] {};        // carré moyen lissé (~300 ms)

    // ── Écoute (plugin) : un filtre passe-bande d'état variable par bande ──
    std::atomic<uint64_t> auditionMask { 0 };
    struct AuditionBandState {
        float a1=0,a2=0,a3=0,g=0,makeup=1.f;
        float ic1L=0,ic2L=0,ic1R=0,ic2R=0;
        bool  designed=false;
    };
    AuditionBandState auditionStates[N_BANDS];
    int   auditionStatesConfigBands { -1 };   // bandes utilisées au dernier calcul des filtres
    // ── Filtres spectre (copie exacte Keystone) ───────────────────────────
    struct BandFilter {
        float x1=0,x2=0,y1=0,y2=0;
        float b0=0,b1=0,b2=0,a1=0,a2=0;
        float peakAcc = 0.f;
        void  reset()  { x1=x2=y1=y2=peakAcc=0.f; }
        void  design   (float fc, float fs, float Q);
        float process  (float x);
    };
    BandFilter filtersA[N_BANDS];
    BandFilter filtersB[N_BANDS];

    // ── Filterbanks corrélation/panorama (L et R séparés, toujours actifs) ──
    BandFilter corrL[N_BANDS];
    BandFilter corrR[N_BANDS];

    // ── Crossover Butterworth 2nd ordre (vectorscope multi-bande) ─────────
    struct XoverFilter {
        float x1=0,x2=0,y1=0,y2=0;
        float b0=0,b1=0,b2=0,a1=0,a2=0;
        void  reset()  { x1=x2=y1=y2=0.f; }
        void  designLP(float fc, float fs);
        void  designHP(float fc, float fs);
        float process (float x);
    };
    // Décimation L/R séparée (peak-hold identique à decimAccA/S)
    float decimAccL { 0.f };
    float decimAccR { 0.f };
    // Accumulateurs EMA par bande
    float corrAccLL[N_BANDS] {};   // E[L²]  par bande
    float corrAccRR[N_BANDS] {};   // E[R²]  par bande
    float corrAccLR[N_BANDS] {};   // E[L×R] par bande
    // Buffers double-tampon (pattern identique à bandBufDB)
    float corrBuf[2][N_BANDS] {};  // corrélation normalisée
    float panBuf [2][N_BANDS] {};  // position stéréo
    std::atomic<int> corrReadIdx { 0 };
    float corrAlpha { 0.f };       // coefficient EMA, calculé dans rebuildFilters()

    float bandBufDB[2][N_BANDS] {};
    // CREST : tranches de ~50 ms (somme des carrés, carré max), anneau de 30 s
    static constexpr int CREST_RING = 640;
    float crestChunkSum[CREST_RING][N_BANDS] {};
    float crestChunkMax[CREST_RING][N_BANDS] {};
    float crestAccSum[N_BANDS] {}, crestAccMax[N_BANDS] {};
    int   crestHead { 0 }, crestFilled { 0 }, crestCount { 0 }, crestChunkLen { 2400 }, crestBands { 0 };
    float crestRmsBuf[2][N_BANDS] {}, crestPkBuf[2][N_BANDS] {};
    std::atomic<int> crestReadIdx { 0 };
    void  pushCrestChunk(int nBands);
    float sideBufDB[2][N_BANDS] {};
    std::atomic<int> bandReadIdx { 0 };
    std::atomic<int> sideReadIdx { 0 };

    // ── PSD : FFT temps réel + moyennage façon Welch ──────────────────────
    // NB : nécessite le module juce_dsp dans le projet Projucer.
    juce::dsp::FFT psdFFT { PSD_FFT_ORDER };
    juce::dsp::WindowingFunction<float> psdWindowFn { (size_t)PSD_FFT_SIZE, juce::dsp::WindowingFunction<float>::hann };
    static constexpr int PSD_HOP = PSD_FFT_SIZE/4;   // 75% de recouvrement
    float psdRing[PSD_FFT_SIZE] {};
    int   psdRingWrite  { 0 };
    int   psdSamplesAcc { 0 };
    float psdFFTBuf[2*PSD_FFT_SIZE] {};
    float psdAvgLin[PSD_NUM_BINS] {};     // puissance moyenne (EMA), domaine linéaire
    float psdAlpha { 0.f }, psdAlphaFast { 0.f };   // lissage normal / retombée rapide (son coupé)
    float psdBuf[2][PSD_NUM_BINS] {};
    std::atomic<int> psdReadIdx { 0 };
    // historique daté (getPSDAt) : PSD_HIST trames, écrites par le thread audio
    static constexpr int PSD_HIST = 16;
    float  psdHist[PSD_HIST][PSD_NUM_BINS] {};
    std::atomic<double> psdHistMs[PSD_HIST] {};
    std::atomic<juce::int64> psdHistSeq[PSD_HIST] {};   // numéro de trame (contrôle de réécriture)
    std::atomic<juce::int64> psdHistCount { 0 };
    juce::int64 psdSampleClock { 0 };       // échantillons reçus depuis le début (thread audio)
    double psdClockOffsetMs { 0.0 };         // heure murale - heure audio, lissée
    double psdClockSr { 0.0 };
    double psdFrameMs { 0.0 };               // heure de la trame en cours de calcul
    void  computePSDFrame();
    // Stereogram : calcul seulement si le module a lu dans la dernière seconde
    std::atomic<double> stereoUseMs { 0.0 };
    float stRingL[PSD_FFT_SIZE] {}, stRingR[PSD_FFT_SIZE] {};
    float stFFTL[2*PSD_FFT_SIZE] {}, stFFTR[2*PSD_FFT_SIZE] {};
    float stAvg[STEREO_BINS] {};
    float stHist[PSD_HIST][STEREO_BINS] {};
    std::atomic<double> stHistMs[PSD_HIST] {};
    std::atomic<juce::int64> stHistSeq[PSD_HIST] {};
    std::atomic<juce::int64> stHistCount { 0 };
    void  computeStereoFrame();

    float runPeakL  { 0.f }, runPeakR  { 0.f };
    float vuRmsAccL { 0.f }, vuRmsAccR { 0.f };
    float vuHoldL   { 0.f }, vuHoldR   { 0.f };
    int   vuHoldFrameL { 0 }, vuHoldFrameR { 0 };
    float tpL { 0.f }, tpR { 0.f };

    // Vrai true peak ITU-R BS.1770-4 (annexe 2) : interpolation x4 par filtre
    // polyphase 48 coefficients (4 phases x 12), max des valeurs absolues —
    // détecte les crêtes inter-échantillons que la crête échantillon ignore.
    struct TruePeakDetector {
        float hist[24] {};   // fenêtre de 12 échantillons, doublée (pas de modulo)
        int   pos { 0 };
        void  reset() { std::fill(std::begin(hist), std::end(hist), 0.f); pos = 0; }
        float process(float x) noexcept;
    };
    TruePeakDetector tpDetL, tpDetR;
    std::atomic<bool> tpOverL { false }, tpOverR { false };

    static constexpr int   VU_HOLD_SAMPLES    = 24000;
    static constexpr float TP_DECAY           = 0.99998f;
    static constexpr float RELEASE_ALPHA      = 0.9990f;
    static constexpr int   UPDATE_INTERVAL    = 64;
    static constexpr int   VU_EXPORT_INTERVAL = 128;

    float rmsCoeff    { 0.f };
    float holdRelease { 0.f };

    // ── Loudness LUFS (ITU-R BS.1770-4 / EBU R128) ─────────────────────────
    // Filtres de pondération K — étage 1 (shelf HF) puis étage 2 (passe-haut "RLB")
    BandFilter kPreL, kPreR;
    BandFilter kRlbL, kRlbR;
    float kBlockSumL { 0.f }, kBlockSumR { 0.f };   // somme des carrés K-pondérés du bloc courant

    // Fenêtres glissantes momentanée (400ms) et court-terme (3000ms), en nombre
    // de blocs VU_EXPORT_INTERVAL — le nombre de blocs actifs est recalculé dans
    // prepareToPlay() selon le sample rate réel (tableaux dimensionnés au max).
    static constexpr int MOM_FRAMES_MAX = 700;   // couvre jusqu'à ~192kHz
    static constexpr int ST_FRAMES_MAX  = 5000;
    float momBuf[MOM_FRAMES_MAX] {};   // puissance stéréo linéaire (z_L+z_R) par bloc
    float stBuf [ST_FRAMES_MAX]  {};
    int   momFramesActive { 24 }, stFramesActive { 180 };
    int   momHead { 0 }, stHead { 0 };
    float momSum  { 0.f }, stSum { 0.f };

    // Histogrammes de gating (BS.1770-4 §intégré / EBU Tech 3342 §LRA)
    // Bins de 0.1 LU de -70 à +5 LUFS
    static constexpr int   GATE_BINS     = 750;
    static constexpr float GATE_MIN_LUFS = -70.f;
    static constexpr float GATE_BIN_W    = 0.1f;
    float integHist[GATE_BINS] {};   // blocs de 100ms (= valeur momentanée échantillonnée)
    float lraHist  [GATE_BINS] {};   // blocs de 1s    (= valeur court-terme échantillonnée)
    int   integBlockSamples { 4800 }, integBlockCounter { 0 };
    int   lraBlockSamples   { 48000 },lraBlockCounter   { 0 };
    float integratedLufs { -120.f };
    float lraValue        { 0.f };

    void  designKWeighting(float fs);
    void  addGateBlock(float* hist, float lufs);
    float gateMeanLUFS(const float* hist, float thresholdLUFS) const;
    float gatePercentileLUFS(const float* hist, float thresholdLUFS, float fraction) const;
    void  recomputeIntegrated();
    void  recomputeLRA();

    mutable juce::SpinLock vuLock;
    VuData       vuExport;
    LoudnessData loudExport;

    double       currentSampleRate { 44100.0 };
    int          numActiveBands    { N_BANDS_31 };
    int          bandMode          { N_BANDS_31 };
    AnalysisMode analysisMode      { AnalysisMode::Stereo };

    int   updateCounter   { 0 };
    int   vuExportCounter { 0 };
    int   decimCounter    { 0 };
    float decimAccA       { 0.f };
    float decimAccS       { 0.f };

    void rebuildFilters();
    void updateLevels();
    void updateVuExport();

    // ── Oscilloscope ─────────────────────────────────────────────────────
    ScopeData scopeBuf;
    std::atomic<juce::uint64> scopeTotal { 0 };   // échantillons écrits depuis prepareToPlay, publié après l'écriture (sans verrou)

    // ── Vectorscope ──────────────────────────────────────────────────────
    mutable juce::SpinLock vectorLock;
    VectorPoint vectorBuf[VECTOR_SIZE] {};
    int         vectorWrite { 0 };
    int         vectorCount { 0 };
    juce::uint64 vectorTotal { 0 };   // points écrits depuis le prepare

    // ── Vectorscope multi-bande ────────────────────────────────────────────
    XoverFilter mbLowL, mbLowR, mbHighL, mbHighR;
    XoverFilter mbMidHpL, mbMidHpR, mbMidLpL, mbMidLpR;
    mutable juce::SpinLock mbVectorLock;
    VectorPoint mbVectorBuf[3][MB_VECTOR_SIZE] {};
    int         mbVectorWrite[3] {};
    int         mbVectorCount[3] {};

    // ── Transitoires ─────────────────────────────────────────────────────


    ScopeHost& scopeHostR;
    juce::AudioBuffer<float> scratch;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MerlinHost)
};
