#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <csignal>
#include <exception>

// 1.1.62 : verification (AXONE_CRASHLOG=1) : pile d'appels dans %TEMP%\axone_crash.txt a l'arret brutal
namespace
{
    void writeCrash (const char* why)
    {
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_crash.txt")
            .appendText (juce::String (why) + "\n" + juce::SystemStats::getStackBacktrace() + "\n----\n");
    }
    struct CrashLog
    {
        CrashLog()
        {
            if (juce::SystemStats::getEnvironmentVariable ("AXONE_CRASHLOG", {}).isEmpty()) return;
            std::signal (SIGABRT, [] (int) { writeCrash ("SIGABRT"); });
            std::set_terminate ([] { writeCrash ("terminate"); std::abort(); });
            juce::SystemStats::setApplicationCrashHandler ([] (void*) { writeCrash ("exception"); });
        }
    } crashLog;
}

AxoneProcessor::AxoneProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AXONE", Params::createLayout()),
      engine (apvts)
{
    numParams = getParameters().size();
    bindArp();
    for (int k = 0; k < Fx::kInst; ++k)
        for (auto* b : { "co_ni", "co_no" }) apvts.addParameterListener (Fx::pid (b, k), &consoleWatch);
    syncConsolePorts();
    for (int m = 0; m < Params::kNumMacros; ++m)   // 1.1.82 : l'hote voit le nom de la macro
        if (auto* mp = dynamic_cast<Params::MacroParam*> (apvts.getParameter ("m" + juce::String (m + 1))))
            mp->nameFn = [this, m] { return macroNames[m].trim(); };
    ccMap.reset (new std::atomic<int>[(size_t) numParams]);
    for (int i = 0; i < numParams; ++i) ccMap[(size_t) i].store (-1);

    for (int s = 0; s < 4; ++s) loadTable (s, defaultTable (s));
    ensureFactoryPresets();
    fx.bind (apvts);
    fx.mods = engine.blockMods;   // 1.1.58 : macros, LFO et enveloppes sur les effets
    loadPrefs();
    loadInitPreset();   // 1.1.35 : une nouvelle instance part du son Init (l'hote remet ensuite son etat s'il en a un)
    linkFollower = std::make_unique<LinkFollower> (*this);

    if (juce::SystemStats::getEnvironmentVariable ("AXONE_AUDIOPROF", {}).isNotEmpty())
    {
        prof.reset (new BlockStat[(size_t) kProf]);
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_audio.txt").deleteFile();
        profTimer = std::make_unique<juce::TimedCallback> ([this] { writeAudioProfile(); });
        profTimer->startTimer (2000);
    }
}

// diagnostic AXONE_AUDIOPROF : resume des blocs des 2 dernieres secondes
void AxoneProcessor::writeAudioProfile()
{
    const auto w = profW.load (std::memory_order_acquire);
    if (w - profR > (juce::uint32) kProf) profR = w - (juce::uint32) kProf;
    const int count = (int) (w - profR);
    if (count <= 0) return;
    std::vector<BlockStat> v ((size_t) count);
    for (int i = 0; i < count; ++i) v[(size_t) i] = prof[(size_t) ((profR + (juce::uint32) i) % (juce::uint32) kProf)];
    profR = w;

    const double sr = juce::jmax (1.0, rate.load());
    int over50 = 0, over100 = 0, late = 0, maxN = 0, minN = 1 << 30;
    double sum = 0.0, sumBudget = 0.0, worstRatio = 0.0, worstGap = 0.0;
    BlockStat worst {};
    std::vector<float> ratios;
    for (auto& b : v)
    {
        const double budget = b.n * 1000.0 / sr;
        const double r = b.total / juce::jmax (1.0e-6, budget);
        ratios.push_back ((float) r);
        sum += b.total; sumBudget += budget;
        if (r > 0.5) ++over50;
        if (r > 1.0) ++over100;
        if (b.gap > 2.0 * budget) ++late;
        worstGap = juce::jmax (worstGap, b.gap / juce::jmax (1.0e-6, budget));
        if (r > worstRatio) { worstRatio = r; worst = b; }
        maxN = juce::jmax (maxN, b.n); minN = juce::jmin (minN, b.n);
    }
    std::sort (ratios.begin(), ratios.end());
    const float p99 = ratios[(size_t) juce::jmin ((int) ratios.size() - 1, (int) (ratios.size() * 0.99))];
    juce::String line;
    line << juce::Time::getCurrentTime().toString (false, true, true, true)
         << " | " << count << " blocs de " << minN << ".." << maxN << " ech. a " << (int) sr << " Hz"
         << " | moyenne " << juce::String (100.0 * sum / juce::jmax (1.0e-6, sumBudget), 1) << " %"
         << " | p99 " << juce::String (100.0 * p99, 1) << " %"
         << " | pire " << juce::String (100.0 * worstRatio, 1) << " % (moteur " << juce::String (worst.engine, 3)
         << " ms, fx " << juce::String (worst.fx, 3) << ", clip " << juce::String (worst.clip, 3)
         << ", reste " << juce::String (worst.rest, 3) << ", " << worst.voices << " voix)"
         << " | >50 % : " << over50 << " | >100 % : " << over100
         << " | appels en retard (>2 blocs) : " << late << ", pire ecart " << juce::String (worstGap, 1) << " blocs"
         << juce::newLine;
    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_audio.txt").appendText (line);
}

//==============================================================================
AxoneProcessor::LinkFollower::LinkFollower (AxoneProcessor& p) : proc (p)
{
    for (int o = 0; o < 2; ++o)
    {
        const juce::String pre = "o" + juce::String (o + 1) + "_";
        for (int i = 0; i < Params::kTableParams; ++i)
        {
            const juce::String id1 = pre + Params::tableParam (i), id2 = id1 + "2";
            auto* a = proc.apvts.getParameter (id1);
            auto* b = proc.apvts.getParameter (id2);
            p1[o][i] = a; p2[o][i] = b;
            keys[id1] = { o, i, 0, a, b };
            keys[id2] = { o, i, 1, b, a };
        }
        keys[pre + "link"] = { o, 0, 2, nullptr, nullptr };
        keys[pre + "lkmask"] = { o, 0, 2, nullptr, nullptr };
        recompute (o);
    }
    for (auto& [id, k] : keys) proc.apvts.addParameterListener (id, this);
}

AxoneProcessor::LinkFollower::~LinkFollower()
{
    for (auto& [id, k] : keys) proc.apvts.removeParameterListener (id, this);
}

void AxoneProcessor::LinkFollower::recompute (int o)
{
    for (int i = 0; i < Params::kTableParams; ++i)
    {
        auto* a = p1[o][i];
        auto* b = p2[o][i];
        if (a != nullptr && b != nullptr)
            offset[o][i].store (b->convertFrom0to1 (b->getValue()) - a->convertFrom0to1 (a->getValue()));
    }
}

void AxoneProcessor::LinkFollower::parameterChanged (const juce::String& id, float v)
{
    const auto it = keys.find (id);
    if (it == keys.end()) return;
    const auto& k = it->second;
    if (k.which == 2) { if (mute.load() == 0) recompute (k.o); return; }   // on lie / delie : ecarts du moment
    if (mute.load() > 0 || k.other == nullptr || ! proc.engine.linked (k.o, k.item)) return;
    const float off = offset[k.o][k.item].load();
    const auto& range = k.other->getNormalisableRange();
    const float target = juce::jlimit (range.start, range.end, k.which == 0 ? v + off : v - off);
    if (std::abs (k.other->convertFrom0to1 (k.other->getValue()) - target) < 1.0e-6f) return;
    ++mute;
    k.other->setValueNotifyingHost (k.other->convertTo0to1 (target));
    --mute;
}

//==============================================================================
namespace
{
    struct SnapAction : public juce::UndoableAction
    {
        SnapAction (AxoneProcessor& pr, AxoneProcessor::Snap b, AxoneProcessor::Snap a) : p (pr), before (std::move (b)), after (std::move (a)) {}
        bool perform() override { if (first) { first = false; return true; } p.applySnap (after); return true; }   // deja fait a la souris
        bool undo() override { p.applySnap (before); return true; }
        int getSizeInUnits() override { return (int) (before.p.size() + after.p.size()) * 4; }
        AxoneProcessor& p;
        AxoneProcessor::Snap before, after;
        bool first = true;
    };
}

AxoneProcessor::Snap AxoneProcessor::takeSnap() const
{
    Snap s;
    const auto& params = getParameters();
    s.p.reserve ((size_t) params.size());
    for (auto* prm : params) s.p.push_back (prm->getValue());
    for (auto& sl : engine.slots)
        if (sl.src.load() >= 0 && sl.target.load() >= 0)
            s.m.push_back ({ (float) sl.src.load(), (float) sl.target.load(), sl.amt.load(), sl.bip.load() ? 1.0f : 0.0f });
    return s;
}

void AxoneProcessor::applySnap (const Snap& s)
{
    LinkMute lm (*this);   // les deux tables reprennent leurs valeurs telles quelles
    const auto& params = getParameters();
    for (int i = 0; i < juce::jmin (params.size(), (int) s.p.size()); ++i)
        if (std::abs (params[i]->getValue() - s.p[(size_t) i]) > 1.0e-6f)
        {
            params[i]->beginChangeGesture();
            params[i]->setValueNotifyingHost (s.p[(size_t) i]);
            params[i]->endChangeGesture();
        }
    if (takeSnap().m != s.m)
    {
        for (int i = 0; i < SynthEngine::kSlots; ++i) removeMod (i);
        for (auto& m : s.m) addMod ((int) m[0], (int) m[1], m[2], m[3] > 0.5f ? 1 : 0);
    }
}

void AxoneProcessor::beginGesture()
{
    if (inGesture) return;
    inGesture = true;
    gestureStart = takeSnap();
}

