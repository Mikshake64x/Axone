#pragma once
#include <JuceHeader.h>
#include "Params.h"
#include "Arp.h"
#include "Wavetable.h"
#include "SynthEngine.h"
#include "ScopeHost.h"
#include "SoftClipper.h"
#include "MerlinHost.h"
#include "FxDsp.h"
#include "FxRoute.h"
#include "StudioGen.h"

//==============================================================================
// Axone -- synthe a table d'onde (Side Key System). VST3 + Standalone.
//==============================================================================
class AxoneProcessor : public juce::AudioProcessor
{
public:
    AxoneProcessor();
    ~AxoneProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    // verification (audit) : une autre instance, invisible, avec le meme son (+ reglages "id=v;..."),
    // joue un accord de `notes` notes pendant `seconds` s et ecrit un .wav 32 bits flottants.
    // Renvoie le temps de calcul (part du temps reel). Ne touche pas a cette instance.
    // 1.1.71 : mega stress test du moteur, sans carte son (AXONE_STRESSAUDIO)
    static void stressAudio (const juce::File& log, double seconds);
    static juce::String renderOffline (AxoneProcessor& src, const juce::File& wav, const juce::String& sets, int notes, double seconds, const juce::String& change = {});
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    SynthEngine engine;

    // ---- tables d'onde (thread UI)
    // slot : 0 = OSC 1 table 1, 1 = OSC 2 table 1, 2 = OSC 1 table 2, 3 = OSC 2 table 2
    bool loadTable (int slot, const juce::String& source);
    juce::String tableSource (int slot) const { return tableSrc[slot & 3]; }
    const Wavetable* getTable (int slot) const { return engine.table[slot & 3].load(); }
    static juce::String defaultTable (int slot) { static const char* d[] { "builtin:0", "builtin:1", "builtin:3", "builtin:7" }; return d[slot & 3]; }
    int oscTab[2] { 0, 0 };   // onglet Table 1 / Table 2 affiche (interface)

