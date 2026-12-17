#include "PluginProcessor.h"
#include <tuple>

// Preregalges : un fichier .axpreset par son, range par theme
// (%APPDATA%\SideKeySystem\Axone\Presets\<Theme>\<Nom>.axpreset ; les sons
// d'usine sont dans Presets\Usine\<Theme>). Un preset ne garde que le son
// (parametres, modulations, tables) : pas le theme, la taille ni les Options.

const juce::StringArray& AxoneProcessor::presetCategories()
{
    static const juce::StringArray c { "Init", "Bass", "Pluck", "Pad", "Synth", "Lead", "Drone", "Keys", "FX", "Arp" };
    return c;
}

juce::StringArray AxoneProcessor::presetSections()
{
    juce::StringArray s (presetCategories());
    juce::StringArray user;
    for (auto& d : presetRoot().findChildFiles (juce::File::findDirectories, false))
    {
        const auto n = d.getFileName();
        if (n != "Usine" && ! s.contains (n)) user.add (n);   // 1.1.82 : le dossier d'usine s'appelle toujours Usine (le nom affiche seul est traduit)
    }
    user.sortNatural();
    s.addArray (user);
    return s;
}

bool AxoneProcessor::createSection (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty() || clean == "Usine" || clean == kNoSection || presetSections().contains (clean)) return false;
    presetsChanged();
    return presetRoot().getChildFile (clean).createDirectory().wasOk();
}

void AxoneProcessor::deleteSection (const juce::String& name)
{
    if (! isUserSection (name)) return;
    presetsChanged();
    const auto root = presetRoot();
    const auto dir = root.getChildFile (name);
    for (auto& f : dir.findChildFiles (juce::File::findFiles, true, "*.axpreset"))
    {
        const int stars = presetRating (f);
        const auto dest = root.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".axpreset", false);
        if (f.moveFileTo (dest) && stars > 0) { setPresetRating (dest, stars); setPresetRating (f, 0); }
    }
    dir.deleteRecursively();
}

bool AxoneProcessor::loadInitPreset()
{
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (juce::String (BinaryData::originalFilenames[i]) == "Init__Init.axpreset")
        {
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            auto xml = juce::XmlDocument::parse (juce::String::fromUTF8 (data, size));
            if (xml == nullptr) return false;
            auto patch = juce::ValueTree::fromXml (*xml);
            if (! patch.hasType ("AxonePatch")) return false;
            applyPatch (patch);
            presetFile = presetRoot().getChildFile ("Usine").getChildFile ("Init").getChildFile ("Init.axpreset");
            if (presetAuthor.isEmpty()) { presetAuthor = kFactoryAuthor; presetSite = kFactorySite; }
            return true;
        }
    return false;
}

juce::File AxoneProcessor::presetRoot()
{
    // 1.1.75 : chemin calcule une fois (avant : demande a Windows + dossier cree a chaque appel, 90 fois par liste)
    static const juce::File d = []
    {
        auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                     .getChildFile ("SideKeySystem").getChildFile ("Axone").getChildFile ("Presets");
        f.createDirectory();
        return f;
    }();
    return d;
}

juce::ValueTree AxoneProcessor::makePatch (const juce::String& name, const juce::String& category) const
{
    juce::ValueTree patch ("AxonePatch");
    patch.setProperty ("name", name, nullptr);
    patch.setProperty ("category", category, nullptr);
    patch.setProperty ("version", ProjectInfo::versionString, nullptr);
    patch.setProperty ("table1", tableSrc[0], nullptr);
    patch.setProperty ("table2", tableSrc[1], nullptr);
    patch.setProperty ("table1b", tableSrc[2], nullptr);
    patch.setProperty ("table2b", tableSrc[3], nullptr);
    juce::ValueTree params ("PARAMS");
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            juce::ValueTree v ("P");
            v.setProperty ("id", rp->getParameterID(), nullptr);
            v.setProperty ("v", rp->convertFrom0to1 (rp->getValue()), nullptr);
            params.appendChild (v, nullptr);
        }
    patch.appendChild (params, nullptr);
    juce::ValueTree mods ("MODS");
    mods.setProperty ("srcv", Params::kSrcVersion, nullptr);   // 1.1.82 : numeros de source a 4 ENV + 6 LFO
    mods.setProperty ("pitchv", 2, nullptr); // 1.1.58 : modulations de PITCH a l'echelle +-36
    for (auto& s : engine.slots)
        if (s.src.load() >= 0 && s.target.load() >= 0)
        {
            juce::ValueTree m ("M");
            m.setProperty ("src", s.src.load(), nullptr);   // srcv 3 : 4 ENV + 6 LFO
            m.setProperty ("target", Params::modTargets()[s.target.load()], nullptr);
            m.setProperty ("amt", s.amt.load(), nullptr);
            m.setProperty ("bip", s.bip.load(), nullptr);
            mods.appendChild (m, nullptr);
        }
    patch.appendChild (mods, nullptr);
    juce::ValueTree macros ("MACRONAMES");
    for (int i = 0; i < Params::kNumMacros; ++i) macros.setProperty ("m" + juce::String (i + 1), macroNames[i], nullptr);
    patch.appendChild (macros, nullptr);
    patch.setProperty ("fxOrder", fxOrderString(), nullptr);
    patch.setProperty ("fxShown", fxShown.load(), nullptr);
    if (fxRoute.custom) patch.setProperty ("fxRoute", routeString(), nullptr);   // 1.1.75 : routage libre (patch)
    if (padX.isNotEmpty()) { patch.setProperty ("padX", padX, nullptr); patch.setProperty ("padY", padY, nullptr); patch.setProperty ("padReturn", padReturn, nullptr); }
    patch.setProperty ("scopeTap", engine.scopeTap.load(), nullptr);   // 1.1.62 : branchement de l'oscilloscope (patch)
    return patch;
}

void AxoneProcessor::applyPatch (const juce::ValueTree& patch)
{
    LinkMute linkMute (*this);   // pas de suivi LINK pendant le chargement
    // tout revient a sa valeur de depart, puis les valeurs du preset. 1.1.71 : la valeur finale est
    // calculee d'abord, et seuls les reglages qui changent sont ecrits (avant : plus de 1400 ecritures
    // a chaque son, chacune signalee a l'hote, et l'audio pouvait passer par les valeurs par defaut)
    {
        const auto& all = getParameters();
        std::vector<float> want ((size_t) all.size());
        for (int i = 0; i < all.size(); ++i) want[(size_t) i] = all[i]->getDefaultValue();
        auto put = [&want] (juce::RangedAudioParameter* rp, float v) { want[(size_t) rp->getParameterIndex()] = rp->convertTo0to1 (v); };
        const auto params = patch.getChildWithName ("PARAMS");
        // ENV 1 : les presets qui ne la precisent pas gardent les anciennes valeurs par defaut (avant 1.1.17)
        static const std::pair<const char*, float> legacy[] { { "e1_a", 4.0f }, { "e1_d", 300.0f }, { "e1_s", 0.75f }, { "e1_r", 350.0f } };
        for (auto& [id, v] : legacy)
            if (! params.getChildWithProperty ("id", juce::String (id)).isValid())
                if (auto* rp = apvts.getParameter (id)) put (rp, v);
        for (auto v : params)
            if (auto* rp = apvts.getParameter (v.getProperty ("id").toString()))
                put (rp, (float) v.getProperty ("v"));
        for (int i = 0; i < all.size(); ++i)
            if (all[i]->getValue() != want[(size_t) i]) all[i]->setValueNotifyingHost (want[(size_t) i]);
    }
    migrateLink (patch.getProperty ("version").toString());
    for (int i = 0; i < SynthEngine::kSlots; ++i) removeMod (i, false);
    const auto modsTree = patch.getChildWithName ("MODS");
    const int srcv = (int) modsTree.getProperty ("srcv", 1);   // 1 : 3 ENV + 3 LFO, 2 : 4 + 4, 3 : 4 ENV + 6 LFO
    const bool oldPitch = (int) modsTree.getProperty ("pitchv", 1) < 2;   // avant 1.1.58 : PITCH +-24
    static const int tPitch = Params::modTargetIndex ("pitch");
    for (auto m : modsTree)
    {
        const int t = Params::modTargetIndex (m.getProperty ("target").toString());
        const int src = (int) m.getProperty ("src");
        const float amt = (float) m.getProperty ("amt") * (oldPitch && t == tPitch ? 48.0f / 72.0f : 1.0f);   // meme hauteur qu'avant
        if (t >= 0) addMod (Params::migrateSource (src, srcv), t, amt,
                            m.hasProperty ("bip") ? ((bool) m.getProperty ("bip") ? 1 : 0) : -1, false);
    }
    {
        const auto mn = patch.getChildWithName ("MACRONAMES");
        for (int i = 0; i < Params::kNumMacros; ++i) macroNames[i] = mn.isValid() ? mn.getProperty ("m" + juce::String (i + 1)).toString() : juce::String();
        macroNamesChanged();
    }
    for (int o = 0; o < 2; ++o)
    {
        const auto src = patch.getProperty (o == 0 ? "table1" : "table2").toString();
        if (src.isEmpty() || ! loadTable (o, src)) loadTable (o, o == 0 ? "builtin:0" : "builtin:1");
        const auto srcB = patch.getProperty (o == 0 ? "table1b" : "table2b").toString();   // morphing (1.1.11)
        if (srcB.isEmpty() || ! loadTable (2 + o, srcB)) loadTable (2 + o, defaultTable (2 + o));
    }
    loadFxChain (patch.getProperty ("fxOrder", "eq,cho,dly,rev").toString(), patch.getProperty ("fxShown"));
    setRouteString (patch.getProperty ("fxRoute").toString());
    padX = patch.getProperty ("padX").toString();
    padY = patch.getProperty ("padY").toString();
    padReturn = (bool) patch.getProperty ("padReturn", false);
    engine.scopeTap.store (juce::jlimit (0, 6, (int) patch.getProperty ("scopeTap", 0)));   // 1.1.62 : ancien son : la sortie
    presetName = patch.getProperty ("name", "Init").toString();
    undoManager.clearUndoHistory();   // un autre son : l'historique repart de zero
    presetCategory = patch.getProperty ("category").toString();
    presetAuthor = patch.getProperty ("author").toString();   // 1.1.48 (absents des anciens fichiers)
    presetSite = patch.getProperty ("site").toString();
    presetNote = patch.getProperty ("note").toString();
    ++presetVersion;
}