void AxoneProcessor::endGesture()
{
    if (! inGesture) return;
    inGesture = false;
    auto now = takeSnap();
    if (now == gestureStart) return;
    undoManager.beginNewTransaction();
    undoManager.perform (new SnapAction (*this, std::move (gestureStart), std::move (now)));
}

void AxoneProcessor::migrateLink (const juce::String& savedVersion)
{
    const auto t = juce::StringArray::fromTokens (savedVersion, ".", "");
    const bool old = t.size() < 3 || t[0].getIntValue() < 1
                  || (t[0].getIntValue() == 1 && (t[1].getIntValue() < 1 || (t[1].getIntValue() == 1 && t[2].getIntValue() < 30)));
    if (! old) return;
    LinkMute lm (*this);
    for (int o = 0; o < 2; ++o)
        for (int i = 0; i < Params::kTableParams; ++i)
            if (engine.linked (o, i))
            {
                const juce::String id1 = "o" + juce::String (o + 1) + "_" + Params::tableParam (i);
                if (auto* a = apvts.getParameter (id1))
                    if (auto* b = apvts.getParameter (id1 + "2")) b->setValueNotifyingHost (a->getValue());
            }
}

// ordre du multi-effet en texte (etat, presets) : "eq,cho,dly,rev" ; 1.1.62 : copies "dly2", "rev3"
namespace
{
    const char* const kFxKeys[] { "eq", "cho", "dly", "rev", "dist", "comp",
                                  "sat", "fuzz", "wah", "phaser", "flanger", "rack", "reverse", "dim", "filter", "geq", "split", "cassette", "console" };
    juce::String fxKey (int id) { const int k = Fx::instOf (id); return juce::String (kFxKeys[Fx::typeOf (id)]) + (k > 0 ? juce::String (k + 1) : juce::String()); }
    int fxFromKey (juce::String t)
    {
        t = t.trim();
        int inst = 0;
        if (t.isNotEmpty() && juce::CharacterFunctions::isDigit (t.getLastCharacter()))
        {
            inst = t.getLastCharacter() - '1';
            t = t.dropLastCharacters (1);
        }
        if (inst < 0 || inst >= Fx::kInst) return -1;
        for (int j = 0; j < Fx::kCount; ++j) if (t == kFxKeys[j]) return j + Fx::kCount * inst;
        return -1;
    }
    // complete un ordre (cases cachees) : d'abord les effets de base absents, puis les copies
    void fillOrder (std::vector<int>& o)
    {
        for (int id = 0; id < Fx::kIds && (int) o.size() < Fx::kSlots; ++id)
            if (std::find (o.begin(), o.end(), id) == o.end()) o.push_back (id);
        o.resize ((size_t) Fx::kSlots);
    }
}
juce::String AxoneProcessor::fxOrderString() const
{
    juce::StringArray a;
    for (int s = 0; s < Fx::kSlots; ++s) a.add (fxKey (fxAt (s)));
    return a.joinIntoString (",");
}

// 1.1.47 : les anciens textes n'ont que 4 effets ; ceux qui manquent vont a la fin
void AxoneProcessor::setFxOrderString (const juce::String& s)
{
    std::vector<int> o;
    for (auto& t : juce::StringArray::fromTokens (s, ",", ""))
    {
        const int id = fxFromKey (t);
        if (id >= 0 && (int) o.size() < Fx::kSlots && std::find (o.begin(), o.end(), id) == o.end()) o.push_back (id);
    }
    fillOrder (o);
    setFxOrder (o.data());
}

bool AxoneProcessor::isFxShown (int id) const
{
    const int n = juce::jlimit (0, (int) Fx::kSlots, fxShown.load());
    for (int s = 0; s < n; ++s) if (fxAt (s) == id) return true;
    return false;
}

// 1.1.62 : le + ajoute un effet d'un type : le premier exemplaire libre (3 au plus)
int AxoneProcessor::addFxType (int type)
{
    if (type < 0 || type >= Fx::kCount || fxShown.load() >= Fx::kSlots) return -1;
    for (int k = 0; k < Fx::kInst; ++k)
    {
        const int id = type + Fx::kCount * k;
        if (! isFxShown (id)) { addFx (id); return isFxShown (id) ? id : -1; }
    }
    return -1;
}

int AxoneProcessor::fxTypeCount (int type) const
{
    int c = 0;
    for (int k = 0; k < Fx::kInst; ++k) if (isFxShown (type + Fx::kCount * k)) ++c;
    return c;
}

void AxoneProcessor::addFx (int id, bool turnOn)
{
    if (id < 0 || id >= Fx::kIds) return;
    if (! isFxShown (id))
    {
        const int n = juce::jlimit (0, (int) Fx::kSlots, fxShown.load());
        if (n >= Fx::kSlots) return;
        // 1.1.85 : la Console arrive libre (aucun cable) : la chaine devient d'abord un patch, puis elle s'ajoute a cote
        if (Fx::typeOf (id) == Fx::CONSOLE && ! fxRoute.custom) editRoute ([] (Route::Model&) {});
        std::vector<int> o;
        for (int s = 0; s < n; ++s) o.push_back (fxAt (s));
        o.push_back (id);
        for (int s = n; s < Fx::kSlots; ++s) if (fxAt (s) != id) o.push_back (fxAt (s));
        fillOrder (o);
        setFxOrder (o.data());
        fxShown.store (n + 1);
        ++fxVersion;
        if (fxRoute.custom) { if (Fx::typeOf (id) != Fx::CONSOLE) Route::insertBeforeOut (fxRoute, id); publishRoute(); }   // 1.1.75 : juste avant OUT (la Console reste libre)
    }
    if (turnOn)
        if (auto* p = apvts.getParameter (Fx::onPid (id)))
            if (p->getValue() < 0.5f) { p->beginChangeGesture(); p->setValueNotifyingHost (1.0f); p->endChangeGesture(); }
}

void AxoneProcessor::removeFx (int id)
{
    if (id < 0 || id >= Fx::kIds) return;
    if (auto* p = apvts.getParameter (Fx::onPid (id)))
        if (p->getValue() > 0.5f) { p->beginChangeGesture(); p->setValueNotifyingHost (0.0f); p->endChangeGesture(); }
    if (! isFxShown (id)) return;
    const int n = juce::jlimit (0, (int) Fx::kSlots, fxShown.load());
    std::vector<int> o;
    for (int s = 0; s < Fx::kSlots; ++s) if (fxAt (s) != id) o.push_back (fxAt (s));
    o.push_back (id);   // a la fin, eteint
    fillOrder (o);
    setFxOrder (o.data());
    fxShown.store (n - 1);
    ++fxVersion;
    if (fxRoute.custom) { Route::spliceOut (fxRoute, id); publishRoute(); }   // 1.1.75 : ce qui y entrait continue
}

//==============================================================================
// 1.1.75 : changer de son sans clic
void AxoneProcessor::loadPresetSmooth (const juce::File& f, std::function<void()> done)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (! switchPending && now - lastBlockMs.load() > 150.0) { loadPreset (f); if (done) done(); return; }   // pas d'audio
    switchFile = f;
    switchAction = nullptr;
    switchDone = std::move (done);
    if (! switchPending) { switchPending = true; switchStartMs = now; }
    switchState.store (1);
    switchTimer.tick = [this]
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        // on attend le silence (au plus 120 ms, ou l'audio qui s'arrete)
        if (switchState.load() != 2 && t - switchStartMs < 120.0 && t - lastBlockMs.load() < 150.0) return;
        switchTimer.stopTimer();
        switchPending = false;
        if (auto act = std::move (switchAction)) { act(); switchState.store (3); if (auto d = std::move (switchDone)) d(); return; }
        loadPreset (switchFile);
        switchState.store (3);
        if (auto d = std::move (switchDone)) d();
        prewarmAround (presetFile);
    };
    switchTimer.startTimer (2);
}

// les tables du son precedent et du suivant (ordre du navigateur), calculees sur un autre fil :
// la premiere fois qu'une table sert, sa creation prend jusqu'a 130 ms ; ensuite elle est en memoire
void AxoneProcessor::prewarmAround (const juce::File& f)
{
    const auto list = presetList();
    if (list.empty()) return;
    int idx = -1;
    for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].file == f) idx = i;
    if (idx < 0) return;
    juce::StringArray srcs;
    for (int d : { 1, -1 })
    {
        const auto& nf = list[(size_t) ((idx + d + (int) list.size()) % (int) list.size())].file;
        if (auto xml = juce::XmlDocument (nf).getDocumentElementIfTagMatches ("AxonePatch"))
            for (auto* a : { "table1", "table2", "table1b", "table2b" })
                if (const auto s = xml->getStringAttribute (a); s.isNotEmpty() && ! s.startsWith ("builtin:")) srcs.addIfNotAlreadyThere (s);
    }
    if (srcs.isEmpty()) return;
    if (warmJobs == nullptr) warmJobs = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Axone tables"));
    warmJobs->addJob ([srcs] { for (auto& s : srcs) Wavetable::shared (s); });
}

//==============================================================================
// 1.1.75 : routage libre (vue PATCH)
std::vector<int> AxoneProcessor::shownFx() const
{
    std::vector<int> v;
    const int n = juce::jlimit (0, (int) Fx::kSlots, fxShown.load());
    for (int s = 0; s < n; ++s) v.push_back (fxAt (s));
    return v;
}

Route::Model AxoneProcessor::routeView() const
{
    if (fxRoute.custom) return fxRoute;
    return Route::derive (shownFx(), [this] (int id, int lane)
    {
        auto* a = apvts.getRawParameterValue (Fx::pid (lane == 0 ? "sp_na" : "sp_nb", Fx::instOf (id)));
        return a != nullptr ? juce::roundToInt (a->load()) : 0;
    });
}

bool AxoneProcessor::editRoute (const std::function<void (Route::Model&)>& fn)
{
    syncConsolePorts();
    auto m = routeView();
    fn (m);
    m.custom = true;
    Route::sanitize (m, shownFx());
    Fx::Plan p;
    if (! Route::compile (m, shownFx(), p)) return false;
    fxRoute = m;
    publishRoute();
    return true;
}