    // ---- matrice de modulation (thread UI)
    int addMod (int src, int target, float amt = 0.3f, int bipolar = -1, bool smooth = true);   // bipolar -1 : LFO oui, le reste non
    void setModBipolar (int slot, bool bip);
    juce::String macroNames[Params::kNumMacros];   // noms des macros (vide : MACRO n)
    juce::MidiKeyboardState kbState;   // 1.1.84 : notes du clavier d'ordinateur (appli autonome), injectees dans processBlock
    void macroNamesChanged()   // 1.1.82 : l'interface suit, l'hote relit les noms des parametres
    {
        ++macroNameVersion;
        auto tell = [this] { updateHostDisplay (juce::AudioProcessor::ChangeDetails().withParameterInfoChanged (true)); };
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) tell();
        else juce::MessageManager::callAsync (tell);
    }
    std::atomic<int> macroNameVersion { 0 };   // renvoie le slot, -1 si plein / deja la
    void removeMod (int slot, bool smooth = true);
    void setModAmount (int slot, float amt, bool fine = false);
    void clearModsFor (int target);
    // LINK table 1 <-> table 2 d'un oscillateur : un reglage qui se delie part de la valeur
    // (et des modulations) de la table 1 ; un reglage qui se lie oublie ceux de la table 2
    void setTableLink (int osc, bool on, int mask);
    // LINK garde l'ecart (1.1.30) : un reglage lie qui bouge sur une table fait bouger
    // l'autre d'autant (en bout de plage elle s'arrete ; en revenant, l'ecart revient)
    struct LinkFollower : public juce::AudioProcessorValueTreeState::Listener
    {
        explicit LinkFollower (AxoneProcessor& p);
        ~LinkFollower() override;
        void parameterChanged (const juce::String& id, float newValue) override;
        void recompute (int osc);
        std::atomic<int> mute { 0 };
    private:
        struct Key { int o = 0, item = 0, which = 0; juce::RangedAudioParameter* self = nullptr; juce::RangedAudioParameter* other = nullptr; };
        AxoneProcessor& proc;
        std::map<juce::String, Key> keys;   // which : 0 table 1, 1 table 2, 2 LINK / masque
        std::atomic<float> offset[2][Params::kTableParams] {};
        juce::RangedAudioParameter* p1[2][Params::kTableParams] {};
        juce::RangedAudioParameter* p2[2][Params::kTableParams] {};
    };
    std::unique_ptr<LinkFollower> linkFollower;
    // chargement (preset, projet) : pas de suivi pendant qu'on remet les valeurs, ecarts recalcules apres
    struct LinkMute
    {
        explicit LinkMute (AxoneProcessor& q) : p (q) { if (p.linkFollower != nullptr) ++p.linkFollower->mute; }
        ~LinkMute() { if (p.linkFollower != nullptr) { --p.linkFollower->mute; p.linkFollower->recompute (0); p.linkFollower->recompute (1); } }
        AxoneProcessor& p;
    };
    // avant 1.1.30, un reglage lie jouait la valeur de la table 1 : la table 2 la recopie
    void migrateLink (const juce::String& savedVersion);

    // ---- Annuler / Retablir (1.1.35) : un geste a la souris = une etape (reglages + modulations).
    // Pris au clic et au relachement : l'automation de l'hote ne remplit pas l'historique.
    struct Snap
    {
        std::vector<float> p;                         // valeurs 0..1 de tous les parametres
        std::vector<std::array<float, 4>> m;          // modulations : source, cible, niveau, bipolaire
        bool operator== (const Snap& o) const { return p == o.p && m == o.m; }
    };
    Snap takeSnap() const;
    void applySnap (const Snap& s);
    std::atomic<int> uiHighlightSrc { -1 };   // pastille d'une macro survolee : ses molettes sont surlignees (interface)
    void beginGesture();
    void endGesture();
    bool isInGesture() const { return inGesture; }
    juce::UndoManager undoManager { 100000, 80 };
private:
    Snap gestureStart;
    bool inGesture = false;
