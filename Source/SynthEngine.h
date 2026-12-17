#pragma once
#include <JuceHeader.h>
#include "Wavetable.h"
#include "Params.h"
#include <atomic>
#include <array>

// Moteur d'Axone : 16 voix, 2 oscillateurs table d'onde + bruit par voix,
// unisson jusqu'a 16 voix avec graves mono (crossover Linkwitz-Riley sur le
// bus : l'oscillateur central passe en bas, l'unisson en haut), glide,
// filtre par voix (SVF, MOG a echelle, formants), 3 enveloppes par voix,
// 3 LFO globaux, 8 macros, matrice de modulation sur tous les reglages.
class SynthEngine
{
public:
    static constexpr int kVoices = 16;   // 1.1.70 : 8 auparavant (notes coupees avec de gros accords)
    static constexpr int kMaxUni = 16;
    static constexpr int kSlots = 96;
    static constexpr int kChunk = 32;
    static constexpr int kMaxTargets = 832;   // 1.1.70 : + nouvelles pedales ; 1.1.62 : + copies des effets   // 1.1.58 : + reglages du multi-effet
    // sources : 0..2 ENV, 3..5 LFO, 6..13 macros
    static constexpr int srcEnv0 = 0, srcLfo0 = Params::kNumEnvs, srcMacro0 = Params::kNumEnvs + Params::kNumLfos;

    struct ModSlot
    {
        std::atomic<int> src { -1 };
        std::atomic<int> target { -1 };
        std::atomic<float> amt { 0.0f };
        std::atomic<bool> bip { false };   // bipolaire : autour de la valeur du bouton (LFO par defaut)
        std::atomic<float> fade { 1.0f };  // 1.1.82 : montee de l'assignation a la creation du cable (plus de clic)
    };
    std::array<ModSlot, kSlots> slots;
    // 1.1.82 : un cable retire finit sa course en fondu (fantome) au lieu de couper net ; file ecrite par
    // l'interface, videe par le fil audio
    struct Ghost { int src = -1, target = -1; float amt = 0.0f, fade = 0.0f; bool bip = false; };
    void pushGhost (int src, int target, float amt, bool bip, float fade) noexcept
    {
        int a, b, c, d;
        ghostFifo.prepareToWrite (1, a, b, c, d);
        if (b > 0) { ghostQ[(size_t) a] = { src, target, amt, fade, bip }; ghostFifo.finishedWrite (1); }
    }

    explicit SynthEngine (juce::AudioProcessorValueTreeState& s);