void AxoneProcessor::resetRoute()
{
    fxRoute = {};
    publishRoute();
}

void AxoneProcessor::syncConsolePorts()
{
    for (int k = 0; k < Fx::kInst; ++k)
    {
        const int id = Fx::CONSOLE + Fx::kCount * k;
        auto get = [this, k] (const char* base) { auto* r = apvts.getRawParameterValue (Fx::pid (base, k)); return r != nullptr ? juce::jlimit (1, 8, juce::roundToInt (r->load())) : 4; };
        Route::gConIn[id].store (get ("co_ni")); Route::gConOut[id].store (get ("co_no"));
    }
}

void AxoneProcessor::publishRoute()
{
    syncConsolePorts();
    const auto shown = shownFx();
    if (fxRoute.custom) Route::sanitize (fxRoute, shown);
    Fx::Plan p;
    if (! Route::compile (fxRoute, shown, p)) { fxRoute = {}; p = {}; }
    fx.setPlan (p);
    ++fxVersion;
}

juce::String AxoneProcessor::routeString() const
{
    if (! fxRoute.custom) return {};
    auto key = [this] (int node) { return node == Route::kBB ? juce::String ("bb") : node == Route::kOUT ? juce::String ("out") : fxKey (node); };
    juce::StringArray src, e;
    for (int d : fxRoute.srcDest) src.add (key (d));
    for (auto& x : fxRoute.edges) e.add (key (x.from) + "." + juce::String (x.fromPort) + ">" + key (x.to) + "." + juce::String (x.toPort));
    return "src=" + src.joinIntoString (",") + ";e=" + e.joinIntoString (",");
}

void AxoneProcessor::setRouteString (const juce::String& s)
{
    fxRoute = {};
    if (s.isNotEmpty())
    {
        auto node = [this] (const juce::String& t) { return t == "bb" ? Route::kBB : t == "out" ? Route::kOUT : fxFromKey (t); };
        const auto src = juce::StringArray::fromTokens (s.fromFirstOccurrenceOf ("src=", false, false).upToFirstOccurrenceOf (";", false, false), ",", "");
        for (int i = 0; i < juce::jmin (Route::kSrc, src.size()); ++i) { const int d = node (src[i]); fxRoute.srcDest[i] = d >= 0 ? d : Route::kBB; }
        for (auto& t : juce::StringArray::fromTokens (s.fromFirstOccurrenceOf ("e=", false, false), ",", ""))
        {
            const auto a = t.upToFirstOccurrenceOf (">", false, false), b = t.fromFirstOccurrenceOf (">", false, false);
            const int f = node (a.upToFirstOccurrenceOf (".", false, false)), to = node (b.upToFirstOccurrenceOf (".", false, false));
            if (f >= 0 && to >= 0) fxRoute.add ({ f, a.fromFirstOccurrenceOf (".", false, false).getIntValue(), to, b.fromFirstOccurrenceOf (".", false, false).getIntValue() });
        }
        fxRoute.custom = true;
    }
    publishRoute();
}

// ordre + nombre d'effets du panneau ; un ancien son (sans fxShown) montre ses effets allumes,
// dans leur ordre (les eteints laissaient passer le son : le resultat ne change pas)
void AxoneProcessor::loadFxChain (const juce::String& order, const juce::var& shown)
{
    setFxOrderString (order);
    if (! shown.isVoid())
    {
        fxShown.store (juce::jlimit (0, (int) Fx::kSlots, (int) shown));
        ++fxVersion;
        return;
    }
    auto isOn = [this] (int id) { auto* a = apvts.getRawParameterValue (Fx::onPid (id)); return a != nullptr && a->load() > 0.5f; };
    std::vector<int> o;
    for (int s = 0; s < Fx::kSlots; ++s) if (isOn (fxAt (s))) o.push_back (fxAt (s));
    const int n = (int) o.size();
    for (int s = 0; s < Fx::kSlots; ++s) if (! isOn (fxAt (s))) o.push_back (fxAt (s));
    fillOrder (o);
    setFxOrder (o.data());
    fxShown.store (n);
    ++fxVersion;
}

//==============================================================================
juce::File AxoneProcessor::prefsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("SideKeySystem").getChildFile ("Axone").getChildFile ("settings.xml");
}

juce::File AxoneProcessor::authorFile()
{
    return prefsFile().getSiblingFile ("author.xml");
}

void AxoneProcessor::saveAuthor() const
{
    juce::XmlElement x ("AxoneAuthor");
    x.setAttribute ("name", authorName);
    x.setAttribute ("site", authorSite);
    authorFile().getParentDirectory().createDirectory();
    x.writeTo (authorFile());
}

namespace
{
    std::unique_ptr<juce::XmlElement> makePrefs (const AxoneProcessor& p)
    {
        auto x = std::make_unique<juce::XmlElement> ("AxonePrefs");
        x->setAttribute ("dark", p.darkMode);
        x->setAttribute ("waveStyle", p.waveStyle);
        x->setAttribute ("waveOnly1", p.waveOnly[0]);
        x->setAttribute ("waveOnly2", p.waveOnly[1]);
        x->setAttribute ("tooltips", p.tooltipsOn);
        x->setAttribute ("wood", p.woodStyle);
        x->setAttribute ("logo", p.logoStyle);
        x->setAttribute ("uiLang", p.uiLanguage);
        x->setAttribute ("pedals", p.pedalStyle);
        x->setAttribute ("knobs", p.knobStyle);
        x->setAttribute ("light", p.lightView);
        x->setAttribute ("tune", (double) p.tuneA4);
        x->setAttribute ("scopeStereo", p.scopeStereo);
        x->setAttribute ("scopeUnison", p.scopeUnison);
        x->setAttribute ("scopeModule", p.scopeModule);
        x->setAttribute ("presetSortCol", p.presetSortCol);
        x->setAttribute ("presetSortDesc", p.presetSortDesc);
        x->setAttribute ("presetFilter", p.presetFilter);
        x->setAttribute ("patchPos", p.patchPositions);
        x->setAttribute ("winPct", p.windowPct);
        x->setAttribute ("authorName", p.authorName);   // 1.1.48 : Options > Jeu > Auteur
        x->setAttribute ("authorSite", p.authorSite);
        auto* sc = x->createNewChildElement ("SCOPE");
        p.scopeHost.save (*sc);
        return x;
    }
}

void AxoneProcessor::loadPrefs()
{
    auto x = juce::XmlDocument::parse (prefsFile());
    if (x == nullptr || ! x->hasTagName ("AxonePrefs"))
    {
        // premier lancement avec les reglages du poste : oscilloscope aux valeurs par defaut
        // (remanence 100 ms, trait 50) plutot que celles d'une ancienne session
        scopeHost.oscPersistAmt = 35;
        scopeHost.oscLineWidth = 50;
        if (auto a = juce::XmlDocument::parse (authorFile()); a != nullptr && a->hasTagName ("AxoneAuthor"))
        {
            authorName = a->getStringAttribute ("name", authorName);   // 1.1.62 : l'auteur survit meme sans reglages
            authorSite = a->getStringAttribute ("site", authorSite);
        }
        return;
    }
    darkMode = x->getBoolAttribute ("dark", darkMode);
    waveStyle = x->getIntAttribute ("waveStyle", waveStyle) == 2 ? 2 : 0;   // Standard ou Neon
    waveOnly[0] = x->getBoolAttribute ("waveOnly1", waveOnly[0]);
    waveOnly[1] = x->getBoolAttribute ("waveOnly2", waveOnly[1]);
    tooltipsOn = x->getBoolAttribute ("tooltips", tooltipsOn);
    woodStyle = juce::jlimit (0, 2, x->getIntAttribute ("wood", woodStyle));
    logoStyle = 0;   // 1.1.84 : l'option Logo n'existe plus, le nom seul
    uiLanguage = juce::jlimit (0, 1, x->getIntAttribute ("uiLang", uiLanguage));
    pedalStyle = juce::jlimit (0, 2, x->getIntAttribute ("pedals", pedalStyle));
    knobStyle = juce::jlimit (0, 3, x->getIntAttribute ("knobs", knobStyle));
    lightView = x->getBoolAttribute ("light", lightView);
    tuneA4 = juce::jlimit (400.0f, 480.0f, (float) x->getDoubleAttribute ("tune", tuneA4));
    scopeStereo = x->getBoolAttribute ("scopeStereo", scopeStereo);
    scopeUnison = x->getBoolAttribute ("scopeUnison", scopeUnison);
    scopeModule = juce::jlimit (0, 7, x->getIntAttribute ("scopeModule", scopeModule));
    presetSortCol = juce::jlimit (0, 4, x->getIntAttribute ("presetSortCol", presetSortCol));
    presetSortDesc = x->getBoolAttribute ("presetSortDesc", presetSortDesc);
    presetFilter = x->getStringAttribute ("presetFilter", presetFilter);
    if (presetFilter == "Factory") presetFilter = "Usine";
    patchPositions = x->getStringAttribute ("patchPos", patchPositions);
    authorName = x->getStringAttribute ("authorName", authorName);
    authorSite = x->getStringAttribute ("authorSite", authorSite);
    // 1.1.62 : le fichier de l'auteur fait foi ; s'il n'existe pas encore, il reprend les reglages
    if (auto a = juce::XmlDocument::parse (authorFile()); a != nullptr && a->hasTagName ("AxoneAuthor"))
    {
        authorName = a->getStringAttribute ("name", authorName);
        authorSite = a->getStringAttribute ("site", authorSite);
    }
    else if (authorName.isNotEmpty() || authorSite.isNotEmpty())
        saveAuthor();
    {
        // anciennes tailles (Auto, 75, 100, 125 %, poignee libre) : 100 %, sauf 125 %
        const int pct = x->getIntAttribute ("winPct", x->getIntAttribute ("windowSize", 0) == 3 ? 125 : 100);
        windowPct = 100;
        for (int v : windowPcts()) if (v == pct) windowPct = v;
    }
    if (auto* sc = x->getChildByName ("SCOPE")) scopeHost.load (*sc);
    if (auto p2 = makePrefs (*this)) lastPrefs = p2->toString();
}

