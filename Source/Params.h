#pragma once
#include <JuceHeader.h>

// Parametres d'Axone : identifiants, plages, et liste des cibles de modulation.
namespace Params
{
    // Filtre FORMANT : la COUPURE decale les trois formants sur toute sa course
    // (20 Hz -> x0,08, 1 kHz -> x1, 20 kHz -> x7). Avant : bloque entre 250 Hz et 4 kHz.
    inline float formantShift (float cutHz) { return juce::jlimit (0.05f, 8.0f, std::pow (cutHz / 1000.0f, 0.65f)); }

    constexpr int kNumEnvs = 4, kNumLfos = 4, kNumMacros = 10;   // 1.1.46 : 4 ENV + 4 LFO (avant 3 + 3)
    constexpr int kLegacyEnvs = 3, kLegacyLfos = 3;
    // numero de source d'un fichier d'avant la 1.1.46 (3 ENV, 3 LFO) -> numero actuel
    inline int migrateSource (int s)
    {
        if (s < kLegacyEnvs) return s;
        if (s < kLegacyEnvs + kLegacyLfos) return s - kLegacyEnvs + kNumEnvs;
        return s - kLegacyEnvs - kLegacyLfos + kNumEnvs + kNumLfos;
    }
    // sources de modulation : ENV 1..3, LFO 1..3, macros 1..8
    constexpr int kNumSources = kNumEnvs + kNumLfos + kNumMacros;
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