    void prepare (double sampleRate, int maxBlock);
    // 1.1.75 : routage libre. Bus de chaque source (0 osc1, 1 osc2, 2 sub, 3 noise, 4 F1, 5 F2) ;
    // le bus 0 sort dans le tampon de l'hote, les bus 1.. dans busOutL / busOutR. bib0 : graves mono sur le bus 0.
    struct BusMap { int nBus = 1; juce::int8 srcBus[6] {}; bool bib0 = true; };
    BusMap busMap;
    static constexpr int kMaxBus = 6;
    float* busOutL[kMaxBus] {};
    float* busOutR[kMaxBus] {};
    float bandCut() const noexcept { return cutSmoothed; }
    bool monoLowsOn() const noexcept { return uMono != nullptr && uMono->load() > 0.5f; }
    // pos : position de l'hote lue une seule fois par bloc par le processeur (Lot 3), nullptr si aucune
    void render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, const juce::AudioPlayHead::PositionInfo* pos);
    void allNotesOff();
    void panic() noexcept;   // 1.1.80 : vide toutes les memoires apres une valeur aberrante

    // tables : 0 = OSC 1 table 1, 1 = OSC 2 table 1, 2 = OSC 1 table 2, 3 = OSC 2 table 2
    std::atomic<Wavetable*> table[4] { nullptr, nullptr, nullptr, nullptr };

    // affichage (derniere voix jouee)
    std::atomic<float> dispPos[2] { 0.0f, 0.0f }, dispBend[2] { 0.0f, 0.0f }, dispPos2[2] { 0.0f, 0.0f }, dispMorph[2] { 0.0f, 0.0f }, dispBend2[2] { 0.0f, 0.0f };

    // LINK : reglage i (Params::tableParam) de la table 2 lie a celui de la table 1
    bool linked (int o, int item) const noexcept
    {
        return linkOn[o]->load (std::memory_order_relaxed) > 0.5f && ((juce::roundToInt (lkMask[o]->load (std::memory_order_relaxed)) >> item) & 1) != 0;
    }
    // valeur jouee d'un reglage de table (1.1.30) : chaque table a sa valeur ; lie, les
    // modulations des deux molettes s'appliquent aux deux tables (chacune autour de la sienne)
    float tableValue (int o, int item, int tab, const float* mods) const noexcept
    {
        const int own = tab == 0 ? tg.t1[o][item] : tg.t2[o][item];
        const int other = tab == 0 ? tg.t2[o][item] : tg.t1[o][item];
        const float add = mods[own] + (linked (o, item) ? mods[other] : 0.0f);
        const float v = juce::jlimit (0.0f, 1.0f, targets[(size_t) own]->getValue() + add);
        return targets[(size_t) own]->convertFrom0to1 (v);
    }
    float previewTable (int o, int item, int tab) const noexcept;   // sans note : macros et LFO
    std::atomic<float> lfoOut[Params::kNumLfos] {}, lfoDisp[Params::kNumLfos] {};
    std::atomic<int> activeVoices { 0 };
    // 1.1.58 : modulations globales a la fin du bloc (macros, LFO, enveloppes de la derniere voix),
    // lues par le multi-effet (meme fil audio, juste apres render)
    float blockMods[kMaxTargets] {};
    std::atomic<float> wheelDisp { 0.0f };   // molette de pitch du clavier, en demi-tons (affichage)
    std::atomic<float> tuneA4 { 440.0f };   // Options > Accordage
    // prise de l'oscilloscope (vue patch) : 0 sortie, 1 osc 1, 2 osc 2, 3 sub, 4 noise, 5 filtre 1, 6 filtre 2
    std::atomic<int> scopeTap { 0 };
    std::vector<float> tapL, tapR;   // signal de la prise (taille du bloc)
    // vue UNISSON de l'oscilloscope : chaque voix d'unisson de la derniere note
    // jouee (ligne kMaxUni = oscillateur central), anneau de kUniRing echantillons
    static constexpr int kUniRing = 8192;
    std::atomic<bool> uniScope { false };
    std::vector<float> uniRing = std::vector<float> ((size_t) (kMaxUni + 1) * kUniRing, 0.0f);
    std::atomic<juce::uint32> uniW { 0 };
    std::atomic<int> uniCount { 0 }, uniOsc { 0 };   // voix captees (0 : aucune note), oscillateur