// ecrit le fichier seulement si un reglage d'affichage a change (appele par l'editeur)
void AxoneProcessor::savePrefsIfChanged()
{
    auto x = makePrefs (*this);
    const auto s = x->toString();
    if (s == lastPrefs) return;
    lastPrefs = s;
    prefsFile().getParentDirectory().createDirectory();
    x->writeTo (prefsFile());
}

bool AxoneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Tout change sans arret pendant que le moteur calcule : notes (jusqu'a 24), les ~900 reglages
// (oscillateurs, unisson, filtres, sub, noise, ENV, LFO, effets), modulations, pedales
// ajoutees / retirees / deplacees, sons charges. On verifie : jamais de valeur aberrante.
void AxoneProcessor::stressAudio (const juce::File& log, double seconds)
{
    constexpr double sr = 48000.0;
    constexpr int maxBlock = 512;
    auto p = std::make_unique<AxoneProcessor>();
    p->setPlayConfigDetails (0, 2, sr, maxBlock);
    p->prepareToPlay (sr, maxBlock);
    juce::Array<juce::File> presets;
    presetRoot().getChildFile ("Usine").findChildFiles (presets, juce::File::findFiles, true, "*.axpreset");
    juce::Random rnd (20261210);
    juce::AudioBuffer<float> buf (2, maxBlock);
    juce::Array<int> held;
    const auto& params = p->getParameters();
    const juce::int64 total = (juce::int64) (seconds * sr);
    juce::int64 done = 0, nextReport = 0, bad = 0, blocks = 0, loads = 0, changes = 0;
    float peak = 0.0f;
    double busy = 0.0, worst = 0.0;
    juce::String last;
    while (done < total)
    {
        static const int sizes[] { 32, 64, 128, 256, 441, 512 };
        const int n = sizes[rnd.nextInt (6)];
        buf.setSize (2, n, false, false, true);
        buf.clear();
        juce::MidiBuffer midi;
        if (rnd.nextInt (12) == 0)
        {
            if (held.size() < 24 && rnd.nextInt (5) < 3) { const int note = 24 + rnd.nextInt (72); held.add (note); midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.2f + 0.8f * rnd.nextFloat()), rnd.nextInt (n)); }
            else if (! held.isEmpty()) { const int i = rnd.nextInt (held.size()); midi.addEvent (juce::MidiMessage::noteOff (1, held[i]), rnd.nextInt (n)); held.remove (i); }
        }
        if (rnd.nextInt (500) == 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, rnd.nextBool() ? 127 : 0), 0);
        if (rnd.nextInt (60) == 0) midi.addEvent (juce::MidiMessage::pitchWheel (1, rnd.nextInt (16384)), 0);
        if (rnd.nextInt (3) == 0)
            for (int j = 1 + rnd.nextInt (4); --j >= 0;)
            {
                auto* prm = params[rnd.nextInt (params.size())];
                const float r = rnd.nextFloat();
                prm->setValueNotifyingHost (r < 0.1f ? 0.0f : r > 0.9f ? 1.0f : rnd.nextFloat());
                ++changes;
            }
        if (rnd.nextInt (50) == 0)   // 1.1.75 : routage libre : cable ajoute / retire, source deplacee, retour a la chaine
        {
            const auto shownIds = p->shownFx();
            std::vector<int> nodesAll { Route::kBB, Route::kOUT };
            for (int id : shownIds) nodesAll.push_back (id);
            auto pick = [&] { return nodesAll[(size_t) rnd.nextInt ((int) nodesAll.size())]; };
            const int what = rnd.nextInt (5);
            if (what == 0) p->resetRoute();
            else p->editRoute ([&] (Route::Model& m)
            {
                if (what == 1) { const int a = pick(), b = pick(); if (a != Route::kOUT && a != b) m.add ({ a, rnd.nextInt (Route::outPorts (a)), b, rnd.nextInt (Route::inPorts (b)) }); }
                else if (what == 2 && ! m.edges.empty()) m.edges.erase (m.edges.begin() + rnd.nextInt ((int) m.edges.size()));
                else m.srcDest[rnd.nextInt (Route::kSrc)] = pick();
            });
            last = "routage " + p->routeString();
        }
        if (rnd.nextInt (40) == 0)   // une pedale arrive, s'allume, part, ou change de place
        {
            const int what = rnd.nextInt (4);
            const int shown = p->fxShown.load();
            if (what == 0) { const int id = p->addFxType (rnd.nextInt (Fx::kCount)); last = "pedale ajoutee " + juce::String (id); }
            else if (what == 1 && shown > 0) { const int id = p->fxAt (rnd.nextInt (shown)); p->removeFx (id); last = "pedale retiree " + juce::String (id); }
            else if (what == 2 && shown > 1)
            {
                int o[Fx::kSlots];
                for (int s = 0; s < Fx::kSlots; ++s) o[s] = p->fxAt (s);
                std::swap (o[rnd.nextInt (shown)], o[rnd.nextInt (shown)]);
                p->setFxOrder (o);
                last = "pedales deplacees";
            }
            else if (shown > 0)
                if (auto* on = p->apvts.getParameter (Fx::onPid (p->fxAt (rnd.nextInt (shown))))) on->setValueNotifyingHost (1.0f);
        }
        if (rnd.nextInt (50) == 0) p->addMod (rnd.nextInt (Params::kNumSources), rnd.nextInt (Params::modTargets().size()), rnd.nextFloat() * 2.0f - 1.0f);
        if (rnd.nextInt (70) == 0) p->removeMod (rnd.nextInt (SynthEngine::kSlots));
        if (rnd.nextInt (1500) == 0 && ! presets.isEmpty()) { const auto f = presets[rnd.nextInt (presets.size())]; p->loadPreset (f); ++loads; last = "son charge " + f.getFileNameWithoutExtension(); }
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        p->processBlock (buf, midi);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        busy += ms;
        worst = juce::jmax (worst, ms / (1000.0 * n / sr));
        ++blocks;
        done += n;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) { if (bad++ == 0) log.getSiblingFile ("axone_stress_bad.txt").replaceWithText ("premiere valeur aberrante a " + juce::String (done / sr, 1) + " s, apres : " + last); }
                else peak = juce::jmax (peak, std::abs (v));
            }
        if (done >= nextReport || done >= total)
        {
            nextReport += (juce::int64) (10 * sr);
            log.replaceWithText (juce::String (done >= total ? "FINI " : "en cours ") + juce::String (done / sr, 0) + " s de son, " + juce::String (blocks) + " blocs, "
                                 + juce::String (changes) + " reglages changes, " + juce::String (loads) + " sons charges\nvaleurs aberrantes : " + juce::String (bad)
                                 + ", crete " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB, calcul " + juce::String (busy / (done / sr * 10.0), 1)
                                 + " % du temps reel, pire bloc " + juce::String (worst * 100.0, 0) + " %\n");
        }
    }
    p->releaseResources();
}

