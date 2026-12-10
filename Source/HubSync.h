#pragma once
#include <JuceHeader.h>

// 1.1.72 : envoi d'un son vers la section "Presets dev" du Side Key Hub.
// Le paquet est un zip : preset.axpreset + tables/<nom>.wav pour les tables PERSO seulement
// (les tables integrees, "builtin:", "premium:" et "analog:", sont deja dans Axone). Dans le preset,
// une table jointe est notee "hubtable:<nom>" ; le Hub remet le chemin local a l'installation.
// 1.1.73 : TOUT LE MONDE peut envoyer (un pseudo, rien a installer). Avec la cle developpeur dans
// %APPDATA%\SideKeySystem\devsync.json, l'envoi est celui du developpeur. Les sons envoyes sont
// visibles par tous dans le Hub (1.1.74).
namespace HubSync
{
    inline const char* const kTableKeys[] { "table1", "table2", "table1b", "table2b" };
    inline const char* const kTableSlots[] { "OSC 1, table 1", "OSC 2, table 1", "OSC 1, table 2", "OSC 2, table 2" };

    struct Config { juce::String key, server, pseudo; juce::StringArray tags; };

    inline juce::File configFile()
    {
        const auto env = juce::SystemStats::getEnvironmentVariable ("SIDEKEY_DEVSYNC", {});   // outils de test
        if (env.isNotEmpty()) return juce::File (env);
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("SideKeySystem").getChildFile ("devsync.json");
    }

    inline Config config()
    {
        Config c;
        const auto v = juce::JSON::parse (configFile());
        c.key = v.getProperty ("key", {}).toString().trim();
        c.server = v.getProperty ("server", "https://license.sidekey.fr").toString().trim();
        c.pseudo = v.getProperty ("pseudo", {}).toString().trim();
        if (auto* a = v.getProperty ("tags", {}).getArray())
            for (auto& t : *a) c.tags.addIfNotAlreadyThere (t.toString());
        return c;
    }

    inline bool isDeveloper() { return config().key.isNotEmpty(); }

    inline void remember (const char* name, const juce::var& value)
    {
        auto v = juce::JSON::parse (configFile());
        if (v.getDynamicObject() == nullptr) v = juce::var (new juce::DynamicObject());
        v.getDynamicObject()->setProperty (name, value);
        configFile().getParentDirectory().createDirectory();
        configFile().replaceWithText (juce::JSON::toString (v));
    }

    // tire au hasard au premier envoi : le serveur ne laisse remplacer un son qu'a celui qui l'a envoye
    inline juce::String senderId()
    {
        auto id = juce::JSON::parse (configFile()).getProperty ("sender", {}).toString();
        if (id.length() < 16) { id = juce::Uuid().toString(); remember ("sender", id); }
        return id;
    }

    inline juce::StringArray defaultTags()
    {
        return { "agressif", "sombre", "live", juce::String::fromUTF8 ("\xc3\xa0 retoucher"), juce::String::fromUTF8 ("valid\xc3\xa9") };
    }

    // meme couleur dans Axone et dans le Hub
    inline juce::Colour tagColour (const juce::String& t)
    {
        static const juce::uint32 colours[] { 0xffff8fa3, 0xffa9a4ff, 0xff4fc3f7, 0xffffa94d, 0xff69db7c, 0xfff783ac, 0xff38d9a9, 0xffffd43b };
        const int i = defaultTags().indexOf (t);
        return juce::Colour (colours[i >= 0 ? i : 5 + (int) ((juce::uint32) t.hashCode() % 3u)]);
    }

    // un tag ajoute par l'utilisateur est propose les fois suivantes
    inline void rememberTag (const juce::String& tag)
    {
        if (tag.isEmpty() || defaultTags().contains (tag)) return;
        juce::Array<juce::var> list;
        const auto saved = juce::JSON::parse (configFile()).getProperty ("tags", {});
        if (auto* a = saved.getArray()) list = *a;
        list.addIfNotAlreadyThere (tag);
        remember ("tags", list);
    }

    inline bool isCustomTable (const juce::String& src)
    {
        return src.isNotEmpty() && ! src.startsWith ("builtin:") && ! src.startsWith ("premium:") && ! src.startsWith ("analog:");
    }

    struct Table { juce::String source, entry; juce::StringArray slots; };