public:
    std::atomic<int> modVersion { 0 };   // ajout / retrait (l'UI reconstruit les carres)
    std::atomic<int> amtVersion { 0 };   // niveau change (l'UI se redessine seulement)

    // ---- MIDI Learn
    int paramIndex (const juce::String& id) const;      // indice dans getParameters()
    int ccFor (int paramIdx) const { return paramIdx >= 0 && paramIdx < numParams ? ccMap[(size_t) paramIdx].load() : -1; }
    void clearCc (int paramIdx);
    std::atomic<int> learnParam { -1 };   // parametre en attente d'un CC
    std::atomic<int> ccVersion { 0 };

    // ---- oscilloscope de sortie
    static constexpr int kScope = 16384;   // puissance de 2
    int readScope (float* dst, int n) const;   // n derniers echantillons (L+R)/2
    double currentRate() const { return rate.load(); }

    float uiScale = 0.0f;   // echelle affichee (calculee par l'editeur, pas enregistree)
    // tailles fixes (1.1.29) : plus de poignee, seulement Options > Taille.
    // 100 % = l'ancienne taille Auto sur un ecran 1080p a 125 % (2/3 du dessin, 1253 x 733)
    static constexpr float kScale100 = 2.0f / 3.0f;
    // 1.1.49 : jusqu'a 200 % par pas de 5 % (ecrans 2K / 4K) ; 50 a 125 % inchanges
    static const std::array<int, 31>& windowPcts()
    {
        static const std::array<int, 31> p { 200, 195, 190, 185, 180, 175, 170, 165, 160, 155, 150, 145, 140, 135, 130,
                                             125, 120, 115, 110, 105, 100, 95, 90, 85, 80, 75, 70, 65, 60, 55, 50 };
        return p;
    }
    // Reglages d'affichage propres au poste (theme, oscilloscope, styles, taille...) :
    // fichier %APPDATA%\SideKeySystem\Axone\settings.xml, relu par chaque instance
    static juce::File prefsFile();
    // 1.1.62 : auteur des sons (Options > Jeu) dans son propre fichier : rien d'autre ne l'ecrit,
    // il traverse les mises a jour et les remises a zero des reglages d'affichage
    static juce::File authorFile();
    void saveAuthor() const;
    void loadPrefs();
    void savePrefsIfChanged();
    juce::String lastPrefs;
    bool earOpen = true;    // oreille de l'oscilloscope ouverte
    int waveStyle = 0;      // vue des frames : 0 Standard, 1 Maillage, 2 Neon, 3 Cristal, 4 Cristal clair
    bool tooltipsOn = true; // infobulles
    int knobStyle = 0;      // Options > Knobs : 0 Soft, 1 Aluminium, 2 Soft-touch (1.1.38), 3 Chrome (1.1.39)
    int uiLanguage = 1;     // 1.1.81 : langue de l'interface : 0 francais, 1 anglais (par defaut)
    int logoStyle = 0;      // 1.1.65 : logo en haut a gauche : 0 le nom (B), 1 pastille + nom (D)
    int pedalStyle = 0;     // 1.1.68 : pedales du multi-effet : 0 le choix par effet, 1 tout A, 2 tout B
    int woodStyle = 1;      // cadre bois (bois de Sunny, comme Sevenpack Alpha) : 0 sans, 1 Classic, 2 New
    int windowPct = 100;    // Options > Taille : 125, 110, 100, 90, 80, 70, 60 ou 50 %
    bool darkMode = false;  // theme sombre (bouton en haut)
    bool lightView = false; // Vue legere : ecrans GPU a 30 i/s
    bool scopeStereo = true;
    bool scopeUnison = false;   // oscilloscope : vue UNISSON (une ligne par voix)
    juce::String patchPositions;   // vue patch : position des modules (id:x,y;...)
    bool waveOnly[2] { false, false };   // vue "onde seule" par oscillateur
    float tuneA4 = 440.0f;  // Options > Accordage
    // VU-metres du master : crete par bloc (lue et remise a zero par l'interface)
    std::atomic<float> vuPeak[2] { 0.0f, 0.0f };
    std::atomic<float> clipLevel { 0.0f };   // activite du soft clip (touche du master)
    // tempo de l'hote (diode qui clignote)
    std::atomic<double> hostBpm { 120.0 }, hostPpq { 0.0 };
    // 1.1.87 : arpegiateur (voir Arp.h) ; reglages relus a chaque bloc depuis les parametres
    Arp arp;
    struct ArpRaw
    {
        std::atomic<float> *on = nullptr, *scale = nullptr, *root = nullptr, *rate = nullptr, *dir = nullptr, *len = nullptr, *gate = nullptr, *swing = nullptr, *tempo = nullptr;
        std::atomic<float>* st[Params::kArpSteps] {}; std::atomic<float>* v[Params::kArpSteps] {};
        int tGate = -1, tSwing = -1;   // 1.1.90 : cibles de modulation DUREE et SWING
    } arpRaw;
    void bindArp();
    void arpSettings (Arp::Settings& s) const;
    double arpBpm() const;   // autonome : le tempo de la page Arpegiateur ; en hote : celui de l'hote
    std::atomic<bool> hostPlaying { false };

    // ---- preregalges par theme (Presets.cpp)
    // 1.1.48 : auteur, site et note du son (lus dans le fichier ; l'usine : Side Key System)
    struct PresetInfo { juce::String name, category; juce::File file; bool factory = false; int stars = 0; juce::Time date;
                        juce::String author, site, note; };
    static constexpr const char* kFactoryAuthor = "Side Key System";
    static constexpr const char* kFactorySite = "sidekeysystem.com";
    static void readPresetMeta (PresetInfo& p);   // auteur, site, note (memoire par date de fichier)
    // notes en etoiles (0..5), gardees a part dans Presets\ratings.xml (marche aussi pour l'usine)
    static int presetRating (const juce::File& f);
    static void setPresetRating (const juce::File& f, int stars);
    // 1.1.58 : auteur et site d'un son de l'utilisateur, reecrits dans son fichier (vide = retire)
    static bool setPresetAuthor (const juce::File& f, const juce::String& author, const juce::String& site);
    // classement du navigateur : 0 nom, 1 theme, 2 auteur, 3 etoiles, 4 date
    int presetSortCol = 1;
    bool presetSortDesc = false;
    std::vector<PresetInfo> presetList() const;   // filtre (theme suivi) + classement
    static const juce::StringArray& presetCategories();   // sections d'usine (Init, Bass, Pluck...)
    // 1.1.35 : sections d'usine + celles creees par l'utilisateur (dossiers du dossier des sons)
    static juce::StringArray presetSections();
    static bool isUserSection (const juce::String& s) { return s.isNotEmpty() && ! presetCategories().contains (s) && presetSections().contains (s); }
    static bool createSection (const juce::String& name);
    static void deleteSection (const juce::String& name);   // ses sons restent, sans section (racine du dossier)
    static constexpr const char* kNoSection = "-";           // filtre : les sons sans section
    // son de depart (le preset Init d'usine) : nouvelle instance et Options > Son de depart
    bool loadInitPreset();
    static juce::File presetRoot();
    std::vector<PresetInfo> scanPresets() const;
    // 1.1.75 : la liste lue sur disque est gardee (15 ms a relire) ; relue apres un changement
    // fait par Axone (presetsChanged) ou au bout de 3 s (fichiers changes hors d'Axone)
    static void presetsChanged() { presetsGen().fetch_add (1); }
    static std::atomic<int>& presetsGen() { static std::atomic<int> g { 0 }; return g; }
    mutable std::vector<PresetInfo> scanCache;
    mutable double scanAt = -1.0e9;
    mutable int scanGen = -1;
    juce::ValueTree makePatch (const juce::String& name, const juce::String& category) const;
    void applyPatch (const juce::ValueTree& patch);
    bool savePreset (const juce::String& name, const juce::String& category,
                     const juce::String& note = {}, const juce::String& author = {}, const juce::String& site = {});
    bool loadPreset (const juce::File& f);
    // 1.1.85 : blocs = parties d'un son (filtres, ENV, LFO, macros, effets, assignations) a recharger sur un autre son
    enum BlockPart { kBlkFilters = 1, kBlkEnvs = 2, kBlkLfos = 4, kBlkMacros = 8, kBlkFx = 16, kBlkMods = 32, kBlkAll = 63 };
    struct BlockInfo { juce::File file; juce::String name; int parts = 0; };
    static juce::File blockRoot();
    static int blockPartOfParam (const juce::String& id);
    std::vector<BlockInfo> blockList() const;
    bool saveBlock (const juce::String& name, int parts);
    bool loadBlock (const juce::File& f, int parts, bool merge);
    void loadBlockSmooth (const juce::File& f, int parts, bool merge, std::function<void()> done = {});
    bool deleteBlock (const juce::File& f);
    void ensureFactoryPresets();
    juce::String presetName { "Init" }, presetCategory, presetFilter;   // filtre : theme suivi par les fleches (vide = tous)
    juce::File presetFile;
    std::unique_ptr<juce::ThreadPool> hubJobs;           // 1.1.72 : envoi au Hub (cree au premier envoi)
    std::unique_ptr<juce::ThreadPool> warmJobs;          // 1.1.75 : tables des sons voisins, preparees a l'avance
    void prewarmAround (const juce::File& f);
    juce::String presetAuthor, presetSite, presetNote;   // 1.1.48 : du son charge (bulle "i" de l'en-tete)
    juce::String authorName, authorSite;                 // Options > Jeu > Auteur : repris a chaque enregistrement
    std::atomic<int> presetVersion { 0 };
    ScopeHost scopeHost;    // oscilloscope GPU (code de Wavecheck)
    MerlinHost merlin { scopeHost };   // analyse des modules de Merlin Alpha (calcule seulement s'ils sont affiches)
    std::atomic<int> testChord { 0 };   // verification : accord tenu (variable AXONE_CHORD)

    // diagnostic des craquements (variable AXONE_AUDIOPROF) : duree de chaque bloc audio,
    // ecrite toutes les 2 s dans %TEMP%\axone_audio.txt. Sans la variable : rien.
    struct BlockStat { float total, engine, fx, clip, rest, gap; int n, voices; };
    static constexpr int kProf = 16384;
    std::unique_ptr<BlockStat[]> prof;
    std::atomic<juce::uint32> profW { 0 };
    juce::uint32 profR = 0;
    double profLastStart = 0.0;
    std::unique_ptr<juce::TimedCallback> profTimer;
    void writeAudioProfile();
    int scopeModule = 0;    // 0 oscilloscope, 1 Crystal 2, 2 Stereogramme, 3 Correlateur, 4 Spectrum, 5 Panorama LED, 6 Surface, 7 Vectorscope

