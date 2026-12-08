#include "Params.h"
#include "FxDsp.h"

namespace
{
    using APF = juce::AudioParameterFloat;
    using API = juce::AudioParameterInt;
    using APB = juce::AudioParameterBool;
    using APC = juce::AudioParameterChoice;
    using Attr = juce::AudioParameterFloatAttributes;

    juce::NormalisableRange<float> skewed (float lo, float hi, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }

    Attr fmt (std::function<juce::String (float)> f)
    {
        return Attr().withStringFromValueFunction ([f] (float v, int) { return f (v); });
    }

    juce::String pct (float v)     { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
    juce::String signedPct (float v)
    {
        const int p = juce::roundToInt (v * 100.0f);
        return (p > 0 ? "+" : p < 0 ? U8 ("\xe2\x88\x92") : "") + juce::String (std::abs (p)) + " %";
    }
    juce::String ms (float v)
    {
        if (v >= 1000.0f) return juce::String (v / 1000.0f, 2).replaceCharacter ('.', ',') + " s";
        return juce::String (juce::roundToInt (v)) + " ms";
    }
    juce::String hz (float v)
    {
        if (v < 1.0f) return juce::String (v, 2).replaceCharacter ('.', ',') + " Hz";
        if (v < 10.0f) return juce::String (v, 1).replaceCharacter ('.', ',') + " Hz";
        return juce::String (juce::roundToInt (v)) + " Hz";
    }
    juce::String db (float gain)
    {
        if (gain <= 0.0001f) return U8 ("\xe2\x88\x92\xe2\x88\x9e");
        const float d = juce::Decibels::gainToDecibels (gain);
        return (d < -0.05f ? U8 ("\xe2\x88\x92") : d > 0.05f ? juce::String ("+") : juce::String()) + juce::String (std::abs (d), 1).replaceCharacter ('.', ',') + " dB";
    }
    juce::String cents (float v)
    {
        const int c = juce::roundToInt (v);
        return (c > 0 ? "+" : c < 0 ? U8 ("\xe2\x88\x92") : "") + juce::String (std::abs (c)) + " ct";
    }
    juce::String panText (float v)
    {
        const int p = juce::roundToInt (v * 100.0f);
        return p == 0 ? juce::String ("C") : (p < 0 ? "G " : "D ") + juce::String (std::abs (p));
    }
    juce::String deg (float v) { return juce::String (juce::roundToInt (v * 360.0f)) + U8 ("\xc2\xb0"); }
    juce::String semis (float v)   // 1.1.35 : toujours 2 chiffres apres la virgule
    {
        const float a = std::abs (v);
        return (v > 0.004f ? "+" : v < -0.004f ? U8 ("\xe2\x88\x92") : "") + juce::String (a, 2).replaceCharacter ('.', ',') + " st";
    }

    void addOsc (juce::AudioProcessorValueTreeState::ParameterLayout& l, int n)
    {
        const juce::String p = "o" + juce::String (n) + "_";
        const juce::String nm = "Osc " + juce::String (n) + " ";
        l.add (std::make_unique<APB> (juce::ParameterID { p + "on", 1 }, nm + "On", n == 1));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "pos", 1 }, nm + "Position", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        // deuxieme table : sa position, et le fondu de la table 1 vers la table 2
        l.add (std::make_unique<APF> (juce::ParameterID { p + "pos2", 1 }, nm + "Position table 2", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "morph", 1 }, nm + "Morph", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "bend", 1 }, nm + "Bend", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (signedPct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "phase", 1 }, nm + "Phase", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (deg)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "level", 1 }, nm + "Niveau", juce::NormalisableRange<float> (0.0f, 1.0f), 0.75f, fmt (db)));
        l.add (std::make_unique<API> (juce::ParameterID { p + "oct", 1 }, nm + "Octave", -3, 3, 0));
        l.add (std::make_unique<API> (juce::ParameterID { p + "semi", 1 }, nm + "Demi-ton", -12, 12, 0));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "fine", 1 }, nm + "Fin", juce::NormalisableRange<float> (-100.0f, 100.0f), 0.0f, fmt (cents)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "pan", 1 }, nm + "Pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (panText)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "f1", 1 }, nm + U8 ("\xe2\x86\x92 Filtre 1"), juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "f2", 1 }, nm + U8 ("\xe2\x86\x92 Filtre 2"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "out", 1 }, nm + U8 ("\xe2\x86\x92 Sortie"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
    }

    // filtre 2 (le filtre 1 garde ses identifiants f_*)
    void addFilter (juce::AudioProcessorValueTreeState::ParameterLayout& l, int n, bool on)
    {
        const juce::String p = "f" + juce::String (n) + "_";
        const juce::String nm = "Filtre " + juce::String (n) + " ";
        l.add (std::make_unique<APB> (juce::ParameterID { p + "on", 1 }, nm + "On", on));
        l.add (std::make_unique<APC> (juce::ParameterID { p + "type", 1 }, nm + "Type", Params::filterTypeNames(), 6));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "cut", 1 }, nm + "Coupure", skewed (20.0f, 20000.0f, 1000.0f), 1000.0f, fmt (hz)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "res", 1 }, nm + U8 ("R\xc3\xa9sonance"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "drive", 1 }, nm + "Drive", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "key", 1 }, nm + "Suivi clavier", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "vowel", 1 }, nm + "Voyelle", juce::NormalisableRange<float> (0.0f, 1.0f), 0.25f, fmt (pct)));
    }

    void addEnv (juce::AudioProcessorValueTreeState::ParameterLayout& l, int n)
    {
        const juce::String p = "e" + juce::String (n) + "_";
        const juce::String nm = "Env " + juce::String (n) + " ";
        const bool amp = n == 1;
        l.add (std::make_unique<APF> (juce::ParameterID { p + "a", 1 }, nm + "Attaque", skewed (0.0f, 10000.0f, 400.0f), amp ? 25.0f : 5.0f, fmt (ms)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "d", 1 }, nm + U8 ("D\xc3\xa9" "clin"), skewed (1.0f, 10000.0f, 600.0f), amp ? 900.0f : 600.0f, fmt (ms)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "s", 1 }, nm + "Maintien", juce::NormalisableRange<float> (0.0f, 1.0f), amp ? 1.0f : 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "r", 1 }, nm + U8 ("Rel\xc3\xa2" "che"), skewed (1.0f, 10000.0f, 600.0f), amp ? 218.0f : 400.0f, fmt (ms)));
    }

    void addLfo (juce::AudioProcessorValueTreeState::ParameterLayout& l, int n)
    {
        const juce::String p = "l" + juce::String (n) + "_";
        const juce::String nm = "LFO " + juce::String (n) + " ";
        l.add (std::make_unique<APF> (juce::ParameterID { p + "rate", 1 }, nm + "Vitesse", skewed (0.01f, 30.0f, 2.0f), n == 1 ? 2.0f : n == 2 ? 0.5f : n == 3 ? 4.0f : 1.0f, fmt (hz)));
        l.add (std::make_unique<APB> (juce::ParameterID { p + "sync", 1 }, nm + "Sync", false));
        l.add (std::make_unique<APC> (juce::ParameterID { p + "div", 1 }, nm + "Division", Params::lfoDivNames(), 3));
        l.add (std::make_unique<APC> (juce::ParameterID { p + "shape", 1 }, nm + "Forme", juce::StringArray { "SIN", "TRI", "SAW", "SQR", "S&H" }, 0));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "depth", 1 }, nm + "Amplitude", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "phase", 1 }, nm + "Phase", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (deg)));
        l.add (std::make_unique<APF> (juce::ParameterID { p + "smooth", 1 }, nm + "Lissage", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APB> (juce::ParameterID { p + "retrig", 1 }, nm + "Retrig", false));
        l.add (std::make_unique<APB> (juce::ParameterID { p + "on", 1 }, nm + "On", true));
    }
}