    // les tables perso du son, chacune une seule fois, avec un nom unique dans le paquet
    inline std::vector<Table> customTables (const juce::ValueTree& patch)
    {
        std::vector<Table> out;
        for (int i = 0; i < 4; ++i)
        {
            const auto src = patch.getProperty (kTableKeys[i]).toString();
            if (! isCustomTable (src)) continue;
            auto it = std::find_if (out.begin(), out.end(), [&src] (const Table& t) { return t.source == src; });
            if (it == out.end())
            {
                const auto file = src.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
                const auto stem = file.upToLastOccurrenceOf (".", false, false);
                auto entry = file;
                for (int n = 2; std::any_of (out.begin(), out.end(), [&entry] (const Table& t) { return t.entry.equalsIgnoreCase (entry); }); ++n)
                    entry = stem + " " + juce::String (n) + ".wav";
                out.push_back ({ src, entry, {} });
                it = std::prev (out.end());
            }
            it->slots.add (kTableSlots[i]);
        }
        return out;
    }

    // renvoie "" si le paquet est pret, sinon le message a afficher
    inline juce::String makePackage (const juce::ValueTree& original, juce::MemoryBlock& zipData, juce::StringArray& tableNames)
    {
        auto patch = original.createCopy();
        juce::ZipFile::Builder zip;
        for (auto& t : customTables (original))
        {
            if (! juce::File::isAbsolutePath (t.source) || ! juce::File (t.source).existsAsFile())
                return "Table introuvable : " + t.entry;
            zip.addFile (juce::File (t.source), 6, "tables/" + t.entry);
            tableNames.add (t.entry);
            for (auto* key : kTableKeys)
                if (patch.getProperty (key).toString() == t.source) patch.setProperty (key, "hubtable:" + t.entry, nullptr);
        }
        auto xml = patch.createXml();
        if (xml == nullptr) return "Son illisible.";
        const auto text = xml->toString();
        zip.addEntry (new juce::MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, "preset.axpreset", juce::Time::getCurrentTime());
        juce::MemoryOutputStream out (zipData, false);
        if (! zip.writeToStream (out, nullptr)) return "Impossible de preparer le paquet.";
        return {};
    }

    struct Message
    {
        juce::String name, category, note, author, sender;
        juce::StringArray tags, tables;
        juce::MemoryBlock package;
    };

    // A appeler hors du fil de l'interface. Renvoie "" si le son est parti.
    inline juce::String send (const Config& c, const Message& m)
    {
        juce::MemoryOutputStream b64;
        juce::Base64::convertToBase64 (b64, m.package.getData(), m.package.getSize());
        auto* o = new juce::DynamicObject();
        const juce::var body (o);
        auto list = [] (const juce::StringArray& s) { juce::Array<juce::var> a; for (auto& x : s) a.add (x); return juce::var (a); };
        o->setProperty ("plugin", "axone");
        o->setProperty ("name", m.name);
        o->setProperty ("category", m.category);
        o->setProperty ("note", m.note);
        const bool developer = c.key.isNotEmpty();
        o->setProperty ("machine", developer ? juce::SystemStats::getComputerName() : juce::String());   // rien sur le PC des autres
        o->setProperty ("author", m.author);
        if (! developer) o->setProperty ("sender", m.sender);
        o->setProperty ("tags", list (m.tags));
        o->setProperty ("tables", list (m.tables));
        o->setProperty ("package", b64.toString());
        int status = 0;
        auto url = juce::URL (c.server + (developer ? "/v1/dev-presets" : "/v1/dev-presets/submit")).withPOSTData (juce::JSON::toString (body, true));
        auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                                 .withExtraHeaders ((developer ? "Authorization: Bearer " + c.key + "\r\n" : juce::String()) + "Content-Type: application/json")
                                                 .withConnectionTimeoutMs (30000)
                                                 .withStatusCode (&status)
                                                 .withHttpRequestCmd ("POST"));
        const auto reply = stream != nullptr ? juce::JSON::parse (stream->readEntireStreamAsString()) : juce::var();
        if (status == 200 && (bool) reply.getProperty ("ok", false)) return {};
        if (status == 401) return juce::String::fromUTF8 ("Cl\xc3\xa9 dev refus\xc3\xa9" "e.");
        if (status == 404) return juce::String::fromUTF8 ("Le serveur n'a pas encore la section presets.");
        if (status == 413) return juce::String::fromUTF8 ("Trop gros : les tables de ce son d\xc3\xa9passent la limite.");
        if (status == 429) return juce::String::fromUTF8 ("Trop d'envois aujourd'hui : r\xc3\xa9" "essaie demain.");
        if (status == 507) return juce::String::fromUTF8 ("La bo\xc3\xaete de r\xc3\xa9" "ception est pleine, pr\xc3\xa9viens Side Key System.");
        if (status == 0) return juce::String::fromUTF8 ("Pas de connexion au serveur.");
        return "Erreur du serveur (" + juce::String (status) + ").";
    }
}