bool AxoneProcessor::savePreset (const juce::String& name, const juce::String& category,
                                 const juce::String& note, const juce::String& author, const juce::String& site)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    presetsChanged();
    auto dir = presetRoot().getChildFile (category);
    dir.createDirectory();
    auto patch = makePatch (name.trim(), category);
    // 1.1.48 : auteur, site et note (seulement s'ils sont remplis : rien ne change pour le son)
    if (author.trim().isNotEmpty()) patch.setProperty ("author", author.trim(), nullptr);
    if (site.trim().isNotEmpty())   patch.setProperty ("site", site.trim(), nullptr);
    if (note.trim().isNotEmpty())   patch.setProperty ("note", note.trim(), nullptr);
    auto xml = patch.createXml();
    if (xml == nullptr) return false;
    const bool ok = xml->writeTo (dir.getChildFile (clean + ".axpreset"));
    if (ok)
    {
        presetName = name.trim(); presetCategory = category;
        presetAuthor = author.trim(); presetSite = site.trim(); presetNote = note.trim();
        ++presetVersion;
    }
    return ok;
}

bool AxoneProcessor::loadPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr) return false;
    auto patch = juce::ValueTree::fromXml (*xml);
    if (! patch.hasType ("AxonePatch")) return false;
    applyPatch (patch);
    presetFile = f;
    if (presetAuthor.isEmpty() && f.isAChildOf (presetRoot().getChildFile ("Usine")))   // l'usine : Side Key System
    {
        presetAuthor = kFactoryAuthor;
        if (presetSite.isEmpty()) presetSite = kFactorySite;
    }
    return true;
}

// 1.1.48 : auteur, site et note lus dans la balise du fichier seulement (pas tout le son),
// gardes en memoire tant que le fichier ne change pas
void AxoneProcessor::readPresetMeta (PresetInfo& p)
{
    struct Meta { juce::Time t; juce::String author, site, note; };
    static std::map<juce::String, Meta> cache;
    const auto key = p.file.getFullPathName();
    const auto t = p.date != juce::Time() ? p.date : p.file.getLastModificationTime();   // 1.1.75 : date deja lue par la liste
    auto it = cache.find (key);
    if (it == cache.end() || it->second.t != t)
    {
        Meta m; m.t = t;
        juce::XmlDocument doc (p.file);
        if (auto e = doc.getDocumentElement (true))
        {
            m.author = e->getStringAttribute ("author");
            m.site = e->getStringAttribute ("site");
            m.note = e->getStringAttribute ("note");
        }
        it = cache.insert_or_assign (key, m).first;
    }
    p.author = it->second.author;
    p.site = it->second.site;
    p.note = it->second.note;
    if (p.factory && p.author.isEmpty())
    {
        p.author = kFactoryAuthor;
        if (p.site.isEmpty()) p.site = kFactorySite;
    }
}

bool AxoneProcessor::setPresetAuthor (const juce::File& f, const juce::String& author, const juce::String& site)
{
    auto x = juce::XmlDocument::parse (f);
    if (x == nullptr) return false;
    presetsChanged();
    auto put = [&x] (const char* key, const juce::String& v) { if (v.trim().isEmpty()) x->removeAttribute (key); else x->setAttribute (key, v.trim()); };
    put ("author", author);
    put ("site", site);
    return x->writeTo (f);   // la date du fichier change : readPresetMeta relit la fiche
}

std::vector<AxoneProcessor::PresetInfo> AxoneProcessor::scanPresets() const
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const int gen = presetsGen().load();
    if (gen == scanGen && now - scanAt < 3000.0) return scanCache;
    std::vector<PresetInfo> out;
    const auto root = presetRoot();
    for (auto& f : root.findChildFiles (juce::File::findFiles, true, "*.axpreset"))
    {
        PresetInfo p;
        p.file = f;
        p.name = f.getFileNameWithoutExtension();
        p.category = f.getParentDirectory() == root ? juce::String() : f.getParentDirectory().getFileName();   // a la racine : sans section
        p.factory = f.isAChildOf (root.getChildFile ("Usine"));
        p.date = f.getLastModificationTime();
        readPresetMeta (p);
        out.push_back (p);
    }
    const auto sections = presetSections();
    auto rank = [&sections] (const juce::String& c) { const int i = sections.indexOf (c); return i < 0 ? 1000 : i; };   // sans section : a la fin
    std::sort (out.begin(), out.end(), [&rank] (const PresetInfo& a, const PresetInfo& b)
    {
        const int ca = rank (a.category), cb = rank (b.category);
        if (ca != cb) return ca < cb;
        if (a.factory != b.factory) return a.factory;
        return a.name.compareIgnoreCase (b.name) < 0;
    });
    scanCache = out; scanAt = now; scanGen = gen;
    return out;
}

//==============================================================================
// Notes en etoiles : un fichier a part (les presets eux-memes ne changent pas)
namespace
{
    juce::File ratingsFile() { return AxoneProcessor::presetRoot().getChildFile ("ratings.xml"); }
    juce::String ratingKey (const juce::File& f)
    {
        // 1.1.75 : decoupage du texte (getRelativePathFrom coutait 70 us par son)
        static const juce::String root = AxoneProcessor::presetRoot().getFullPathName() + juce::File::getSeparatorString();
        const auto full = f.getFullPathName();
        if (full.startsWithIgnoreCase (root)) return full.substring (root.length()).replaceCharacter ('\\', '/');
        return f.getRelativePathFrom (AxoneProcessor::presetRoot()).replaceCharacter ('\\', '/');
    }
    std::map<juce::String, int>& ratings()
    {
        static std::map<juce::String, int> m;
        static bool loaded = false;
        if (! loaded)
        {
            loaded = true;
            if (auto xml = juce::XmlDocument::parse (ratingsFile()))
                for (auto* e : xml->getChildIterator())
                    m[e->getStringAttribute ("file")] = juce::jlimit (0, 5, e->getIntAttribute ("stars"));
        }
        return m;
    }
}

int AxoneProcessor::presetRating (const juce::File& f)
{
    auto& m = ratings();
    auto it = m.find (ratingKey (f));
    return it != m.end() ? it->second : 0;
}

void AxoneProcessor::setPresetRating (const juce::File& f, int stars)
{
    auto& m = ratings();
    if (stars <= 0) m.erase (ratingKey (f)); else m[ratingKey (f)] = juce::jlimit (1, 5, stars);
    juce::XmlElement xml ("AxoneRatings");
    for (auto& [k, v] : m)
    {
        auto* e = xml.createNewChildElement ("R");
        e->setAttribute ("file", k);
        e->setAttribute ("stars", v);
    }
    presetRoot().createDirectory();
    xml.writeTo (ratingsFile());
}

std::vector<AxoneProcessor::PresetInfo> AxoneProcessor::presetList() const
{
    std::vector<PresetInfo> out;
    for (auto& p : scanPresets())
        if (presetFilter.isEmpty() || p.category == presetFilter || (presetFilter == kNoSection && p.category.isEmpty()))
        {
            auto q = p;
            q.stars = presetRating (q.file);
            out.push_back (q);
        }
    const int col = presetSortCol;
    const bool desc = presetSortDesc;
    const auto sections = presetSections();
    std::stable_sort (out.begin(), out.end(), [col, desc, &sections] (const PresetInfo& a, const PresetInfo& b)
    {
        auto byTheme = [&sections] (const PresetInfo& x, const PresetInfo& y)
        {
            auto rank = [&sections] (const juce::String& c) { const int i = sections.indexOf (c); return i < 0 ? 1000 : i; };
            const int cx = rank (x.category), cy = rank (y.category);
            if (cx != cy) return cx < cy ? -1 : 1;
            return 0;
        };
        int c = 0;
        switch (col)
        {
            case 0:  c = a.name.compareNatural (b.name); break;
            case 1:  c = byTheme (a, b); break;
            case 2:  c = a.author.isEmpty() != b.author.isEmpty() ? (a.author.isEmpty() ? 1 : -1)   // 1.1.48 : par auteur,
                               : a.author.compareNatural (b.author); break;                           // sans auteur a la fin
            case 3:  c = a.stars == b.stars ? 0 : (a.stars > b.stars ? -1 : 1); break;   // les mieux notes d'abord
            default: c = a.factory != b.factory ? (a.factory ? 1 : -1)                     // utilisateur d'abord (l'usine n'a pas de date)
                               : a.factory ? 0 : (a.date == b.date ? 0 : (a.date > b.date ? -1 : 1)); break;   // les plus recents d'abord
        }
        if (c != 0) return desc ? c > 0 : c < 0;
        const int t = byTheme (a, b);
        if (t != 0) return t < 0;
        return a.name.compareNatural (b.name) < 0;
    });
    return out;
}

//==============================================================================
// Sons d'usine : ecrits au premier lancement (et remis s'ils manquent).
namespace
{
    using PV = std::pair<const char*, float>;
    // source (0..3 ENV, 4..7 LFO, 8.. macros), cible, quantite ; bip : -1 = comme d'habitude, 0 = unipolaire
    struct MV { int src; const char* target; float amt; int bip = -1; };
    struct Factory
    {
        const char* name; const char* cat; int t1, t2;
        std::vector<PV> p;
        std::vector<MV> m;
    };
    enum { E1 = 0, E2, E3, E4, L1, L2, L3, L4, M1, M2, M3, M4 };   // 1.1.46 : 4 ENV + 4 LFO