private:
    struct Env
    {
        enum State { Idle, Att, Dec, Sus, Rel };
        State st = Idle;
        float v = 0.0f, aInc = 1.0f, dCoef = 0.9f, sLvl = 1.0f, rCoef = 0.9f;
        void set (float aMs, float dMs, float s, float rMs, double sr) noexcept;
        void noteOn() noexcept  { st = Att; }
        void noteOff() noexcept { if (st != Idle) st = Rel; }
        float next() noexcept;
    };

    struct Voice
    {
        int note = -1;
        bool gate = false, sustained = false;
        float vel = 1.0f;
        juce::uint32 age = 0;
        double pitch = 60.0, target = 60.0;
        Env env[Params::kNumEnvs];
        double ph[2][kMaxUni + 1] {};   // [kMaxUni] = oscillateur central
        double ph2[2][kMaxUni + 1] {};  // table 2 quand sa hauteur differe (LINK coupe sur octave / demi-ton / fin)
        struct FiltState { float s[3][8] {}; float cut = 0.0f, res = 0.0f; bool fresh = true; };
        FiltState flt[2];                 // filtres 1 et 2 : etats (mono, L, R)
        double subPh = 0.0;
        int fadeOut = 0, fadeIn = 0;   // 1.1.79 : Retrig d'une voix qui sonne encore : fondu, phases remises, fondu
        float noiseLp[2] {};              // couleur du bruit
        juce::uint32 noiseSeed = 1;
        struct OscState { float fp = 0, k = 1, ph = 0, lvl = 0, lev = 0, fp2 = 0, mo = 0, k2 = 1, phB = 0, lvl2 = 0, lev2 = 0; double offSm = 0; float dr = 0, dT = 0; double dLeft = 0; bool fresh = true; const Wavetable* tbl = nullptr; const Wavetable* tbl2 = nullptr;
                          float ugl[kMaxUni] {}, ugr[kMaxUni] {}, umx = 0.0f; int uN = 1; bool uFade = false; };   // 1.1.82 : gains d'unisson du dernier bloc (fondu quand le nombre de voix change)
        OscState os[2];
        bool active() const noexcept { return env[0].st != Env::Idle; }
    };

    struct Lfo
    {
        double ph = 0.0, total = 0.0;
        float held = 0.0f, out = 0.0f;
        bool restart = false;    // retrig : repart de zero a la prochaine note
        // 1.1.62 : DERIVE (LFO libre) : bruit lent et doux qui fait fluctuer la vitesse
        float dn = 0.0f, dTarget = 0.0f;
        double dLeft = 0.0;
    };

    // indices des cibles (dans Params::modTargets)
    struct Targets
    {
        int pos[2], pos2[2], morph[2], bend[2], phase[2], level[2], oct[2], semi[2], fine[2], pan[2], send1[2], send2[2], sendOut[2];
        int t1[2][Params::kTableParams], t2[2][Params::kTableParams];   // reglages de la table 1 / de la table 2
        int sLevel, sPan, sSend1, sSend2, nSend1, nSend2, sOut, nOut, f1Out, f2Out, f1f2, f2f1;
        int nLevel, nColor, nWidth, uVoices, uDetune, uWidth, uCut, uMix, uPhase;
        int fCut[2], fRes[2], fDrive[2], fKey[2], fVowel[2];
        int env[Params::kNumEnvs][4];
        int lfoRate[Params::kNumLfos], lfoDepth[Params::kNumLfos], lfoPhase[Params::kNumLfos], lfoSmooth[Params::kNumLfos], lfoDivT[Params::kNumLfos];
        int lfoDrift[Params::kNumLfos];
        int master, pitch;
    } tg {};

    void noteOn (int note, float vel);
    void noteOff (int note);
    void renderChunk (float* L, float* R, int n, double ppq, bool playing, double bpm, float* tL, float* tR);
    float modNorm (int target, const float* mods) const noexcept;
public:
    // valeur d'un reglage avec les modulations globales (macros, LFO), sans note : pour l'affichage
    float previewValue (int target) const noexcept;
    // Lot 2 (audit) : les memes valeurs, mais les modulations calculees une seule fois par tic
    // de l'interface (avant : une fois par molette). previewFrom (t, m) == previewValue (t).
    void previewMods (float* mods) const noexcept { sumMods (mods, nullptr); }
    float previewFrom (int target, const float* mods) const noexcept { return modNorm (target, mods); }
    // 1.1.88 : valeur du reglage avec la seule modulation d'une assignation (bille de la pastille choisie) ; affichage seulement
    float previewSlot (int slot) const noexcept;
