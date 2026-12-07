#pragma once
#include <JuceHeader.h>

// Wavecheck : plugin VST3 (la source est la piste) et appli autonome depuis la
// 1.0.4 (la source est l'entrée de la carte son, réglée par Options en haut de
// la fenêtre). Les mêmes sources servent aux deux.
namespace AppMode
{
    constexpr bool isPlugin = true;   // (OptionsUi de Merlin) : rien de propre à l'appli dans Wavecheck
}

// Étiquette de version : affichée après le numéro (Options) et envoyée au
// serveur de licence comme plugin_version. Le numéro du .jucer reste purement
// numérique. Chaîne vide = version finale.
#define WAVECHECK_BUILD_LABEL "beta"

inline juce::String appVersionLabel()
{
    const juce::String number (ProjectInfo::versionString), label (WAVECHECK_BUILD_LABEL);
    return label.isEmpty() ? number : number + " " + label;
}

// Nom affiché. Les textes repris de Merlin gardent leur clé de traduction
// (« Merlin α ») : on remplace le nom après la traduction.
inline juce::String appName() { return "Axone"; }
inline juce::String withAppName (juce::String s)
{
    return s.replace (juce::String (juce::CharPointer_UTF8 ("Merlin \xce\xb1")), appName())
            .replace ("Merlin", appName());
}