    const std::vector<Factory>& factories()
    {
        static const std::vector<Factory> f = {
            // ---- Bass
            { "Sub Growl", "Bass", 7, 1,
              { { "o1_pos", 0.35f }, { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.75f }, { "s_f1", 0 }, { "s_f2", 1 },
                { "f_type", 5 }, { "f_cut", 700 }, { "f_res", 0.35f }, { "f_drive", 0.3f }, { "u_on", 0 },
                { "e1_a", 2 }, { "e1_d", 400 }, { "e1_s", 0.8f }, { "e1_r", 150 }, { "e2_a", 1 }, { "e2_d", 250 }, { "e2_s", 0.2f }, { "e2_r", 200 } },
              { { E2, "f_cut", 0.25f }, { M1, "o1_pos", 0.5f } } },
            { "Reese", "Bass", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_fine", 14 }, { "o2_level", 0.7f },
                { "u_voices", 3 }, { "u_detune", 22 }, { "u_width", 0.6f }, { "f_type", 0 }, { "f_cut", 900 }, { "f_res", 0.2f },
                { "s_on", 1 }, { "s_level", 0.55f }, { "s_f1", 0 }, { "s_f2", 1 }, { "l1_rate", 0.3f } },
              { { L1, "f_cut", 0.1f } } },
            { "Wobble Cell", "Bass", 0, 1,
              { { "o1_pos", 0.66f }, { "f_type", 5 }, { "f_cut", 400 }, { "f_res", 0.5f }, { "f_drive", 0.4f },
                { "l1_sync", 1 }, { "l1_div", 3 }, { "l1_retrig", 1 }, { "s_on", 1 }, { "s_f1", 0 }, { "s_f2", 1 } },
              { { L1, "f_cut", 0.45f } } },
            // ---- Pluck
            { "Glass Pluck", "Pluck", 5, 1,
              { { "o1_pos", 0.3f }, { "e1_a", 1 }, { "e1_d", 350 }, { "e1_s", 0 }, { "e1_r", 300 }, { "f_cut", 2200 }, { "f_res", 0.25f },
                { "e2_a", 0 }, { "e2_d", 220 }, { "e2_s", 0 }, { "u_voices", 2 }, { "u_detune", 8 } },
              { { E2, "f_cut", 0.35f } } },
            { "Marimba Cell", "Pluck", 5, 1,
              { { "o1_pos", 0.6f }, { "e1_d", 250 }, { "e1_s", 0 }, { "e1_r", 200 }, { "f_type", 1 }, { "f_cut", 3500 } }, {} },
            { "Chip Pluck", "Pluck", 8, 1,
              { { "o1_pos", 0.5f }, { "e1_d", 180 }, { "e1_s", 0 }, { "e1_r", 100 }, { "f_on", 0 } }, {} },
            // ---- Pad
            { "Glass Choir", "Pad", 3, 0,
              { { "o1_pos", 0.5f }, { "o2_on", 1 }, { "o2_pos", 0.33f }, { "o2_level", 0.55f },
                { "o1_f1", 0 }, { "o1_f2", 1 }, { "f2_on", 1 }, { "f2_type", 6 }, { "f2_vowel", 0.25f }, { "f2_res", 0.5f },
                { "f_cut", 3000 }, { "u_voices", 6 }, { "u_detune", 20 }, { "u_width", 0.9f },
                { "e1_a", 900 }, { "e1_d", 800 }, { "e1_s", 0.8f }, { "e1_r", 1800 }, { "l1_rate", 0.15f }, { "l2_rate", 0.1f } },
              { { L1, "f2_vowel", 0.3f }, { L2, "o1_pos", 0.2f } } },
            { "Slow Neurons", "Pad", 1, 1,
              { { "o1_pos", 0.4f }, { "l1_rate", 0.12f }, { "e1_a", 1500 }, { "e1_s", 0.85f }, { "e1_r", 2500 },
                { "u_voices", 4 }, { "u_detune", 15 }, { "f_cut", 2500 } },
              { { L1, "o1_pos", 0.35f } } },
            { "Myelin Strings", "Pad", 0, 1,
              { { "o1_pos", 0.66f }, { "u_voices", 8 }, { "u_detune", 25 }, { "u_width", 1 }, { "e1_a", 600 }, { "e1_s", 0.9f }, { "e1_r", 1500 },
                { "f_cut", 3500 }, { "f_res", 0.1f }, { "l3_rate", 5 }, { "l3_depth", 1 } },
              { { L3, "o1_fine", 0.04f } } },
            // ---- Synth
            { "Super Axone", "Synth", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_oct", 1 }, { "o2_level", 0.5f },
                { "u_voices", 8 }, { "u_detune", 30 }, { "f_cut", 8000 }, { "e1_a", 5 }, { "e1_d", 300 }, { "e1_s", 0.8f }, { "e1_r", 300 } }, {} },
            { "Square Keys", "Synth", 2, 1,
              { { "o1_pos", 0.2f }, { "l1_rate", 0.4f }, { "f_type", 1 }, { "f_cut", 4000 } },
              { { L1, "o1_pos", 0.4f } } },
            { "Sync Stab", "Synth", 4, 1,
              { { "o1_pos", 0.3f }, { "e2_d", 300 }, { "e2_s", 0 }, { "e1_d", 400 }, { "e1_s", 0.3f } },
              { { E2, "o1_pos", 0.6f } } },
            // ---- Lead
            { "Vibrato Lead", "Lead", 0, 1,
              { { "o1_pos", 0.66f }, { "g_on", 1 }, { "g_time", 90 }, { "g_legato", 1 }, { "l3_rate", 6 }, { "l3_depth", 0 },
                { "f_type", 5 }, { "f_cut", 3000 }, { "f_res", 0.3f }, { "u_voices", 2 }, { "u_detune", 10 } },
              { { L3, "o1_fine", 0.15f }, { M1, "l3_depth", 1.0f } } },
            { "Sync Lead", "Lead", 4, 1,
              { { "o1_pos", 0.5f }, { "g_on", 1 }, { "g_time", 60 }, { "e2_d", 600 }, { "e2_s", 0.2f } },
              { { E2, "o1_pos", 0.4f } } },
            // ---- Drone
            { "Deep Drone", "Drone", 6, 7,
              { { "o1_pos", 0.5f }, { "o2_on", 1 }, { "o2_pos", 0.2f }, { "o2_level", 0.5f }, { "o2_oct", -1 },
                { "n_on", 1 }, { "n_level", 0.2f }, { "n_color", -0.4f }, { "e1_a", 2000 }, { "e1_s", 1 }, { "e1_r", 4000 },
                { "l1_rate", 0.05f }, { "f_cut", 1200 }, { "f_res", 0.4f } },
              { { L1, "f_cut", 0.3f } } },
            { "Petri Air", "Drone", 1, 1,
              { { "o1_pos", 0.7f }, { "n_on", 1 }, { "n_level", 0.35f }, { "n_color", 0.3f }, { "n_f1", 0 }, { "n_f2", 1 },
                { "f2_on", 1 }, { "f2_type", 6 }, { "e1_a", 1800 }, { "e1_s", 1 }, { "e1_r", 3000 }, { "l2_rate", 0.08f } },
              { { L2, "f2_vowel", 0.5f } } },
            // ---- Keys
            { "Soft Organ", "Keys", 6, 1,
              { { "o1_pos", 0.4f }, { "e1_a", 5 }, { "e1_d", 200 }, { "e1_s", 0.9f }, { "e1_r", 200 }, { "f_type", 1 }, { "f_cut", 6000 } }, {} },
            { "Bell Keys", "Keys", 5, 1,
              { { "o1_pos", 0.45f }, { "e1_d", 1200 }, { "e1_s", 0.2f }, { "e1_r", 800 } }, {} },
            // ---- FX
            { "Noise Sweep", "FX", 0, 1,
              { { "o1_on", 0 }, { "n_on", 1 }, { "n_level", 0.7f }, { "f_type", 3 }, { "f_cut", 800 }, { "f_res", 0.6f },
                { "l1_rate", 0.25f }, { "l1_shape", 1 } },
              { { L1, "f_cut", 0.5f } } },
            { "Formant Talk", "FX", 0, 1,
              { { "o1_pos", 0.66f }, { "f_type", 6 }, { "f_vowel", 0 }, { "f_res", 0.6f }, { "l1_rate", 1.5f } },
              { { L1, "f_vowel", 0.5f } } },
            // ---- Arp
            { "Chip Arp", "Arp", 8, 1,
              { { "o1_pos", 0.7f }, { "e1_d", 120 }, { "e1_s", 0 }, { "e1_r", 80 }, { "l1_sync", 1 }, { "l1_div", 4 }, { "l1_shape", 4 }, { "l1_retrig", 1 } },
              { { L1, "o1_pos", 0.4f } } },
            { "Neuron Arp", "Arp", 1, 1,
              { { "o1_pos", 0.6f }, { "e1_d", 160 }, { "e1_s", 0 }, { "e2_d", 180 }, { "e2_s", 0 }, { "f_type", 5 }, { "f_cut", 900 }, { "f_res", 0.5f } },
              { { E2, "f_cut", 0.4f } } },
            // ==== 1.1.8 : basses neurofunk
            { "Rust Reese", "Bass", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_fine", 18 }, { "o2_level", 0.7f },
                { "u_voices", 4 }, { "u_detune", 28 }, { "u_width", 0.7f }, { "u_cut", 140 },
                { "f_type", 5 }, { "f_cut", 650 }, { "f_res", 0.3f }, { "f_drive", 0.55f },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.6f }, { "s_f1", 0 }, { "s_out", 1 },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 40 }, { "l1_sync", 1 }, { "l1_div", 1 }, { "l1_retrig", 1 } },
              { { L1, "f_cut", 0.25f }, { M1, "f_drive", 0.4f } } },
            { "Talking Growl", "Bass", 7, 1,
              { { "o1_pos", 0.4f }, { "u_voices", 2 }, { "u_detune", 12 },
                { "f_type", 6 }, { "f_cut", 1000 }, { "f_vowel", 0.2f }, { "f_res", 0.55f }, { "f_drive", 0.4f },
                { "l1_sync", 1 }, { "l1_div", 3 }, { "l1_shape", 1 }, { "l1_retrig", 1 },
                { "l2_sync", 1 }, { "l2_div", 2 }, { "l2_shape", 2 }, { "l2_retrig", 1 },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.6f }, { "s_f1", 0 }, { "s_out", 1 }, { "mono", 1 } },
              { { L1, "f_vowel", 0.45f }, { L2, "o1_pos", 0.35f }, { M1, "o1_bend", 0.6f } } },
            { "Metal Snarl", "Bass", 4, 1,
              { { "o1_pos", 0.55f }, { "o1_bend", 0.35f }, { "f_type", 5 }, { "f_cut", 1200 }, { "f_res", 0.45f }, { "f_drive", 0.7f },
                { "e2_a", 0 }, { "e2_d", 180 }, { "e2_s", 0.15f }, { "l1_sync", 1 }, { "l1_div", 4 }, { "l1_retrig", 1 },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.55f }, { "s_f1", 0 }, { "s_out", 1 }, { "mono", 1 } },
              { { E2, "f_cut", 0.3f }, { L1, "o1_bend", 0.4f } } },
            { "Hollow Neuro", "Bass", 1, 7,
              { { "o1_pos", 0.5f }, { "o2_on", 1 }, { "o2_pos", 0.6f }, { "o2_fine", -10 }, { "o2_level", 0.6f },
                { "o1_f2", 0.5f }, { "f_type", 0 }, { "f_cut", 800 }, { "f_res", 0.4f }, { "f_drive", 0.5f },
                { "f2_on", 1 }, { "f2_type", 6 }, { "f2_vowel", 0.6f }, { "f2_res", 0.5f },
                { "l1_sync", 1 }, { "l1_div", 2 }, { "l1_retrig", 1 },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.55f }, { "s_f1", 0 }, { "s_out", 1 }, { "mono", 1 } },
              { { L1, "f2_vowel", 0.4f }, { L1, "f_cut", 0.2f } } },
            { "Stepped Wobble", "Bass", 0, 1,
              { { "o1_pos", 0.66f }, { "u_voices", 3 }, { "u_detune", 15 },
                { "f_type", 5 }, { "f_cut", 500 }, { "f_res", 0.55f }, { "f_drive", 0.5f },
                { "l1_sync", 1 }, { "l1_div", 4 }, { "l1_shape", 4 }, { "l1_retrig", 1 },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.6f }, { "s_f1", 0 }, { "s_out", 1 }, { "mono", 1 } },
              { { L1, "f_cut", 0.4f } } },
            { "Pressure Bass", "Bass", 7, 1,
              { { "o1_pos", 0.75f }, { "o1_bend", -0.4f }, { "u_voices", 6 }, { "u_detune", 35 }, { "u_width", 0.9f }, { "u_cut", 180 },
                { "f_type", 0 }, { "f_cut", 1800 }, { "f_res", 0.2f }, { "f_drive", 0.35f }, { "e2_d", 300 }, { "e2_s", 0.3f },
                { "s_on", 1 }, { "s_oct", -1 }, { "s_level", 0.6f }, { "s_f1", 0 }, { "s_out", 1 }, { "mono", 1 } },
              { { E2, "f_cut", 0.25f }, { M1, "o1_pos", 0.25f }, { M2, "o1_bend", 0.5f } } },
            // ==== synths neuro
            { "Chrome Stab", "Synth", 4, 7,
              { { "o1_pos", 0.7f }, { "o2_on", 1 }, { "o2_pos", 0.5f }, { "o2_semi", 7 }, { "o2_level", 0.6f },
                { "u_voices", 4 }, { "u_detune", 20 }, { "f_type", 5 }, { "f_cut", 2500 }, { "f_res", 0.35f }, { "f_drive", 0.6f },
                { "e1_a", 1 }, { "e1_d", 220 }, { "e1_s", 0 }, { "e1_r", 120 }, { "e2_d", 160 }, { "e2_s", 0 } },
              { { E2, "f_cut", 0.35f }, { E2, "o1_bend", 0.3f } } },
            { "Formant Shriek", "Lead", 7, 1,
              { { "o1_pos", 0.5f }, { "f_type", 6 }, { "f_cut", 1400 }, { "f_vowel", 0.4f }, { "f_res", 0.7f }, { "f_drive", 0.5f },
                { "l1_rate", 3 }, { "l1_shape", 1 }, { "mono", 1 }, { "g_on", 1 }, { "g_time", 70 }, { "g_legato", 1 } },
              { { L1, "f_vowel", 0.3f }, { M1, "o1_bend", 0.7f } } },
            { "Grinder Lead", "Lead", 4, 1,
              { { "o1_pos", 0.8f }, { "o1_bend", 0.5f }, { "u_voices", 3 }, { "u_detune", 14 },
                { "f_type", 5 }, { "f_cut", 3500 }, { "f_res", 0.25f }, { "f_drive", 0.8f },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 50 }, { "l3_rate", 5.5f }, { "l3_depth", 0.6f } },
              { { L3, "o1_fine", 0.05f }, { M1, "o1_bend", 0.4f } } },
            { "Glitch Shards", "Synth", 8, 1,
              { { "o1_pos", 0.6f }, { "f_type", 3 }, { "f_cut", 2000 }, { "f_res", 0.5f },
                { "e1_d", 150 }, { "e1_s", 0.2f }, { "e1_r", 100 },
                { "l1_sync", 1 }, { "l1_div", 4 }, { "l1_shape", 4 }, { "l1_retrig", 1 } },
              { { L1, "o1_pos", 0.5f }, { L1, "f_cut", 0.3f } } },
            // ==== synthwave : claviers
            { "Night Drive EP", "Keys", 5, 0,
              { { "o1_pos", 0.35f }, { "o2_on", 1 }, { "o2_pos", 0.33f }, { "o2_level", 0.45f }, { "u_voices", 2 }, { "u_detune", 6 },
                { "e1_a", 2 }, { "e1_d", 1400 }, { "e1_s", 0.25f }, { "e1_r", 700 }, { "f_type", 1 }, { "f_cut", 4500 },
                { "l3_rate", 4.5f }, { "l3_depth", 0.4f } },
              { { L3, "o1_fine", 0.02f } } },
            { "Neon Piano", "Keys", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 1.0f }, { "o2_oct", 1 }, { "o2_level", 0.35f },
                { "e1_a", 1 }, { "e1_d", 900 }, { "e1_s", 0.15f }, { "e1_r", 500 },
                { "f_type", 0 }, { "f_cut", 2200 }, { "f_res", 0.15f }, { "f_key", 0.5f }, { "e2_d", 700 }, { "e2_s", 0.1f } },
              { { E2, "f_cut", 0.3f } } },
            { "Sunset Pluck", "Keys", 2, 1,
              { { "o1_pos", 0.4f }, { "u_voices", 3 }, { "u_detune", 12 }, { "u_width", 0.8f },
                { "e1_d", 450 }, { "e1_s", 0 }, { "e1_r", 350 }, { "f_cut", 1600 }, { "f_res", 0.3f },
                { "e2_d", 260 }, { "e2_s", 0 }, { "l1_rate", 0.3f } },
              { { E2, "f_cut", 0.4f }, { L1, "o1_pos", 0.2f } } },
            { "Chorus Keys", "Keys", 0, 0,
              { { "o1_pos", 0.33f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_fine", 7 }, { "o2_level", 0.5f },
                { "u_voices", 4 }, { "u_detune", 16 }, { "u_width", 1 },
                { "e1_a", 4 }, { "e1_d", 600 }, { "e1_s", 0.6f }, { "e1_r", 400 }, { "f_type", 1 }, { "f_cut", 3200 }, { "l1_rate", 0.6f } },
              { { L1, "o2_fine", 0.03f } } },
            // ==== synthwave : nappes
            { "Retro Horizon", "Pad", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_fine", -9 }, { "o2_level", 0.6f },
                { "u_voices", 8 }, { "u_detune", 30 }, { "u_width", 1 },
                { "e1_a", 1200 }, { "e1_d", 1500 }, { "e1_s", 0.85f }, { "e1_r", 2200 },
                { "f_type", 0 }, { "f_cut", 1100 }, { "f_res", 0.2f },
                { "e2_a", 2500 }, { "e2_d", 3000 }, { "e2_s", 0.6f }, { "e2_r", 2000 }, { "l1_rate", 0.08f } },
              { { E2, "f_cut", 0.3f }, { L1, "f_cut", 0.08f } } },
            { "VHS Choir", "Pad", 3, 1,
              { { "o1_pos", 0.4f }, { "o1_f1", 0 }, { "o1_f2", 1 }, { "f2_on", 1 }, { "f2_type", 6 }, { "f2_vowel", 0.5f }, { "f2_res", 0.45f },
                { "u_voices", 6 }, { "u_detune", 22 }, { "e1_a", 1500 }, { "e1_s", 0.9f }, { "e1_r", 2500 },
                { "n_on", 1 }, { "n_level", 0.08f }, { "n_color", 0.4f }, { "n_f1", 0 }, { "n_out", 1 },
                { "l1_rate", 0.2f }, { "l3_rate", 5 }, { "l3_depth", 0.3f } },
              { { L1, "f2_vowel", 0.2f }, { L3, "o1_fine", 0.03f } } },
            { "Arcade Dusk", "Pad", 2, 1,
              { { "o1_pos", 0.5f }, { "u_voices", 5 }, { "u_detune", 18 }, { "e1_a", 800 }, { "e1_s", 0.8f }, { "e1_r", 1600 },
                { "f_type", 1 }, { "f_cut", 2600 }, { "l2_rate", 0.25f } },
              { { L2, "o1_pos", 0.35f } } },
            { "Laser Grid", "Pad", 4, 1,
              { { "o1_pos", 0.3f }, { "u_voices", 8 }, { "u_detune", 25 }, { "u_width", 1 },
                { "f_type", 0 }, { "f_cut", 3000 }, { "f_res", 0.35f }, { "e1_a", 600 }, { "e1_s", 0.9f }, { "e1_r", 1800 },
                { "l1_rate", 0.07f }, { "l2_rate", 0.15f } },
              { { L1, "o1_pos", 0.4f }, { L2, "f_cut", 0.12f } } },
            // ==== basses cheap (synthwave, hip-hop, trip-hop)
            { "Cassette Saw Bass", "Bass", 0, 1,
              { { "o1_pos", 0.66f }, { "u_on", 0 }, { "mono", 1 }, { "g_on", 1 }, { "g_time", 35 },
                { "f_type", 1 }, { "f_cut", 450 }, { "f_res", 0.35f }, { "f_key", 0.3f },
                { "e1_a", 1 }, { "e1_d", 400 }, { "e1_s", 0.6f }, { "e1_r", 120 }, { "e2_d", 180 }, { "e2_s", 0.1f } },
              { { E2, "f_cut", 0.3f } } },
            { "Pulse Runner", "Bass", 0, 1,
              { { "o1_pos", 1.0f }, { "u_on", 0 }, { "mono", 1 }, { "f_type", 0 }, { "f_cut", 700 }, { "f_res", 0.25f },
                { "e1_d", 250 }, { "e1_s", 0.5f }, { "e1_r", 100 }, { "e2_d", 120 }, { "e2_s", 0 } },
              { { E2, "f_cut", 0.35f } } },
            { "Boom Sub 808", "Bass", 0, 1,
              { { "o1_on", 0 }, { "u_on", 0 }, { "s_on", 1 }, { "s_shape", 0 }, { "s_oct", 0 }, { "s_level", 0.9f }, { "s_f1", 1 }, { "s_out", 0 },
                { "f_type", 0 }, { "f_cut", 900 }, { "f_drive", 0.6f }, { "mono", 1 }, { "g_on", 1 }, { "g_time", 60 },
                { "e1_a", 1 }, { "e1_d", 1600 }, { "e1_s", 0 }, { "e1_r", 400 } }, {} },
            { "Dusty Round", "Bass", 0, 1,
              { { "o1_pos", 0.33f }, { "o1_oct", -1 }, { "u_on", 0 }, { "s_on", 1 }, { "s_shape", 3 }, { "s_oct", -1 }, { "s_level", 0.6f },
                { "f_type", 1 }, { "f_cut", 380 }, { "f_res", 0.1f }, { "f_drive", 0.35f },
                { "e1_a", 3 }, { "e1_d", 600 }, { "e1_s", 0.7f }, { "e1_r", 180 }, { "mono", 1 } }, {} },
            { "Smoky Low", "Bass", 6, 1,
              { { "o1_pos", 0.2f }, { "u_on", 0 }, { "f_type", 0 }, { "f_cut", 260 }, { "f_res", 0.2f }, { "f_drive", 0.25f },
                { "e1_a", 8 }, { "e1_d", 900 }, { "e1_s", 0.6f }, { "e1_r", 300 },
                { "n_on", 1 }, { "n_level", 0.06f }, { "n_color", -0.5f },
                { "s_on", 1 }, { "s_shape", 0 }, { "s_oct", -1 }, { "s_level", 0.5f },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 80 } }, {} },
            { "Velvet Dub", "Bass", 0, 1,
              { { "o1_pos", 0.5f }, { "u_on", 0 }, { "f_type", 5 }, { "f_cut", 320 }, { "f_res", 0.45f }, { "f_drive", 0.3f },
                { "e2_a", 5 }, { "e2_d", 500 }, { "e2_s", 0.2f }, { "l1_rate", 0.15f },
                { "s_on", 1 }, { "s_shape", 3 }, { "s_oct", -1 }, { "s_level", 0.5f }, { "mono", 1 } },
              { { E2, "f_cut", 0.15f }, { L1, "f_cut", 0.06f } } },
            // ==== 1.1.12 : cuivres synthwave (esprit polysynth analogique des annees 80)
            { "Neon Brass 86", "Synth", 0, 0,
              { { "o1_pos", 0.66f }, { "o2_on", 1 }, { "o2_pos", 0.66f }, { "o2_fine", -6 }, { "o2_level", 0.6f },
                { "u_voices", 3 }, { "u_detune", 9 }, { "u_width", 0.6f },
                { "f_type", 0 }, { "f_cut", 900 }, { "f_res", 0.2f }, { "f_key", 0.4f },
                { "e1_a", 40 }, { "e1_d", 300 }, { "e1_s", 0.85f }, { "e1_r", 350 },
                { "e2_a", 120 }, { "e2_d", 600 }, { "e2_s", 0.4f }, { "e2_r", 400 },
                { "l3_rate", 5.5f }, { "l3_depth", 0 } },
              { { E2, "f_cut", 0.35f }, { L3, "o1_fine", 0.04f }, { L3, "o2_fine", 0.04f }, { M1, "l3_depth", 1.0f } } },
            // ==== 1.1.76 : nappes facon synthese FM numerique des annees 80 (tables 18 a 21).
            // ENV 2 ouvre l'indice de modulation, macro 1 = brillance, chorus et reverb comme a l'epoque
            { "FM Crystal Pad", "Pad", 19, 18,
              { { "master", 0.84f }, { "o1_pos", 0.22f }, { "o2_on", 1 }, { "o2_pos", 0.18f }, { "o2_level", 0.55f }, { "o2_fine", 7 },
                { "u_voices", 3 }, { "u_detune", 8 }, { "u_width", 0.85f },
                { "e1_a", 450 }, { "e1_d", 2500 }, { "e1_s", 0.75f }, { "e1_r", 2600 },
                { "e2_a", 900 }, { "e2_d", 3500 }, { "e2_s", 0.35f }, { "e2_r", 2500 },
                { "f_type", 1 }, { "f_cut", 11000 }, { "f_res", 0.05f }, { "l1_rate", 0.13f }, { "l2_rate", 0.09f },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_rate", 0.45f }, { "ch_depth", 0.5f }, { "ch_mix", 0.5f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 4.0f }, { "rv_mix", 0.34f } },
              { { E2, "o1_pos", 0.35f }, { L1, "o2_pos", 0.16f }, { L2, "o1_pos", 0.08f }, { M1, "o1_pos", 0.45f }, { M1, "o2_pos", 0.35f } } },
            { "FM Tine Pad", "Pad", 18, 18,
              { { "master", 0.71f }, { "o1_pos", 0.2f }, { "o1_fine", -6 }, { "o2_on", 1 }, { "o2_pos", 0.35f }, { "o2_fine", 6 }, { "o2_level", 0.6f },
                { "u_voices", 2 }, { "u_detune", 6 }, { "u_width", 0.8f },
                { "e1_a", 180 }, { "e1_d", 3000 }, { "e1_s", 0.6f }, { "e1_r", 1800 },
                { "e2_a", 2 }, { "e2_d", 1600 }, { "e2_s", 0.15f }, { "e2_r", 1200 },
                { "f_type", 1 }, { "f_cut", 7500 }, { "f_res", 0.05f }, { "f_key", 0.3f }, { "l1_rate", 0.2f },
                { "ch_on", 1 }, { "ch_voices", 2 }, { "ch_rate", 0.7f }, { "ch_depth", 0.55f }, { "ch_mix", 0.55f },
                { "rv_on", 1 }, { "rv_model", 2 }, { "rv_decay", 3.0f }, { "rv_mix", 0.28f } },
              { { E2, "o1_pos", 0.4f }, { E2, "o2_pos", 0.25f }, { L1, "o2_pos", 0.08f }, { M1, "o1_pos", 0.45f }, { M1, "o2_pos", 0.4f } } },
            { "FM Strings 83", "Pad", 20, 20,
              { { "master", 0.71f }, { "o1_pos", 0.45f }, { "o1_fine", -8 }, { "o2_on", 1 }, { "o2_pos", 0.3f }, { "o2_fine", 9 }, { "o2_level", 0.65f },
                { "u_voices", 4 }, { "u_detune", 12 }, { "u_width", 1 },
                { "e1_a", 650 }, { "e1_d", 1500 }, { "e1_s", 0.88f }, { "e1_r", 1500 },
                { "e2_a", 1200 }, { "e2_d", 2500 }, { "e2_s", 0.6f }, { "e2_r", 1500 },
                { "f_type", 1 }, { "f_cut", 6500 }, { "f_res", 0.08f }, { "f_key", 0.35f },
                { "l1_rate", 0.17f }, { "l3_rate", 5.2f }, { "l3_depth", 0.35f },
                { "ch_on", 1 }, { "ch_voices", 2 }, { "ch_rate", 0.85f }, { "ch_depth", 0.6f }, { "ch_mix", 0.55f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 2.8f }, { "rv_mix", 0.3f } },
              { { E2, "o1_pos", 0.25f }, { L1, "o2_pos", 0.15f }, { L3, "o1_fine", 0.025f }, { M1, "o1_pos", 0.4f }, { M1, "f_cut", 0.2f } } },
            { "FM Digital Choir", "Pad", 21, 21,
              { { "master", 1.0f }, { "o1_pos", 0.2f }, { "o1_fine", -5 }, { "o2_on", 1 }, { "o2_pos", 0.65f }, { "o2_fine", 7 }, { "o2_level", 0.45f },
                { "u_voices", 4 }, { "u_detune", 11 }, { "u_width", 0.95f },
                { "e1_a", 800 }, { "e1_d", 1500 }, { "e1_s", 0.9f }, { "e1_r", 2200 },
                { "f_type", 1 }, { "f_cut", 8000 }, { "f_res", 0.05f },
                { "l1_rate", 0.11f }, { "l2_rate", 0.07f }, { "l3_rate", 4.8f }, { "l3_depth", 0.3f },
                { "n_on", 1 }, { "n_level", 0.05f }, { "n_color", 0.35f },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_rate", 0.5f }, { "ch_depth", 0.55f }, { "ch_mix", 0.5f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 4.5f }, { "rv_mix", 0.4f } },
              { { L1, "o1_pos", 0.22f }, { L2, "o2_pos", -0.2f }, { L3, "o1_fine", 0.02f }, { M1, "o1_pos", 0.5f } } },
            { "FM Frozen Bells", "Pad", 19, 19,
              { { "master", 1.0f }, { "o1_pos", 0.15f }, { "o2_on", 1 }, { "o2_pos", 0.5f }, { "o2_oct", 1 }, { "o2_fine", 5 }, { "o2_level", 0.3f },
                { "u_voices", 2 }, { "u_detune", 7 }, { "u_width", 0.9f },
                { "e1_a", 25 }, { "e1_d", 4500 }, { "e1_s", 0.45f }, { "e1_r", 3500 },
                { "e2_a", 1 }, { "e2_d", 2200 }, { "e2_s", 0.1f }, { "e2_r", 2500 },
                { "f_type", 1 }, { "f_cut", 12000 }, { "f_res", 0.05f }, { "l1_rate", 0.15f },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_rate", 0.35f }, { "ch_depth", 0.4f }, { "ch_mix", 0.4f },
                { "dl_on", 1 }, { "dl_mix", 0.18f }, { "dl_fb", 0.4f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 5.0f }, { "rv_mix", 0.42f } },
              { { E2, "o1_pos", 0.5f }, { E2, "o2_pos", 0.3f }, { L1, "o1_pos", 0.1f }, { M1, "o1_pos", 0.4f } } },
            // ==== 1.1.77 : sons facon synthe analogique a filtre en echelle (tous prefixes "MOG").
            // Tables 100+ = oscillateurs analogiques (101 triangle, 102 requin, 103 scie, 104 carre, 105 pulse),
            // 16 / 17 = Mono Saw / Mono Square ; f_type 16 = ladder 24 dB. Macro 1 = ouverture du filtre.
            // ---- basses
            { "MOG Fat Bass", "Bass", 103, 104,
              { { "master", 1.21f }, { "o2_on", 1 }, { "o2_oct", -1 }, { "o2_fine", 6 }, { "o2_level", 0.6f }, { "u_on", 0 },
                { "s_on", 1 }, { "s_shape", 3 }, { "s_oct", -1 }, { "s_level", 0.5f }, { "s_f1", 1 }, { "s_f2", 0 },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 45 }, { "g_legato", 1 },
                { "f_type", 16 }, { "f_cut", 260 }, { "f_res", 0.28f }, { "f_drive", 0.45f }, { "f_key", 0.3f },
                { "e1_a", 2 }, { "e1_d", 600 }, { "e1_s", 0.85f }, { "e1_r", 120 },
                { "e2_a", 1 }, { "e2_d", 320 }, { "e2_s", 0.15f }, { "e2_r", 200 } },
              { { E2, "f_cut", 0.28f }, { M1, "f_cut", 0.3f }, { M2, "f_res", 0.4f } } },
            { "MOG Deep Round", "Bass", 101, 100,
              { { "master", 0.96f }, { "o2_on", 1 }, { "o2_oct", -1 }, { "o2_level", 0.7f }, { "u_on", 0 },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 70 }, { "g_legato", 1 },
                { "f_type", 16 }, { "f_cut", 420 }, { "f_res", 0.12f }, { "f_drive", 0.3f }, { "f_key", 0.3f },
                { "e1_a", 4 }, { "e1_d", 900 }, { "e1_s", 0.9f }, { "e1_r", 180 },
                { "e2_a", 1 }, { "e2_d", 450 }, { "e2_s", 0.3f }, { "e2_r", 200 } },
              { { E2, "f_cut", 0.15f }, { M1, "f_cut", 0.35f }, { M2, "f_drive", 0.5f } } },
            { "MOG Squelch Bass", "Bass", 103, 105,
              { { "master", 0.91f }, { "o2_on", 1 }, { "o2_oct", -1 }, { "o2_level", 0.4f }, { "u_on", 0 },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 80 }, { "g_legato", 1 },
                { "f_type", 16 }, { "f_cut", 190 }, { "f_res", 0.68f }, { "f_drive", 0.55f }, { "f_key", 0.35f },
                { "e1_a", 1 }, { "e1_d", 400 }, { "e1_s", 0.7f }, { "e1_r", 90 },
                { "e2_a", 1 }, { "e2_d", 230 }, { "e2_s", 0.0f }, { "e2_r", 120 } },
              { { E2, "f_cut", 0.42f }, { M1, "f_cut", 0.25f }, { M2, "f_res", 0.25f } } },
            { "MOG Funk Bass", "Bass", 104, 103,
              { { "master", 1.38f }, { "o1_pos", 0.35f }, { "o2_on", 1 }, { "o2_fine", -8 }, { "o2_level", 0.55f }, { "u_on", 0 },
                { "s_on", 1 }, { "s_shape", 2 }, { "s_oct", -1 }, { "s_level", 0.35f }, { "s_f1", 1 }, { "s_f2", 0 },
                { "mono", 1 },
                { "f_type", 7 }, { "f_cut", 330 }, { "f_res", 0.45f }, { "f_drive", 0.35f }, { "f_key", 0.4f },
                { "e1_a", 1 }, { "e1_d", 260 }, { "e1_s", 0.45f }, { "e1_r", 70 },
                { "e2_a", 0 }, { "e2_d", 130 }, { "e2_s", 0.05f }, { "e2_r", 80 } },
              { { E2, "f_cut", 0.38f }, { M1, "f_cut", 0.3f }, { M2, "f_res", 0.4f } } },
            // ---- synths
            { "MOG Brass", "Synth", 103, 103,
              { { "master", 0.52f }, { "o1_fine", -7 }, { "o2_on", 1 }, { "o2_fine", 11 }, { "o2_level", 0.75f }, { "u_on", 0 },
                { "f_type", 16 }, { "f_cut", 620 }, { "f_res", 0.14f }, { "f_drive", 0.3f }, { "f_key", 0.4f },
                { "e1_a", 35 }, { "e1_d", 500 }, { "e1_s", 0.85f }, { "e1_r", 220 },
                { "e2_a", 90 }, { "e2_d", 650 }, { "e2_s", 0.45f }, { "e2_r", 300 }, { "l3_rate", 5.3f }, { "l3_depth", 0.3f },
                { "rv_on", 1 }, { "rv_model", 0 }, { "rv_decay", 1.4f }, { "rv_mix", 0.16f } },
              { { E2, "f_cut", 0.3f }, { M1, "f_cut", 0.3f }, { L3, "o2_fine", 0.025f } } },
            { "MOG Fifth Stack", "Synth", 103, 103,
              { { "master", 0.54f }, { "o2_on", 1 }, { "o2_semi", 7 }, { "o2_level", 0.6f }, { "u_voices", 2 }, { "u_detune", 9 },
                { "s_on", 1 }, { "s_shape", 2 }, { "s_oct", -1 }, { "s_level", 0.35f }, { "s_f1", 1 }, { "s_f2", 0 },
                { "f_type", 16 }, { "f_cut", 900 }, { "f_res", 0.3f }, { "f_drive", 0.4f }, { "f_key", 0.4f },
                { "e1_a", 3 }, { "e1_d", 500 }, { "e1_s", 0.8f }, { "e1_r", 250 },
                { "e2_a", 1 }, { "e2_d", 420 }, { "e2_s", 0.25f }, { "e2_r", 300 },
                { "dl_on", 1 }, { "dl_mix", 0.16f }, { "dl_fb", 0.3f } },
              { { E2, "f_cut", 0.24f }, { M1, "f_cut", 0.3f }, { M2, "f_res", 0.35f } } },
            { "MOG Shark Solo", "Synth", 102, 103,
              { { "master", 1.24f }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_fine", 7 }, { "o2_level", 0.35f }, { "u_on", 0 },
                { "mono", 1 }, { "g_on", 1 }, { "g_time", 90 }, { "g_legato", 1 },
                { "f_type", 16 }, { "f_cut", 1500 }, { "f_res", 0.35f }, { "f_drive", 0.5f }, { "f_key", 0.5f },
                { "e1_a", 3 }, { "e1_d", 400 }, { "e1_s", 0.85f }, { "e1_r", 220 },
                { "e2_a", 5 }, { "e2_d", 600 }, { "e2_s", 0.4f }, { "e2_r", 300 }, { "l3_rate", 5.6f }, { "l3_depth", 0.5f },
                { "dl_on", 1 }, { "dl_mix", 0.22f }, { "dl_fb", 0.38f },
                { "rv_on", 1 }, { "rv_model", 2 }, { "rv_decay", 2.0f }, { "rv_mix", 0.16f } },
              { { E2, "f_cut", 0.2f }, { M1, "f_cut", 0.3f }, { L3, "o1_fine", 0.05f }, { L3, "o2_fine", 0.05f } } },
            { "MOG Morph Sweep", "Synth", 16, 16,
              { { "master", 0.77f }, { "o1_pos", 0.4f }, { "o2_on", 1 }, { "o2_pos", 0.7f }, { "o2_fine", 9 }, { "o2_level", 0.6f },
                { "u_voices", 2 }, { "u_detune", 8 }, { "l1_rate", 0.25f }, { "l2_rate", 0.17f },
                { "f_type", 16 }, { "f_cut", 1500 }, { "f_res", 0.4f }, { "f_drive", 0.3f }, { "f_key", 0.4f },
                { "e1_a", 5 }, { "e1_d", 600 }, { "e1_s", 0.85f }, { "e1_r", 350 },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_mix", 0.35f } },
              { { L1, "o1_pos", 0.3f }, { L2, "o2_pos", -0.25f }, { M1, "f_cut", 0.3f } } },
            // ---- nappes
            { "MOG Warm Pad", "Pad", 103, 101,
              { { "master", 0.54f }, { "o1_fine", -7 }, { "o2_on", 1 }, { "o2_fine", 8 }, { "o2_level", 0.7f },
                { "u_voices", 4 }, { "u_detune", 12 }, { "u_width", 0.9f },
                { "f_type", 16 }, { "f_cut", 650 }, { "f_res", 0.15f }, { "f_drive", 0.2f }, { "f_key", 0.35f },
                { "e1_a", 900 }, { "e1_d", 1500 }, { "e1_s", 0.85f }, { "e1_r", 2200 },
                { "e2_a", 1800 }, { "e2_d", 2500 }, { "e2_s", 0.6f }, { "e2_r", 2000 }, { "l1_rate", 0.1f },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_rate", 0.4f }, { "ch_depth", 0.45f }, { "ch_mix", 0.45f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 3.2f }, { "rv_mix", 0.3f } },
              { { E2, "f_cut", 0.16f }, { L1, "f_cut", 0.05f }, { M1, "f_cut", 0.3f } } },
            { "MOG Wide Sweep", "Pad", 103, 103,
              { { "master", 0.36f }, { "o1_pan", -0.6f }, { "o1_f1", 1 }, { "o1_f2", 0 },
                { "o2_on", 1 }, { "o2_pan", 0.6f }, { "o2_fine", 10 }, { "o2_level", 0.75f }, { "o2_f1", 0 }, { "o2_f2", 1 },
                { "u_voices", 3 }, { "u_detune", 12 },
                { "f_type", 16 }, { "f_cut", 600 }, { "f_res", 0.48f },
                { "f2_on", 1 }, { "f2_type", 16 }, { "f2_cut", 1100 }, { "f2_res", 0.48f },
                { "e1_a", 700 }, { "e1_d", 1500 }, { "e1_s", 0.9f }, { "e1_r", 2500 },
                { "l1_rate", 0.09f }, { "l2_rate", 0.063f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 3.8f }, { "rv_mix", 0.32f } },
              { { L1, "f_cut", 0.16f }, { L2, "f2_cut", 0.16f }, { M1, "f_cut", 0.25f }, { M1, "f2_cut", 0.25f } } },
            { "MOG Dark Strings", "Pad", 103, 105,
              { { "master", 0.64f }, { "o1_fine", -10 }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_fine", 10 }, { "o2_level", 0.35f },
                { "u_voices", 6 }, { "u_detune", 16 }, { "u_width", 1 },
                { "f_type", 16 }, { "f_cut", 1500 }, { "f_res", 0.08f }, { "f_key", 0.4f },
                { "e1_a", 500 }, { "e1_d", 1200 }, { "e1_s", 0.9f }, { "e1_r", 1400 }, { "l3_rate", 5.0f }, { "l3_depth", 0.4f },
                { "ch_on", 1 }, { "ch_voices", 2 }, { "ch_rate", 0.8f }, { "ch_depth", 0.55f }, { "ch_mix", 0.55f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 2.6f }, { "rv_mix", 0.28f } },
              { { L3, "o1_fine", 0.02f }, { M1, "f_cut", 0.3f } } },
            { "MOG Slow Dawn", "Pad", 16, 101,
              { { "master", 0.64f }, { "o1_pos", 0.25f }, { "o2_on", 1 }, { "o2_oct", -1 }, { "o2_level", 0.5f },
                { "u_voices", 3 }, { "u_detune", 10 }, { "u_width", 0.9f },
                { "f_type", 16 }, { "f_cut", 300 }, { "f_res", 0.35f }, { "f_key", 0.35f },
                { "e1_a", 1400 }, { "e1_d", 2000 }, { "e1_s", 0.95f }, { "e1_r", 3500 },
                { "e2_a", 4000 }, { "e2_d", 4000 }, { "e2_s", 0.7f }, { "e2_r", 3000 }, { "l1_rate", 0.07f },
                { "dl_on", 1 }, { "dl_mix", 0.15f }, { "dl_fb", 0.4f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 5.0f }, { "rv_mix", 0.4f } },
              { { E2, "f_cut", 0.3f }, { L1, "o1_pos", 0.35f }, { M1, "f_cut", 0.3f } } },
            // ---- claviers
            { "MOG Mellow Keys", "Keys", 101, 104,
              { { "master", 0.64f }, { "o2_on", 1 }, { "o2_pos", 0.1f }, { "o2_level", 0.3f }, { "u_on", 0 },
                { "f_type", 16 }, { "f_cut", 900 }, { "f_res", 0.15f }, { "f_drive", 0.2f }, { "f_key", 0.6f },
                { "e1_a", 3 }, { "e1_d", 1600 }, { "e1_s", 0.35f }, { "e1_r", 450 },
                { "e2_a", 1 }, { "e2_d", 700 }, { "e2_s", 0.1f }, { "e2_r", 400 },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_mix", 0.35f },
                { "rv_on", 1 }, { "rv_model", 0 }, { "rv_decay", 1.6f }, { "rv_mix", 0.18f } },
              { { E2, "f_cut", 0.22f }, { M1, "f_cut", 0.3f } } },
            { "MOG Funk Clav", "Keys", 105, 104,
              { { "master", 0.53f }, { "o1_pos", 0.5f }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_level", 0.35f }, { "u_on", 0 },
                { "f_type", 7 }, { "f_cut", 1100 }, { "f_res", 0.45f }, { "f_drive", 0.3f }, { "f_key", 0.6f },
                { "e1_a", 1 }, { "e1_d", 700 }, { "e1_s", 0.15f }, { "e1_r", 110 },
                { "e2_a", 0 }, { "e2_d", 170 }, { "e2_s", 0.0f }, { "e2_r", 110 } },
              { { E2, "f_cut", 0.3f }, { M1, "f_cut", 0.3f }, { M2, "f_res", 0.35f } } },
            { "MOG Round Organ", "Keys", 101, 104,
              { { "master", 0.39f }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_level", 0.3f }, { "u_on", 0 },
                { "s_on", 1 }, { "s_shape", 3 }, { "s_oct", -1 }, { "s_level", 0.5f }, { "s_f1", 1 }, { "s_f2", 0 },
                { "f_type", 16 }, { "f_cut", 2200 }, { "f_res", 0.1f }, { "f_key", 0.4f },
                { "e1_a", 8 }, { "e1_d", 200 }, { "e1_s", 1 }, { "e1_r", 140 }, { "l3_rate", 6.0f }, { "l3_depth", 0.4f },
                { "ch_on", 1 }, { "ch_voices", 1 }, { "ch_rate", 1.2f }, { "ch_mix", 0.45f } },
              { { L3, "o1_fine", 0.025f }, { M1, "f_cut", 0.3f } } },
            // ---- plucks
            { "MOG Rubber Pluck", "Pluck", 103, 104,
              { { "master", 1.04f }, { "o2_on", 1 }, { "o2_fine", 7 }, { "o2_level", 0.5f }, { "u_on", 0 },
                { "f_type", 16 }, { "f_cut", 240 }, { "f_res", 0.5f }, { "f_drive", 0.35f }, { "f_key", 0.45f },
                { "e1_a", 1 }, { "e1_d", 500 }, { "e1_s", 0.0f }, { "e1_r", 280 },
                { "e2_a", 0 }, { "e2_d", 170 }, { "e2_s", 0.0f }, { "e2_r", 150 },
                { "dl_on", 1 }, { "dl_mix", 0.14f }, { "dl_fb", 0.28f } },
              { { E2, "f_cut", 0.45f }, { M1, "f_cut", 0.3f } } },
            { "MOG Bright Pluck", "Pluck", 103, 105,
              { { "master", 1.01f }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_level", 0.4f }, { "u_voices", 2 }, { "u_detune", 8 },
                { "f_type", 16 }, { "f_cut", 800 }, { "f_res", 0.3f }, { "f_key", 0.45f },
                { "e1_a", 1 }, { "e1_d", 700 }, { "e1_s", 0.0f }, { "e1_r", 500 },
                { "e2_a", 0 }, { "e2_d", 270 }, { "e2_s", 0.0f }, { "e2_r", 250 },
                { "dl_on", 1 }, { "dl_mix", 0.22f }, { "dl_fb", 0.4f },
                { "rv_on", 1 }, { "rv_model", 2 }, { "rv_decay", 2.0f }, { "rv_mix", 0.2f } },
              { { E2, "f_cut", 0.4f }, { M1, "f_cut", 0.3f } } },
            { "MOG Drop Pluck", "Pluck", 101, 102,
              { { "master", 0.89f }, { "o2_on", 1 }, { "o2_level", 0.55f }, { "o2_fine", -6 }, { "u_on", 0 },
                { "f_type", 16 }, { "f_cut", 320 }, { "f_res", 0.74f }, { "f_drive", 0.25f }, { "f_key", 0.55f },
                { "e1_a", 1 }, { "e1_d", 550 }, { "e1_s", 0.0f }, { "e1_r", 400 },
                { "e2_a", 0 }, { "e2_d", 130 }, { "e2_s", 0.0f }, { "e2_r", 120 },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 2.6f }, { "rv_mix", 0.3f } },
              { { E2, "f_cut", 0.4f }, { M1, "f_cut", 0.3f } } },
            // ---- arpeges : tenir UNE note. LFO 1 et 2 (carres, unipolaires) font les 4 hauteurs,
            // LFO 3 (rampe) referme le filtre a chaque pas
            { "MOG Octave Arp", "Arp", 103, 104,
              { { "master", 0.81f }, { "o2_on", 1 }, { "o2_fine", 7 }, { "o2_level", 0.45f }, { "u_on", 0 }, { "mono", 1 },
                { "f_type", 16 }, { "f_cut", 2600 }, { "f_res", 0.4f }, { "f_drive", 0.35f }, { "f_key", 0.3f },
                { "e1_a", 2 }, { "e1_d", 300 }, { "e1_s", 1 }, { "e1_r", 150 },
                { "l1_sync", 1 }, { "l1_div", 3 }, { "l1_shape", 3 }, { "l1_retrig", 1 }, { "l1_phase", 0.5f },
                { "l2_sync", 1 }, { "l2_div", 2 }, { "l2_shape", 3 }, { "l2_retrig", 1 }, { "l2_phase", 0.5f },
                { "l3_sync", 1 }, { "l3_div", 4 }, { "l3_shape", 2 }, { "l3_retrig", 1 }, { "l3_phase", 0.5f },
                { "dl_on", 1 }, { "dl_mix", 0.18f }, { "dl_fb", 0.35f } },
              { { L1, "pitch", 0.0972222f, 0 }, { L2, "pitch", 0.1666667f, 0 }, { L3, "f_cut", -0.34f, 0 }, { M1, "f_cut", 0.25f } } },
            { "MOG Minor Arp", "Arp", 104, 103,
              { { "master", 0.95f }, { "o1_pos", 0.2f }, { "o2_on", 1 }, { "o2_oct", -1 }, { "o2_level", 0.5f }, { "u_on", 0 }, { "mono", 1 },
                { "f_type", 16 }, { "f_cut", 2200 }, { "f_res", 0.48f }, { "f_drive", 0.35f }, { "f_key", 0.3f },
                { "e1_a", 2 }, { "e1_d", 300 }, { "e1_s", 1 }, { "e1_r", 150 },
                { "l1_sync", 1 }, { "l1_div", 3 }, { "l1_shape", 3 }, { "l1_retrig", 1 }, { "l1_phase", 0.5f },
                { "l2_sync", 1 }, { "l2_div", 2 }, { "l2_shape", 3 }, { "l2_retrig", 1 }, { "l2_phase", 0.5f },
                { "l3_sync", 1 }, { "l3_div", 4 }, { "l3_shape", 2 }, { "l3_retrig", 1 }, { "l3_phase", 0.5f },
                { "dl_on", 1 }, { "dl_mix", 0.2f }, { "dl_fb", 0.4f },
                { "rv_on", 1 }, { "rv_model", 2 }, { "rv_decay", 1.8f }, { "rv_mix", 0.15f } },
              { { L1, "pitch", 0.0416667f, 0 }, { L2, "pitch", 0.0972222f, 0 }, { L3, "f_cut", -0.34f, 0 }, { M1, "f_cut", 0.25f } } },
            { "MOG Major Run", "Arp", 102, 103,
              { { "master", 1.21f }, { "o2_on", 1 }, { "o2_oct", 1 }, { "o2_level", 0.3f }, { "u_on", 0 }, { "mono", 1 },
                { "f_type", 16 }, { "f_cut", 3000 }, { "f_res", 0.3f }, { "f_drive", 0.25f }, { "f_key", 0.3f },
                { "e1_a", 2 }, { "e1_d", 300 }, { "e1_s", 1 }, { "e1_r", 200 },
                { "l1_sync", 1 }, { "l1_div", 2 }, { "l1_shape", 3 }, { "l1_retrig", 1 }, { "l1_phase", 0.5f },
                { "l2_sync", 1 }, { "l2_div", 1 }, { "l2_shape", 3 }, { "l2_retrig", 1 }, { "l2_phase", 0.5f },
                { "l3_sync", 1 }, { "l3_div", 3 }, { "l3_shape", 2 }, { "l3_retrig", 1 }, { "l3_phase", 0.5f },
                { "dl_on", 1 }, { "dl_mix", 0.22f }, { "dl_fb", 0.4f },
                { "rv_on", 1 }, { "rv_model", 1 }, { "rv_decay", 2.4f }, { "rv_mix", 0.22f } },
              { { L1, "pitch", 0.0555556f, 0 }, { L2, "pitch", 0.0972222f, 0 }, { L3, "f_cut", -0.36f, 0 }, { M1, "f_cut", 0.25f } } },
        };
        return f;
    }
}

