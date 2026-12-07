#pragma once
#include <JuceHeader.h>
#include "ScopeHost.h"

//==============================================================================
// Préréglages de couleurs (1.0.28) : les 7 couleurs d'un style (fond, grille,
// L, R, Mid, Side, MONO) gardées sous un nom. Un seul fichier pour la machine,
// commun au plugin et à l'appli : %APPDATA%\Wavecheck\ColourPresets.xml
//==============================================================================
namespace ColourPresets
{
    using Colours7 = std::array<juce::uint32, ScopeHost::kPalSize>;
    struct Preset { juce::String name; Colours7 pal {}; juce::String family; };   // famille (1.0.31) : vide = « Mes couleurs »

    inline juce::File file()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Axone").getChildFile ("ColourPresets.xml");
    }

    // Préréglages d'usine (1.0.29) : ajoutés une seule fois au fichier (un
    // préréglage supprimé ne revient pas) ; kFactoryVersion monte si on en ajoute.
    // Ordre des couleurs : fond, grille, L, R, Mid, Side, MONO.
    static constexpr int kFactoryVersion = 1;
    struct Factory { const char* name; const char* family; Colours7 pal; };
    inline const std::vector<Factory>& factory()
    {
        static const std::vector<Factory> f {
            { "N\xc3\xa9" "on Miami", "Flashy", { 0xFF0A0014, 0x30FF3EA5, 0xFFFF2BD6, 0xFF00F0FF, 0xFFFF2BD6, 0xFFFFE600, 0xFFFF2BD6 } },
            { "Acide", "Flashy", { 0xFF050A00, 0x2CB6FF00, 0xFFB6FF00, 0xFFFF00A8, 0xFFB6FF00, 0xFF00E5FF, 0xFFB6FF00 } },
            { "Laser", "Flashy", { 0xFF000000, 0x30FF1E1E, 0xFFFF1E1E, 0xFF00FF66, 0xFFFF1E1E, 0xFFFFFFFF, 0xFFFF1E1E } },
            { "Arcade", "Flashy", { 0xFF07001A, 0x387A5CFF, 0xFFFFEA00, 0xFFFF3EA5, 0xFF00F5D4, 0xFFFFEA00, 0xFFFFEA00 } },
            { "Synthwave", "Flashy", { 0xFF12001F, 0x33FF6EC7, 0xFFFF6EC7, 0xFF41E2FF, 0xFFFFB86C, 0xFF41E2FF, 0xFFFF6EC7 } },
            { "Vaporwave", "Flashy", { 0xFF1B0F2E, 0x3001CDFE, 0xFFFF71CE, 0xFF01CDFE, 0xFFB967FF, 0xFFFFFB96, 0xFFFF71CE } },
            { "Lave", "Flashy", { 0xFF120400, 0x2AFF4500, 0xFFFF4500, 0xFFFFC300, 0xFFFF4500, 0xFFFFC300, 0xFFFF6A1A } },
            { "Bl\xc3\xa9" " et ciel", "Jaune et bleu", { 0xFF02081A, 0x28FFD500, 0xFFFFD500, 0xFF2E7BFF, 0xFFFFD500, 0xFF2E7BFF, 0xFFFFD500 } },
            { "Su\xc3\xa9" "dois", "Jaune et bleu", { 0xFF001A3D, 0x30FFCC00, 0xFFFFCC00, 0xFF4FA3FF, 0xFFFFCC00, 0xFFFFFFFF, 0xFFFFCC00 } },
            { "Taxi de nuit", "Jaune et bleu", { 0xFF0D0D0D, 0x26FFC300, 0xFFFFC300, 0xFF3FA9F5, 0xFFFFC300, 0xFF3FA9F5, 0xFFFFC300 } },
            { "\xc3\x89" "lectrique", "Jaune et bleu", { 0xFF00061A, 0x3000B3FF, 0xFFFFF200, 0xFF00B3FF, 0xFFFFF200, 0xFF00B3FF, 0xFFFFF200 } },
            { "Citron givr\xc3\xa9" "", "Jaune et bleu", { 0xFF0A1420, 0x26FFF59D, 0xFFFFF59D, 0xFF7FC8FF, 0xFFFFF59D, 0xFF7FC8FF, 0xFFFFF59D } },
            { "Barbe \xc3\xa0" " papa", "Rose", { 0xFF1A0612, 0x2CFF9ECF, 0xFFFF9ECF, 0xFFB8A4FF, 0xFFFF9ECF, 0xFFB8A4FF, 0xFFFF9ECF } },
            { "Flamant", "Rose", { 0xFF14040A, 0x2CFF5C8A, 0xFFFF5C8A, 0xFFFFB3C7, 0xFFFF5C8A, 0xFFFFB3C7, 0xFFFF5C8A } },
            { "Rose et menthe", "Rose", { 0xFF08120F, 0x227DFFC8, 0xFFFF7EB6, 0xFF7DFFC8, 0xFFFF7EB6, 0xFF7DFFC8, 0xFFFF7EB6 } },
            { "Hot pink", "Rose", { 0xFF000000, 0x30FF1493, 0xFFFF1493, 0xFFFFFFFF, 0xFFFF1493, 0xFFFFFFFF, 0xFFFF1493 } },
            { "P\xc3\xaa" "che", "Rose", { 0xFF1A0D0A, 0x28FFB199, 0xFFFFB199, 0xFFFF6F91, 0xFFFFB199, 0xFFFF6F91, 0xFFFFB199 } },
            { "Bauhaus", "Design", { 0xFFF2EBDD, 0x281A1A1A, 0xFFE63B2E, 0xFF1F4E9C, 0xFFF2B705, 0xFF1F4E9C, 0xFF1A1A1A } },
            { "Papier encre", "Design", { 0xFFF4F1EA, 0x1E000000, 0xFF111111, 0xFFC0392B, 0xFF111111, 0xFFC0392B, 0xFF111111 } },
            { "Nordique", "Design", { 0xFF2E3440, 0x2A88C0D0, 0xFF88C0D0, 0xFFB48EAD, 0xFFA3BE8C, 0xFFEBCB8B, 0xFF88C0D0 } },
            { "Graphite cuivre", "Design", { 0xFF141414, 0x22D08B5B, 0xFFE8A87C, 0xFF8FA3B0, 0xFFE8A87C, 0xFF8FA3B0, 0xFFE8A87C } },
            { "Labo blanc", "Design", { 0xFF0B0B0B, 0x1CFFFFFF, 0xFFFFFFFF, 0xFF9A9A9A, 0xFFFFFFFF, 0xFF9A9A9A, 0xFFFFFFFF } },
            { "Oc\xc3\xa9" "an", "Design", { 0xFF001219, 0x300A9396, 0xFF94D2BD, 0xFFEE9B00, 0xFFE9D8A6, 0xFFCA6702, 0xFF94D2BD } },
            { "Coucher de soleil", "Design", { 0xFF1A0B0B, 0x28FF7B54, 0xFFFFB26B, 0xFFFF5E78, 0xFFFFD56B, 0xFF939B62, 0xFFFFB26B } },
            { "For\xc3\xaa" "t", "Design", { 0xFF0B1A10, 0x248BC34A, 0xFFC5E86C, 0xFFFFB74D, 0xFFC5E86C, 0xFFFFB74D, 0xFFC5E86C } },
            { "R\xc3\xa9" "tro 70", "Design", { 0xFF2B1D0E, 0x26F4A259, 0xFFF4A259, 0xFFBC4B51, 0xFF8CB369, 0xFFF4E285, 0xFFF4A259 } },
            { "Matrix", "Design", { 0xFF000500, 0x2200FF41, 0xFF00FF41, 0xFF008F11, 0xFF00FF41, 0xFFB6FF00, 0xFF00FF41 } },
        };
        return f;
    }

    inline bool save (const std::vector<Preset>& presets);

    inline std::vector<Preset> load()
    {
        std::vector<Preset> out;
        auto xml = juce::XmlDocument::parse (file());
        if (xml != nullptr)
            for (auto* e : xml->getChildWithTagNameIterator ("PRESET"))
            {
                const auto t = juce::StringArray::fromTokens (e->getStringAttribute ("pal"), " ", "");
                const auto name = e->getStringAttribute ("name").trim();
                if (name.isEmpty() || t.size() < 6) continue;
                Preset p { name, {}, e->getStringAttribute ("family") };
                for (int i = 0; i < ScopeHost::kPalSize; ++i)
                    p.pal[(size_t) i] = (juce::uint32) t[juce::jmin (i, t.size() - 1)].getHexValue64();
                if (t.size() == 6) p.pal[6] = p.pal[4];   // sans couleur MONO : celle de Mid
                if (p.family.isEmpty())   // fichier de la 1.0.29 : famille des préréglages d'usine retrouvée par le nom
                    for (auto& f : factory())
                        if (p.name == juce::String (juce::CharPointer_UTF8 (f.name))) p.family = f.family;
                out.push_back (p);
            }
        // préréglages d'usine pas encore proposés sur cette machine
        const int seen = xml != nullptr ? xml->getIntAttribute ("factory", 0) : 0;
        if (seen < kFactoryVersion)
        {
            for (auto& f : factory())
            {
                const auto n = juce::String (juce::CharPointer_UTF8 (f.name));
                if (std::none_of (out.begin(), out.end(), [&] (const Preset& p) { return p.name.equalsIgnoreCase (n); }))
                    out.push_back ({ n, f.pal, f.family });
            }
            save (out);
        }
        return out;
    }

    inline bool save (const std::vector<Preset>& presets)
    {
        juce::XmlElement xml ("WAVECHECK_COLOURS");
        xml.setAttribute ("factory", kFactoryVersion);
        for (auto& p : presets)
        {
            juce::StringArray t;
            for (auto c : p.pal) t.add (juce::String::toHexString ((juce::int64) c).paddedLeft ('0', 8));
            auto* e = xml.createNewChildElement ("PRESET");
            e->setAttribute ("name", p.name);
            e->setAttribute ("pal", t.joinIntoString (" "));
            if (p.family.isNotEmpty()) e->setAttribute ("family", p.family);
        }
        file().getParentDirectory().createDirectory();
        return xml.writeTo (file());
    }

    inline juce::StringArray names()
    {
        juce::StringArray n;
        for (auto& p : load()) n.add (p.name);
        return n;
    }

    // même nom (sans tenir compte des majuscules) : le préréglage est remplacé
    inline void put (const juce::String& name, const Colours7& pal)
    {
        auto all = load();
        for (auto& p : all)
            if (p.name.equalsIgnoreCase (name)) { p.pal = pal; p.family.clear(); save (all); return; }   // devient l'un des siens
        all.insert (all.begin(), { name, pal, {} });   // nouveaux préréglages en tête de liste
        save (all);
    }

    inline void remove (const juce::String& name)
    {
        auto all = load();
        all.erase (std::remove_if (all.begin(), all.end(), [&] (const Preset& p) { return p.name == name; }), all.end());
        save (all);
    }

    inline bool find (const juce::String& name, Colours7& out)
    {
        for (auto& p : load())
            if (p.name == name) { out = p.pal; return true; }
        return false;
    }
}