namespace Params
{
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        addOsc (l, 1);
        addOsc (l, 2);

        // bruit (dans le filtre avec les oscillateurs)
        l.add (std::make_unique<APB> (juce::ParameterID { "n_on", 1 }, "Noise On", false));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_level", 1 }, "Noise Niveau", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, fmt (db)));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_color", 1 }, "Noise Couleur", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (signedPct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_width", 1 }, "Noise Largeur", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));

        l.add (std::make_unique<API> (juce::ParameterID { "u_voices", 1 }, "Unisson Voix", 1, 16, 1));
        l.add (std::make_unique<APF> (juce::ParameterID { "u_detune", 1 }, U8 ("Unisson D\xc3\xa9saccord"), juce::NormalisableRange<float> (0.0f, 100.0f), 18.0f, fmt (cents)));
        l.add (std::make_unique<APF> (juce::ParameterID { "u_width", 1 }, "Unisson Largeur", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "u_cut", 1 }, "Unisson Coupure", skewed (30.0f, 600.0f, 140.0f), 120.0f, fmt (hz)));
        l.add (std::make_unique<APF> (juce::ParameterID { "u_mix", 1 }, "Unisson Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "u_phase", 1 }, U8 ("Unisson Phase al\xc3\xa9" "atoire"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APB> (juce::ParameterID { "u_mono", 1 }, "Graves mono", true));

        l.add (std::make_unique<APB> (juce::ParameterID { "g_on", 1 }, "Glide On", false));
        l.add (std::make_unique<APF> (juce::ParameterID { "g_time", 1 }, "Glide", skewed (0.0f, 2000.0f, 200.0f), 120.0f, fmt (ms)));
        l.add (std::make_unique<APB> (juce::ParameterID { "g_legato", 1 }, "Glide legato", false));
        l.add (std::make_unique<APB> (juce::ParameterID { "mono", 1 }, "Mono", false));   // une seule note a la fois

        // sub : oscillateur simple pour les graves
        l.add (std::make_unique<APB> (juce::ParameterID { "s_on", 1 }, "Sub On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "s_shape", 1 }, "Sub Forme", juce::StringArray { "SIN", "SAW", "SQR", "TRI" }, 0));
        l.add (std::make_unique<API> (juce::ParameterID { "s_oct", 1 }, "Sub Octave", -2, 2, -1));   // 0 au milieu
        l.add (std::make_unique<APF> (juce::ParameterID { "s_pan", 1 }, "Sub Pan", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (panText)));
        l.add (std::make_unique<APF> (juce::ParameterID { "s_level", 1 }, "Sub Niveau", juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f, fmt (db)));
        l.add (std::make_unique<APF> (juce::ParameterID { "s_f1", 1 }, U8 ("Sub \xe2\x86\x92 Filtre 1"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "s_f2", 1 }, U8 ("Sub \xe2\x86\x92 Filtre 2"), juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_f1", 1 }, U8 ("Noise \xe2\x86\x92 Filtre 1"), juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_f2", 1 }, U8 ("Noise \xe2\x86\x92 Filtre 2"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "s_out", 1 }, U8 ("Sub \xe2\x86\x92 Sortie"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "n_out", 1 }, U8 ("Noise \xe2\x86\x92 Sortie"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f1_out", 1 }, U8 ("Filtre 1 \xe2\x86\x92 Sortie"), juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f2_out", 1 }, U8 ("Filtre 2 \xe2\x86\x92 Sortie"), juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f1_f2", 1 }, U8 ("Filtre 1 \xe2\x86\x92 Filtre 2"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f2_f1", 1 }, U8 ("Filtre 2 \xe2\x86\x92 Filtre 1"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APB> (juce::ParameterID { "u_on", 1 }, "Unisson On", true));
        l.add (std::make_unique<APB> (juce::ParameterID { "u_o1", 1 }, "Unisson Osc 1", true));
        l.add (std::make_unique<APB> (juce::ParameterID { "u_o2", 1 }, "Unisson Osc 2", true));
        l.add (std::make_unique<APC> (juce::ParameterID { "f_route", 1 }, "Filtres Routage", juce::StringArray { U8 ("Parall\xc3\xa8le"), U8 ("S\xc3\xa9rie") }, 0));
        addFilter (l, 2, false);

        l.add (std::make_unique<APB> (juce::ParameterID { "f_on", 1 }, "Filtre On", true));
        l.add (std::make_unique<APC> (juce::ParameterID { "f_type", 1 }, "Filtre Type", filterTypeNames(), 0));
        l.add (std::make_unique<APF> (juce::ParameterID { "f_cut", 1 }, "Filtre Coupure", skewed (20.0f, 20000.0f, 1000.0f), 12000.0f, fmt (hz)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f_res", 1 }, U8 ("Filtre R\xc3\xa9sonance"), juce::NormalisableRange<float> (0.0f, 1.0f), 0.1f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f_drive", 1 }, "Filtre Drive", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f_key", 1 }, "Filtre Suivi clavier", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));
        l.add (std::make_unique<APF> (juce::ParameterID { "f_vowel", 1 }, "Filtre Voyelle", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                       fmt ([] (float v) { static const char* n[] { "A", "E", "I", "O", "U" }; const float x = v * 4.0f; const int i = juce::jlimit (0, 4, juce::roundToInt (x)); return juce::String (n[i]) + (std::abs (x - (float) i) > 0.05f ? juce::String ("~") : juce::String()); })));

        for (int e = 1; e <= kLegacyEnvs; ++e) addEnv (l, e);
        for (int k = 1; k <= kLegacyLfos; ++k) addLfo (l, k);
        for (int m = 1; m <= kNumMacros; ++m)
            l.add (std::make_unique<APF> (juce::ParameterID { "m" + juce::String (m), 1 }, "Macro " + juce::String (m), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));

        {   // 1.1.31 : jusqu'a +6 dB (gain 2), aimante a 0 dB ; 0 dB au milieu de la course
            juce::NormalisableRange<float> mr (0.0f, 2.0f,
                [] (float lo, float hi, float v) { return lo + v * (hi - lo); },
                [] (float lo, float hi, float v) { return (v - lo) / (hi - lo); },
                [] (float lo, float hi, float v) { v = juce::jlimit (lo, hi, v); return std::abs (juce::Decibels::gainToDecibels (v, -100.0f)) < 0.45f ? 1.0f : v; });
            l.add (std::make_unique<APF> (juce::ParameterID { "master", 1 }, "Master", mr, 0.5f, fmt (db)));
        }
        // pitch general (comme Massive) : transpose tout, en demi-tons continus
        {   // 1.1.35 : aimante sur chaque demi-ton entier
            juce::NormalisableRange<float> pr (-36.0f, 36.0f,   // 1.1.58 : +-36 (avant +-24 ; la valeur enregistree est en demi-tons)
                [] (float lo, float hi, float v) { return lo + v * (hi - lo); },
                [] (float lo, float hi, float v) { return (v - lo) / (hi - lo); },
                [] (float lo, float hi, float v) { v = juce::jlimit (lo, hi, v); const float r = std::round (v); return std::abs (v - r) < 0.12f ? r : v; });
            l.add (std::make_unique<APF> (juce::ParameterID { "pitch", 1 }, "Pitch", pr, 0.0f, fmt (semis)));
        }
        l.add (std::make_unique<API> (juce::ParameterID { "bendrange", 1 }, "Pitch bend", 0, 24, 2));
        l.add (std::make_unique<APB> (juce::ParameterID { "sc_on", 1 }, "Soft clip", true));

        // ---- multi-effet (1.1.23) : tout eteint par defaut (les anciens sons ne changent pas)
        auto dbv = [] (float v) { return (v > 0.05f ? "+" : v < -0.05f ? U8 ("\xe2\x88\x92") : "") + juce::String (std::abs (v), 1).replaceCharacter ('.', ',') + " dB"; };
        auto qv  = [] (float v) { return juce::String (v, 2).replaceCharacter ('.', ','); };
        auto sec = [] (float v) { return juce::String (v, v < 1.0f ? 2 : 1).replaceCharacter ('.', ',') + " s"; };
        auto F = [&l] (const char* id, const char* name, juce::NormalisableRange<float> r, float def, Attr a)
        {
            l.add (std::make_unique<APF> (juce::ParameterID { id, 1 }, name, r, def, a));
        };
        // EQ 3 bandes
        l.add (std::make_unique<APB> (juce::ParameterID { "eq_on", 1 }, "EQ On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "eq_t1", 1 }, "EQ Grave type", juce::StringArray { "Shelf", "Cloche", "Coupe-bas" }, 0));
        F ("eq_f1", "EQ Grave freq", skewed (20.0f, 1000.0f, 120.0f), 110.0f, fmt (hz));
        F ("eq_g1", "EQ Grave gain", juce::NormalisableRange<float> (-18.0f, 18.0f), 0.0f, fmt (dbv));
        F ("eq_q1", "EQ Grave Q", skewed (0.3f, 10.0f, 1.0f), 0.71f, fmt (qv));
        F ("eq_f2", "EQ Medium freq", skewed (100.0f, 10000.0f, 1000.0f), 1000.0f, fmt (hz));
        F ("eq_g2", "EQ Medium gain", juce::NormalisableRange<float> (-18.0f, 18.0f), 0.0f, fmt (dbv));
        F ("eq_q2", "EQ Medium Q", skewed (0.3f, 10.0f, 1.0f), 1.2f, fmt (qv));
        l.add (std::make_unique<APC> (juce::ParameterID { "eq_t3", 1 }, "EQ Aigu type", juce::StringArray { "Shelf", "Cloche", "Coupe-haut" }, 0));
        F ("eq_f3", "EQ Aigu freq", skewed (1000.0f, 20000.0f, 5000.0f), 6500.0f, fmt (hz));
        F ("eq_g3", "EQ Aigu gain", juce::NormalisableRange<float> (-18.0f, 18.0f), 0.0f, fmt (dbv));
        F ("eq_q3", "EQ Aigu Q", skewed (0.3f, 10.0f, 1.0f), 0.71f, fmt (qv));
        F ("eq_out", "EQ Sortie", juce::NormalisableRange<float> (-12.0f, 12.0f), 0.0f, fmt (dbv));
        // Chorus
        l.add (std::make_unique<APB> (juce::ParameterID { "ch_on", 1 }, "Chorus On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "ch_voices", 1 }, "Chorus Voix", juce::StringArray { "2 voix", "3 voix", "4 voix" }, 1));
        F ("ch_rate", "Chorus Rate", skewed (0.05f, 5.0f, 0.6f), 0.6f, fmt (hz));
        F ("ch_depth", "Chorus Depth", juce::NormalisableRange<float> (0.0f, 1.0f), 0.45f, fmt (pct));
        F ("ch_delay", "Chorus Delay", skewed (2.0f, 30.0f, 9.0f), 9.0f, fmt (ms));
        F ("ch_spread", "Chorus Ecart", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, fmt (pct));
        F ("ch_fb", "Chorus Feedback", juce::NormalisableRange<float> (0.0f, 0.7f), 0.1f, fmt (pct));
        F ("ch_send", "Chorus Send", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        F ("ch_mix", "Chorus Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.4f, fmt (pct));
        F ("ch_low", "Chorus Low cut", skewed (20.0f, 500.0f, 150.0f), 150.0f, fmt (hz));
        // Delay stereo
        juce::StringArray notes;
        for (auto& nv : Fx::noteValues()) notes.add (nv.first);
        l.add (std::make_unique<APB> (juce::ParameterID { "dl_on", 1 }, "Delay On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "dl_mode", 1 }, "Delay Mode",
                                      juce::StringArray { U8 ("St\xc3\xa9r\xc3\xa9o"), "Ping-pong", "Cross", "Mono", "Haas" }, 1));
        l.add (std::make_unique<APB> (juce::ParameterID { "dl_sync", 1 }, "Delay Sync", true));
        l.add (std::make_unique<APB> (juce::ParameterID { "dl_link", 1 }, "Delay G=D", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "dl_nl", 1 }, "Delay Note G", notes, 6));
        l.add (std::make_unique<APC> (juce::ParameterID { "dl_nr", 1 }, "Delay Note D", notes, 8));
        F ("dl_tl", "Delay Temps G", skewed (1.0f, 2000.0f, 300.0f), 375.0f, fmt (ms));
        F ("dl_tr", "Delay Temps D", skewed (1.0f, 2000.0f, 300.0f), 500.0f, fmt (ms));
        F ("dl_fb", "Delay Feedback", juce::NormalisableRange<float> (0.0f, 0.95f), 0.45f, fmt (pct));
        F ("dl_send", "Delay Send", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        F ("dl_mix", "Delay Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, fmt (pct));
        F ("dl_width", "Delay Largeur", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        F ("dl_low", "Delay Low cut", skewed (20.0f, 1000.0f, 150.0f), 150.0f, fmt (hz));
        F ("dl_high", "Delay High cut", skewed (1000.0f, 20000.0f, 6000.0f), 6000.0f, fmt (hz));
        F ("dl_haas", "Delay Haas", juce::NormalisableRange<float> (1.0f, 30.0f), 14.0f, fmt (ms));
        // Reverb
        l.add (std::make_unique<APB> (juce::ParameterID { "rv_on", 1 }, "Reverb On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "rv_model", 1 }, "Reverb Modele",
                                      juce::StringArray { "Room", "Hall", "Plate", "Chamber", "Early Ref.", "Reflective", "Stage" }, 1));
        F ("rv_send", "Reverb Send", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        F ("rv_mix", "Reverb Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f, fmt (pct));
        F ("rv_size", "Reverb Taille", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f, fmt (pct));
        F ("rv_decay", "Reverb Decay", skewed (0.1f, 10.0f, 1.5f), 2.4f, fmt (sec));
        F ("rv_pre", "Reverb Pre-delay", skewed (0.0f, 200.0f, 30.0f), 24.0f, fmt (ms));
        F ("rv_damp", "Reverb Amorti", juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f, fmt (pct));
        F ("rv_width", "Reverb Largeur", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        F ("rv_low", "Reverb Low cut", skewed (20.0f, 1000.0f, 120.0f), 120.0f, fmt (hz));
        F ("rv_high", "Reverb High cut", skewed (1000.0f, 20000.0f, 7000.0f), 7000.0f, fmt (hz));

        // molette VIBRATO (1.1.35) : seulement le bouton pour l'instant, pas encore branchee au son
        l.add (std::make_unique<APF> (juce::ParameterID { "vibrato", 1 }, "Vibrato", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (pct)));

        // ---- LINK (1.1.29) : reglages propres a la table 2 de chaque oscillateur (a la fin : les autres ne bougent pas)
        for (int n = 1; n <= 2; ++n)
        {
            const juce::String p = "o" + juce::String (n) + "_";
            const juce::String nm = "Osc " + juce::String (n) + " ";
            l.add (std::make_unique<APB> (juce::ParameterID { p + "link", 1 }, nm + "Link", true));
            l.add (std::make_unique<API> (juce::ParameterID { p + "lkmask", 1 }, nm + "Link reglages", 0, 255, kDefaultLinkMask));
            l.add (std::make_unique<APF> (juce::ParameterID { p + "bend2", 1 }, nm + "Bend T2", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (signedPct)));
            l.add (std::make_unique<APF> (juce::ParameterID { p + "phase2", 1 }, nm + "Phase T2", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, fmt (deg)));
            l.add (std::make_unique<API> (juce::ParameterID { p + "oct2", 1 }, nm + "Octave T2", -3, 3, 0));
            l.add (std::make_unique<API> (juce::ParameterID { p + "semi2", 1 }, nm + "Demi-ton T2", -12, 12, 0));
            l.add (std::make_unique<APF> (juce::ParameterID { p + "fine2", 1 }, nm + "Fin T2", juce::NormalisableRange<float> (-100.0f, 100.0f), 0.0f, fmt (cents)));
            l.add (std::make_unique<APF> (juce::ParameterID { p + "pan2", 1 }, nm + "Pan T2", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f, fmt (panText)));
            l.add (std::make_unique<APF> (juce::ParameterID { p + "level2", 1 }, nm + "Niveau T2", juce::NormalisableRange<float> (0.0f, 1.0f), 0.75f, fmt (db)));
        }
        // 1.1.46 : ENV 4 et LFO 4 (a la fin : les autres parametres ne bougent pas)
        for (int e = kLegacyEnvs + 1; e <= kNumEnvs; ++e) addEnv (l, e);
        for (int k = kLegacyLfos + 1; k <= kNumLfos; ++k) addLfo (l, k);

        // 1.1.47 : Distorsion du multi-effet (5 courbes, filtre, niveau, mix, surechantillonnage)
        l.add (std::make_unique<APB> (juce::ParameterID { "ds_on", 1 }, "Distorsion On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "ds_type", 1 }, "Distorsion Courbe",
                                      juce::StringArray { "Tube", "Diode", "Douce", "Dure", "Asym." }, 1));
        l.add (std::make_unique<APF> (juce::ParameterID { "ds_drive", 1 }, "Distorsion Drive", juce::NormalisableRange<float> (-12.0f, 36.0f), 0.0f, fmt (dbv)));
        l.add (std::make_unique<APF> (juce::ParameterID { "ds_tone", 1 }, "Distorsion Ton", skewed (200.0f, 20000.0f, 3000.0f), 20000.0f, fmt (hz)));
        l.add (std::make_unique<APF> (juce::ParameterID { "ds_level", 1 }, "Distorsion Niveau", juce::NormalisableRange<float> (-36.0f, 12.0f), 0.0f, fmt (dbv)));
        l.add (std::make_unique<APF> (juce::ParameterID { "ds_mix", 1 }, "Distorsion Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct)));
        l.add (std::make_unique<APC> (juce::ParameterID { "ds_os", 1 }, U8 ("Distorsion Sur\xc3\xa9" "chantillonnage"),
                                      juce::StringArray { U8 ("\xc3\x97" "1"), U8 ("\xc3\x97" "2"), U8 ("\xc3\x97" "4") }, 1));
        // 1.1.54 : Compresseur du multi-effet = moteur du Suppressor (FeedbackCompressor), memes plages.
        // L'expansion suit le ratio, le coude, l'attaque et le release de la compression (mode Comp du Suppressor).
        auto msFine = [] (float v) { return juce::String (v, v < 1.0f ? 2 : v < 10.0f ? 1 : 0).replaceCharacter ('.', ',') + " ms"; };
        auto msLong = [] (float v) { return v >= 1000.0f ? juce::String (v / 1000.0f, 2).replaceCharacter ('.', ',') + " s" : juce::String (juce::roundToInt (v)) + " ms"; };
        auto FU = [&l] (const char* id, const char* utf8Name, juce::NormalisableRange<float> r, float def, Attr a)
        {
            l.add (std::make_unique<APF> (juce::ParameterID { id, 1 }, U8 (utf8Name), r, def, a));
        };
        l.add (std::make_unique<APB> (juce::ParameterID { "cp_on", 1 }, "Compresseur On", false));
        l.add (std::make_unique<APC> (juce::ParameterID { "cp_ratio", 1 }, "Compresseur Ratio",
                                      juce::StringArray { "2:1", "3:1", "4:1", "6:1", "10:1", "20:1", "NUKE" }, 3));
        l.add (std::make_unique<APC> (juce::ParameterID { "cp_char", 1 }, U8 ("Compresseur Caract\xc3\xa8re"),
                                      juce::StringArray { "Normal", "Optical", "Overkill" }, 0));
        F ("cp_input", "Compresseur Input", juce::NormalisableRange<float> (-30.0f, 30.0f), 0.0f, fmt (dbv));
        F ("cp_attack", "Compresseur Attack", juce::NormalisableRange<float> (0.05f, 40.0f, 0.001f, 0.3f), 5.6f, fmt (msFine));
        F ("cp_release", "Compresseur Release", juce::NormalisableRange<float> (50.0f, 3000.0f, 0.1f, 0.3f), 260.0f, fmt (msLong));
        F ("cp_knee", "Compresseur Knee", juce::NormalisableRange<float> (0.0f, 24.0f), 9.0f, fmt (dbv));
        F ("cp_expand", "Compresseur Expansion", juce::NormalisableRange<float> (0.0f, 5.0f), 0.0f, fmt (dbv));
        F ("cp_output", "Compresseur Output", juce::NormalisableRange<float> (-24.0f, 24.0f), 0.0f, fmt (dbv));
        F ("cp_mix", "Compresseur Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, fmt (pct));
        l.add (std::make_unique<APB> (juce::ParameterID { "cp_hp", 1 }, U8 ("Compresseur D\xc3\xa9tecteur HP"), false));
        FU ("cp_hpf", "Compresseur D\xc3\xa9tecteur HP fr\xc3\xa9quence", juce::NormalisableRange<float> (20.0f, 2000.0f, 0.1f, 0.3f), 100.0f, fmt (hz));
        l.add (std::make_unique<APB> (juce::ParameterID { "cp_bell", 1 }, U8 ("Compresseur D\xc3\xa9tecteur Bell"), false));
        FU ("cp_bellf", "Compresseur D\xc3\xa9tecteur Bell fr\xc3\xa9quence", juce::NormalisableRange<float> (20.0f, 2000.0f, 0.1f, 0.3f), 650.0f, fmt (hz));
        FU ("cp_bellg", "Compresseur D\xc3\xa9tecteur Bell gain", juce::NormalisableRange<float> (0.0f, 18.0f), 6.0f, fmt (dbv));
        l.add (std::make_unique<APB> (juce::ParameterID { "cp_link", 1 }, "Compresseur Link", true));
        return l;
    }

    const juce::StringArray& filterTypeNames()
    {
        // l'index est la valeur enregistree dans les sons : on n'ajoute qu'a la fin, on ne deplace rien
        static const juce::StringArray t { "LP 24", "LP 12", "HP 12", "BP 12", "NOTCH", "MOG", "FORMANT",   // 1.1.55 : modeles analogiques a la suite
                                           "MOG 12", "DIODE 18", "SALLEN 35", "OTA 12", "STATE 12", "DIODE SK", "CMOS 12", "CASCADE 24", "OTA 24",
                                           "MOG 24" };   // 1.1.56 : MOG garde sa place et son son ; le ladder 4 poles est a la fin
        return t;
    }

    // 1.1.56 : ordre du menu : LP 24, LP 12, HP 12, BP 12 en tete, puis tous les autres par ordre alphabetique
    const std::vector<int>& filterTypeMenuOrder()
    {
        static const std::vector<int> o = []
        {
            const auto& n = filterTypeNames();
            std::vector<int> v { 0, 1, 2, 3 }, rest;
            for (int i = 4; i < n.size(); ++i) rest.push_back (i);
            std::sort (rest.begin(), rest.end(), [&n] (int a, int b) { return n[a].compareNatural (n[b]) < 0; });
            v.insert (v.end(), rest.begin(), rest.end());
            return v;
        }();
        return o;
    }

    // Tout ce qui se tourne est modulable (ENV, LFO, macros) : pas les
    // interrupteurs, les listes, les macros elles-memes ni la plage du bend.
    const juce::StringArray& modTargets()
    {
        static const juce::StringArray t = []
        {
            juce::StringArray a;
            for (int o = 1; o <= 2; ++o)
                for (auto* k : { "pos", "bend", "phase", "level", "oct", "semi", "fine", "pan", "f1", "f2", "out" })
                    a.add ("o" + juce::String (o) + "_" + k);
            for (auto* k : { "s_level", "s_pan", "s_f1", "s_f2", "s_out",
                             "n_level", "n_color", "n_width", "n_f1", "n_f2", "n_out",
                             "f1_out", "f2_out", "f1_f2", "f2_f1",
                             "u_voices", "u_detune", "u_width", "u_cut", "u_mix", "u_phase",
                             "f_cut", "f_res", "f_drive", "f_key", "f_vowel",
                             "f2_cut", "f2_res", "f2_drive", "f2_key", "f2_vowel" })
                a.add (k);
            for (int e = 1; e <= kLegacyEnvs; ++e)
                for (auto* k : { "a", "d", "s", "r" }) a.add ("e" + juce::String (e) + "_" + k);
            for (int l = 1; l <= kLegacyLfos; ++l)
                for (auto* k : { "rate", "depth", "phase", "smooth" }) a.add ("l" + juce::String (l) + "_" + k);
            a.add ("master");
            a.add ("pitch");   // ajoute a la fin : les index des autres cibles ne bougent pas
            for (auto* k : { "o1_pos2", "o1_morph", "o2_pos2", "o2_morph" }) a.add (k);   // 1.1.11 : morphing
            for (int o = 1; o <= 2; ++o)                                                    // 1.1.29 : reglages de la table 2
                for (auto* k : { "bend2", "phase2", "oct2", "semi2", "fine2", "pan2", "level2" })
                    a.add ("o" + juce::String (o) + "_" + k);
            for (int l = 1; l <= kLegacyLfos; ++l) a.add ("l" + juce::String (l) + "_div");   // 1.1.31 : DIVISION modulable (macros)
            // 1.1.46 : ENV 4 et LFO 4, a la fin
            for (int e = kLegacyEnvs + 1; e <= kNumEnvs; ++e)
                for (auto* k : { "a", "d", "s", "r" }) a.add ("e" + juce::String (e) + "_" + k);
            for (int l = kLegacyLfos + 1; l <= kNumLfos; ++l)
            {
                for (auto* k : { "rate", "depth", "phase", "smooth" }) a.add ("l" + juce::String (l) + "_" + k);
                a.add ("l" + juce::String (l) + "_div");
            }
            // 1.1.58 : reglages tournants du multi-effet (macros, LFO, enveloppe de la derniere note)
            for (auto* k : { "eq_f1", "eq_g1", "eq_q1", "eq_f2", "eq_g2", "eq_q2", "eq_f3", "eq_g3", "eq_q3", "eq_out",
                             "ch_rate", "ch_depth", "ch_delay", "ch_spread", "ch_fb", "ch_send", "ch_mix", "ch_low",
                             "dl_tl", "dl_tr", "dl_fb", "dl_send", "dl_mix", "dl_width", "dl_low", "dl_high", "dl_haas",
                             "rv_send", "rv_mix", "rv_size", "rv_decay", "rv_pre", "rv_damp", "rv_width", "rv_low", "rv_high",
                             "ds_drive", "ds_tone", "ds_level", "ds_mix",
                             "cp_input", "cp_attack", "cp_release", "cp_knee", "cp_expand", "cp_output", "cp_mix", "cp_hpf", "cp_bellf", "cp_bellg" })
                a.add (k);
            return a;
        }();
        return t;
    }

    int modTargetIndex (const juce::String& id) { return modTargets().indexOf (id); }

    bool valueFromTyped (juce::RangedAudioParameter& prm, const juce::String& id, const juce::String& typedIn, float& plain)
    {
        const juce::String minus = U8 ("\xe2\x88\x92");
        const auto raw = typedIn.trim().replace (minus, "-");
        auto t = raw.replaceCharacter (',', '.').toLowerCase();
        if (t.isEmpty()) return false;
        const auto range = prm.getNormalisableRange();
        auto clampOut = [&] (double v) { plain = juce::jlimit (range.start, range.end, (float) v); return true; };

        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&prm))   // un choix : son nom, ou son numero
        {
            for (int i = 0; i < c->choices.size(); ++i)
                if (c->choices[i].trim().equalsIgnoreCase (raw)) { plain = (float) i; return true; }
            if (! t.containsOnly ("0123456789")) return false;
            plain = (float) juce::jlimit (0, c->choices.size() - 1, t.getIntValue() - 1);
            return true;
        }

        const bool infinite = t.contains ("inf") || t.contains (U8 ("\xe2\x88\x9e"));
        double v = 0.0;
        {
            const int i = t.indexOfAnyOf ("+-.0123456789");
            const bool hasNumber = i >= 0 && t.substring (i).containsAnyOf ("0123456789");
            if (hasNumber) v = t.substring (i).getDoubleValue();
            else if (! infinite && t != "c") return false;
        }
        if (dynamic_cast<juce::AudioParameterInt*> (&prm) != nullptr) return clampOut (std::round (v));

        const auto shown = prm.getCurrentValueAsText().trim().replace (minus, "-").toLowerCase();
        if (id.endsWith ("pan") || id.endsWith ("pan2"))   // G 30 / C / D 30 (ou -30 / 0 / 30)
        {
            if (t == "c") return clampOut (0.0);
            if (t.startsWith ("g")) v = -std::abs (v);
            return clampOut (v / 100.0);
        }
        if (shown.endsWith ("%")) return clampOut (v / 100.0);
        if (shown.endsWith (U8 ("\xc2\xb0"))) return clampOut (v / 360.0);
        if (shown.endsWith ("db") || shown.contains (U8 ("\xe2\x88\x9e")))
        {
            const bool gain = id.endsWith ("level") || id.endsWith ("level2") || id == "master";   // niveau : affiche en dB
            if (gain) return clampOut (infinite ? 0.0 : (double) juce::Decibels::decibelsToGain ((float) v, -100.0f));
            return clampOut (v);
        }
        if (shown.endsWith (" ms") || shown.endsWith (" s"))
        {
            // reglages en ms (enveloppes, glide) ou en secondes (effets) ; sans unite tapee : celle affichee
            double msv = t.endsWith ("ms") ? v : t.endsWith ("s") ? v * 1000.0 : (shown.endsWith (" ms") ? v : v * 1000.0);
            return clampOut (range.end > 100.0f ? msv : msv / 1000.0);
        }
        if (shown.endsWith ("hz")) return clampOut (t.contains ("k") ? v * 1000.0 : v);
        return clampOut (v);   // ct, st, nombres sans unite
    }

    bool isBipolar (const juce::String& pid)
    {
        // reglages de la table 2 (o1_bend2...) : comme ceux de la table 1
        const juce::String id = (pid.startsWith ("o1_") || pid.startsWith ("o2_")) && pid.endsWithChar ('2') ? pid.dropLastCharacters (1) : pid;
        return id.endsWith ("_bend") || id.endsWith ("_oct") || id.endsWith ("_semi") || id.endsWith ("_fine") || id.endsWith ("_pan") || id == "n_color" || id == "pitch"
            || id == "eq_g1" || id == "eq_g2" || id == "eq_g3" || id == "eq_out";
    }

    juce::String displayName (const juce::String& id)
    {
        if (id.startsWith ("o1_") || id.startsWith ("o2_"))
        {
            static const std::map<juce::String, const char*> o { { "pos", "Position" }, { "pos2", "Position T2" }, { "morph", "Morph" }, { "bend", "Bend" }, { "phase", "Phase" }, { "level", "Niveau" },
                                                                 { "oct", "Octave" }, { "semi", "Demi-ton" }, { "fine", "Fin" }, { "pan", "Pan" },
                                                                 { "bend2", "Bend T2" }, { "phase2", "Phase T2" }, { "level2", "Niveau T2" }, { "oct2", "Octave T2" },
                                                                 { "semi2", "Demi-ton T2" }, { "fine2", "Fin T2" }, { "pan2", "Pan T2" }, { "link", "Link" }, { "lkmask", "Link" },
                                                                 { "f1", "\xe2\x86\x92 F1" }, { "f2", "\xe2\x86\x92 F2" } };
            return "OSC " + id.substring (1, 2) + " " + U8 (o.at (id.substring (3)));
        }
        if (id.length() >= 4 && id[0] == 'e' && id[2] == '_')
        {
            static const std::map<juce::String, const char*> e { { "a", "Attaque" }, { "d", "D\xc3\xa9" "clin" }, { "s", "Maintien" }, { "r", "Rel\xc3\xa2" "che" } };
            return "ENV " + id.substring (1, 2) + " " + U8 (e.at (id.substring (3)));
        }
        if (id.length() >= 4 && id[0] == 'l' && id[2] == '_')
        {
            static const std::map<juce::String, const char*> f { { "rate", "Vitesse" }, { "depth", "Amplitude" }, { "phase", "Phase" }, { "smooth", "Lissage" }, { "div", "Division" } };
            return "LFO " + id.substring (1, 2) + " " + U8 (f.at (id.substring (3)));
        }
        static const std::map<juce::String, const char*> names {
            { "s_level", "Sub Niveau" }, { "s_pan", "Sub Pan" }, { "s_f1", "Sub \xe2\x86\x92 F1" }, { "s_f2", "Sub \xe2\x86\x92 F2" },
            { "n_f1", "Noise \xe2\x86\x92 F1" }, { "n_f2", "Noise \xe2\x86\x92 F2" },
            { "f2_cut", "Filtre 2 Coupure" }, { "f2_res", "Filtre 2 R\xc3\xa9sonance" }, { "f2_drive", "Filtre 2 Drive" }, { "f2_key", "Filtre 2 Suivi" }, { "f2_vowel", "Filtre 2 Voyelle" },
            { "n_level", "Noise Niveau" }, { "n_color", "Noise Couleur" }, { "n_width", "Noise Largeur" },
            { "u_voices", "Unisson Voix" }, { "u_detune", "Unisson D\xc3\xa9saccord" }, { "u_width", "Unisson Largeur" }, { "u_mix", "Unisson Mix" },
            { "u_cut", "Coupure graves" }, { "u_phase", "Unisson Phase" }, { "g_time", "Glide" },
            { "f_cut", "Filtre Coupure" }, { "f_res", "Filtre R\xc3\xa9sonance" }, { "f_drive", "Filtre Drive" }, { "f_key", "Filtre Suivi" },
            { "f_vowel", "Filtre Voyelle" }, { "master", "Master" }, { "pitch", "Pitch" }
        };
        auto it = names.find (id);
        if (it != names.end()) return U8 (it->second);
        // 1.1.58 : reglages du multi-effet (cibles de modulation)
        static const std::map<juce::String, std::pair<const char*, std::map<juce::String, const char*>>> fx {
            { "eq", { "EQ", { { "f1", "Grave Fr\xc3\xa9q." }, { "g1", "Grave Gain" }, { "q1", "Grave Q" }, { "f2", "M\xc3\xa9" "dium Fr\xc3\xa9q." }, { "g2", "M\xc3\xa9" "dium Gain" },
                              { "q2", "M\xc3\xa9" "dium Q" }, { "f3", "Aigu Fr\xc3\xa9q." }, { "g3", "Aigu Gain" }, { "q3", "Aigu Q" }, { "out", "Sortie" } } } },
            { "ch", { "Chorus", { { "rate", "Rate" }, { "depth", "Depth" }, { "delay", "Delay" }, { "spread", "\xc3\x89" "cart" }, { "fb", "Feedback" },
                                  { "send", "Send" }, { "mix", "Mix" }, { "low", "Low cut" } } } },
            { "dl", { "Delay", { { "tl", "Temps G" }, { "tr", "Temps D" }, { "fb", "Feedback" }, { "send", "Send" }, { "mix", "Mix" }, { "width", "Largeur" },
                                 { "low", "Low cut" }, { "high", "High cut" }, { "haas", "Haas" } } } },
            { "rv", { "Reverb", { { "send", "Send" }, { "mix", "Mix" }, { "size", "Taille" }, { "decay", "Decay" }, { "pre", "Pre-delay" }, { "damp", "Amorti" },
                                  { "width", "Largeur" }, { "low", "Low cut" }, { "high", "High cut" } } } },
            { "ds", { "Disto", { { "drive", "Drive" }, { "tone", "Ton" }, { "level", "Niveau" }, { "mix", "Mix" } } } },
            { "cp", { "Comp", { { "input", "Input" }, { "attack", "Attack" }, { "release", "Release" }, { "knee", "Knee" }, { "expand", "Expansion" },
                                { "output", "Output" }, { "mix", "Mix" }, { "hpf", "D\xc3\xa9tecteur HP" }, { "bellf", "D\xc3\xa9tecteur Bell" }, { "bellg", "D\xc3\xa9tecteur Gain" } } } } };
        const auto pre = id.upToFirstOccurrenceOf ("_", false, false), key = id.fromFirstOccurrenceOf ("_", false, false);
        auto f = fx.find (pre);
        if (f != fx.end())
        {
            auto k = f->second.second.find (key);
            if (k != f->second.second.end()) return juce::String (f->second.first) + " " + U8 (k->second);
        }
        return id;
    }

    const juce::StringArray& lfoDivNames()
    {
        static const juce::StringArray d { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/4.", "1/8.", "2/1", "4/1" };
        return d;
    }

    double lfoDivBeats (int i)
    {
        static const double b[] { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.5, 0.75, 8.0, 16.0 };
        return b[juce::jlimit (0, 12, i)];
    }
}