void AxoneProcessor::ensureFactoryPresets()
{
    presetsChanged();
    const auto root = presetRoot().getChildFile ("Usine");
    // 1.1.82 : depuis la 1.1.81 le dossier d'usine portait le nom traduit (Factory en anglais) : deux copies des sons d'usine,
    // dont l'une apparaissait comme des sons "utilisateur" supprimables, recreees au demarrage. On fusionne dans Usine.
    {
        const auto old = presetRoot().getChildFile ("Factory");
        if (old.isDirectory())
        {
            for (auto& f : old.findChildFiles (juce::File::findFiles, true, "*.axpreset"))
            {
                const auto twin = root.getChildFile (f.getRelativePathFrom (old));
                if (twin.existsAsFile()) f.deleteFile();   // meme son dans Usine (la version d'usine d'aujourd'hui fait foi)
            }
            for (auto& d : old.findChildFiles (juce::File::findDirectories, true))
                if (d.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) d.deleteRecursively();
            if (old.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) old.deleteRecursively();
            // les etoiles posees sur l'ancien chemin suivent
            auto rf = ratingsFile();
            if (auto xml = juce::XmlDocument::parse (rf))
            {
                bool changed = false;
                for (auto* e : xml->getChildIterator())
                    if (e->getStringAttribute ("file").startsWith ("Factory/")) { e->setAttribute ("file", "Usine/" + e->getStringAttribute ("file").fromFirstOccurrenceOf ("/", false, false)); changed = true; }
                if (changed) xml->writeTo (rf);
            }
        }
    }
    // sons refaits par l'utilisateur et le son Init (1.1.35), embarques : "<Section>__<Nom>.axpreset"
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const juce::String fn (BinaryData::originalFilenames[i]);
        if (! fn.endsWith (".axpreset") || ! fn.contains ("__")) continue;
        auto file = root.getChildFile (fn.upToFirstOccurrenceOf ("__", false, false)).getChildFile (fn.fromFirstOccurrenceOf ("__", false, false));
        int size = 0;
        const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
        // 1.1.61 : un son d'usine refait dans une nouvelle version remplace l'ancienne copie
        // (le dossier Usine n'appartient qu'aux sons d'usine ; les sons de l'utilisateur sont ailleurs)
        if (file.existsAsFile())
        {
            juce::MemoryBlock cur;
            if (file.loadFileAsData (cur) && cur.getSize() == (size_t) size && std::memcmp (cur.getData(), data, (size_t) size) == 0)
                continue;
        }
        file.getParentDirectory().createDirectory();
        file.replaceWithData (data, (size_t) size);
    }
    // 1.1.80 : les versions retouchees ont pris le nom des originaux ; les anciennes copies d'usine disparaissent
    for (auto* dead : { "Arp/Neuron Arp Modified", "Bass/Cassette Saw Bass Modified", "Bass/Dusty Round Modified", "Bass/Hollow Neuro Modified",
                        "Bass/Pulse Runner Modified", "Bass/Pulse Runner Modified V2", "Bass/Wobble Cell Modified" })
        root.getChildFile (juce::String (dead) + ".axpreset").deleteFile();
    // 1.1.85 : sons d'usine notes 1 etoile par l'auteur : retires (et plus jamais recrees)
    static const juce::StringArray retired { "Arp/Chip Arp", "Bass/MOG Deep Round", "Bass/Metal Snarl", "Bass/Smoky Low", "Bass/Sub Growl",
                                             "Bass/Talking Growl", "Bass/Velvet Dub", "Bass/Wobble Cell", "Synth/Chrome Stab", "Synth/Glitch Shards" };
    for (auto& r : retired) root.getChildFile (r + ".axpreset").deleteFile();
    for (auto& fp : factories())
    {
        if (retired.contains (juce::String (fp.cat) + "/" + fp.name)) continue;
        auto file = root.getChildFile (fp.cat).getChildFile (juce::String (fp.name) + ".axpreset");
        if (file.existsAsFile()) continue;
        juce::ValueTree patch ("AxonePatch");
        patch.setProperty ("name", fp.name, nullptr);
        patch.setProperty ("category", fp.cat, nullptr);
        // 100 + n : oscillateur analogique n (1.1.77), sinon table integree
        auto tableName = [] (int t) { return t >= 100 ? "analog:" + juce::String (t - 100) : "builtin:" + juce::String (t); };
        patch.setProperty ("table1", tableName (fp.t1), nullptr);
        patch.setProperty ("table2", tableName (fp.t2), nullptr);
        juce::ValueTree params ("PARAMS");
        for (auto& pv : fp.p)
        {
            juce::ValueTree v ("P");
            v.setProperty ("id", pv.first, nullptr);
            v.setProperty ("v", pv.second, nullptr);
            params.appendChild (v, nullptr);
        }
        patch.appendChild (params, nullptr);
        juce::ValueTree mods ("MODS");
        mods.setProperty ("srcv", 2, nullptr);
        mods.setProperty ("pitchv", 2, nullptr);   // 1.1.77 : PITCH a l'echelle +-36 (les arpeges)
        for (auto& mv : fp.m)
        {
            juce::ValueTree m ("M");
            m.setProperty ("src", mv.src, nullptr);
            m.setProperty ("target", mv.target, nullptr);
            m.setProperty ("amt", mv.amt, nullptr);
            if (mv.bip >= 0) m.setProperty ("bip", mv.bip, nullptr);
            mods.appendChild (m, nullptr);
        }
        patch.appendChild (mods, nullptr);
        file.getParentDirectory().createDirectory();
        if (auto xml = patch.createXml()) xml->writeTo (file);
    }
}