private:
    juce::String tableSrc[4];
    std::vector<std::shared_ptr<Wavetable>> tableStore;   // gardees en vie (lues par l'audio)

    int numParams = 0;
    std::unique_ptr<std::atomic<int>[]> ccMap;
    void handleCc (int cc, int value);

    std::vector<float> scope = std::vector<float> (kScope, 0.0f);
    std::atomic<juce::uint32> scopeW { 0 };
    std::atomic<double> rate { 48000.0 };

    // Soft clip du master (repris du THD de 7pack Alpha : lineaire jusqu'a -3 dB
    // sous le plafond, puis tanh vers -0.5 dBFS), sur-echantillonne x4
    SoftClipper clipper[2];
    // 1.1.80 : garde-fou contre la perte de son (valeur aberrante) ; note l'etage fautif dans son_coupe.log
    struct SilenceLog : juce::AsyncUpdater
    {
        AxoneProcessor* owner = nullptr;
        std::atomic<int> stage { 0 };
        void handleAsyncUpdate() override;
        ~SilenceLog() override { cancelPendingUpdate(); }
    } silenceLog;
    bool guard (juce::AudioBuffer<float>& buffer, int stage) noexcept;
    int switchHeld = 0, nanCountdown = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> clipOs;
    int clipOsBlock = 0;
    // 1.1.64 : allumer / couper le soft clip en fondu (avant : saut = clic)
    float clipMix = 0.0f;            // 0 = son direct, 1 = soft clip
    int clipWarm = 0;                // echantillons d'amorcage du surechantillonneur avant le fondu
    juce::AudioBuffer<float> clipDry;
    std::atomic<float>* scOn = nullptr;
    void softClip (juce::AudioBuffer<float>& buffer);