juce::String AxoneProcessor::renderOffline (AxoneProcessor& src, const juce::File& wav, const juce::String& sets, int notes, double seconds, const juce::String& change)
{
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    auto p = std::make_unique<AxoneProcessor>();
    {
        juce::MemoryBlock mb;
        src.getStateInformation (mb);
        p->setStateInformation (mb.getData(), (int) mb.getSize());
    }
    {   // audit : AXONE_RENDERPRESET=fichier.axpreset -> ce son-la
        const auto pf = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERPRESET", {});
        if (pf.isNotEmpty()) p->loadPreset (juce::File (pf));
    }
    for (auto& kv : juce::StringArray::fromTokens (sets, ";", ""))   // banc d'essai : "fxorder=wah,eq" place les pedales
        if (kv.trim().startsWith ("fxorder=")) p->setFxOrderString (kv.fromFirstOccurrenceOf ("=", false, false));
    for (auto& kv : juce::StringArray::fromTokens (sets, ";", ""))
        if (auto* prm = p->apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false).trim()))
            prm->setValueNotifyingHost (prm->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
    for (auto& kv : juce::StringArray::fromTokens (sets, ";", ""))   // 1.1.90 : "mod=m1:arp_gate:0.5" : macro 1 sur ce reglage, quantite 0,5
        if (kv.trim().startsWith ("mod="))
        {
            const auto f = juce::StringArray::fromTokens (kv.fromFirstOccurrenceOf ("=", false, false), ":", "");
            if (f.size() == 3 && f[0].startsWithIgnoreCase ("m") && Params::modTargetIndex (f[1]) >= 0)
                p->addMod (Params::kNumEnvs + Params::kNumLfos + f[0].substring (1).getIntValue() - 1, Params::modTargetIndex (f[1]), f[2].getFloatValue());
        }
    for (auto& kv : juce::StringArray::fromTokens (sets, ";", ""))   // 1.1.75 : "fxroute=derive" (la chaine en patch) ou un routage
        if (kv.trim().startsWith ("fxshown=")) { p->fxShown.store (kv.fromFirstOccurrenceOf ("=", false, false).getIntValue()); p->publishRoute(); }
        else if (kv.trim().startsWith ("fxroute="))
        {
            const auto v = kv.fromFirstOccurrenceOf ("=", false, false).replace ("|", ";");
            if (v == "derive") p->editRoute ([] (Route::Model&) {});
            else p->setRouteString (v);
        }
    p->setPlayConfigDetails (0, 2, sr, block);
    p->prepareToPlay (sr, block);
    const int total = (int) (seconds * sr), offAt = (int) (seconds * 0.7 * sr);
    static const int chord[] { 48, 55, 60, 64, 67, 71, 74, 79 };
    juce::AudioBuffer<float> out (2, total);
    juce::AudioBuffer<float> buf (2, block);
    double busy = 0.0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = juce::jmin (block, total - pos);
        buf.setSize (2, n, false, false, true);
        buf.clear();
        juce::MidiBuffer midi;
        if (pos == 0 && sets.contains ("wheel=max")) { midi.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); midi.addEvent (juce::MidiMessage::noteOn (1, 120, 0.8f), 1); }   // banc d'essai : molette en butee, note tres aigue
        for (int k = 0; k < juce::jlimit (1, 8, notes); ++k)
        {
            if (pos == 0) midi.addEvent (juce::MidiMessage::noteOn (1, chord[k], 0.8f), k * 3);
            if (offAt >= pos && offAt < pos + n) midi.addEvent (juce::MidiMessage::noteOff (1, chord[k]), offAt - pos);
        }
        {
            static const int again = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERAGAIN", {}).getIntValue();
            const int every = (int) (again * sr / 1000.0);
            if (every > block && pos > 0 && pos / every != (pos - block) / every && pos < offAt)
                for (int k = 0; k < juce::jlimit (1, 8, notes); ++k)
                    midi.addEvent (juce::MidiMessage::noteOn (1, chord[k], 0.8f), 0);
        }
        // verification (1.1.64) : AXONE_RENDERSWITCH="rv_model:1,2,4,0" change ce choix toutes les 0,4 s
        {
            // 1.1.69 : "~id:min,max" = un knob qu'on tourne sans arret (aller-retour en 0,8 s)
            static const auto env = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERSWITCH", {});
            const auto sw = change.isNotEmpty() ? change : env;
            const int every = (int) (0.4 * sr);
            if (sw.startsWith ("presets:") || sw.startsWith ("presetsfade:"))   // 1.1.75 : "presets:a|b|c" : un autre son toutes les 0,4 s (fade : en douceur)
            {
                static int nextIdx = 0;
                static bool waiting = false;
                const bool fade = sw.startsWith ("presetsfade:");
                const auto files = juce::StringArray::fromTokens (sw.fromFirstOccurrenceOf (":", false, false), "|", "");
                auto loadNext = [&] { p->loadPreset (juce::File (files[nextIdx++ % juce::jmax (1, files.size())])); };
                if (pos > 0 && pos / every != (pos - block) / every && pos < offAt)
                {
                    if (fade) { p->switchState.store (1); waiting = true; }
                    else loadNext();
                }
                if (waiting && p->switchState.load() == 2) { loadNext(); p->switchState.store (3); waiting = false; }
            }
            else if (sw.startsWith ("route:"))   // 1.1.85 : "route:<cables>/<cables>" : un autre routage du patch toutes les 0,4 s ("|" pour ";")
            {
                if (pos > 0 && pos / every != (pos - block) / every && pos < offAt)
                {
                    const auto routes = juce::StringArray::fromTokens (sw.fromFirstOccurrenceOf (":", false, false), "/", "");
                    p->setRouteString (routes[(pos / every - 1) % juce::jmax (1, routes.size())].replace ("|", ";"));
                }
            }
            else if (sw.startsWith ("chain:"))   // "chain:cho+dly/dly+cho" : les pedales changent de place toutes les 0,4 s
            {
                if (pos > 0 && pos / every != (pos - block) / every && pos < offAt)
                {
                    const auto orders = juce::StringArray::fromTokens (sw.fromFirstOccurrenceOf (":", false, false), "/", "");
                    p->setFxOrderString (orders[(pos / every - 1) % juce::jmax (1, orders.size())].replaceCharacter ('+', ','));
                }
            }
            else if (sw.startsWithChar ('~'))
            {
                const auto range = juce::StringArray::fromTokens (sw.fromFirstOccurrenceOf (":", false, false), ",", "");
                auto* prm = p->apvts.getParameter (sw.substring (1).upToFirstOccurrenceOf (":", false, false));
                if (prm != nullptr && pos >= every && pos < offAt)
                {
                    const double ph = std::fmod ((pos - every) / (0.8 * sr), 1.0);
                    const float tri = (float) (ph < 0.5 ? 2.0 * ph : 2.0 - 2.0 * ph);
                    const float a = prm->convertTo0to1 (range[0].getFloatValue()), b = prm->convertTo0to1 (range[1].getFloatValue());
                    prm->setValueNotifyingHost (a + (b - a) * tri);
                }
            }
            else if (sw.isNotEmpty() && pos > 0 && pos / every != (pos - block) / every && pos < offAt)
            {
                const auto values = juce::StringArray::fromTokens (sw.fromFirstOccurrenceOf (":", false, false), ",", "");
                if (auto* prm = p->apvts.getParameter (sw.upToFirstOccurrenceOf (":", false, false)))
                    prm->setValueNotifyingHost (prm->convertTo0to1 (values[(pos / every - 1) % juce::jmax (1, values.size())].getFloatValue()));
            }
        }
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        p->processBlock (buf, midi);
        busy += juce::Time::getMillisecondCounterHiRes() - t0;
        for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, pos, buf, ch, 0, n);
    }
    wav.deleteFile();
    if (auto os = std::unique_ptr<juce::FileOutputStream> (wav.createOutputStream()))
    {
        juce::WavAudioFormat fmt;
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (fmt.createWriterFor (os.get(), sr, 2, 32, {}, 0)))
        {
            os.release();
            w->writeFromAudioSampleBuffer (out, 0, total);
        }
    }
    p->releaseResources();
    return juce::String (busy / (seconds * 1000.0) * 100.0, 2) + " % du temps reel (" + juce::String (busy, 1) + " ms pour " + juce::String (seconds, 1) + " s)";
}

// Une sortie infinie, invalide ou enorme reste enfermee dans les filtres et les effets : plus de son jusqu'a
// la reinsertion du plugin. On vide tout et on note l'etage (1 moteur, 2 effets, 3 soft clip).
bool AxoneProcessor::guard (juce::AudioBuffer<float>& buffer, int stage) noexcept
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        const float* p = buffer.getReadPointer (c);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! (std::abs (p[i]) < 1.0e4f))
            {
                buffer.clear();
                engine.panic();
                fx.panic();
                if (clipOs != nullptr) clipOs->reset();
                for (auto& cl : clipper) cl.reset();
                silenceLog.owner = this;
                silenceLog.stage.store (stage);
                silenceLog.triggerAsyncUpdate();
                return true;
            }
    }
    return false;
}

void AxoneProcessor::SilenceLog::handleAsyncUpdate()
{
    static const char* const names[] { "?", "moteur", "effets", "soft clip" };
    const auto f = AxoneProcessor::prefsFile().getSiblingFile ("son_coupe.log");
    if (f.getSize() > 100000) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S") + "  etage : " + names[juce::jlimit (0, 3, stage.load())]
                  + "  son : " + owner->presetName + "  version " + ProjectInfo::versionString + juce::newLine);
}

void AxoneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    rate.store (sampleRate);
    scopeHost.setSampleRate (sampleRate);
    merlin.prepareToPlay (sampleRate, samplesPerBlock);
    engine.prepare (sampleRate, samplesPerBlock);
    fx.prepare (sampleRate, samplesPerBlock);
    clipOsBlock = juce::jmax (64, samplesPerBlock);
    clipOs = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
    clipOs->initProcessing ((size_t) clipOsBlock);
    for (auto& c : clipper) { c.setOversamplingFactor (4); c.setCeilingDb (-0.5f); c.reset(); }
    clipDry.setSize (2, clipOsBlock);
    // deja allume au demarrage : pas de fondu (son identique)
    clipMix = apvts.getRawParameterValue ("sc_on")->load() > 0.5f ? 1.0f : 0.0f;
    clipWarm = 0;
}

void AxoneProcessor::softClip (juce::AudioBuffer<float>& buffer)
{
    if (scOn == nullptr) scOn = apvts.getRawParameterValue ("sc_on");
    if (clipOs == nullptr || buffer.getNumChannels() < 2) { clipLevel.store (0.0f); return; }
    const bool on = scOn->load() > 0.5f;
    if (! on && clipMix <= 0.0f) { clipWarm = 0; clipLevel.store (0.0f); return; }
    // on vient de l'allumer : filtres vides, on les laisse se remplir (son direct) avant le fondu
    if (on && clipMix <= 0.0f && clipWarm == 0) { clipOs->reset(); for (auto& c : clipper) c.reset(); clipWarm = 128; }
    const float step = 1.0f / (0.012f * (float) juce::jmax (8000.0, rate.load()));   // fondu de 12 ms
    juce::dsp::AudioBlock<float> all (buffer.getArrayOfWritePointers(), 2, (size_t) buffer.getNumSamples());
    float act = 0.0f;
    for (size_t start = 0; start < all.getNumSamples(); start += (size_t) clipOsBlock)
    {
        const int n = (int) juce::jmin ((size_t) clipOsBlock, all.getNumSamples() - start);
        auto blk = all.getSubBlock (start, (size_t) n);
        const bool blend = ! on || clipMix < 1.0f;
        if (blend) for (int ch = 0; ch < 2; ++ch) clipDry.copyFrom (ch, 0, blk.getChannelPointer ((size_t) ch), n);
        auto up = clipOs->processSamplesUp (blk);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* d = up.getChannelPointer (ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i) d[i] = clipper[ch].processSample (d[i]);
            act = juce::jmax (act, clipper[ch].getClipAmount());
        }
        clipOs->processSamplesDown (blk);
        if (! blend) continue;
        float* L = blk.getChannelPointer (0);
        float* R = blk.getChannelPointer (1);
        const float* dl = clipDry.getReadPointer (0);
        const float* dr = clipDry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            if (on && clipWarm > 0) --clipWarm;
            else clipMix = juce::jlimit (0.0f, 1.0f, clipMix + (on ? step : -step));
            L[i] = dl[i] + clipMix * (L[i] - dl[i]);
            R[i] = dr[i] + clipMix * (R[i] - dr[i]);
        }
    }
    clipLevel.store (on ? act : 0.0f);
}

void AxoneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const double tp0 = prof != nullptr ? juce::Time::getMillisecondCounterHiRes() : 0.0;
    double tp1 = 0.0, tp2 = 0.0, tp3 = 0.0;

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isController() && ! m.isSustainPedalOn() && ! m.isSustainPedalOff()
            && m.getControllerNumber() < 120)
            handleCc (m.getControllerNumber(), m.getControllerValue());
    }

    kbState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);   // 1.1.84 : clavier d'ordinateur
    {   // 1.1.87 : l'arpegiateur transforme les notes tenues en notes jouees pas a pas (eteint : ne touche a rien)
        Arp::Settings as;
        arpSettings (as);
        arp.process (midi, buffer.getNumSamples(), getSampleRate(), arpBpm(), as);
    }
    engine.tuneA4.store (tuneA4);
    if (const int tc = testChord.load(); tc == 1 || tc == 8)   // verification seulement (AXONE_CHORD) : un accord tenu (4 ou 8 notes)
    {
        static const int chord8[] { 48, 55, 60, 64, 67, 71, 74, 79 };
        for (int k = 0; k < (tc == 8 ? 8 : 4); ++k) midi.addEvent (juce::MidiMessage::noteOn (1, chord8[k], 0.8f), 0);
        testChord = 2;
    }
    // Lot 3 (audit) : position de l'hote lue une seule fois par bloc (avant : moteur + processeur)
    juce::Optional<juce::AudioPlayHead::PositionInfo> hostPos;
    if (auto* ph = getPlayHead()) hostPos = ph->getPosition();
    // 1.1.75 : routage libre : le moteur suit le plan que joue le multi-effet
    fx.beginBlock();
    {
        const auto& pl = fx.playingPlan();
        auto& bm = engine.busMap;
        bm.nBus = pl.custom ? juce::jlimit (1, (int) SynthEngine::kMaxBus, pl.nBus) : 1;
        for (int s = 0; s < 6; ++s) bm.srcBus[s] = pl.custom ? pl.srcBus[s] : (juce::int8) 0;
        bm.bib0 = ! pl.custom || pl.busBiband[0];
    }
    engine.render (buffer, midi, hostPos.hasValue() ? &*hostPos : nullptr);
    guard (buffer, 1);
    {   // essai (AXONE_NANTEST=1) : une valeur invalide envoyee dans les effets, une fois
        static const bool nanTest = juce::SystemStats::getEnvironmentVariable ("AXONE_NANTEST", {}).isNotEmpty();
        if (nanTest && ++nanCountdown == 100 && buffer.getNumSamples() > 0) buffer.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    }
    fx.bbCut = engine.bandCut();
    fx.bbMono = engine.monoLowsOn();
    if (prof != nullptr) tp1 = juce::Time::getMillisecondCounterHiRes();
    if (buffer.getNumChannels() >= 2)   // multi-effet, dans l'ordre des cases
        fx.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(), hostBpm.load(),
                    engine.busOutL, engine.busOutR);
    if (prof != nullptr) tp2 = juce::Time::getMillisecondCounterHiRes();
    guard (buffer, 2);
    renderStudio (buffer);   // 1.1.60 : ecoute du Studio de tables (rien tant qu'on n'appuie pas sur Play)
    softClip (buffer);
    guard (buffer, 3);
    // un changement de son qui n'aboutit pas ne doit jamais laisser le synthe muet
    if (const int s = switchState.load(); s == 1 || s == 2)
    {
        switchHeld += buffer.getNumSamples();
        if (switchHeld > (int) getSampleRate()) { switchState.store (3); switchHeld = 0; }
    }
    else switchHeld = 0;
    // 1.1.75 : changement de son : fondu de sortie (8 ms vers le silence, 15 ms pour revenir)
    lastBlockMs.store (juce::Time::getMillisecondCounterHiRes());
    if (const int st = switchState.load(); st != 0 || switchGain < 1.0f)
    {
        const float fs = (float) juce::jmax (8000.0, getSampleRate());
        const float down = 1.0f / (0.008f * fs), up = 1.0f / (0.015f * fs);
        const bool out = st == 1 || st == 2;
        const int nn = buffer.getNumSamples();
        float* L = buffer.getWritePointer (0);
        float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
        for (int i = 0; i < nn; ++i)
        {
            switchGain = out ? juce::jmax (0.0f, switchGain - down) : juce::jmin (1.0f, switchGain + up);
            const float k = switchGain * switchGain * (3.0f - 2.0f * switchGain);
            L[i] *= k;
            if (R != nullptr) R[i] *= k;
        }
        int e = 1;
        if (st == 1 && switchGain <= 0.0f) switchState.compare_exchange_strong (e, 2);
        e = 3;
        if (st == 3 && switchGain >= 1.0f) switchState.compare_exchange_strong (e, 0);
    }
    if (prof != nullptr) tp3 = juce::Time::getMillisecondCounterHiRes();
    if (hostPos.hasValue())   // meme moment qu'avant : le multi-effet de ce bloc a lu le tempo du bloc precedent
    {
        if (auto b = hostPos->getBpm()) hostBpm.store (*b);
        if (auto q = hostPos->getPpqPosition()) hostPpq.store (*q);
        hostPlaying.store (hostPos->getIsPlaying());
    }
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        const float pk = buffer.getMagnitude (ch, 0, buffer.getNumSamples());
        if (pk > vuPeak[ch].load()) vuPeak[ch].store (pk);
    }

    const int n = buffer.getNumSamples();
    const float* L = buffer.getReadPointer (0);
    const float* R = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : L;
    auto w = scopeW.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
        scope[(size_t) ((w + (juce::uint32) i) & (kScope - 1))] = 0.5f * (L[i] + R[i]);
    scopeW.store (w + (juce::uint32) n, std::memory_order_release);
    if (engine.scopeTap.load() > 0 && (int) engine.tapL.size() >= n)
    {
        scopeHost.push (engine.tapL.data(), engine.tapR.data(), n);
        merlin.process (engine.tapL.data(), engine.tapR.data(), n);
    }
    else
    {
        scopeHost.push (L, R, n);
        merlin.process (L, R, n);
    }
    if (prof != nullptr)
    {
        const double tp4 = juce::Time::getMillisecondCounterHiRes();
        const auto pw = profW.load (std::memory_order_relaxed);
        prof[(size_t) (pw % (juce::uint32) kProf)] = { (float) (tp4 - tp0), (float) (tp1 - tp0), (float) (tp2 - tp1), (float) (tp3 - tp2), (float) (tp4 - tp3),
                                                       (float) (profLastStart > 0.0 ? tp0 - profLastStart : 0.0), n, engine.activeVoices.load() };
        profLastStart = tp0;
        profW.store (pw + 1, std::memory_order_release);
    }
}

int AxoneProcessor::readScope (float* dst, int n) const
{
    n = juce::jmin (n, kScope - 2048);
    const auto w = scopeW.load (std::memory_order_acquire);
    for (int i = 0; i < n; ++i)
        dst[i] = scope[(size_t) ((w - (juce::uint32) n + (juce::uint32) i) & (kScope - 1))];
    return n;
}

//==============================================================================
// Studio de tables : l'image affichee, a bande limitee (mipmaps de Wavetable), jouee en note tenue
void AxoneProcessor::setStudioPreview (std::unique_ptr<Wavetable> t)
{
    if (t == nullptr) return;
    studioTable.store (t.get(), std::memory_order_release);
    studioStore.push_back (std::move (t));
    // l'audio lit au plus l'actuelle et la precedente (fondu de 256 echantillons) ; une par tic d'interface
    if (studioStore.size() > 6) studioStore.erase (studioStore.begin(), studioStore.end() - 6);
}

void AxoneProcessor::renderStudio (juce::AudioBuffer<float>& buffer)
{
    const bool play = studioPlay.load (std::memory_order_relaxed);
    if (! play && stGain <= 0.0f) return;
    const auto* t = studioTable.load (std::memory_order_acquire);
    if (t != stCur) { stPrev = stCur; stCur = t; stXf = stPrev != nullptr ? 0.0f : 1.0f; }
    if (stCur == nullptr) return;
    const double inc = (double) studioFreq.load (std::memory_order_relaxed) / juce::jmax (8000.0, rate.load());
    const int lvl = Wavetable::levelFor (inc);
    const float k = 1.0f - std::exp (-1.0f / (0.015f * (float) juce::jmax (8000.0, rate.load())));   // ~15 ms
    auto read = [this, lvl] (const Wavetable* w)
    {
        const float* d = w->get (0, lvl);
        const double p = stPh * Wavetable::N;
        const int i = juce::jlimit (0, Wavetable::N - 1, (int) p);
        const float fr = (float) (p - (double) i);
        return d[i] + fr * (d[i + 1] - d[i]);
    };
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const float target = play ? 1.0f : 0.0f;
    for (int n = 0; n < buffer.getNumSamples(); ++n)
    {
        stGain += (target - stGain) * k;
        float v = read (stCur);
        if (stXf < 1.0f && stPrev != nullptr) { v = v * stXf + read (stPrev) * (1.0f - stXf); stXf = juce::jmin (1.0f, stXf + 1.0f / 256.0f); }
        stPh += inc;
        if (stPh >= 1.0) stPh -= 1.0;
        const float o = v * stGain * 0.3f;
        L[n] += o;
        if (R != nullptr) R[n] += o;
    }
    if (! play && stGain < 1.0e-4f) { stGain = 0.0f; stPh = 0.0; }
}