//==============================================================================
// 1.1.85 : BLOCS. Un bloc garde une partie d'un son (filtres, enveloppes, LFO, macros, effets,
// assignations) pour la recharger sur un autre son ; le reste du son (oscillateurs, unisson,
// volume...) ne bouge pas. Fichiers .axblock dans <dossier des sons>/../Blocs.
juce::File AxoneProcessor::blockRoot()
{
    static const juce::File d = []
    {
        auto f = presetRoot().getParentDirectory().getChildFile ("Blocs");
        f.createDirectory();
        return f;
    }();
    return d;
}

int AxoneProcessor::blockPartOfParam (const juce::String& id)
{
    const int n = id.length();
    if (n < 3) return 0;
    if (id.startsWith ("f_") || id.startsWith ("f2_") || id == "f1_out" || id == "f2_out" || id == "f1_f2" || id == "f2_f1") return kBlkFilters;
    const auto c0 = id[0], c1 = id[1];
    if ((c0 == 'e' || c0 == 'l') && c1 >= '1' && c1 <= '9' && id[2] == '_') return c0 == 'e' ? kBlkEnvs : kBlkLfos;
    if (c0 == 'm' && id.substring (1).containsOnly ("0123456789")) return kBlkMacros;
    // effets : deux lettres, un numero d'exemplaire facultatif, puis "_" (eq_on, dl2_mix, ph3_rate...)
    static const juce::StringArray fx { "eq", "ch", "dl", "rv", "ds", "cp", "sa", "fz", "wa", "ph", "fl", "rk", "rs", "dm", "ft", "gq", "sp", "ca", "co" };
    if (fx.contains (id.substring (0, 2)) && (id[2] == '_' || (id[2] >= '1' && id[2] <= '9' && n > 3 && id[3] == '_'))) return kBlkFx;
    return 0;
}