public:
    // multi-effet : 4 effets dans l'ordre des cases (Fx::EQ, CHORUS, DELAY, REVERB)
    Fx::Chain fx;
    int fxAt (int slot) const { return Fx::Chain::unpack (fx.orderPacked.load(), slot); }
    void setFxOrder (const int* order) { fx.orderPacked.store (Fx::Chain::pack (order)); ++fxVersion; }
    juce::String fxOrderString() const;
    void setFxOrderString (const juce::String& s);
    // 1.1.47 : le panneau ne montre que les effets ajoutes (les fxShown premieres cases) ;
    // les autres suivent, eteints. Ajouter : a la fin de la liste, allume ; retirer : eteint.
    std::atomic<int> fxShown { 0 };
    // 1.1.70 : PAD X/Y : les deux reglages pilotes, et RETOUR au relacher
    juce::String padX, padY;
    bool padReturn = false;
    bool isFxShown (int id) const;
    void addFx (int id, bool turnOn = true);
    int addFxType (int type);              // 1.1.62 : premier exemplaire libre d'un type (-1 : plus de place)
    int fxTypeCount (int type) const;      // exemplaires de ce type dans le panneau
    void removeFx (int id);
    void loadFxChain (const juce::String& order, const juce::var& shown);
    std::atomic<int> fxVersion { 0 };