//==============================================================================
bool AxoneProcessor::loadTable (int osc, const juce::String& source)
{
    osc &= 3;
    // deja en place : rien a faire (changer de preset ne recalcule pas les tables identiques)
    if (source.startsWith ("builtin:") && source == tableSrc[osc] && engine.table[osc].load() != nullptr) return true;
    auto t = Wavetable::shared (source);
    if (t == nullptr) return false;
    tableSrc[osc] = source;
    engine.table[osc].store (t.get(), std::memory_order_release);
    tableStore.push_back (std::move (t));
    // libere les tables qui ne servent plus (on garde une marge : l'audio peut
    // encore lire l'ancienne pendant un bloc)
    if (tableStore.size() > 12)
    {
        const Wavetable* inUse[4] { engine.table[0].load(), engine.table[1].load(), engine.table[2].load(), engine.table[3].load() };
        for (size_t i = 0; i + 6 < tableStore.size();)
        {
            auto* p = tableStore[i].get();
            if (p != inUse[0] && p != inUse[1] && p != inUse[2] && p != inUse[3]) tableStore.erase (tableStore.begin() + (long) i);
            else ++i;
        }
    }
    return true;
}

//==============================================================================
void AxoneProcessor::setTableLink (int o, bool on, int mask)
{
    const juce::String p = "o" + juce::String (o + 1) + "_";
    auto* linkP = apvts.getParameter (p + "link");
    auto* maskP = apvts.getParameter (p + "lkmask");
    if (linkP == nullptr || maskP == nullptr) return;
    LinkMute lm (*this);   // les valeurs ne bougent pas ; l'ecart du moment est garde (recalcule a la fin)
    mask &= 0xFF;
    for (int i = 0; i < Params::kTableParams; ++i)
    {
        const bool was = engine.linked (o, i), now = on && ((mask >> i) & 1) != 0;
        if (was == now) continue;
        const juce::String id1 = p + Params::tableParam (i), id2 = id1 + "2";
        const int t1 = Params::modTargetIndex (id1), t2 = Params::modTargetIndex (id2);
        struct M { int src; float amt; bool bip; };
        std::vector<M> m1, m2;
        for (auto& s : engine.slots)
            if (s.src.load() >= 0)
            {
                if (s.target.load() == t1) m1.push_back ({ s.src.load(), s.amt.load(), s.bip.load() });
                if (s.target.load() == t2) m2.push_back ({ s.src.load(), s.amt.load(), s.bip.load() });
            }
        if (now)
        {
            // se lie : les modulations jouent sur les deux tables ; un doublon (meme source) part de la table 2
            for (int si = 0; si < SynthEngine::kSlots; ++si)
            {
                auto& s = engine.slots[(size_t) si];
                if (s.target.load() == t2)
                    for (auto& a : m1) if (a.src == s.src.load()) { removeMod (si); break; }
            }
        }
        else
        {
            // se delie : chaque table garde tout ce qui la modulait (le son ne change pas)
            for (auto& a : m2) addMod (a.src, t1, a.amt, a.bip ? 1 : 0);
            for (auto& a : m1) addMod (a.src, t2, a.amt, a.bip ? 1 : 0);
        }
    }
    linkP->setValueNotifyingHost (on ? 1.0f : 0.0f);
    maskP->setValueNotifyingHost (maskP->convertTo0to1 ((float) mask));
}

int AxoneProcessor::addMod (int src, int target, float amt, int bipolar, bool smooth)
{
    if (src < 0 || target < 0) return -1;
    int count = 0;
    for (auto& s : engine.slots)
        if (s.target.load() == target)
        {
            if (s.src.load() == src) return -1;
            ++count;
        }
    if (count >= 3) return -1;   // 3 sources max par molette
    for (int i = 0; i < SynthEngine::kSlots; ++i)
    {
        auto& s = engine.slots[(size_t) i];
        if (s.src.load() < 0)
        {
            s.amt.store (amt);
            s.fade.store (smooth ? 0.0f : 1.0f);   // 1.1.82 : le cable monte en 6 ms (chargement d'un son : tout de suite)
            s.bip.store (bipolar < 0 ? (src >= SynthEngine::srcLfo0 && src < SynthEngine::srcMacro0) : bipolar > 0);
            s.target.store (target);
            s.src.store (src);
            ++modVersion;
            return i;
        }
    }
    return -1;
}

void AxoneProcessor::removeMod (int slot, bool smooth)
{
    if (slot < 0 || slot >= SynthEngine::kSlots) return;
    auto& s = engine.slots[(size_t) slot];
    if (smooth && s.src.load() >= 0 && s.target.load() >= 0)   // 1.1.82 : le cable finit en fondu (fantome)
        engine.pushGhost (s.src.load(), s.target.load(), s.amt.load(), s.bip.load(), s.fade.load());
    s.src.store (-1);
    s.target.store (-1);
    s.amt.store (0.0f);
    ++modVersion;
}

void AxoneProcessor::setModAmount (int slot, float amt, bool fine)
{
    // 1.1.80 : sur PITCH (+-36 demi-tons) la quantite avance par demi-tons entiers ; Maj (fine) : libre
    static const int tPitch = Params::modTargetIndex ("pitch");
    if (! fine && slot >= 0 && engine.slots[(size_t) slot].target.load() == tPitch) amt = std::round (amt * 72.0f) / 72.0f;
    if (slot < 0 || slot >= SynthEngine::kSlots) return;
    engine.slots[(size_t) slot].amt.store (juce::jlimit (-1.0f, 1.0f, amt));
    ++amtVersion;
}

void AxoneProcessor::setModBipolar (int slot, bool bip)
{
    if (slot < 0 || slot >= SynthEngine::kSlots) return;
    engine.slots[(size_t) slot].bip.store (bip);
    ++amtVersion;
}

void AxoneProcessor::clearModsFor (int target)
{
    for (int i = 0; i < SynthEngine::kSlots; ++i)
        if (engine.slots[(size_t) i].target.load() == target) removeMod (i);
}

//==============================================================================
int AxoneProcessor::paramIndex (const juce::String& id) const
{
    if (auto* p = apvts.getParameter (id)) return p->getParameterIndex();
    return -1;
}

void AxoneProcessor::clearCc (int paramIdx)
{
    if (paramIdx < 0 || paramIdx >= numParams) return;
    ccMap[(size_t) paramIdx].store (-1);
    ++ccVersion;
}

void AxoneProcessor::handleCc (int cc, int value)
{
    const int learn = learnParam.load();
    if (learn >= 0 && learn < numParams)
    {
        for (int i = 0; i < numParams; ++i)
            if (ccMap[(size_t) i].load() == cc) ccMap[(size_t) i].store (-1);
        ccMap[(size_t) learn].store (cc);
        learnParam.store (-1);
        ++ccVersion;
    }
    const auto& params = getParameters();
    for (int i = 0; i < numParams; ++i)
        if (ccMap[(size_t) i].load (std::memory_order_relaxed) == cc)
            params[i]->setValueNotifyingHost ((float) value / 127.0f);
}

//==============================================================================
void AxoneProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    juce::ValueTree extra ("EXTRA");
    extra.setProperty ("version", ProjectInfo::versionString, nullptr);   // LINK : migration des anciens projets
    extra.setProperty ("table1", tableSrc[0], nullptr);
    extra.setProperty ("table2", tableSrc[1], nullptr);
    extra.setProperty ("table1b", tableSrc[2], nullptr);
    extra.setProperty ("table2b", tableSrc[3], nullptr);
    extra.setProperty ("waveStyle", waveStyle, nullptr);
    extra.setProperty ("earOpen", earOpen, nullptr);
    extra.setProperty ("tooltips", tooltipsOn, nullptr);
    extra.setProperty ("dark", darkMode, nullptr);
    extra.setProperty ("light", lightView, nullptr);
    extra.setProperty ("tune", tuneA4, nullptr);
    extra.setProperty ("scopeStereo", scopeStereo, nullptr);
    extra.setProperty ("scopeUnison", scopeUnison, nullptr);
    extra.setProperty ("scopeModule", scopeModule, nullptr);
    extra.setProperty ("fxOrder", fxOrderString(), nullptr);
    extra.setProperty ("fxShown", fxShown.load(), nullptr);
    extra.setProperty ("fxRoute", routeString(), nullptr);   // 1.1.75 : vide = la chaine d'avant
    extra.setProperty ("padX", padX, nullptr);
    extra.setProperty ("padY", padY, nullptr);
    extra.setProperty ("padReturn", padReturn, nullptr);
    extra.setProperty ("presetSortCol", presetSortCol, nullptr);
    extra.setProperty ("presetSortDesc", presetSortDesc, nullptr);
    extra.setProperty ("waveOnly1", waveOnly[0], nullptr);
    extra.setProperty ("waveOnly2", waveOnly[1], nullptr);
    extra.setProperty ("presetName", presetName, nullptr);
    extra.setProperty ("presetAuthor", presetAuthor, nullptr);   // 1.1.48
    extra.setProperty ("presetSite", presetSite, nullptr);
    extra.setProperty ("presetNote", presetNote, nullptr);
    extra.setProperty ("scopeTap", engine.scopeTap.load(), nullptr);
    extra.setProperty ("patchPos", patchPositions, nullptr);
    extra.setProperty ("presetCategory", presetCategory, nullptr);
    extra.setProperty ("presetFilter", presetFilter, nullptr);
    extra.setProperty ("presetFile", presetFile.getFullPathName(), nullptr);
    juce::ValueTree mods ("MODS");
    mods.setProperty ("srcv", Params::kSrcVersion, nullptr);   // 1.1.82 : numeros de source a 4 ENV + 6 LFO
    mods.setProperty ("pitchv", 2, nullptr); // 1.1.58 : modulations de PITCH a l'echelle +-36
    for (auto& s : engine.slots)
        if (s.src.load() >= 0)
        {
            juce::ValueTree m ("M");
            m.setProperty ("src", s.src.load(), nullptr);
            m.setProperty ("target", Params::modTargets()[s.target.load()], nullptr);
            m.setProperty ("amt", s.amt.load(), nullptr);
            m.setProperty ("bip", s.bip.load(), nullptr);
            mods.appendChild (m, nullptr);
        }
    extra.appendChild (mods, nullptr);
    juce::ValueTree macros ("MACRONAMES");
    for (int i = 0; i < Params::kNumMacros; ++i) macros.setProperty ("m" + juce::String (i + 1), macroNames[i], nullptr);
    extra.appendChild (macros, nullptr);
    juce::ValueTree midiMap ("MIDI");
    const auto& params = getParameters();
    for (int i = 0; i < numParams; ++i)
        if (ccMap[(size_t) i].load() >= 0)
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[i]))
            {
                juce::ValueTree c ("CC");
                c.setProperty ("param", rp->getParameterID(), nullptr);
                c.setProperty ("cc", ccMap[(size_t) i].load(), nullptr);
                midiMap.appendChild (c, nullptr);
            }
    extra.appendChild (midiMap, nullptr);

    juce::ValueTree root ("AxoneState");
    root.setProperty ("version", ProjectInfo::versionString, nullptr);
    root.appendChild (state, nullptr);
    root.appendChild (extra, nullptr);
    if (auto xml = root.createXml())
    {
        auto* sc = xml->createNewChildElement ("SCOPE");
        scopeHost.save (*sc);
        copyXmlToBinary (*xml, dest);
    }
}

void AxoneProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    if (auto* sc = xml->getChildByName ("SCOPE")) scopeHost.load (*sc);
    auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("AxoneState")) return;

    LinkMute linkMute (*this);   // pas de suivi LINK pendant le rechargement
    undoManager.clearUndoHistory();   // un autre son : l'historique repart de zero
    auto state = root.getChildWithName (apvts.state.getType());
    if (state.isValid()) apvts.replaceState (state);

    auto extra = root.getChildWithName ("EXTRA");
    if (extra.isValid())
    {
        for (int o = 0; o < 2; ++o)
        {
            const auto src = extra.getProperty (o == 0 ? "table1" : "table2").toString();
            if (src.isNotEmpty() && ! loadTable (o, src)) loadTable (o, "builtin:0");
            const auto srcB = extra.getProperty (o == 0 ? "table1b" : "table2b").toString();
            if (srcB.isEmpty() || ! loadTable (2 + o, srcB)) loadTable (2 + o, defaultTable (2 + o));
        }
        waveStyle = (int) extra.getProperty ("waveStyle", 0) == 2 ? 2 : 0;   // Standard ou Neon
        earOpen = (bool) extra.getProperty ("earOpen", true);
        tooltipsOn = (bool) extra.getProperty ("tooltips", true);
        darkMode = (bool) extra.getProperty ("dark", false);
        lightView = (bool) extra.getProperty ("light", false);
        tuneA4 = juce::jlimit (400.0f, 480.0f, (float) extra.getProperty ("tune", 440.0f));
        scopeStereo = (bool) extra.getProperty ("scopeStereo", true);
        scopeUnison = (bool) extra.getProperty ("scopeUnison", false);
        scopeModule = juce::jlimit (0, 7, (int) extra.getProperty ("scopeModule", 0));
        loadFxChain (extra.getProperty ("fxOrder", "eq,cho,dly,rev").toString(), extra.getProperty ("fxShown"));
        setRouteString (extra.getProperty ("fxRoute").toString());
        padX = extra.getProperty ("padX").toString();
        padY = extra.getProperty ("padY").toString();
        padReturn = (bool) extra.getProperty ("padReturn", false);
        presetSortCol = juce::jlimit (0, 4, (int) extra.getProperty ("presetSortCol", 1));
        presetSortDesc = (bool) extra.getProperty ("presetSortDesc", false);
        waveOnly[0] = (bool) extra.getProperty ("waveOnly1", false);
        waveOnly[1] = (bool) extra.getProperty ("waveOnly2", false);
        presetName = extra.getProperty ("presetName", "Init").toString();
        presetAuthor = extra.getProperty ("presetAuthor").toString();
        presetSite = extra.getProperty ("presetSite").toString();
        presetNote = extra.getProperty ("presetNote").toString();
        engine.scopeTap.store (juce::jlimit (0, 6, (int) extra.getProperty ("scopeTap", 0)));
        patchPositions = extra.getProperty ("patchPos").toString();
        presetCategory = extra.getProperty ("presetCategory").toString();
        presetFilter = extra.getProperty ("presetFilter").toString();
        if (presetFilter == "Factory") presetFilter = "Usine";
        presetFile = juce::File (extra.getProperty ("presetFile").toString());
        migrateLink (extra.getProperty ("version").toString());
        ++presetVersion;
        for (int i = 0; i < SynthEngine::kSlots; ++i) removeMod (i, false);
        const auto modsTree = extra.getChildWithName ("MODS");
        const int srcv = (int) modsTree.getProperty ("srcv", 1);   // 1 : 3 ENV + 3 LFO, 2 : 4 + 4, 3 : 4 ENV + 6 LFO
        const bool oldPitch = (int) modsTree.getProperty ("pitchv", 1) < 2;   // avant 1.1.58 : PITCH +-24
        static const int tPitch = Params::modTargetIndex ("pitch");
        for (auto m : modsTree)
        {
            const int t = Params::modTargetIndex (m.getProperty ("target").toString());
            const int src = (int) m.getProperty ("src");
            const float amt = (float) m.getProperty ("amt") * (oldPitch && t == tPitch ? 48.0f / 72.0f : 1.0f);   // meme hauteur qu'avant
            const int slot = addMod (Params::migrateSource (src, srcv), t, amt,
                                     m.hasProperty ("bip") ? ((bool) m.getProperty ("bip") ? 1 : 0) : -1, false);
            juce::ignoreUnused (slot);
        }
        {
            const auto mn = extra.getChildWithName ("MACRONAMES");
            for (int i = 0; i < Params::kNumMacros; ++i) macroNames[i] = mn.isValid() ? mn.getProperty ("m" + juce::String (i + 1)).toString() : juce::String();
            macroNamesChanged();
        }
        for (int i = 0; i < numParams; ++i) ccMap[(size_t) i].store (-1);
        for (auto c : extra.getChildWithName ("MIDI"))
        {
            const int idx = paramIndex (c.getProperty ("param").toString());
            if (idx >= 0) ccMap[(size_t) idx].store ((int) c.getProperty ("cc"));
        }
        ++ccVersion;
    }
    loadPrefs();   // affichage : les reglages du poste l'emportent sur ceux du projet
}

juce::AudioProcessorEditor* AxoneProcessor::createEditor() { return new AxoneEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AxoneProcessor(); }

// 1.1.85 : charger un bloc sans clic (meme fondu que le changement de son)
void AxoneProcessor::loadBlockSmooth (const juce::File& f, int parts, bool merge, std::function<void()> done)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (switchPending || now - lastBlockMs.load() > 150.0) { loadBlock (f, parts, merge); if (done) done(); return; }   // pas d'audio (ou un son deja demande)
    switchFile = presetFile;
    switchAction = [this, f, parts, merge] { loadBlock (f, parts, merge); };
    switchDone = std::move (done);
    switchPending = true; switchStartMs = now;
    switchState.store (1);
    switchTimer.tick = [this]
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        if (switchState.load() != 2 && t - switchStartMs < 120.0 && t - lastBlockMs.load() < 150.0) return;
        switchTimer.stopTimer();
        switchPending = false;
        if (auto act = std::move (switchAction)) act();
        switchState.store (3);
        if (auto d = std::move (switchDone)) d();
    };
    switchTimer.startTimer (2);
}

AxoneProcessor::~AxoneProcessor()
{
    for (int k = 0; k < Fx::kInst; ++k)
        for (auto* b : { "co_ni", "co_no" }) apvts.removeParameterListener (Fx::pid (b, k), &consoleWatch);
}

// 1.1.87 : reglages de l'arpegiateur lus dans les parametres (valeurs brutes, sans allocation)
void AxoneProcessor::bindArp()
{
    auto g = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    arpRaw.on = g ("arp_on"); arpRaw.scale = g ("arp_scale"); arpRaw.root = g ("arp_root"); arpRaw.rate = g ("arp_rate"); arpRaw.dir = g ("arp_dir");
    arpRaw.len = g ("arp_len"); arpRaw.gate = g ("arp_gate"); arpRaw.swing = g ("arp_swing"); arpRaw.tempo = g ("arp_tempo");
    for (int i = 0; i < Params::kArpSteps; ++i) { arpRaw.st[i] = g ("arp_s" + juce::String (i + 1)); arpRaw.v[i] = g ("arp_v" + juce::String (i + 1)); }
    arpRaw.tGate = Params::modTargetIndex ("arp_gate"); arpRaw.tSwing = Params::modTargetIndex ("arp_swing");
}

void AxoneProcessor::arpSettings (Arp::Settings& s) const
{
    const auto& r = arpRaw;
    s.on = r.on->load() > 0.5f;
    s.scale = juce::roundToInt (r.scale->load()); s.root = juce::roundToInt (r.root->load()); s.rate = juce::roundToInt (r.rate->load());
    s.dir = juce::roundToInt (r.dir->load()); s.length = juce::roundToInt (r.len->load());
    s.gate = r.gate->load(); s.swing = r.swing->load();
    // 1.1.90 : une macro / un LFO branche sur DUREE ou SWING les fait bouger ; sans branchement, la valeur du reglage telle quelle
    if (r.tGate >= 0 && r.tSwing >= 0)
    {
        float mods[SynthEngine::kMaxTargets];
        engine.previewMods (mods);
        if (mods[r.tGate] != 0.0f) s.gate = engine.previewFrom (r.tGate, mods);
        if (mods[r.tSwing] != 0.0f) s.swing = engine.previewFrom (r.tSwing, mods);
    }
    for (int i = 0; i < Params::kArpSteps; ++i) { s.step[i] = juce::roundToInt (r.st[i]->load()); s.vel[i] = r.v[i]->load(); }
}

double AxoneProcessor::arpBpm() const
{
    if (wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        return (double) arpRaw.tempo->load();
    return hostBpm.load();
}