std::vector<AxoneProcessor::BlockInfo> AxoneProcessor::blockList() const
{
    std::vector<BlockInfo> out;
    for (auto& f : blockRoot().findChildFiles (juce::File::findFiles, false, "*.axblock"))
        if (auto xml = juce::XmlDocument::parse (f); xml != nullptr && xml->hasTagName ("AxoneBlock"))
            out.push_back ({ f, xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), xml->getIntAttribute ("parts") });
    std::sort (out.begin(), out.end(), [] (const BlockInfo& a, const BlockInfo& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return out;
}

bool AxoneProcessor::saveBlock (const juce::String& name, int parts)
{
    parts &= kBlkAll;
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty() || parts == 0) return false;
    juce::ValueTree b ("AxoneBlock");
    b.setProperty ("name", name.trim(), nullptr);
    b.setProperty ("parts", parts, nullptr);
    b.setProperty ("version", ProjectInfo::versionString, nullptr);
    juce::ValueTree params ("PARAMS");
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (blockPartOfParam (rp->getParameterID()) & parts)
            {
                juce::ValueTree v ("P");
                v.setProperty ("id", rp->getParameterID(), nullptr);
                v.setProperty ("v", rp->convertFrom0to1 (rp->getValue()), nullptr);
                params.appendChild (v, nullptr);
            }
    b.appendChild (params, nullptr);
    if (parts & kBlkMods)
    {
        const int sel = (parts & ~kBlkMods) != 0 ? (parts & ~kBlkMods) : (int) kBlkAll;
        juce::ValueTree mods ("MODS");
        mods.setProperty ("srcv", Params::kSrcVersion, nullptr);
        mods.setProperty ("pitchv", 2, nullptr);
        for (auto& s : engine.slots)
            if (s.src.load() >= 0 && s.target.load() >= 0)
            {
                const auto tid = Params::modTargets()[s.target.load()];
                if (! (blockPartOfParam (tid) & sel)) continue;
                juce::ValueTree m ("M");
                m.setProperty ("src", s.src.load(), nullptr);
                m.setProperty ("target", tid, nullptr);
                m.setProperty ("amt", s.amt.load(), nullptr);
                m.setProperty ("bip", s.bip.load(), nullptr);
                mods.appendChild (m, nullptr);
            }
        b.appendChild (mods, nullptr);
    }
    if (parts & kBlkMacros)
    {
        juce::ValueTree macros ("MACRONAMES");
        for (int i = 0; i < Params::kNumMacros; ++i) macros.setProperty ("m" + juce::String (i + 1), macroNames[i], nullptr);
        b.appendChild (macros, nullptr);
    }
    if (parts & kBlkFx)
    {
        b.setProperty ("fxOrder", fxOrderString(), nullptr);
        b.setProperty ("fxShown", fxShown.load(), nullptr);
        if (fxRoute.custom) b.setProperty ("fxRoute", routeString(), nullptr);
    }
    auto xml = b.createXml();
    return xml != nullptr && xml->writeTo (blockRoot().getChildFile (clean + ".axblock"));
}

