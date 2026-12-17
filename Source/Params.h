#pragma once
#include <JuceHeader.h>

// Parametres d'Axone : identifiants, plages, et liste des cibles de modulation.
namespace Params
{
    // Filtre FORMANT : la COUPURE decale les trois formants sur toute sa course
    // (20 Hz -> x0,08, 1 kHz -> x1, 20 kHz -> x7). Avant : bloque entre 250 Hz et 4 kHz.
    inline float formantShift (float cutHz) { return juce::jlimit (0.05f, 8.0f, std::pow (cutHz / 1000.0f, 0.65f)); }

    // 1.1.82 : une macro dont le nom suit celui choisi dans Axone (l'hote - Ableton... - l'affiche au lieu de "Macro n")
    class MacroParam : public juce::AudioParameterFloat
    {
    public:
        using juce::AudioParameterFloat::AudioParameterFloat;
        std::function<juce::String()> nameFn;
        juce::String getName (int maximumStringLength) const override
        {
            if (nameFn)
            {
                const auto n = nameFn();
                if (n.isNotEmpty()) return n.substring (0, juce::jmax (1, maximumStringLength));
            }
            return juce::AudioParameterFloat::getName (maximumStringLength);
        }
    };

    constexpr int kNumEnvs = 4, kNumLfos = 6, kNumMacros = 10;   // 1.1.46 : 4 ENV + 4 LFO (avant 3 + 3) ; 1.1.82 : 6 LFO
    constexpr int kLegacyEnvs = 3, kLegacyLfos = 3;
    constexpr int kLfos46 = 4;   // nombre de LFO de la 1.1.46 a la 1.1.81 : leurs parametres et cibles gardent leur place
    constexpr int kSrcVersion = 3;   // numerotation des sources enregistrees (srcv) : 1 = 3+3, 2 = 4+4, 3 = 4 ENV + 6 LFO
    // numero de source d'un fichier de version srcv (1 : 3 ENV + 3 LFO, 2 : 4 + 4) -> numero actuel
    inline int migrateSource (int s, int srcv)
    {
        if (srcv < 2)   // avant 1.1.46 : 3 ENV + 3 LFO -> 4 ENV + 4 LFO
        {
            if (s < kLegacyEnvs) return s;
            if (s < kLegacyEnvs + kLegacyLfos) return s - kLegacyEnvs + kNumEnvs;
            return s - kLegacyEnvs - kLegacyLfos + kNumEnvs + kNumLfos;
        }
        if (srcv < 3 && s >= kNumEnvs + kLfos46) return s + (kNumLfos - kLfos46);   // avant 1.1.82 : les macros suivaient 4 LFO
        return s;
    }
    // sources de modulation : ENV 1..3, LFO 1..3, macros 1..8
    constexpr int kNumSources = kNumEnvs + kNumLfos + kNumMacros;
    // 1.1.87 : Arpegiateur. Gammes (nom + intervalles en demi-tons depuis la tonique) ; les pas sont des degres de la gamme.
    struct ArpScale { const char* name; std::vector<int> steps; };
    const std::vector<ArpScale>& arpScales();
    constexpr int kArpSteps = 16, kArpRows = 10;   // 16 pas, 10 lignes (degres) dans la grille
    // 1.1.89 : styles d'arpeges tout prets : reglent la grille, les velocites, la gamme, la vitesse, le sens, la longueur,
    // la duree et le swing d'un coup (la tonique et le tempo restent a l'utilisateur). steps : ligne de la grille, -1 : silence ;
    // acc : velocite des 4 temps du pas, repetee sur les 16 pas.
    struct ArpStyle { const char* name; int scale, rate, dir, len; float gate, swing; int steps[16]; float acc[4]; };
    const std::vector<ArpStyle>& arpStyles();
    inline int arpSemis (const ArpScale& s, int row) { const int n = (int) s.steps.size(); return s.steps[(size_t) (row % n)] + 12 * (row / n); }
    const juce::StringArray& filterTypeNames();
    const std::vector<int>& filterTypeMenuOrder();   // 1.1.56 : ordre du menu (index des types)
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Cibles modulables (ordre fixe : l'indice sert dans la matrice).
    const juce::StringArray& modTargets();
    int modTargetIndex (const juce::String& paramId);   // -1 si non modulable
    // 1.1.44 : valeur tapee au clavier -> valeur du parametre, dans les unites affichees
    // (%, dB, Hz / kHz, ms / s, degres, ct, st, G / C / D, nom d'un choix). Faux si illisible.
    bool valueFromTyped (juce::RangedAudioParameter& prm, const juce::String& id, const juce::String& typed, float& plain);

    // Reglages d'une table (ordre des molettes) : la table 2 a les memes, suffixes "2".
    // LINK (1.1.29) : o1_link allume, o1_lkmask = reglages lies (bit i = tableParam (i)) ;
    // un reglage lie : la table 2 prend celui de la table 1 (valeur et modulations).
    constexpr int kTableParams = 8;
    inline const char* tableParam (int i)
    {
        static const char* const t[kTableParams] { "pos", "bend", "phase", "oct", "semi", "fine", "pan", "level" };
        return t[juce::jlimit (0, kTableParams - 1, i)];
    }
    constexpr int kDefaultLinkMask = 0xFE;   // tout sauf la position (comme avant 1.1.29)

    // Parametres bipolaires (0 au centre) : la molette part du milieu.
    bool isBipolar (const juce::String& paramId);

    // Nom court affiche (cibles de modulation, infobulles).
    juce::String displayName (const juce::String& paramId);

    // Divisions de tempo des LFO, en temps (noires).
    const juce::StringArray& lfoDivNames();
    double lfoDivBeats (int index);
}

// Texte UTF-8 ecrit en sequences \x.. (sources ASCII).
inline juce::String U8 (const char* s) { return juce::String::fromUTF8 (s); }