private:
    float sourceValue (int src, const Voice* v) const noexcept;
    void sumMods (float* mods, const Voice* v, bool withGhosts = false) const noexcept;
    void tickModFades (int n) noexcept;   // fil audio : montee des cables neufs, fondu des fantomes
    juce::AbstractFifo ghostFifo { 32 };
    std::array<Ghost, 32> ghostQ;
    std::array<Ghost, 16> ghosts;
    double modFadeStep = 0.01;

    juce::AudioProcessorValueTreeState& apvts;
    double sr = 48000.0;
    std::array<Voice, kVoices> voices;
    std::array<Lfo, Params::kNumLfos> lfos;
    Voice* lastVoice = nullptr;
    // mode MONO : une seule voix ; les notes tenues sont gardees pour revenir
    // a la precedente quand on relache la derniere (thread audio seulement)
    std::array<int, 128> monoStack {};
    int monoCount = 0;
    std::atomic<float>* monoP = nullptr;
    juce::uint32 ageCounter = 0;
    juce::Random rng { 0x5eed };
    juce::Random rngNew { 0x5eee };   // 1.1.46 : LFO ajoutes (le hasard des LFO 1-3 et de l'unisson reste le meme)
    bool sustainPedal = false;
    float wheelSemis = 0.0f;
    // 1.1.62 : PITCH general lisse (la molette avance par demi-tons, le son glisse)
    double pitchSm = 0.0;
    juce::Random driftRng { 0x5eed };
    juce::Random anaRng { 0xa7a10 };   // 1.1.63 : derive des oscillateurs analogiques   // DERIVE des LFO : son propre tirage (les autres hasards ne bougent pas)
    bool pitchSmInit = false;
    static constexpr double kPitchSlew = 60.0;   // demi-tons par seconde
    double samplePos = 0.0;

    juce::dsp::LinkwitzRileyFilter<float> lpMono, hpWide;
    float cutSmoothed = 120.0f, masterPrev = 0.5f;
    juce::HeapBlock<float> monoBus, wideL, wideR;
    juce::HeapBlock<float> extraBus;               // bus 1..5 : (stereo gauche, droite) x kChunk
    std::vector<float> busStore;                   // sorties des bus 1..5 (bloc entier)
    int chunkOff = 0, busCap = 0;
    float monoMix = -1.0f;   // 1.1.80 : part des graves mono (fondu a l'allumage / extinction) ; -1 : premier bloc
    bool monoWasOn = true;   // 1.1.75 : canal mono des filtres calcule seulement pour les graves mono
    juce::HeapBlock<float> monoR;   // sortie mono : canal droit de travail, prepare (Lot 3)
    int monoRSize = 0;

    std::atomic<float>* oscOn[2] {};
    std::atomic<float>* linkOn[2] {};
    std::atomic<float>* lkMask[2] {};
    std::atomic<float>* nOn = nullptr;
    std::atomic<float>* uMono = nullptr;
    std::atomic<float>* uRetrig = nullptr;
    void restartPhases (Voice& v) noexcept;
    int fadeLength() const noexcept { return juce::jmax (1, (int) (sr * 0.002)); }   // 2 ms
    std::atomic<float>* gLegato = nullptr; std::atomic<float>* gOn = nullptr; std::atomic<float>* gTime = nullptr;
    std::atomic<float>* sOn = nullptr; std::atomic<float>* sShape = nullptr; std::atomic<float>* sOct = nullptr;
    std::atomic<float>* uOn = nullptr; std::atomic<float>* uOsc[2] {}; std::atomic<float>* fRoute = nullptr;
    std::atomic<float>* lfoSync[Params::kNumLfos] {}; std::atomic<float>* lfoDiv[Params::kNumLfos] {};
    std::atomic<float>* lfoShape[Params::kNumLfos] {}; std::atomic<float>* lfoRetrig[Params::kNumLfos] {}; std::atomic<float>* lfoOn[Params::kNumLfos] {};
    std::atomic<float>* macro[Params::kNumMacros] {};
    std::atomic<float>* bendRange = nullptr;
    std::atomic<float>* fOnP[2] {}; std::atomic<float>* fTypeP[2] {};
    std::vector<juce::RangedAudioParameter*> targets;
    int numTargets = 0;
};