bool AxoneProcessor::loadBlock (const juce::File& f, int parts, bool merge)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName ("AxoneBlock")) return false;
    const auto b = juce::ValueTree::fromXml (*xml);
    parts &= (int) b.getProperty ("parts", 0);
    if (parts == 0) return false;
    LinkMute linkMute (*this);
    for (auto v : b.getChildWithName ("PARAMS"))
    {
        const auto id = v.getProperty ("id").toString();
        if (! (blockPartOfParam (id) & parts)) continue;
        if (auto* rp = apvts.getParameter (id))
        {
            const float nv = rp->convertTo0to1 ((float) v.getProperty ("v"));
            if (rp->getValue() != nv) rp->setValueNotifyingHost (nv);
        }
    }
    if (parts & kBlkMods)
    {
        const int sel = (parts & ~kBlkMods) != 0 ? (parts & ~kBlkMods) : (int) kBlkAll;
        if (! merge)   // remplacer : les cables qui vont vers ces blocs partent
            for (int i = 0; i < SynthEngine::kSlots; ++i)
            {
                const int t = engine.slots[(size_t) i].target.load();
                if (engine.slots[(size_t) i].src.load() >= 0 && t >= 0 && (blockPartOfParam (Params::modTargets()[t]) & sel)) removeMod (i, false);
            }
        const auto modsTree = b.getChildWithName ("MODS");
        const int srcv = (int) modsTree.getProperty ("srcv", 3);
        for (auto m : modsTree)
        {
            const auto tid = m.getProperty ("target").toString();
            const int t = Params::modTargetIndex (tid);
            if (t < 0 || ! (blockPartOfParam (tid) & sel)) continue;
            addMod (Params::migrateSource ((int) m.getProperty ("src"), srcv), t, (float) m.getProperty ("amt"),
                    m.hasProperty ("bip") ? ((bool) m.getProperty ("bip") ? 1 : 0) : -1, false);
        }
    }
    if (parts & kBlkMacros)
    {
        const auto mn = b.getChildWithName ("MACRONAMES");
        for (int i = 0; i < Params::kNumMacros; ++i) macroNames[i] = mn.isValid() ? mn.getProperty ("m" + juce::String (i + 1)).toString() : juce::String();
        macroNamesChanged();
    }
    if (parts & kBlkFx)
    {
        loadFxChain (b.getProperty ("fxOrder", "eq,cho,dly,rev").toString(), b.getProperty ("fxShown"));
        setRouteString (b.getProperty ("fxRoute").toString());
    }
    ++presetVersion;
    return true;
}

bool AxoneProcessor::deleteBlock (const juce::File& f) { return f.isAChildOf (blockRoot()) && f.deleteFile(); }