private:
    struct SwitchTimer : juce::Timer { std::function<void()> tick; void timerCallback() override { if (tick) tick(); } } switchTimer;
    juce::File switchFile;
    std::function<void()> switchDone, switchAction;   // switchAction : 1.1.85, charge un bloc au lieu d'un son
    bool switchPending = false;
    double switchStartMs = 0.0;
    float switchGain = 1.0f;
    std::atomic<double> lastBlockMs { -1.0e9 };
public:
    // 1.1.75 : changer de son sans clic : la sortie s'efface (8 ms), le son change dans le silence,
    // elle revient (15 ms). Sans audio en marche : tout de suite. done : appele une fois le son charge.
    void loadPresetSmooth (const juce::File& f, std::function<void()> done = {});
    juce::File presetTarget() const { return switchPending ? switchFile : presetFile; }   // le son demande (fleches rapides)
    std::atomic<int> switchState { 0 };   // 0 normal, 1 on s'efface, 2 silence atteint, 3 on revient
    // 1.1.75 : routage libre du multi-effet (vue PATCH), fil de messages
    Route::Model fxRoute;
    // 1.1.85 : ENTREES / SORTIES d'une Console changees : les prises du patch suivent (cables en trop retires)
    struct ConsolePortWatch : juce::AudioProcessorValueTreeState::Listener, juce::AsyncUpdater
    {
        explicit ConsolePortWatch (AxoneProcessor& o) : owner (o) {}
        ~ConsolePortWatch() override { cancelPendingUpdate(); }
        void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override { owner.syncConsolePorts(); if (owner.fxRoute.custom) owner.publishRoute(); ++owner.fxVersion; }
        AxoneProcessor& owner;
    } consoleWatch { *this };
    std::vector<int> shownFx() const;
    Route::Model routeView() const;                                    // custom : fxRoute ; sinon la chaine actuelle
    bool editRoute (const std::function<void (Route::Model&)>& fn);    // false : refuse (boucle)
    void resetRoute();
    juce::String routeString() const;
    void setRouteString (const juce::String& s);
    void publishRoute();
    void syncConsolePorts();   // 1.1.85 : nombre d'entrees / sorties des Consoles -> Route::gConIn / gConOut

    // ---- Studio de tables (1.1.60) : la table en cours (gardee tant que le plugin est ouvert)
    // et l'ecoute de l'image affichee (une note tenue, a cote du synthe)
    Studio::Model studioModel = Studio::Model::makeDefault();
    int studioFrame = 20, studioNote = 0;   // 1.1.85 : C2 au depart
    std::atomic<bool> studioPlay { false };
    std::atomic<float> studioFreq { 130.81f };
    void setStudioPreview (std::unique_ptr<Wavetable> t);   // fil de messages : nouvelle image a ecouter
private:
    std::atomic<const Wavetable*> studioTable { nullptr };
    std::vector<std::unique_ptr<Wavetable>> studioStore;   // gardees en vie (l'audio peut lire les 2 dernieres)
    const Wavetable* stCur = nullptr;
    const Wavetable* stPrev = nullptr;
    double stPh = 0.0;
    float stGain = 0.0f, stXf = 1.0f;
    void renderStudio (juce::AudioBuffer<float>& buffer);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AxoneProcessor)
};
