#include "FastShadow.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "LogoPaths.h"

#if JucePlugin_Build_Standalone
 juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace
{
    using UiSize::kW; using UiSize::kH; using UiSize::kInner; using UiSize::kOx;
    constexpr int pad = 18;
}

//==============================================================================
AxonePanel::AxonePanel (AxoneProcessor& p) : proc (p)
{
    Soft::setDark (proc.darkMode);
    look.refresh();
    setLookAndFeel (&look);
    standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    if (standalone) compKeys = std::make_unique<ComputerKeys> (proc);
    auto& sh = proc.scopeHost;
    juce::ignoreUnused (sh);
    Lang::set (proc.uiLanguage == 0 ? Lang::French : Lang::English);
    Col::vivid = 0;
    OptionsUi::lightTheme() = ! proc.darkMode;
    Ui::textScale = 1.3f;   // textes de l'oscilloscope et des options plus grands

    // ---- en-tete
    tempo = std::make_unique<TempoLed> (proc);
    addAndMakeVisible (*tempo);
    themeBtn.setTooltip (TR (U8 ("Th\xc3\xa8me clair / sombre")));
    themeBtn.setToggleState (proc.darkMode, juce::dontSendNotification);
    themeBtn.onClick = [this] { applyTheme (themeBtn.getToggleState()); };
    addAndMakeVisible (themeBtn);
    optionsBtn.setTooltip ("Options");
    optionsBtn.onClick = [this] { if (options.isVisible()) closeOptions(); else openOptions(); };
    prevBtn.onClick = [this] { stepPreset (-1); };
    nextBtn.onClick = [this] { stepPreset (1); };
    catBtn.onClick = [this] { showCategoryMenu(); };
    nameBtn.onClick = [this] { if (browser != nullptr && browser->isVisible()) closeBrowser(); else openBrowser(); };
    saveBtn.onClick = [this] { showSaveDialog (&saveBtn); };
    prevBtn.setTooltip (TR (U8 ("Pr\xc3\xa9r\xc3\xa9glage pr\xc3\xa9" "c\xc3\xa9" "dent (dans le th\xc3\xa8me choisi)")));
    nextBtn.setTooltip (TR (U8 ("Pr\xc3\xa9r\xc3\xa9glage suivant (dans le th\xc3\xa8me choisi)")));
    catBtn.setTooltip (TR (U8 ("Th\xc3\xa8me parcouru par les fl\xc3\xa8" "ches")));
    nameBtn.setTooltip (TR (U8 ("Ouvrir le navigateur de pr\xc3\xa9r\xc3\xa9glages")));
    for (auto* b : { &prevBtn, &nextBtn, &catBtn, &nameBtn, &saveBtn }) addAndMakeVisible (b);
    for (auto* b : std::initializer_list<juce::Button*> { &prevBtn, &nextBtn, &catBtn, &nameBtn, &undoBtn, &redoBtn, &patchBtn, &studioBtn, &arpBtn, &audioBtn })
        b->getProperties().set ("hdr", 1);   // 1.1.75 : en-tete en couleur
    saveBtn.getProperties().set ("hdr", 2);  // Enregistrer en rouge
    // 1.1.55 : plus de bouton "i" dans l'en-tete (la fiche du son est dans le gestionnaire de presets)
    // etoiles : seulement dans le gestionnaire de presets (plus dans l'en-tete, 1.1.25)
    patchBtn.setClickingTogglesState (false);
    patchBtn.setTooltip (TR (U8 ("Vue PATCH : brancher les sources, les filtres, la sortie et l'oscilloscope avec des c\xc3\xa2" "bles")));
    patchBtn.onClick = [this] { fadePatch (! patchOpen()); };
    addAndMakeVisible (patchBtn);
    patch = std::make_unique<PatchView> (proc);
    patch->onOpenFx = [this] (int id) { openFx (id); };
    patch->onClose = [this] { fadePatch (false); };   // 1.1.58 : croix de la vue patch
    addChildComponent (*patch);
    // 1.1.60 : Studio de tables (bouton a gauche de PATCH, meme fondu)
    studioBtn.setClickingTogglesState (false);
    studioBtn.onClick = [this] { fadeStudio (! studioOpen()); };
    addAndMakeVisible (studioBtn);
    studio = std::make_unique<TableStudio> (proc);
    studio->onClose = [this] { fadeStudio (false); };
    studio->onTablesChanged = [this] { fillTableBox (0); fillTableBox (1); };
    addChildComponent (*studio);
    // 1.1.87 : arpegiateur (bouton a gauche de STUDIO, meme fondu)
    arpBtn.setClickingTogglesState (false);
    arpBtn.setTooltip (TR (U8 ("Arp\xc3\xa9giateur : rejoue les notes tenues pas \xc3\xa0 pas, dans la gamme de ton choix")));
    arpBtn.onClick = [this] { fadeArp (! arpOpen()); };
    addAndMakeVisible (arpBtn);
    arpPage = std::make_unique<ArpPage> (proc);
    arpPage->onClose = [this] { fadeArp (false); };
    addChildComponent (*arpPage);
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_SHOW_ARP", {}).isNotEmpty())   // verification
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->setArpMode (true); });
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_STUDIO", {}).isNotEmpty())   // verification : le studio s'ouvre 3 s apres
        juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->fadeStudio (true); });
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_SHOW_PATCH", {}).isNotEmpty())
        juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->fadePatch (true); });   // apres l'ouverture : on voit le fondu
    if (const auto pd = juce::SystemStats::getEnvironmentVariable ("AXONE_PATCHDRAG", {}); pd.isNotEmpty())   // 1.1.75 : gestes du patch -> %TEMP%\axone_patch.txt
        juce::Timer::callAfterDelay (4500, [safe = juce::Component::SafePointer<AxonePanel> (this), pd]
        {
            if (safe == nullptr || safe->patch == nullptr) return;
            safe->patch->testDrags (pd);
            juce::Timer::callAfterDelay (800, [safe]
            {
                if (safe == nullptr) return;
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_patch.txt")
                    .replaceWithText (safe->proc.routeString() + "\n" + safe->patch->lastMessage() + "\n");
            });
        });
    {
        const auto srcEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_SELECT_SRC", {});   // captures de verification
        if (srcEnv.isNotEmpty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this), n = srcEnv.getIntValue()] { if (safe != nullptr) safe->selectSource (n); });
    }
    {   // verification : module de l'oscilloscope et accord tenu au lancement
        const auto sm = juce::SystemStats::getEnvironmentVariable ("AXONE_SCOPEMOD", {});
        if (sm.isNotEmpty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this), n = sm.getIntValue()] { if (safe != nullptr) safe->setScopeModule (n); });
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_ARPPROF", {}).isNotEmpty())   // 1.1.90 : place restante dans la liste des cibles
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_arp.txt").appendText ("cibles de modulation : " + juce::String (Params::modTargets().size()) + " / " + juce::String (SynthEngine::kMaxTargets) + "\n");
        // 1.1.88 : AXONE_ARPOPEN=1 (2 : page fermee) : page Arpegiateur ouverte et accord tenu au clavier (passe par l'arp) ; mesure de fluidite
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_ARPOPEN", {}).isNotEmpty())
            juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)]
            {
                if (safe == nullptr) return;
                if (juce::SystemStats::getEnvironmentVariable ("AXONE_ARPOPEN", {}) != "2") safe->setArpMode (true);   // 2 : page fermee (comparaison)
                if (juce::SystemStats::getEnvironmentVariable ("AXONE_ARPMOD", {}).isNotEmpty())   // 1.1.90 : macros 1 et 2 sur DUREE et SWING
                {
                    safe->proc.addMod (Params::kNumEnvs + Params::kNumLfos, Params::modTargetIndex ("arp_gate"), 0.4f);
                    safe->proc.addMod (Params::kNumEnvs + Params::kNumLfos + 1, Params::modTargetIndex ("arp_swing"), 0.3f);
                }
                if (const auto sty = juce::SystemStats::getEnvironmentVariable ("AXONE_ARPSTYLE", {}); sty.isNotEmpty()) safe->arpPage->selectStyle (sty.getIntValue());
                for (int n : { 48, 55, 60, 64 }) safe->proc.kbState.noteOn (1, n, 0.8f);
            });
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_CHORD", {}).isNotEmpty()) proc.testChord = juce::SystemStats::getEnvironmentVariable ("AXONE_CHORD", {}) == "8" ? 8 : 1;   // 8 : accord de 8 notes
    }
    {   // mesures de processeur : AXONE_TEST="nogl" / "notimer"
        const auto test = juce::SystemStats::getEnvironmentVariable ("AXONE_TEST", {});
        if (test.isNotEmpty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this), test]
            {
                if (safe == nullptr) return;
                if (test.contains ("nogl")) { safe->scope->setSuspended (true); for (auto& u : safe->osc) u.view->setSuspended (true); }
                if (test.contains ("notimer")) safe->stopTimer();
            });
    }
    {   // captures de verification : AXONE_SET="o1_morph=0.5;o2_morph=0.8"
        const auto sets = juce::SystemStats::getEnvironmentVariable ("AXONE_SET", {});
        for (auto& kv : juce::StringArray::fromTokens (sets, ";", ""))
            if (auto* prm = proc.apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false).trim()))
                prm->setValueNotifyingHost (prm->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
    }
    {   // captures de verification : style des tables et theme imposes au lancement
        const auto st = juce::SystemStats::getEnvironmentVariable ("AXONE_STYLE", {});
        const auto th = juce::SystemStats::getEnvironmentVariable ("AXONE_THEME", {});
        if (st.isNotEmpty() || th.isNotEmpty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this), st, th]
            {
                if (safe == nullptr) return;
                if (st.isNotEmpty()) { safe->proc.waveStyle = st.getIntValue() % 10; safe->proc.waveOnly[0] = safe->proc.waveOnly[1] = st.getIntValue() >= 10; safe->applyWaveStyles(); }
                if (th.isNotEmpty())   // apres l'ouverture : on voit le fondu (captures)
                    juce::Timer::callAfterDelay (3000, [safe, th] { if (safe != nullptr) safe->applyTheme (th == "dark"); });
            });
    }
    {   // mesure : AXONE_BENCH=1 charge 8 presets et ecrit les temps dans %TEMP%xone_bench.txt
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_BENCH", {}).isNotEmpty())
            juce::Timer::callAfterDelay (3000, [safe = juce::Component::SafePointer<AxonePanel> (this)]
            {
                if (safe == nullptr) return;
                juce::String out;
                const auto list = safe->proc.presetList();
                for (int i = 0; i < juce::jmin (8, (int) list.size()); ++i)
                {
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    safe->proc.loadPreset (list[(size_t) i].file);
                    const double t1 = juce::Time::getMillisecondCounterHiRes();
                    if (auto* peer = safe->getPeer()) peer->performAnyPendingRepaintsNow();
                    const double t2 = juce::Time::getMillisecondCounterHiRes();
                    out << list[(size_t) i].name << " : charge " << juce::String (t1 - t0, 1) << " ms, ecran " << juce::String (t2 - t1, 1) << " ms" << juce::newLine;
                }
                const double t3 = juce::Time::getMillisecondCounterHiRes();
                auto tb = Wavetable::fromSource ("builtin:3");
                out << "une table (builtin:3) : " << juce::String (juce::Time::getMillisecondCounterHiRes() - t3, 1) << " ms" << juce::newLine;
                juce::ignoreUnused (tb);
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_bench.txt").replaceWithText (out);
            });
    }
    {   // verification : AXONE_TABLE="premium:M83.wav" charge une table sur OSC 1 (frames ecrites dans %TEMP%xone_table.txt)
        const auto tb = juce::SystemStats::getEnvironmentVariable ("AXONE_TABLE", {});
        if (tb.isNotEmpty())
        {
            const bool ok = proc.loadTable (0, tb);
            const auto* t = proc.getTable (0);
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_table.txt")
                .replaceWithText (tb + (ok ? " ok, " : " ECHEC, ") + (t != nullptr ? t->name + " : " + juce::String (t->numFrames) + " frames" : juce::String()));
            fillTableBox (0);
        }
    }
    {   // captures de verification : AXONE_FX=0..3 ouvre la fenetre d'un effet
        const auto fxEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_FX", {});
        if (fxEnv.isNotEmpty() || juce::SystemStats::getEnvironmentVariable ("AXONE_FXADD", {}).isNotEmpty())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this), fxEnv]
            {
                if (safe == nullptr) return;
                // 1.1.62 : AXONE_FXADD="2,2,3" ajoute ces effets (copies comprises) avant d'ouvrir AXONE_FX (0..17)
                for (auto& t : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("AXONE_FXADD", {}), ",", ""))
                    if (t.trim().isNotEmpty()) safe->proc.addFxType (t.getIntValue());
                if (fxEnv.isNotEmpty()) safe->openFx (juce::jlimit (0, Fx::kIds - 1, fxEnv.getIntValue()));
            });
    }
    {   // captures de verification : AXONE_TAB="0,1" (OSC 1, onglet Table 2), AXONE_LINKPANEL=0 (panneau LINK de l'OSC 1)
        const auto tabEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_TAB", {});
        const auto lpEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_LINKPANEL", {});
        if (tabEnv.isNotEmpty() || lpEnv.isNotEmpty())
            juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this), tabEnv, lpEnv]
            {
                if (safe == nullptr) return;
                if (tabEnv.isNotEmpty()) safe->setOscTab (juce::jlimit (0, 1, tabEnv.upToFirstOccurrenceOf (",", false, false).getIntValue()),
                                                          juce::jlimit (0, 1, tabEnv.fromFirstOccurrenceOf (",", false, false).getIntValue()));
                if (lpEnv.isNotEmpty()) safe->showLinkPanel (juce::jlimit (0, 1, lpEnv.getIntValue()));
            });
        {   // AXONE_MOD="6:l1_depth:0.5;7:o1_bend:0.3" (source:cible:niveau), AXONE_SAVEPANEL=1
            const auto modEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_MOD", {});
            for (auto& m : juce::StringArray::fromTokens (modEnv, ";", ""))
            {
                const auto parts = juce::StringArray::fromTokens (m, ":", "");
                if (parts.size() == 3) proc.addMod (parts[0].getIntValue(), Params::modTargetIndex (parts[1]), parts[2].getFloatValue(), 0);
            }
            if (juce::SystemStats::getEnvironmentVariable ("AXONE_SAVEPANEL", {}).isNotEmpty())
                juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->showSaveDialog(); });
        }
        const auto szEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_SIZEPCT", {});   // tailles enchainees : "125,70,100"
        if (szEnv.isNotEmpty())
        {
            int delay = 1500;
            for (auto& v : juce::StringArray::fromTokens (szEnv, ",", ""))
            {
                juce::Timer::callAfterDelay (delay, [safe = juce::Component::SafePointer<AxonePanel> (this), pct = v.getIntValue()]
                { if (safe != nullptr) safe->sizeBox.setSelectedId (pct); });
                delay += 2200;
            }
        }
        // AXONE_STRESSAUDIO=fichier (+ AXONE_STRESSSEC=n) : mega stress test du moteur, sans carte son
        const auto sa = juce::SystemStats::getEnvironmentVariable ("AXONE_STRESSAUDIO", {});
        if (sa.isNotEmpty())
            juce::Timer::callAfterDelay (1500, [sa]
            { AxoneProcessor::stressAudio (juce::File (sa), juce::SystemStats::getEnvironmentVariable ("AXONE_STRESSSEC", "300").getDoubleValue()); });
        // AXONE_BLOCKTEST=fichier : un bloc (filtres, ENV, LFO, assignations) pris sur un son puis pose sur Init :
        // seuls ces reglages doivent changer (rien des oscillateurs, de l'unisson, du volume)
        const auto bt = juce::SystemStats::getEnvironmentVariable ("AXONE_BLOCKTEST", {});
        if (bt.isNotEmpty())
            juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<AxonePanel> (this), bt]
            {
                if (safe == nullptr) return;
                auto& p = safe->proc;
                auto snap = [&p]
                {
                    std::map<juce::String, float> m;
                    for (auto* q : p.getParameters())
                        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (q)) m[rp->getParameterID()] = rp->getValue();
                    return m;
                };
                auto mods = [&p]
                {
                    int n = 0;
                    for (auto& s : p.engine.slots) if (s.src.load() >= 0 && s.target.load() >= 0) ++n;
                    return n;
                };
                const auto parts = AxoneProcessor::kBlkFilters | AxoneProcessor::kBlkEnvs | AxoneProcessor::kBlkLfos | AxoneProcessor::kBlkMods;
                p.loadPreset (AxoneProcessor::presetRoot().getChildFile ("Usine/Bass/Neuro Zorg.axpreset"));
                const auto srcState = snap(); const int srcMods = mods();
                p.saveBlock ("zz_blocktest", parts);
                p.loadInitPreset();
                const auto before = snap(); const int modsBefore = mods();
                p.loadBlock (AxoneProcessor::blockRoot().getChildFile ("zz_blocktest.axblock"), parts, false);
                const auto after = snap(); const int modsAfter = mods();
                int changed = 0, outside = 0, wrongValue = 0;
                juce::String log;
                for (auto& [id, v] : after)
                {
                    const int part = AxoneProcessor::blockPartOfParam (id);
                    if (std::abs (v - before.at (id)) > 1.0e-6f)
                    {
                        ++changed;
                        if (! (part & parts)) { ++outside; log << "HORS BLOC change : " << id << "\n"; }
                    }
                    if ((part & parts) && std::abs (v - srcState.at (id)) > 1.0e-4f) { ++wrongValue; log << "valeur differente de la source : " << id << "\n"; }
                }
                AxoneProcessor::blockRoot().getChildFile ("zz_blocktest.axblock").deleteFile();
                juce::File (bt).replaceWithText ("reglages changes " + juce::String (changed) + ", hors bloc " + juce::String (outside) + ", valeurs fausses "
                                                 + juce::String (wrongValue) + "\nassignations : source " + juce::String (srcMods) + ", init " + juce::String (modsBefore)
                                                 + ", apres le bloc " + juce::String (modsAfter) + "\n" + log);
            });
        // AXONE_PRESETBENCH=fichier : charge tous les sons d'usine a la suite et note le temps de chacun
        const auto pb = juce::SystemStats::getEnvironmentVariable ("AXONE_PRESETBENCH", {});
        if (pb.isNotEmpty())
            juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<AxonePanel> (this), pb]
            {
                if (safe == nullptr) return;
                juce::Array<juce::File> files;
                AxoneProcessor::presetRoot().getChildFile ("Usine").findChildFiles (files, juce::File::findFiles, true, "*.axpreset");
                double total = 0.0, worst = 0.0;
                int changes = 0;
                juce::String slow;   // 1.1.75 : les plus lents (passe 1 = premier chargement)
                for (int pass = 0; pass < 2; ++pass)
                    for (auto& f : files)
                    {
                        const double t0 = juce::Time::getMillisecondCounterHiRes();
                        safe->proc.loadPreset (f);
                        safe->updatePresetLabels(); safe->fillTableBox (0); safe->fillTableBox (1);
                        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                        total += ms; worst = juce::jmax (worst, ms); ++changes;
                        if (ms > 25.0) slow << "  " << (pass + 1) << " " << f.getFileNameWithoutExtension() << " : " << juce::String (ms, 1) << " ms\n";
                    }
                // 1.1.75 : la liste des sons (fleches, navigateur) et l'affichage du navigateur
                double tl = juce::Time::getMillisecondCounterHiRes();
                for (int k = 0; k < 20; ++k) safe->proc.presetList();
                tl = (juce::Time::getMillisecondCounterHiRes() - tl) / 20.0;
                safe->openBrowser();
                double tb = juce::Time::getMillisecondCounterHiRes();
                for (int k = 0; k < 20; ++k) safe->browser->refresh();
                tb = (juce::Time::getMillisecondCounterHiRes() - tb) / 20.0;
                slow << "liste des sons " << juce::String (tl, 2) << " ms, navigateur rafraichi " << juce::String (tb, 2) << " ms\n";
                {
                    auto tm = [] (auto fn) { const double a = juce::Time::getMillisecondCounterHiRes(); for (int k = 0; k < 20; ++k) fn(); return (juce::Time::getMillisecondCounterHiRes() - a) / 20.0; };
                    const auto sc = safe->proc.scanPresets();
                    slow << "  scan " << juce::String (tm ([&] { safe->proc.scanPresets(); }), 2)
                         << " ms, sections " << juce::String (tm ([] { AxoneProcessor::presetSections(); }), 2)
                         << " ms, notes " << juce::String (tm ([&] { for (auto& q : sc) AxoneProcessor::presetRating (q.file); }), 2)
                         << " ms, racine " << juce::String (tm ([] { AxoneProcessor::presetRoot(); }), 3) << " ms\n";
                }
                juce::File (pb).replaceWithText (juce::String (changes) + " chargements, moyenne " + juce::String (total / juce::jmax (1, changes), 1)
                                                 + " ms, pire " + juce::String (worst, 1) + " ms\n" + slow);
            });
        // AXONE_RENDERBATCH=liste : une ligne "fichier.wav|reglages|changement" par rendu de 4 s (banc d'essai des effets)
        const auto rb = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERBATCH", {});
        if (rb.isNotEmpty())
            juce::Timer::callAfterDelay (800, [safe = juce::Component::SafePointer<AxonePanel> (this), rb]
            {
                if (safe == nullptr) return;
                juce::StringArray lines;
                juce::File (rb).readLines (lines);
                for (auto& line : lines)
                {
                    const auto f = juce::StringArray::fromTokens (line, "|", "");
                    if (f.size() >= 3) AxoneProcessor::renderOffline (safe->proc, juce::File (f[0]), f[1], 1, 4.0, f[2]);
                }
                juce::File (rb + ".done").replaceWithText ("ok");
            });
        // AXONE_RENDERWAV=fichier.wav (+ AXONE_RENDERSET="id=v;...", AXONE_RENDERNOTES=n) : rendu hors ligne (audit)
        const auto rw = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERWAV", {});
        if (rw.isNotEmpty())
            juce::Timer::callAfterDelay (800, [safe = juce::Component::SafePointer<AxonePanel> (this), rw]
            {
                if (safe == nullptr) return;
                const auto res = AxoneProcessor::renderOffline (safe->proc, juce::File (rw),
                                                                juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERSET", {}),
                                                                juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERNOTES", "4").getIntValue(), 6.0);
                juce::File (rw).withFileExtension ("txt").replaceWithText (res);
            });
        // AXONE_TABLEDUMP="10,11" : images 0, 21, 42, 63 de tables integrees -> %TEMP%\axone_tables.txt (verification, 1.1.57)
        {
            const auto td = juce::SystemStats::getEnvironmentVariable ("AXONE_TABLEDUMP", {});
            if (td.isNotEmpty())
            {
                juce::String out;
                for (auto& tok : juce::StringArray::fromTokens (td, ",", ""))
                    if (auto t = Wavetable::builtin (tok.getIntValue()))
                        for (int f : { 0, 21, 42, 63 })
                        {
                            out << tok.getIntValue() << " " << f;
                            const float* r = t->rawFrame (juce::jmin (f, t->numFrames - 1));
                            for (int i = 0; i < Wavetable::N; i += 4) out << " " << juce::String (r[i], 4);
                            out << juce::newLine;
                        }
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_tables.txt").replaceWithText (out);
            }
        }
        // AXONE_DISTTEST=1 : valeurs des 5 courbes de la distorsion (%TEMP%\axone_dist.txt) ; AXONE_FXMENU=1 : liste du +
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_DISTTEST", {}).isNotEmpty())
        {
            juce::String out;
            for (int t = 0; t < 5; ++t)
                for (float gdb : { 0.0f, 12.0f })
                    for (int i = 0; i <= 20; ++i)
                    {
                        const float x = -1.0f + 0.1f * (float) i;
                        out << t << " " << gdb << " " << juce::String (x, 2) << " " << juce::String (Fx::Distortion::shape (t, x, juce::Decibels::decibelsToGain (gdb)), 7) << "\n";
                    }
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_dist.txt").replaceWithText (out);
        }
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_FXMENU", {}).isNotEmpty())
            juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr && safe->fxSlots != nullptr) safe->fxSlots->openAddMenu(); });
        // AXONE_MODDUMP="a.axpreset|b.axpreset" : modulations lues dans ces presets (1.1.46 : renumerotation 4 + 4)
        const auto md = juce::SystemStats::getEnvironmentVariable ("AXONE_MODDUMP", {});
        if (md.isNotEmpty())
        {
            juce::String out;
            for (auto& f : juce::StringArray::fromTokens (md, "|", ""))
            {
                auto p = std::make_unique<AxoneProcessor>();
                p->loadPreset (juce::File (f));
                out << juce::File (f).getFileNameWithoutExtension() << " :";
                for (auto& sl : p->engine.slots)
                    if (sl.src.load() >= 0) out << "  " << Soft::sourceCode (sl.src.load()) << " -> " << Params::modTargets()[sl.target.load()] << " " << juce::String (sl.amt.load(), 4);   // 1.1.58 : + niveau
                out << "\n";
            }
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_mods.txt").replaceWithText (out);
        }
        // AXONE_TYPETEST=1 : saisies tapees -> valeur obtenue (sans rien changer), %TEMP%\axone_typed.txt
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_TYPETEST", {}).isNotEmpty())
        {
            static const char* cases[][2] = {
                { "o1_pos", "66" }, { "o1_pos", "66 %" }, { "o1_pos", "150" }, { "o1_bend", "-28" }, { "o1_phase", "90" },
                { "o1_level", "-6" }, { "o1_level", "-inf" }, { "master", "+3" }, { "o1_fine", "-12 ct" }, { "o1_pan", "G 30" },
                { "o1_pan", "D 15" }, { "o1_pan", "c" }, { "o1_oct", "2" }, { "o1_semi", "-7" }, { "f_cut", "440" },
                { "f_cut", "2,5 kHz" }, { "e1_a", "250" }, { "e1_a", "1,5 s" }, { "e1_r", "2" }, { "l1_rate", "0,25" },
                { "l1_div", "1/8" }, { "u_voices", "7" }, { "u_detune", "33" }, { "pitch", "-5,5" }, { "g_time", "80 ms" },
                { "m1", "40" }, { "dl_fb", "45" }, { "rv_decay", "3,2" }, { "eq_g1", "-4,5" }, { "o1_pos", "abc" } };
            juce::String out;
            for (auto& c : cases)
                if (auto* prm = proc.apvts.getParameter (c[0]))
                {
                    float plain = 0.0f;
                    const bool ok = Params::valueFromTyped (*prm, c[0], juce::String::fromUTF8 (c[1]), plain);
                    out << c[0] << "  \"" << c[1] << "\"  ->  " << (ok ? prm->getText (prm->convertTo0to1 (plain), 0) + "   (" + juce::String (plain, 4) + ")" : juce::String ("refuse")) << "\n";
                }
                else out << c[0] << "  (parametre inconnu)\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_typed.txt").replaceWithText (out);
        }
        // AXONE_EDITVALUE=id : champ de saisie ouvert sur cette molette (captures de verification)
        const auto ev = juce::SystemStats::getEnvironmentVariable ("AXONE_EDITVALUE", {});
        if (ev.isNotEmpty())
            juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this), ev]
            {
                if (safe != nullptr) for (auto* k : safe->allKnobs) if (k->paramId() == ev && k->isShowing()) { k->beginValueEdit(); break; }
            });
        // 1.1.48 : AXONE_CLICKS="v:g_time;away;dn:master;dv:o1_pos;dn:m1;du;gu:40;..." : clics souris
        // simules par la fenetre (meme chemin qu'une vraie souris) -> %TEMP%xone_clicks.txt
        const auto ck = juce::SystemStats::getEnvironmentVariable ("AXONE_CLICKS", {});
        if (ck.isNotEmpty())
            juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<AxonePanel> (this), ck]
            { if (safe != nullptr) safe->runClickTest (juce::StringArray::fromTokens (ck, ";", {}), {}); });
        // AXONE_MENU=1 : menu du clic droit de l'oscilloscope ; AXONE_HIGHLIGHT=n : assignations de la macro n
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_MENU", {}).isNotEmpty())
            juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->showScopeMenu(); });
        const auto hlEnv = juce::SystemStats::getEnvironmentVariable ("AXONE_HIGHLIGHT", {});
        if (hlEnv.isNotEmpty())
            juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<AxonePanel> (this), m = juce::jlimit (0, 9, hlEnv.getIntValue() - 1)]
            { if (safe != nullptr) safe->showAssignments (SynthEngine::srcMacro0 + m, safe->badges[m]); });
    }
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_SHOW_ABOUT", {}).isNotEmpty())   // captures de verification
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->openAbout(); });
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_SHOW_BROWSER", {}).isNotEmpty())   // captures de verification
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->openBrowser(); });
    browser = std::make_unique<PresetBrowser> (proc);
    browser->onClose = [this] { closeBrowser(); };
    browser->onLoaded = [this] { updatePresetLabels(); };
    browser->onSave = [this] (juce::Component* c) { showSaveDialog (c); };
    browser->onSend = [this] (juce::Component* c) { showHubSend (c); };
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_HUBSEND", {}).isNotEmpty())
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->showHubSend (&safe->saveBtn); });
    addChildComponent (*browser);
    updatePresetLabels();
    addAndMakeVisible (optionsBtn);
    // Annuler / Retablir (1.1.35) : boutons de l'en-tete, Ctrl+Z / Ctrl+Y (ou Ctrl+Maj+Z)
    gestureWatch.onDown = [this] { proc.beginGesture(); };
    gestureWatch.onUp = [this] { proc.endGesture(); };
    juce::Desktop::getInstance().addGlobalMouseListener (&gestureWatch);
    undoBtn.onClick = [this] { doUndo (false); };
    redoBtn.onClick = [this] { doUndo (true); };
    for (auto* b : { &undoBtn, &redoBtn }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    // 1.1.62 : Axone ne prend plus le clavier sur un clic (dans Ableton, le clavier MIDI de
    // l'ordinateur restait coince dans le plugin). Seuls les champs de texte le prennent ;
    // annuler / retablir : fleches de l'en-tete.
    setWantsKeyboardFocus (false);
    {   // taille de la fenetre, dans l'en-tete a droite (100 % = l'ancienne taille Auto)
        const auto& pcts = AxoneProcessor::windowPcts();
        for (int i = 0; i < (int) pcts.size(); ++i) sizeBox.addItem (juce::String (pcts[(size_t) i]) + " %", pcts[(size_t) i]);
        sizeBox.setSelectedId (proc.windowPct, juce::dontSendNotification);
        sizeBox.onChange = [this, sp = juce::Component::SafePointer<AxonePanel> (this)]
        {
            const int pct = sizeBox.getSelectedId();
            if (pct <= 0 || pct == proc.windowPct) return;
            proc.windowPct = pct;
            // 1.1.36 : la page de chargement couvre le changement, les ecrans OpenGL sont recrees a la bonne taille
            auto resize = [sp] { if (sp != nullptr && sp->onScaleRequest) sp->onScaleRequest (0.0f); };
            // 1.1.37 : fige, sans page blanche ; la taille change quand l'image est a l'ecran
            if (juce::SystemStats::getEnvironmentVariable ("AXONE_NOSPLASH", {}).isEmpty()) startSplash (true, resize);
            else juce::MessageManager::callAsync (resize);
        };
        addAndMakeVisible (sizeBox);
    }
    if (standalone)
    {
        audioBtn.onClick = []
        {
           #if JucePlugin_Build_Standalone
            if (auto* h = juce::StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog();
           #endif
        };
        addAndMakeVisible (audioBtn);
    }

    // ---- oscillateurs
    for (int o = 0; o < 2; ++o)
    {
        auto& u = osc[o];
        const juce::String pre = "o" + juce::String (o + 1) + "_";
        addToggle (u.on, pre + "on");
        addAndMakeVisible (u.table);
        u.table.onChange = [this, o]
        {
            auto& ui = osc[o];
            const int id = ui.table.getSelectedId();
            if (id >= 1 && id <= 50) proc.loadTable (slotOf (o), "builtin:" + juce::String (id - 1));
            else if (id >= 200 && id < 300) proc.loadTable (slotOf (o), "premium:" + Wavetable::premiumFile (id - 200));
            else if (id >= 400 && id < 400 + Wavetable::kAnalogShapes) proc.loadTable (slotOf (o), "analog:" + juce::String (id - 400));   // 1.1.63
            else if (id >= 1000 && id - 1000 < (int) ui.userFiles.size()) proc.loadTable (slotOf (o), ui.userFiles[(size_t) (id - 1000)].getFullPathName());
            else if (id == 999) chooseWav (o);
            else if (id == 998) Wavetable::userFolder().startAsProcess();
            if (id >= 998) fillTableBox (o);
        };
        // LINK : clic = lier / delier les tables 1 et 2 ; fleche ou clic droit = reglages lies
        u.link.onToggle = [this, o]
        {
            const juce::String p = "o" + juce::String (o + 1) + "_";
            const bool on = proc.apvts.getRawParameterValue (p + "link")->load() > 0.5f;
            proc.setTableLink (o, ! on, juce::roundToInt (proc.apvts.getRawParameterValue (p + "lkmask")->load()));
            updateTableKnobs (o);
        };
        u.link.onMenu = [this, o] { showLinkPanel (o); };
        addAndMakeVisible (u.link);
        // un seul bouton : 3D <-> Onde
        u.viewBtn.onClick = [this, o] { proc.waveOnly[o] = ! proc.waveOnly[o]; applyWaveStyles(); };
        u.viewBtn.setTooltip (TR (U8 ("Vue 3D des frames ou seulement la forme d'onde jou\xc3\xa9" "e (un clic pour changer)")));
        addAndMakeVisible (u.viewBtn);
        // onglets Table 1 / Table 2 : les reglages de la table choisie
        for (int t = 0; t < 2; ++t)
        {
            auto& b = t == 0 ? u.tab1 : u.tab2;
            b.setClickingTogglesState (false);
            b.onClick = [this, o, t] { setOscTab (o, t); };
            b.setTooltip (t == 0 ? TR ("Table 1 : choix, import et position (MORPH \xc3\xa0 0 %)") : TR ("Table 2 : choix, import et position (MORPH \xc3\xa0 100 %)"));
            addAndMakeVisible (b);
        }
        u.view = std::make_unique<GpuWaveView> (proc, o);
        u.view->setTheme (Soft::bg);
        u.view->onFileDropped = [this, o] (const juce::File& f) { importWav (o, f); };
        addAndMakeVisible (*u.view);
        u.knobs2 = { addKnob (pre + "pos2", "POSITION"), addKnob (pre + "bend2", "BEND"), addKnob (pre + "phase2", "PHASE"),
                     addKnob (pre + "oct2", "OCTAVE"), addKnob (pre + "semi2", TR ("DEMI-TON")), addKnob (pre + "fine2", TR ("FIN")),
                     addKnob (pre + "pan2", "PAN"), addKnob (pre + "level2", TR ("NIVEAU")) };
        u.pos2 = u.knobs2[0];
        u.morph = addKnob (pre + "morph", "MORPH", 0, true);
        u.morph->setTooltip (TR (U8 ("MORPH : fondu de la table 1 (\xc3\xa0 gauche) vers la table 2 (\xc3\xa0 droite) \xe2\x80\x94 glisse un onglet ENV/LFO ici pour le moduler")));
        u.knobs = { addKnob (pre + "pos", "POSITION"), addKnob (pre + "bend", "BEND"), addKnob (pre + "phase", "PHASE"),
                    addKnob (pre + "oct", "OCTAVE"), addKnob (pre + "semi", TR ("DEMI-TON")), addKnob (pre + "fine", TR ("FIN")),
                    addKnob (pre + "pan", "PAN"), addKnob (pre + "level", TR ("NIVEAU")) };
        for (int s = 0; s < 2; ++s)
        {
            auto& sl = u.send[s];
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            sl.setPopupDisplayEnabled (true, true, this);
            sl.getProperties().set ("litColour", (juce::int64) (s == 0 ? Soft::accent : Soft::coral).getARGB());
            sl.setTooltip (s == 0 ? TR ("Envoi vers le filtre 1") : TR ("Envoi vers le filtre 2"));
            addAndMakeVisible (sl);
            u.sendAtt[s] = std::make_unique<SliderAtt> (proc.apvts, pre + (s == 0 ? "f1" : "f2"), sl);
        }
        setOscTab (o, proc.oscTab[o]);
    }
    applyWaveStyles();

    // ---- sub
    addToggle (subOn, "s_on");
    // boutons dans l'ordre sinus, triangle, scie, carre ; valeur du parametre : 0 SIN, 3 TRI, 1 SAW, 2 SQR
    for (int i = 0; i < 4; ++i)
    {
        static const int value[] { 0, 3, 1, 2 };
        static const char* tip[] { "Sinus", "Triangle", "Dent de scie", "Carr\xc3\xa9" };
        auto* b = subShape.add (new ShapeButton (i, false));
        b->setTooltip (juce::String ("Sub : ") + TR (U8 (tip[i])));
        b->onClick = [this, i] { if (auto* prm = proc.apvts.getParameter ("s_shape")) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) value[i])); };
        addAndMakeVisible (b);
    }
    subKnobs = { addKnob ("s_oct", "OCTAVE", 54), addKnob ("s_pan", "PAN", 54), addKnob ("s_level", TR ("NIVEAU"), 54) };   // envois : vue PATCH

    // ---- filtres
    for (int f = 0; f < 2; ++f)
    {
        auto& u = filt[f];
        const juce::String pre = f == 0 ? "f_" : "f2_";
        addToggle (u.on, pre + "on");
        for (int ti : Params::filterTypeMenuOrder()) u.type.addItem (Params::filterTypeNames()[ti], ti + 1);   // 1.1.56 : ordre du menu
        addAndMakeVisible (u.type);
        u.typeAtt = std::make_unique<ChoiceIdAttachment> (*proc.apvts.getParameter (pre + "type"), u.type);
        u.view = std::make_unique<FilterView> (proc, pre);
        addAndMakeVisible (*u.view);
        u.knobs = { addKnob (pre + "cut", TR ("COUPURE"), 52), addKnob (pre + "res", TR (U8 ("R\xc3\x89SO.")), 52), addKnob (pre + "drive", "DRIVE", 52),
                    addKnob (pre + "key", TR ("SUIVI"), 52), addKnob (pre + "vowel", TR ("VOYELLE"), 52) };
        for (auto* k : u.knobs) k->oneRowChips = true;   // 1.1.85 : filtres : 3 pastilles sur une ligne
    }
    route.addItemList ({ TR (U8 ("Parall\xc3\xa8le")), TR (U8 ("S\xc3\xa9rie F1 > F2")), TR ("Patch libre") }, 1);
    route.setItemEnabled (3, false);
    route.setTooltip (TR (U8 ("Parall\xc3\xa8le : F1 + F2 \xc2\xb7 S\xc3\xa9rie : F1 puis F2 \xc2\xb7 le reste se r\xc3\xa8gle dans la vue PATCH")));
    addAndMakeVisible (route);
    route.onChange = [this] { applyRoute (route.getSelectedId()); };
    syncRoute();

    // ---- bruit
    addToggle (noiseOn, "n_on");
    noiseKnobs = { addKnob ("n_level", TR ("NIVEAU"), 54), addKnob ("n_color", TR ("COULEUR"), 54), addKnob ("n_width", TR ("LARGEUR"), 54) };   // envois : vue PATCH

    // ---- macros
    for (int m = 0; m < Params::kNumMacros; ++m)
    {
        macroKnobs.push_back (addKnob ("m" + juce::String (m + 1), "MACRO " + juce::String (m + 1), 60));
        macroKnobs.back()->labelSize = 13.5f;
        macroKnobs.back()->onLabelDoubleClick = [this, m] { renameMacro (m); };
        addAndMakeVisible (grips.add (new MacroGrip (SynthEngine::srcMacro0 + m)));
        addAndMakeVisible (badges.add (new MacroBadge (SynthEngine::srcMacro0 + m)));
        badges.getLast()->onHover = [this, m] (bool on) { showAssignments (SynthEngine::srcMacro0 + m, on ? badges[m] : nullptr); };
    }

    // ---- multi-effet : 4 cases (ordre libre) et la fenetre de l'effet choisi
    fxSlots = std::make_unique<FxUi::Slots> (proc);
    fxSlots->onOpen = [this] (int id) { if (fxOpen() && fxWin->fxId == id) closeFx(); else openFx (id); };
    addAndMakeVisible (*fxSlots);
    fxWin = std::make_unique<FxUi::Window> (proc);
    fxWin->onClose = [this] { closeFx(); };
    addChildComponent (*fxWin);
    xyPage = std::make_unique<PadPage> (proc);
    xyPage->onClose = [this] { closePad(); };
    addChildComponent (*xyPage);
    xyBtn.onClick = [this] { if (padOpen()) closePad(); else openPad(); };
    addAndMakeVisible (xyBtn);
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_PAD", {}).isNotEmpty())   // verification (capture)
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<AxonePanel> (this)] { if (safe != nullptr) safe->openPad(); });

    // ---- oscilloscope (moteur GPU de Wavecheck), ecran sombre
    sh.oscDesign = 0; sh.oscUltra = false; sh.oscSkin = 0; sh.oscSplit = false; sh.oscMS = false;
    sh.oscMono = ! proc.scopeStereo;
    sh.oscStyle = 1;
    sh.oscPal[1] = { 0xFF0D1220, 0x55304060, 0xFF5FD3E6, 0xFFFF7AA8, 0xFF5FD3E6, 0xFFFFB454, 0xFF5FD3E6 };
    scope = std::make_unique<GpuOscilloscopeDisplay> (sh);
    scope->setMinimal (true, Soft::bg);
    scope->setMinimalShades (juce::Colours::transparentBlack, juce::Colours::transparentBlack);   // creux : scopeFrame
    addAndMakeVisible (*scope);
    scope->addAndMakeVisible (scopeFrame);
    scopeFrame.useTheme(); uniFrame.useTheme(); merlinFrame.useTheme();   // couleurs du theme ouvert
    scopeStereo.setButtonText (TR (U8 ("ST\xc3\x89R\xc3\x89O")));
    for (auto* b : { &scopeMono, &scopeStereo })
    {
        b->onClick = [this, b]
        {
            proc.scopeStereo = b == &scopeStereo;
            proc.scopeHost.oscMono = ! proc.scopeStereo;
            proc.scopeUnison = false;
            proc.scopeModule = 0;
            scope->syncFromProcessor();
            applyScopeMode();
        };
        addAndMakeVisible (b);
    }
    scopeUni.setTooltip (TR (U8 ("Une ligne par voix d'unisson de la derni\xc3\xa8re note jou\xc3\xa9" "e (le nombre suit VOIX)")));
    scopeUni.onClick = [this] { proc.scopeUnison = true; proc.scopeModule = 0; applyScopeMode(); };
    scope->addMouseListener (this, true);   // clic droit : modules de Merlin Alpha
    addAndMakeVisible (scopeUni);
    uniScope = std::make_unique<UniScope> (proc);
    uniScope->addMouseListener (this, true);
    addChildComponent (*uniScope);

    // ---- unisson
    uni = std::make_unique<UniView> (proc);
    addAndMakeVisible (*uni);
    addToggle (uniOn, "u_on");
    addToggle (uniO1, "u_o1");
    addToggle (uniO2, "u_o2");
    addToggle (monoBtn, "u_mono");
    addToggle (uniRetrig, "u_retrig");
    uniO1.setTooltip (TR ("L'oscillateur 1 passe en unisson"));
    uniO2.setTooltip (TR ("L'oscillateur 2 passe en unisson"));
    monoBtn.setTooltip (TR (U8 ("Sous la coupure, le son reste mono (pas de probl\xc3\xa8me de phase dans les graves)")));
    uKnobs = { addKnob ("u_voices", TR ("VOIX"), 50), addKnob ("u_detune", TR (U8 ("D\xc3\x89" "SACCORD")), 50), addKnob ("u_width", TR ("LARGEUR"), 50),
               addKnob ("u_cut", TR ("COUPURE"), 50), addKnob ("u_mix", "MIX", 50), addKnob ("u_phase", "PHASE", 50) };
    for (auto* k : uKnobs) k->oneRowChips = true;   // 1.1.85

    // ---- glide + master
    addToggle (glideOn, "g_on");
    addToggle (legatoBtn, "g_legato");
    legatoBtn.setTooltip (TR (U8 ("Glide seulement quand les notes se chevauchent ; en MONO, les notes li\xc3\xa9" "es ne relancent pas les enveloppes")));
    for (auto* b : { &monoModeBtn, &polyModeBtn })
    {
        b->setClickingTogglesState (false);
        b->onClick = [this, b]
        {
            if (auto* prm = proc.apvts.getParameter ("mono")) prm->setValueNotifyingHost (b == &monoModeBtn ? 1.0f : 0.0f);
        };
        addAndMakeVisible (b);
    }
    monoModeBtn.setTooltip (TR (U8 ("Monophonique : une seule note \xc3\xa0 la fois (la derni\xc3\xa8re jou\xc3\xa9" "e)")));
    polyModeBtn.setTooltip (TR (U8 ("Polyphonique : jusqu'\xc3\xa0 8 notes ensemble")));
    glideKnob = addKnob ("g_time", TR ("TEMPS"), 66);
    master = addKnob ("master", "MASTER", 76);
    master->slider.setDoubleClickReturnValue (true, 1.0);   // 1.1.62 : double-clic = 0 dB (le defaut du parametre reste -6 dB)
    pitchKnob = addKnob ("pitch", "PITCH", 52);   // transpose tout le synthe (modulable) ; suit la molette de pitch du clavier
    vibratoKnob = addKnob ("vibrato", "VIBRATO", 40);   // deuxieme molette des claviers : pas encore branchee
    addToggle (softClipBtn, "sc_on");
    softClipBtn.setTooltip (TR (U8 ("Soft clip sur le master (comme le THD de 7pack Alpha) : arrondit les cr\xc3\xaates au lieu de cliper, plafond -0,5 dBFS \xc2\xb7 le texte rougit quand il travaille")));
    meter = std::make_unique<MasterMeter> (proc);
    addAndMakeVisible (*meter);

    // ---- bande de modulation
    for (int s = 0; s < Params::kNumEnvs + Params::kNumLfos; ++s)
    {
        auto* t = tabs.add (new ModTab (proc, s));
        t->onSelect = [this] (int src) { selectSource (src); };
        addAndMakeVisible (t);
    }
    srcView = std::make_unique<SourceView> (proc);
    addAndMakeVisible (*srcView);
    // (essai 1.1.17 : graphe en OpenGL -> plus couteux qu'en logiciel avec repeint partiel, abandonne)
    for (int i = 0; i < 5; ++i)
    {
        auto* b = shapes.add (new ShapeButton (i));
        b->onClick = [this, i]
        {
            if (selSrc < Params::kNumEnvs) return;
            if (auto* prm = proc.apvts.getParameter ("l" + juce::String (selSrc - Params::kNumEnvs + 1) + "_shape"))
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        };
        addAndMakeVisible (b);
    }
    for (auto* b : { &syncBtn, &retrigBtn, &lfoOnBtn }) { b->setClickingTogglesState (true); addAndMakeVisible (b); }
    retrigBtn.setTooltip (TR (U8 ("Le LFO repart du d\xc3\xa9" "but \xc3\xa0 chaque note (cale-le avec la phase)")));
    lfoOnBtn.setTooltip (TR ("Allume / coupe ce LFO"));
    targets = std::make_unique<TargetList> (proc);
    addAndMakeVisible (*targets);
    srcLabel.setFont (Soft::font (13.0f, true));
    addAndMakeVisible (srcLabel);
    const char* envIds[] { "a", "d", "s", "r" };
    const char* envNames[] { "ATTAQUE", "D\xc3\x89" "CLIN", "MAINTIEN", "REL\xc3\x82" "CHE" };
    for (int e = 0; e < Params::kNumEnvs; ++e)
        for (int k = 0; k < 4; ++k)
            srcKnobs[e].push_back (addKnob ("e" + juce::String (e + 1) + "_" + envIds[k], TR (U8 (envNames[k])), 68));
    for (int l = 0; l < Params::kNumLfos; ++l)
    {
        const juce::String pre = "l" + juce::String (l + 1) + "_";
        srcKnobs[Params::kNumEnvs + l] = { addKnob (pre + "rate", TR ("VITESSE"), 68), addKnob (pre + "div", "DIVISION", 68), addKnob (pre + "depth", "AMPLITUDE", 68),
                            addKnob (pre + "phase", "PHASE", 68), addKnob (pre + "smooth", TR ("LISSAGE"), 68),
                            addKnob (pre + "drift", TR (U8 ("D\xc3\x89RIVE")), 68) };   // 1.1.62
    }

    // ---- Options
    {
        auto& o = options;
        o.onDismiss = [this] { closeOptions(); };
        o.onWaveStyle = [this] (int i) { proc.waveStyle = i; applyWaveStyles(); };
        o.onDark = [this] (bool b) { applyTheme (b); };
        o.onWood = [this] (int i) { proc.woodStyle = juce::jlimit (0, 2, i); if (onWoodChanged) onWoodChanged(); };
        o.onPedals = [this] (int i)
        {
            proc.pedalStyle = juce::jlimit (0, 2, i);
            if (fxOpen()) openFx (fxWin->fxId);
            fxSlots->repaint();
            proc.savePrefsIfChanged();
        };
        o.onKnobs = [this] (int i)
        {
            proc.knobStyle = juce::jlimit (0, 3, i);
            Soft::knobStyle = proc.knobStyle;
            bgCache = {};
            repaint();   // tous les knobs
        };
        o.onLight = [this] (bool b) { proc.lightView = b; applyGraphics(); };
        o.onLineWidth = [this] (int v) { proc.scopeHost.oscLineWidth = v; scope->syncFromProcessor(); };
        o.onPersist = [this] (int v) { proc.scopeHost.oscPersistAmt = v; scope->syncFromProcessor(); };
        o.onTimeWin = [this] (int i)
        {
            static const double ms[] { 20.0, 25.0, 30.0, 40.0 };
            const double sr = proc.scopeHost.getCurrentSampleRate() > 0.0 ? proc.scopeHost.getCurrentSampleRate() : 48000.0;
            proc.scopeHost.oscTimeDiv = juce::roundToInt (ms[juce::jlimit (0, 3, i)] * 0.001 * sr);
            scope->setTimeDiv (proc.scopeHost.oscTimeDiv);
            scope->refreshFaders();
        };
        o.onBendRange = [this] (int i)
        {
            static const float r[] { 2.0f, 7.0f, 12.0f, 24.0f };
            if (auto* prm = proc.apvts.getParameter ("bendrange")) prm->setValueNotifyingHost (prm->convertTo0to1 (r[juce::jlimit (0, 3, i)]));
        };
        o.onTune = [this] (float hz) { proc.tuneA4 = hz; };
        o.onAuthor = [this] (const juce::String& n, const juce::String& site) { proc.authorName = n; proc.authorSite = site; proc.saveAuthor(); };
        o.onLearn = [this] (bool b) { setLearn (b); };
        o.onForgetCcs = [this]
        {
            for (int i = 0; i < proc.getParameters().size(); ++i) proc.clearCc (i);
            options.setState (optionsState());
        };
        o.onInitSound = [this] { initSound(); };
        o.onAbout = [this] { openAbout(); };
        o.onLanguage = [this] (int i)
        {
            if (i == proc.uiLanguage) return;
            proc.uiLanguage = i;
            proc.savePrefsIfChanged();
            Lang::set (i == 0 ? Lang::French : Lang::English);
            if (onLanguageChanged) onLanguageChanged();   // l'editeur refait l'interface dans la nouvelle langue
        };
        o.onOpenTables = [] { Wavetable::userFolder().startAsProcess(); };
        addChildComponent (options);
    }

    Soft::knobStyle = proc.knobStyle;   // Options > Knobs (1.1.38)
    setSize (kW, kH);
    applyGraphics();
    selectSource (3);
    startTimerHz (30);
    // 1.1.66 : voile des sections eteintes : au-dessus des commandes, sous les fenetres qui les couvrent
    for (auto* b : { &osc[0].on, &osc[1].on, &filt[0].on, &filt[1].on, &subOn, &noiseOn, &uniOn, &glideOn, &lfoOnBtn })
        b->getProperties().set ("power", true);
    dimmer.onPaint = [this] (juce::Graphics& g) { paintDimmed (g); };
    dimmer.getProperties().set ("axFixed", true);
    addAndMakeVisible (dimmer);
    for (juce::Component* c : std::initializer_list<juce::Component*> { fxWin.get(), xyPage.get(), patch.get(), studio.get(), browser.get(), &options, splash.get() })
        if (c != nullptr) c->toFront (false);

    // 1.1.48 : plus d'ecran de chargement a l'ouverture (logo + barre, 1.1.32) : Axone s'ouvre
    // tout de suite. AXONE_SPLASH=1 le remet (comparaisons). Le changement de taille garde
    // son image figee (startSplash (true, ...)).
    if (juce::SystemStats::getEnvironmentVariable ("AXONE_SPLASH", {}).isNotEmpty()) startSplash();
}

// page de chargement : a l'ouverture, et (1.1.36) a chaque changement de taille, ou les ecrans
// OpenGL sont recrees a la nouvelle taille au lieu d'etre deplaces (le carre sombre revenait)
void AxonePanel::startSplash (bool quick, std::function<void()> onFrozen)
{
    splash.reset();   // une page encore en cours : rend ses ecrans avant d'en ouvrir une autre
    splash = std::make_unique<LoadSplash>();
    splash->modules = [this]
    {
        std::vector<GpuModuleBase*> v;
        for (auto& u : osc) if (u.view != nullptr && u.view->isVisible()) v.push_back (u.view.get());
        if (scope != nullptr && scope->isVisible()) v.push_back (scope.get());
        if (auto* gm = merlinGpu()) if (gm->isVisible()) v.push_back (gm);
        return v;
    };
    splash->onDone = [sp = juce::Component::SafePointer<AxonePanel> (this), raw = splash.get()]
    {
        juce::MessageManager::callAsync ([sp, raw] { if (sp != nullptr && sp->splash.get() == raw) sp->splash.reset(); });
    };
    splash->pixelScale = [this]
    {
        float sc = juce::Component::getApproximateScaleFactorForComponent (this);
        if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
        return sc;
    };
    splash->snapshot = [this] (float sc)
    {
        splash->setVisible (false);
        auto img = fadeSnapshot (sc);   // 1.1.59 : ecrans OpenGL compris
        splash->setVisible (true);
        return img;
    };
    addAndMakeVisible (*splash);
    splash->setBounds (getLocalBounds());
    splash->toFront (false);
    if (quick) { splash->onFrozen = std::move (onFrozen); splash->beginQuick(); }
    else splash->begin();
}

AxonePanel::~AxonePanel()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (&clickAway);
    juce::Desktop::getInstance().removeGlobalMouseListener (&gestureWatch);
    stopTimer();
    proc.savePrefsIfChanged();
    srcGl.detach();
    if (uniScope != nullptr) uniScope->setActive (false, 30);
    proc.merlin.wanted = false;
    merlinView.reset();
    setLookAndFeel (nullptr);
}

ModKnob* AxonePanel::addKnob (const juce::String& id, const juce::String& label, int size, bool fader)
{
    auto* k = allKnobs.add (new ModKnob (proc, id, label, size, fader));
    addAndMakeVisible (k);
    return k;
}

void AxonePanel::addToggle (juce::TextButton& b, const juce::String& paramId)
{
    b.setClickingTogglesState (true);
    addAndMakeVisible (b);
    btnAtts.push_back (std::make_unique<ButtonAtt> (proc.apvts, paramId, b));
}

//==============================================================================
// cadres incrustes : toujours au premier plan de leur ecran, a sa taille
void AxonePanel::placeFixed (juce::Component* c, juce::Rectangle<int> r)
{
    if (c == nullptr) return;
    c->getProperties().set ("axFixed", true);
    c->getProperties().remove ("axOx");
    c->setBounds (r.translated (kOx, 0));   // ne bouge que si la position change vraiment
}

// panneau ENV / LFO : courbe, formes, boutons, cibles et molettes de la source choisie.
// Positions finales directes (decalage kOx compris) : un clic sur un onglet ne remet plus
// tout le synthe en page (avant : toutes les fenetres OpenGL bougeaient deux fois).
void AxonePanel::layoutSourcePanel()
{
    srcPanel = { pad, 722, 1180, 186 };
    const auto in = srcPanel.reduced (16);
    placeFixed (srcView.get(), { in.getX(), in.getY() - 4, 430, in.getHeight() + 8 });
    const int mx = in.getX() + 446, mw = 262;
    placeFixed (&srcLabel, { mx - 4, in.getY() - 4, mw, 18 });
    for (int i = 0; i < 5; ++i) placeFixed (shapes[i], { mx + i * 52, in.getY() + 14, 50, 44 });
    const bool lfo = selSrc >= Params::kNumEnvs;
    placeFixed (&syncBtn, { mx - 3, in.getY() + 60, 110, 32 });
    placeFixed (&retrigBtn, { mx + 108, in.getY() + 60, 82, 32 });
    placeFixed (&lfoOnBtn, { mx + 192, in.getY() + 60, 66, 32 });
    placeFixed (targets.get(), { mx, lfo ? in.getY() + 98 : in.getY(), mw, lfo ? in.getBottom() - (in.getY() + 98) : in.getHeight() });
    const int kx = mx + mw + 14;
    for (int s = 0; s < Params::kNumEnvs + Params::kNumLfos; ++s)
    {
        const float step = (float) (in.getRight() - kx) / (s >= Params::kNumEnvs ? 5.0f : 4.0f);   // LFO : + DERIVE
        int slot = 0;
        for (size_t k = 0; k < srcKnobs[s].size(); ++k)
        {
            auto* kn = srcKnobs[s][k];
            if (s >= Params::kNumEnvs && k == 1) slot = 0;   // DIVISION prend la place de VITESSE
            placeFixed (kn, { kx + juce::roundToInt (step * ((float) slot + 0.5f)) - 44, centreKnobY (in.getY(), in.getBottom(), 68), 88, kn->preferredHeight() });
            ++slot;
        }
    }
}

void AxonePanel::layoutFrames()
{
    if (scope != nullptr) { scopeFrame.setBounds (scope->getLocalBounds()); scopeFrame.toFront (false); }
    if (uniScope != nullptr)
    {
        if (uniFrame.getParentComponent() != uniScope.get()) uniScope->addAndMakeVisible (uniFrame);
        uniFrame.setBounds (uniScope->getLocalBounds()); uniFrame.toFront (false);
    }
    if (merlinView != nullptr) { merlinFrame.setBounds (merlinView->getLocalBounds()); merlinFrame.toFront (false); }
}

// Clair <-> sombre. Le bouton glisse d'abord (il ne doit pas saccader), puis tout
// passe en meme temps dans un fondu : partie logicielle par images, ecrans OpenGL
// par couleurs intermediaires.
void AxonePanel::applyTheme (bool dark)
{
    if (themeFade != nullptr) themeFade->finish();
    if (dark == Soft::dark) { proc.darkMode = dark; themeBtn.setToggleState (dark, juce::dontSendNotification); return; }
    proc.darkMode = dark;
    themeBtn.setToggleState (dark, juce::dontSendNotification);   // le bouton glisse tout de suite
    juce::Component::SafePointer<AxonePanel> safe (this);
    juce::Timer::callAfterDelay (isShowing() ? 230 : 0, [safe, dark]
    {
        if (safe != nullptr && safe->proc.darkMode == dark && dark != Soft::dark) safe->startThemeFade (dark);
    });
}

void AxonePanel::startThemeFade (bool dark)
{
    // images a la resolution REELLE de l'ecran (mise a l'echelle de la fenetre x echelle de Windows) :
    // dessinees pixel pour pixel, les textes restent nets pendant tout le fondu
    float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
    sc = juce::jmax (0.25f, sc);
    const bool canFade = isShowing() && getWidth() > 0;
    // couleurs des ecrans OpenGL avant / apres
    const auto thFrom = GpuWaveView::current();
    const auto pFrom = Soft::bg;
    // ecrans OpenGL de la fenetre d'effet ouverte (chorus, queues en direct)
    std::vector<juce::Component::SafePointer<FxGl::LineView>> fxGl;
    if (fxOpen()) for (auto* v : fxWin->glViews()) fxGl.emplace_back (v);
    const auto glFrom = FxGl::Theme::current();
    juce::Image before;
    if (canFade) before = fadeSnapshot (sc);   // 1.1.59 : ecrans OpenGL compris
    applyThemeNow (dark);
    const auto thTo = GpuWaveView::current();
    const auto pTo = Soft::bg;
    const auto shTo = Soft::shadow, liTo = Soft::light;
    const auto glTo = FxGl::Theme::current();
    std::vector<Soft::InsetFrame*> glFrames { &osc[0].view->frame, &osc[1].view->frame, &scopeFrame };
    for (auto& v : fxGl) if (v != nullptr) glFrames.push_back (&v->frame);
    if (merlinGpu() != nullptr) glFrames.push_back (&merlinFrame);
    else merlinFrame.setColours (pTo, shTo, liTo);
    uniFrame.setColours (pTo, shTo, liTo);
    if (! canFade)
    {
        for (auto& u : osc) u.view->setTheme (pTo);
        for (auto* f : glFrames) f->setColours (pTo, shTo, liTo);
        for (auto& v : fxGl) if (v != nullptr) v->setTheme (glTo);
        scope->setMinimalPanel (pTo);
        return;
    }
    for (auto* f : glFrames) f->fadeTo (pTo, shTo, liTo);
    themeFade = std::make_unique<ThemeFade>();
    themeFade->from = before;
    addAndMakeVisible (*themeFade);
    themeFade->setBounds (getLocalBounds());
    themeBtn.toFront (false);   // le bouton reste vivant au-dessus du fondu
    juce::Component::SafePointer<AxonePanel> safe (this);
    themeFade->onStep = [safe, thFrom, thTo, pFrom, pTo, glFrames, fxGl, glFrom, glTo] (float e)
    {
        if (safe == nullptr) return;
        for (auto& v : fxGl) if (v != nullptr) v->setTheme (FxGl::Theme::lerp (glFrom, glTo, e));
        const auto th = GpuWaveView::lerp (thFrom, thTo, e);
        const auto pc = pFrom.interpolatedWith (pTo, e);
        for (auto& u : safe->osc) u.view->setThemeColours (th, pc);
        safe->scope->setMinimalPanel (pc);
        for (auto* f : glFrames) f->setMix (e);
    };
    themeFade->onDone = [safe, pTo, fxGl, glTo]
    {
        if (safe == nullptr) return;
        for (auto& v : fxGl) if (v != nullptr) v->setTheme (glTo);
        for (auto& u : safe->osc) u.view->setTheme (pTo);
        safe->scope->setMinimalPanel (pTo);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->themeFade.reset(); });
    };
    themeFade->start (450.0);
}

void AxonePanel::applyThemeNow (bool dark)
{
    proc.darkMode = dark;
    Soft::setDark (dark);
    look.refresh();
    OptionsUi::lightTheme() = ! dark;
    bgCache = {};
    lastModV = -1;   // couleurs des macros (grisees ou non) recalculees au prochain tic
    uni->invalidateBackground();
    srcView->invalidateBackground();
    for (auto& f : filt) f.view->invalidateBackground();
    for (auto& u : osc)
        for (int s = 0; s < 2; ++s)
            u.send[s].getProperties().set ("litColour", (juce::int64) (s == 0 ? Soft::accent : Soft::coral).getARGB());
    themeBtn.setToggleState (dark, juce::dontSendNotification);
    updatePresetLabels();
    sendLookAndFeelChange();
    if (options.isVisible()) { options.sendLookAndFeelChange(); options.setState (optionsState()); }
    std::function<void (juce::Component&)> rep = [&] (juce::Component& c) { c.repaint(); for (auto* ch : c.getChildren()) rep (*ch); };
    rep (*this);
    // les ecrans OpenGL : startThemeFade s'en charge (fondu en meme temps que le reste)
}

void AxonePanel::applyWaveStyles()
{
    for (int o = 0; o < 2; ++o)
    {
        osc[o].view->setStyle (proc.waveOnly[o] ? GpuWaveView::WaveOnly : proc.waveStyle);
        osc[o].viewBtn.setButtonText (proc.waveOnly[o] ? "Onde" : "3D");
    }
}

void AxonePanel::applyGraphics()
{
    const int fps = proc.lightView ? 30 : 60;
    scope->setGraphics (proc.scopeHost.gpuMsaa, proc.scopeHost.gpuVsync, fps);
    for (auto& u : osc) u.view->setGraphics (4, true, fps);
    if (uniScope != nullptr) applyScopeMode();
}

//==============================================================================
// Onglet Table 1 / Table 2 : choix de table, import, POSITION et vue 3D de la table choisie
void AxonePanel::setOscTab (int o, int t)
{
    auto& u = osc[o];
    proc.oscTab[o] = t & 1;
    const auto c1 = Soft::accent, c2 = juce::Colour (Soft::dark ? 0xff3fc1b6 : 0xff0e8c83);
    u.tab1.setToggleState (t == 0, juce::dontSendNotification);
    u.tab2.setToggleState (t == 1, juce::dontSendNotification);
    u.tab1.setColour (juce::TextButton::textColourOnId, c1);
    u.tab2.setColour (juce::TextButton::textColourOnId, c2);
    updateTableKnobs (o);
    u.morph->leftColour = c1;
    u.morph->rightColour = c2;
    u.morph->slider.getProperties().set ("fromColour", (juce::int64) c1.getARGB());
    u.morph->slider.getProperties().set ("toColour", (juce::int64) c2.getARGB());
    u.view->setTab (t);
    fillTableBox (o);
    u.morph->repaint();
}

// Onglet 1 : les reglages de la table 1. Onglet 2 : ceux de la table 2 (vert), sauf
// ceux que LINK lie : la molette de la table 1 (meme reglage pour les deux tables).
void AxonePanel::updateTableKnobs (int o)
{
    auto& u = osc[o];
    const int t = proc.oscTab[o];
    const auto c1 = LinkUi::table1(), c2 = LinkUi::table2();
    const juce::String p = "o" + juce::String (o + 1) + "_";
    const bool on = proc.apvts.getRawParameterValue (p + "link")->load() > 0.5f;
    const int mask = juce::roundToInt (proc.apvts.getRawParameterValue (p + "lkmask")->load());
    u.shownLink = (on ? 256 : 0) | mask;
    u.link.setToggleState (on, juce::dontSendNotification);
    u.link.repaint();
    for (int i = 0; i < Params::kTableParams; ++i)
    {
        const bool own2 = t == 1;   // 1.1.30 : la table 2 garde toujours sa valeur (LINK garde l'ecart)
        auto* k1 = u.knobs[(size_t) i];
        auto* k2 = u.knobs2[(size_t) i];
        k1->setVisible (! own2);
        k2->setVisible (own2);
        k1->slider.getProperties().set ("litColour", (juce::int64) c1.getARGB());
        k2->slider.getProperties().set ("litColour", (juce::int64) c2.getARGB());
        k1->repaint();
        k2->repaint();
    }
}

void AxonePanel::showLinkPanel (int o)
{
    auto panel = std::make_unique<LinkUi::Panel> (proc, o, [safe = juce::Component::SafePointer<AxonePanel> (this), o]
    {
        if (safe != nullptr) safe->updateTableKnobs (o);
    });
    panel->setLookAndFeel (&getLookAndFeel());
    juce::CallOutBox::launchAsynchronously (std::move (panel), osc[o].link.getScreenBounds(), nullptr);
}

// Macros : double-clic sur le nom pour le changer (garde dans la session et les presets)
void AxonePanel::updateMacroLabels()
{
    for (int m = 0; m < (int) macroKnobs.size(); ++m)
    {
        const auto n = proc.macroNames[m].trim();
        macroKnobs[(size_t) m]->setLabel (n.isEmpty() ? "MACRO " + juce::String (m + 1) : n.toUpperCase());
        macroKnobs[(size_t) m]->setTooltip ((n.isEmpty() ? "Macro " + juce::String (m + 1) : n)
                                            + TR (U8 ("  \xe2\x80\x94 double-clic sur le nom pour le changer \xc2\xb7 glisse la poign\xc3\xa9" "e M")) + juce::String (m + 1) + TR (U8 (" sur une molette")));
    }
}

// Renommer une macro sur place : le nom devient un champ de saisie a la meme
// place (Entree / clic ailleurs : valider, Echap : annuler), comme un fichier
void AxonePanel::renameMacro (int m)
{
    if (editingMacro >= 0) endMacroEdit (true);
    auto* k = macroKnobs[(size_t) m];
    editingMacro = m;
    const auto r = k->getBounds();
    macroEdit.setBounds (r.getX() - 2, r.getY() + k->knobSize() + 1, r.getWidth() + 4, 20);
    macroEdit.setFont (Soft::font (12.5f, true));
    macroEdit.setJustification (juce::Justification::centred);
    macroEdit.setInputRestrictions (14);
    macroEdit.setColour (juce::TextEditor::backgroundColourId, Soft::insetBg);
    macroEdit.setColour (juce::TextEditor::textColourId, Soft::ink);
    macroEdit.setColour (juce::TextEditor::outlineColourId, Soft::accent);
    macroEdit.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent);
    macroEdit.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
    macroEdit.setText (proc.macroNames[m].isNotEmpty() ? proc.macroNames[m] : "MACRO " + juce::String (m + 1), juce::dontSendNotification);
    macroEdit.onReturnKey = [this] { endMacroEdit (true); };
    macroEdit.onEscapeKey = [this] { endMacroEdit (false); };
    macroEdit.onFocusLost = [this] { endMacroEdit (true); };
    clickAway.onDown = [this] (const juce::MouseEvent& e)
    {
        auto* c = e.eventComponent;
        if (c != &macroEdit && ! macroEdit.isParentOf (c)) endMacroEdit (true);
    };
    juce::Desktop::getInstance().removeGlobalMouseListener (&clickAway);
    juce::Desktop::getInstance().addGlobalMouseListener (&clickAway);
    addAndMakeVisible (macroEdit);
    macroEdit.toFront (true);
    macroEdit.grabKeyboardFocus();
    macroEdit.selectAll();
}

void AxonePanel::endMacroEdit (bool commit)
{
    const int m = editingMacro;
    if (m < 0) return;
    editingMacro = -1;
    juce::Desktop::getInstance().removeGlobalMouseListener (&clickAway);
    if (commit)
    {
        auto t = macroEdit.getText().trim();
        if (t.equalsIgnoreCase ("MACRO " + juce::String (m + 1))) t = {};
        proc.macroNames[m] = t.substring (0, 14);
        proc.macroNamesChanged();
    }
    juce::Component::SafePointer<AxonePanel> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->macroEdit.setVisible (false); });
}

void AxonePanel::fillTableBox (int o)
{
    auto& u = osc[o];
    u.table.clear (juce::dontSendNotification);
    auto* root = u.table.getRootMenu();
    // dossiers : Usine (tables calculees), Premium (integrees au plugin), Mes tables (imports)
    // et un dossier par sous-dossier cree dans le dossier des tables
    {
        // 1.1.58 : chaque dossier par ordre alphabetique (les numeros des tables, enregistres dans les sons, ne changent pas)
        auto sorted = [] (const juce::StringArray& n, int from, int to)
        {
            std::vector<int> v;
            for (int i = from; i < to; ++i) v.push_back (i);
            std::sort (v.begin(), v.end(), [&n] (int x, int y) { return n[x].compareNatural (n[y]) < 0; });
            return v;
        };
        juce::PopupMenu usine, analog, fm;
        const auto names = Wavetable::builtinNames();
        for (int i : sorted (names, 0, juce::jmin (10, names.size()))) usine.addItem (i + 1, names[i]);
        for (int i : sorted (names, 10, juce::jmin (18, names.size()))) analog.addItem (i + 1, names[i]);   // 1.1.57 : formes analogiques a part
        for (int i : sorted (names, 18, names.size())) fm.addItem (i + 1, names[i]);                       // 1.1.76 : synthese FM
        root->addSubMenu (TR ("Usine"), usine);
        root->addSubMenu (TR ("Analogiques"), analog);
        root->addSubMenu ("FM", fm);
        juce::PopupMenu prem;
        const auto pn = Wavetable::premiumNames();
        for (int i : sorted (pn, 0, pn.size())) prem.addItem (200 + i, pn[i]);
        root->addSubMenu ("Premium", prem);
        // 1.1.63 : vrais signaux (pas des tables), seuls dans leur categorie
        juce::PopupMenu osca;
        const auto an = Wavetable::analogNames();
        for (int i = 0; i < an.size(); ++i) osca.addItem (400 + i, an[i]);
        root->addSubMenu (TR ("Oscillateurs analogiques"), osca);
    }
    u.userFiles.clear();
    auto byName = [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareIgnoreCase (b.getFileName()) < 0; };
    auto addFolder = [&u, root, byName] (const juce::String& title, const juce::File& dir, bool recursive)
    {
        auto files = dir.findChildFiles (juce::File::findFiles, recursive, "*.wav");
        std::sort (files.begin(), files.end(), byName);
        juce::PopupMenu m;
        for (auto& f : files)
        {
            m.addItem (1000 + (int) u.userFiles.size(), f.getFileNameWithoutExtension());
            u.userFiles.push_back (f);
        }
        if (files.size() > 0) root->addSubMenu (title, m);
    };
    const auto userDir = Wavetable::userFolder();
    addFolder (TR ("Mes tables"), userDir, false);
    auto subDirs = userDir.findChildFiles (juce::File::findDirectories, false);
    std::sort (subDirs.begin(), subDirs.end(), byName);
    for (auto& d : subDirs) addFolder (d.getFileName(), d, true);
    u.table.addSeparator();
    u.table.addItem (TR (U8 ("Importer un .wav\xe2\x80\xa6")), 999);
    u.table.addItem (TR ("Ouvrir le dossier des tables"), 998);

    const auto src = proc.tableSource (slotOf (o));
    int sel = 0;
    if (src.startsWith ("builtin:")) sel = src.fromFirstOccurrenceOf (":", false, false).getIntValue() + 1;
    else if (src.startsWith ("analog:")) sel = 400 + src.fromFirstOccurrenceOf (":", false, false).getIntValue();
    else if (src.startsWith ("premium:"))
    {
        for (int i = 0; i < Wavetable::premiumNames().size(); ++i)
            if ("premium:" + Wavetable::premiumFile (i) == src) sel = 200 + i;
    }
    else
        for (size_t i = 0; i < u.userFiles.size(); ++i)
            if (u.userFiles[i].getFullPathName() == src) sel = 1000 + (int) i;
    if (sel > 0) u.table.setSelectedId (sel, juce::dontSendNotification);
    else if (const auto* t = proc.getTable (slotOf (o))) u.table.setText (t->name, juce::dontSendNotification);
}

void AxonePanel::chooseWav (int o)
{
    chooser = std::make_unique<juce::FileChooser> (TR ("Importer une table d'onde"), juce::File(), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, o] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.existsAsFile()) importWav (o, f);
        else fillTableBox (o);
    });
}

void AxonePanel::importWav (int o, const juce::File& f)
{
    juce::String err;
    if (Wavetable::loadWav (f, err) == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Axone",
                                                TR (U8 ("Impossible d'importer ")) + f.getFileName() + " : " + err);
        fillTableBox (o);
        return;
    }
    auto folder = Wavetable::userFolder();
    juce::File dest = f;
    if (! f.isAChildOf (folder))
    {
        dest = folder.getChildFile (f.getFileName());
        if (dest.existsAsFile() && dest.getSize() != f.getSize())
            dest = folder.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".wav", false);
        if (! dest.existsAsFile()) f.copyFileTo (dest);
    }
    proc.loadTable (slotOf (o), dest.getFullPathName());
    fillTableBox (0);
    fillTableBox (1);
}

//==============================================================================
void AxonePanel::selectSource (int s)
{
    selSrc = s;
    for (auto* t : tabs) { t->selected = t->src == s; t->repaint(); }
    srcView->setSource (s);
    targets->src = s;
    targets->repaint();
    const bool lfo = s >= Params::kNumEnvs;
    for (auto* b : shapes) b->setVisible (lfo);
    syncBtn.setVisible (lfo);
    retrigBtn.setVisible (lfo);
    lfoOnBtn.setVisible (lfo);
    syncAtt.reset();
    retrigAtt.reset();
    lfoOnAtt.reset();
    if (lfo)
    {
        const juce::String pre = "l" + juce::String (s - Params::kNumEnvs + 1) + "_";
        syncAtt = std::make_unique<ButtonAtt> (proc.apvts, pre + "sync", syncBtn);
        retrigAtt = std::make_unique<ButtonAtt> (proc.apvts, pre + "retrig", retrigBtn);
        lfoOnAtt = std::make_unique<ButtonAtt> (proc.apvts, pre + "on", lfoOnBtn);
    }
    srcLabel.setText (TR ("FORME"), juce::dontSendNotification);
    srcLabel.setVisible (lfo);   // enveloppes : seulement les molettes
    updateSourcePanel();
    layoutSourcePanel();   // Lot 1 : plus de remise en page complete (clignotement des ecrans OpenGL)
}

void AxonePanel::updateSourcePanel()
{
    for (int s = 0; s < Params::kNumEnvs + Params::kNumLfos; ++s)
        for (auto* k : srcKnobs[s]) k->setVisible (s == selSrc);
    if (selSrc >= Params::kNumEnvs)
    {
        const juce::String pre = "l" + juce::String (selSrc - Params::kNumEnvs + 1) + "_";
        const bool sync = proc.apvts.getRawParameterValue (pre + "sync")->load() > 0.5f;
        srcKnobs[selSrc][0]->setVisible (! sync);
        srcKnobs[selSrc][1]->setVisible (sync);
        srcKnobs[selSrc][5]->setAlpha (sync ? 0.4f : 1.0f);   // 1.1.62 : DERIVE sans effet quand le LFO suit le tempo
        const int shape = (int) proc.apvts.getRawParameterValue (pre + "shape")->load();
        for (auto* b : shapes) b->setToggleState (b->shape == shape, juce::dontSendNotification);
    }
}

//==============================================================================
void AxonePanel::resized()
{
    // Lot 1 (audit) : l'image de fond ne depend que du theme (jetee par applyThemeNow) : on la garde.
    // annule le decalage du passage precedent (un composant non replace ne doit pas glisser)
    for (auto* c : getChildren())
        if (c->getProperties().contains ("axOx") && ! c->getProperties().contains ("axFixed"))
        { c->setBounds (c->getBounds().translated (-kOx, 0)); c->getProperties().remove ("axOx"); }
    // en-tete
    optionsBtn.setBounds (kInner - pad - 44, 20, 44, 40);
    int hx = optionsBtn.getX() - 8;
    if (standalone) { audioBtn.setBounds (hx - 112, 20, 112, 40); hx = audioBtn.getX() - 8; }
    patchBtn.setBounds (hx - 92, 20, 92, 40);
    studioBtn.setBounds (patchBtn.getX() - 8 - 104, 20, 104, 40);
    arpBtn.setBounds (studioBtn.getX() - 8 - 64, 20, 64, 40);   // 1.1.87
    sizeBox.setBounds (arpBtn.getX() - 8 - 76, 25, 76, 30);
    themeBtn.setBounds (206, 24, 60, 34);
    tempo->setBounds (1108, 26, 94, 28);
    if (patch != nullptr) patch->setBounds (pad, 82, 1180, kH - 82 - pad);   // toute la zone de gauche
    if (studio != nullptr) studio->setBounds (pad, 82, 1180, kH - 82 - pad);
    if (arpPage != nullptr) arpPage->setBounds (pad, 82, 1180, kH - 82 - pad);
    options.setBounds (kW - AxoneOptions::kDrawerWidth, 0, AxoneOptions::kDrawerWidth, kH);
    catBtn.setBounds (448, 20, 116, 40);   // Tous, puis < nom >
    prevBtn.setBounds (568, 20, 42, 40);
    nameBtn.setBounds (614, 20, 230, 40);   // 1.1.55 : reprend la place du "i"
    nextBtn.setBounds (848, 20, 42, 40);
    saveBtn.setBounds (894, 20, 124, 40);
    undoBtn.setBounds (1024, 20, 40, 40);   // Annuler / Retablir (1.1.35)
    redoBtn.setBounds (1066, 20, 40, 40);
    if (browser != nullptr) browser->setBounds (190, 68, 1010, 800);   // reste a gauche de l'oscilloscope (OpenGL)

    // oscillateurs
    for (int o = 0; o < 2; ++o)
    {
        auto& u = osc[o];
        oscPanel[o] = { pad + o * 597, 82, 583, 390 };
        const auto in = oscPanel[o].reduced (16);
        u.on.setBounds (in.getX() - 3, in.getY() - 3, 56, 34);
        u.tab1.setBounds (in.getX() + 112, in.getY() - 3, 70, 34);
        u.tab2.setBounds (in.getX() + 184, in.getY() - 3, 70, 34);
        u.link.setBounds (in.getRight() - 96, in.getY() - 3, 99, 34);
        u.viewBtn.setBounds (u.link.getX() - 6 - 58, in.getY() - 3, 58, 34);
        u.table.setBounds (u.tab2.getRight() + 6, in.getY() + 1, u.viewBtn.getX() - 6 - (u.tab2.getRight() + 6), 26);
        placeFixed (u.view.get(), { in.getX(), in.getY() + 40, in.getWidth(), 140 });   // OpenGL : une seule fois, a sa place finale
        u.morph->setBounds (in.getX(), in.getY() + 186, in.getWidth(), u.morph->preferredHeight());
        const float step = (float) in.getWidth() / 8.0f;
        for (int k = 0; k < 8; ++k)
            u.knobs[(size_t) k]->setBounds (in.getX() + juce::roundToInt (step * ((float) k + 0.5f)) - 34, in.getY() + 220, 68, u.knobs[(size_t) k]->preferredHeight());
        for (int k = 0; k < 8; ++k) u.knobs2[(size_t) k]->setBounds (u.knobs[(size_t) k]->getBounds());
        // 1.1.63 : rangee ENVOIS 6 px plus bas (place pour la 2e ligne de pastilles des molettes)
        u.send[0].setBounds (in.getX() + 124, in.getBottom() - 16, 146, 22);
        u.send[1].setBounds (in.getX() + 352, in.getBottom() - 16, 146, 22);
    }

    // sub
    subPanel = { pad, 922, 300, kH - 922 - pad };   // rangee du bas : Sub, Noise, Multi-effet
    {
        const auto in = subPanel.reduced (16);
        subOn.setBounds (in.getX() - 3, in.getY() - 3, 56, 34);
        for (int i = 0; i < 4; ++i) subShape[i]->setBounds (in.getRight() - 166 + i * 42, in.getY() - 4, 42, 34);
        const float step = (float) in.getWidth() / 3.0f;
        for (int k = 0; k < 3; ++k)
            subKnobs[(size_t) k]->setBounds (in.getX() + juce::roundToInt (step * ((float) k + 0.5f)) - 42, centreKnobY (in.getY() + 30, in.getBottom(), 54), 84, subKnobs[(size_t) k]->preferredHeight());
    }

    // filtres
    filterPanel = { pad, 486, 1180, 170 };   // les deux filtres sur toute la largeur
    {
        const auto in = filterPanel.reduced (16);
        for (int f = 0; f < 2; ++f)
        {
            auto& u = filt[f];
            const int half = in.getWidth() / 2;
            const int hx2 = in.getX() + f * (half + 8);
            u.on.setBounds (hx2 - 3, in.getY() - 3, 56, 34);
            u.type.setBounds (hx2 + 150, in.getY() + 1, 140, 26);
            u.view->setBounds (hx2, in.getY() + 38, 170, 98);
            // VOYELLE n'agit qu'en FORMANT : masquee sur les autres types, les autres molettes se recentrent
            const bool formant = (int) proc.apvts.getRawParameterValue (f == 0 ? "f_type" : "f2_type")->load() == 6;
            u.knobs[4]->setVisible (formant);
            const int n = formant ? 5 : 4;
            const int x0 = hx2 + 182, span = (f == 0 ? in.getX() + half - 10 : in.getRight()) - x0;
            const int w = juce::jmin (84, span / n);
            const int gap = (span - n * w) / n;
            for (int k = 0; k < n; ++k)
                u.knobs[(size_t) k]->setBounds (x0 + gap / 2 + k * (w + gap), centreKnobY (in.getY() + 30, in.getBottom(), 52), w, u.knobs[(size_t) k]->preferredHeight());
        }
        route.setBounds (in.getRight() - 132, in.getY() + 1, 132, 26);
    }

    // bruit, macros, multi-effet
    noisePanel = { pad + 314, 922, 280, kH - 922 - pad };   // rangee du bas : Noise, Macros, Multi-effet
    {
        const auto in = noisePanel.reduced (16);
        noiseOn.setBounds (in.getX() - 3, in.getY() - 3, 56, 34);
        const float step = (float) in.getWidth() / 3.0f;
        for (int k = 0; k < 3; ++k)
            noiseKnobs[(size_t) k]->setBounds (in.getX() + juce::roundToInt (step * ((float) k + 0.5f)) - 40, centreKnobY (in.getY() + 30, in.getBottom(), 54), 80, noiseKnobs[(size_t) k]->preferredHeight());
    }
    fxPanel = { pad + 608, 922, 572, kH - 922 - pad };
    if (fxSlots != nullptr) fxSlots->setBounds (fxPanel.reduced (14).withTrimmedTop (28));
    xyBtn.setBounds (fxPanel.getRight() - 100, fxPanel.getY() + 7, 86, 24);
    if (xyPage != nullptr) xyPage->setBounds (pad, 82, 1180, 922 - 82 - 14);
    if (fxWin != nullptr) fxWin->setBounds (pad, 82, 1180, 660 - 82);   // 1.1.71 : ENV / LFO et la rangee du bas restent visibles

    // bande de modulation
    {   // ENV / LFO sous les filtres : 1.1.46, 8 onglets sur la meme largeur (avant 6 de 191 px)
        const float step = (1180.0f + 6.0f) / (float) juce::jmax (1, tabs.size());
        for (int i = 0; i < tabs.size(); ++i)
            tabs[i]->setBounds (pad + juce::roundToInt (step * (float) i), 668, juce::roundToInt (step * (float) (i + 1)) - juce::roundToInt (step * (float) i) - 6, 46);
    }
    layoutSourcePanel();   // Lot 1 : positions finales directes (aussi appele seul au clic d'un onglet)

    // colonne de droite : oscilloscope, unisson, glide + master
    scopePanel = { 1214, 82, 528, 478 };
    {
        const auto in = scopePanel.reduced (16);
        scopeUni.setBounds (in.getRight() - 104, in.getY() - 6, 106, 32);
        scopeStereo.setBounds (scopeUni.getX() - 98, in.getY() - 6, 96, 32);
        scopeMono.setBounds (scopeStereo.getX() - 80, in.getY() - 6, 78, 32);
        const juce::Rectangle<int> screen (in.getX(), in.getY() + 34, in.getWidth(), in.getHeight() - 34);
        placeFixed (scope.get(), screen);   // OpenGL : une seule fois, a sa place finale
        if (uniScope != nullptr) placeFixed (uniScope.get(), screen);
        if (merlinView != nullptr) placeFixed (merlinView.get(), screen);
        layoutFrames();
    }
    uniPanel = { 1214, 574, 528, 236 };
    {
        const auto in = uniPanel.reduced (16);
        uniOn.setBounds (in.getX() - 3, in.getY() - 3, 56, 34);
        monoBtn.setBounds (in.getRight() - 105, in.getY() - 6, 108, 32);
        uniO2.setBounds (monoBtn.getX() - 4 - 62, in.getY() - 6, 62, 32);
        uniO1.setBounds (uniO2.getX() - 4 - 62, in.getY() - 6, 62, 32);
        uniRetrig.setBounds (uniO1.getX() - 4 - 66, in.getY() - 6, 66, 32);
        uni->setBounds (in.getX(), in.getY() + 34, in.getWidth(), 64);
        const float step = (float) in.getWidth() / 6.0f;
        for (int k = 0; k < 6; ++k)
            uKnobs[(size_t) k]->setBounds (in.getX() + juce::roundToInt (step * ((float) k + 0.5f)) - 40, centreKnobY (in.getY() + 98, in.getBottom(), 50), 80, uKnobs[(size_t) k]->preferredHeight());
    }
    outPanel = { 1214, 824, 528, kH - 824 - pad };
    {
        const auto in = outPanel.reduced (16);
        glideOn.setBounds (in.getX() + 66, in.getY() - 6, 56, 32);
        polyModeBtn.setBounds (in.getX() + 14, in.getBottom() - 72, 62, 30);
        monoModeBtn.setBounds (in.getX() + 80, in.getBottom() - 72, 62, 30);
        glideKnob->setBounds (in.getX() + 10, in.getY() + 30, 130, glideKnob->preferredHeight());
        legatoBtn.setBounds (in.getX() + 20, in.getBottom() - 34, 110, 32);
        pitchKnob->setBounds (in.getX() + 170, in.getY() + 18, 110, pitchKnob->preferredHeight());
        vibratoKnob->setBounds (in.getX() + 170, pitchKnob->getY() + pitchKnob->layoutHeight() + 2, 110, vibratoKnob->preferredHeight());
        master->setBounds (in.getX() + 286, in.getY() + 24, 112, master->preferredHeight());
        softClipBtn.setBounds (in.getX() + 282, in.getBottom() - 34, 120, 32);
        meter->setBounds (in.getRight() - 90, in.getY() + 4, 90, in.getHeight() - 4);
    }

    // le synthe passe a droite de la colonne des macros
    for (auto* c : getChildren())
    {
        if (c == &options || c == &macroEdit || c == splash.get() || c->getProperties().contains ("axFixed")) continue;
        bool isMacro = false;
        for (auto* gr : grips) isMacro |= c == gr;
        for (auto* b : badges) isMacro |= c == b;
        for (auto* k : macroKnobs) isMacro |= c == k;
        if (! isMacro) { c->setBounds (c->getBounds().translated (kOx, 0)); c->getProperties().set ("axOx", true); }
    }
    // colonne des macros : poignee, molette, nom (double-clic pour renommer)
    macroCol = { 12, 14, kOx - 18, kH - 14 - pad };   // toute la hauteur, a cote du titre
    logoHit.setBounds (20 + kOx, 18, 178, 46);   // s'arrete avant le bouton clair / sombre (x = 206)
    about.setBounds (getLocalBounds());
    addChildComponent (about);
    addAndMakeVisible (logoHit);
    logoHit.onClick = [this] { openAbout(); };
    about.onClose = [this] { closeAbout(); };
    if (about.isVisible()) about.toFront (false);
    {
        const auto in = macroCol.reduced (6, 0).withTrimmedTop (42).withTrimmedBottom (6);
        const float step = (float) in.getHeight() / (float) Params::kNumMacros;
        for (int m = 0; m < Params::kNumMacros; ++m)
        {
            // 1.1.31 : molette 60 centree, nom et valeur dessous (pas de pastilles : une macro n'est pas une cible) ;
            // nombre d'assignations a gauche, poignee (9 points + code) a droite, centree sur la molette
            const int kh = 60 + 38;
            const int top = in.getY() + juce::roundToInt (step * (float) m) + juce::jmax (0, (juce::roundToInt (step) - kh) / 2);
            macroKnobs[(size_t) m]->setBounds (in.getX(), top, in.getWidth(), kh);
            const int kcy = top + 2 + 30;
            grips[m]->setBounds (in.getRight() - 26 + 2, kcy - 19, 26, 38);
            badges[m]->setBounds (in.getX() - 2, top + 2, 20, 20);
        }
    }
    if (splash != nullptr) { splash->setBounds (getLocalBounds()); splash->toFront (false); }
}

//==============================================================================
// fond : le synthe decale de kOx, puis la colonne des macros a gauche
void AxonePanel::drawBackground (juce::Graphics& g)
{
    g.fillAll (Soft::bg);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::translation ((float) kOx, 0.0f));
        drawMain (g);
    }
    Soft::raised (g, macroCol.toFloat(), 22.0f, 9);
    g.setColour (Soft::ink);
    g.setFont (Soft::font (15.5f, true));
    g.drawText ("Macros", macroCol.withHeight (32).translated (0, 8), juce::Justification::centred);
}

void AxonePanel::drawMain (juce::Graphics& g)
{
    g.fillAll (Soft::bg);

    {   // logo + titre
        // 1.1.65 : logo de Sunny, deux presentations au choix (Options > Design > Logo)
        auto wordmark = [&g] (float x, float h, juce::Colour letters, juce::Colour o)
        {
            const auto t = juce::AffineTransform::scale (h / 100.0f).translated (x, 41.0f - h * 0.5f);
            g.setColour (letters); g.fillPath (Logo::wordLetters(), t);
            g.setColour (o);       g.fillPath (Logo::wordO(), t);
        };
        if (proc.logoStyle == 0)
            wordmark (24.0f, 32.0f, Soft::ink, Soft::accent);          // B : le nom, son O en couleur
        else
        {
            const auto disc = juce::Rectangle<float> (22.0f, 20.0f, 42.0f, 42.0f);   // D : pastille + nom
            g.setColour (Soft::accent);
            g.fillEllipse (disc);
            const float h = 29.0f;
            g.setColour (Soft::dark ? Soft::bg : juce::Colours::white);
            g.fillPath (Logo::picto(), juce::AffineTransform::scale (h / 100.0f).translated (disc.getCentreX() - Logo::kPictoWidth * h / 200.0f, disc.getCentreY() - h * 0.5f));
            wordmark (76.0f, 23.0f, Soft::ink, Soft::ink);
        }
        Soft::inset (g, { 278.0f, 29.0f, 156.0f, 24.0f }, 12.0f, 3);
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (11.0f));
        g.drawText ("V" + juce::String (ProjectInfo::versionString),   // 1.1.36 : la version seule
                    278, 29, 156, 24, juce::Justification::centred);
    }

    auto title = [&g] (juce::Rectangle<int> r, const juce::String& t)
    {
        g.setColour (Soft::ink);
        g.setFont (Soft::font (15.5f, true));
        g.drawText (t, r, juce::Justification::centredLeft);
    };
    auto small = [&g] (juce::Rectangle<int> r, const juce::String& t, juce::Justification j = juce::Justification::centredLeft)
    {
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.5f, true));
        g.drawText (t, r, j);
    };

    for (int o = 0; o < 2; ++o)
    {
        Soft::raised (g, oscPanel[o].toFloat(), 22.0f, 9);
        const auto in = oscPanel[o].reduced (16);
        title ({ in.getX() + 62, in.getY(), 64, 28 }, "OSC " + juce::String (o + 1));
        small ({ in.getX(), in.getBottom() - 16, 66, 22 }, TR ("ENVOIS"));   // 1.1.63 : 6 px plus bas
        small ({ in.getX() + 58, in.getBottom() - 16, 60, 22 }, TR ("VERS F1"), juce::Justification::centredRight);
        small ({ in.getX() + 280, in.getBottom() - 16, 66, 22 }, TR ("VERS F2"), juce::Justification::centredRight);
    }
    Soft::raised (g, subPanel.toFloat(), 22.0f, 9);
    title ({ subPanel.getX() + 16 + 62, subPanel.getY() + 16, 80, 28 }, "Sub");
    Soft::raised (g, filterPanel.toFloat(), 22.0f, 9);
    for (int f = 0; f < 2; ++f)
        title ({ filterPanel.getX() + 16 + f * ((filterPanel.getWidth() - 32) / 2 + 8) + 62, filterPanel.getY() + 16, 80, 28 }, TR ("Filtre ") + juce::String (f + 1));
    g.setColour (Soft::track);
    g.fillRect (filterPanel.getX() + 16 + (filterPanel.getWidth() - 32) / 2 - 1, filterPanel.getY() + 20, 1, filterPanel.getHeight() - 40);
    Soft::raised (g, noisePanel.toFloat(), 22.0f, 9);
    title ({ noisePanel.getX() + 16 + 62, noisePanel.getY() + 16, 80, 28 }, "Noise");
    Soft::raised (g, fxPanel.toFloat(), 22.0f, 9);
    {
        const auto in = fxPanel.reduced (16);
        title (in.withHeight (22).translated (0, -3), TR ("Multi-effet"));
    }
    Soft::raised (g, srcPanel.toFloat(), 22.0f, 9);
    Soft::raised (g, scopePanel.toFloat(), 22.0f, 9);
    title (scopePanel.reduced (16).withHeight (22).translated (0, -3), "Scope");
    Soft::raised (g, uniPanel.toFloat(), 22.0f, 9);
    title ({ uniPanel.getX() + 16 + 62, uniPanel.getY() + 16, 200, 28 }, TR ("Biband Unisson"));
    Soft::raised (g, outPanel.toFloat(), 22.0f, 9);
    {
        const auto in = outPanel.reduced (16);
        title ({ in.getX(), in.getY() - 3, 70, 22 }, "Glide");
        title ({ in.getX() + 176, in.getY() - 3, 90, 22 }, "Pitch");
        title ({ in.getX() + 296, in.getY() - 3, 90, 22 }, "Master");
        g.setColour (Soft::track);
        g.fillRect (in.getX() + 160, in.getY() + 10, 1, in.getHeight() - 20);
    }
}

void AxonePanel::paint (juce::Graphics& g)
{
    if (auto* c = GlCompositor::find (this)) c->background = Soft::bg.getARGB();
    GlCompositor::excludeHoles (g, *this);   // 1.1.59 : trous a la place des ecrans OpenGL
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! bgCache.isValid() || bgCache.getWidth() != juce::roundToInt ((float) kW * scale))
    {
        bgCache = juce::Image (juce::Image::RGB, juce::roundToInt ((float) kW * scale), juce::roundToInt ((float) kH * scale), true);
        juce::Graphics ig (bgCache);
        ig.addTransform (juce::AffineTransform::scale (scale));
        drawBackground (ig);
    }
    g.drawImage (bgCache, getLocalBounds().toFloat());
    g.setColour (Soft::muted);
    g.setFont (Soft::mono (13.0f));
    // (le compte des voix etait cache sous la taille d affichage : avec 16 voix un chiffre depassait)
}

namespace
{
    const char* const kPowerIds[] { "o1_on", "o2_on", "f_on", "f2_on", "s_on", "n_on", "u_on", "g_on" };
}

void AxonePanel::updateDimmer()
{
    juce::int64 sig = Soft::dark ? 1 : 2;
    for (auto* id : kPowerIds) sig = sig * 2 + (proc.apvts.getRawParameterValue (id)->load() > 0.5f ? 1 : 0);
    sig = sig * 5 + Soft::knobStyle;
    sig = sig * 31 + (int) proc.apvts.getRawParameterValue ("f_type")->load();
    sig = sig * 31 + (int) proc.apvts.getRawParameterValue ("f2_type")->load();
    if (dimmer.getBounds() != getLocalBounds()) dimmer.setBounds (getLocalBounds());
    if (sig != dimSig) { dimSig = sig; dimmer.repaint(); }
}

void AxonePanel::paintDimmed (juce::Graphics& g)
{
    const auto fIn = filterPanel.reduced (16);
    const int half = fIn.getWidth() / 2;
    const juce::Rectangle<int> zones[] {
        oscPanel[0], oscPanel[1],
        filterPanel.withRight (fIn.getX() + half - 2), filterPanel.withLeft (fIn.getX() + half + 2),
        subPanel, noisePanel, uniPanel,
        outPanel.withWidth (166).withBottom (polyModeBtn.getY() - 4) };   // Glide : son titre et son temps (pas POLY / MONO)
    const juce::Button* switches[] { &osc[0].on, &osc[1].on, &filt[0].on, &filt[1].on, &subOn, &noiseOn, &uniOn, &glideOn };
    for (int i = 0; i < 8; ++i)
    {
        if (proc.apvts.getRawParameterValue (kPowerIds[i])->load() > 0.5f) continue;
        const auto zone = zones[i].translated (kOx, 0).toFloat().reduced (2.0f);
        juce::Path veil;
        veil.setUsingNonZeroWinding (false);   // les formes ajoutees ensuite sont des trous
        veil.addRoundedRectangle (zone, 20.0f);
        veil.addRoundedRectangle (switches[i]->getBounds().toFloat().reduced (2.0f), 11.0f);
        if (i == 3) veil.addRoundedRectangle (route.getBounds().toFloat(), 10.0f);   // le routage sert aux deux filtres
        if (Soft::knobStyle >= 1)   // knobs realistes : ils restent en couleur
            forEachKnob ([&] (ModKnob* k)
            {
                if (k->isFader() || ! k->isVisible() || k->getParentComponent() != this) return;
                const auto r = k->slider.getBounds().toFloat() + k->getPosition().toFloat();
                if (zone.contains (r.getCentre())) veil.addEllipse (r.expanded (1.0f));
            });
        g.setColour (Soft::bg.withAlpha (0.64f));
        g.fillPath (veil);
    }
}

void AxonePanel::paintOverChildren (juce::Graphics& g)
{
    if (learnMode)
    {
        g.setColour (Soft::source (3));
        g.setFont (Soft::font (13.0f, true));
        const bool waiting = proc.learnParam.load() >= 0;
        g.drawText (waiting ? TR (U8 ("Bouge un contr\xc3\xb4leur MIDI\xe2\x80\xa6")) : TR (U8 ("MIDI Learn : clique une molette \xc3\xa0 assigner")),
                    380 + kOx, 60, 500, 16, juce::Justification::centredLeft);
    }
}

void AxonePanel::cacheTickParams()
{
    for (int o = 0; o < 2; ++o)
    {
        const juce::String p = "o" + juce::String (o + 1) + "_";
        rawLink[o] = proc.apvts.getRawParameterValue (p + "link");
        rawLkMask[o] = proc.apvts.getRawParameterValue (p + "lkmask");
    }
    for (int l = 0; l < Params::kNumLfos; ++l) rawSync[l] = proc.apvts.getRawParameterValue ("l" + juce::String (l + 1) + "_sync");
    rawFType[0] = proc.apvts.getRawParameterValue ("f_type");
    rawFType[1] = proc.apvts.getRawParameterValue ("f2_type");
    rawSShape = proc.apvts.getRawParameterValue ("s_shape");
    rawMono = proc.apvts.getRawParameterValue ("mono");
}

//==============================================================================
// 1.1.62 : aucun composant ne prend le clavier sur un clic, sauf les champs de texte
// (refait a chaque tic : fenetres d'effets, studio, presets... creees en cours de route)
static void releaseKeyboardGrab (juce::Component& c)
{
    if (dynamic_cast<juce::TextEditor*> (&c) != nullptr) return;
    c.setMouseClickGrabsKeyboardFocus (false);
    for (auto* ch : c.getChildren()) releaseKeyboardGrab (*ch);
}

void AxonePanel::timerCallback()
{
    ++tick;
    updateDimmer();
    if (auto* top = getTopLevelComponent()) releaseKeyboardGrab (*top);
    if (! auditRendererDone)
    {
        static const auto ren = juce::SystemStats::getEnvironmentVariable ("AXONE_RENDERER", {});
        if (ren.isEmpty()) auditRendererDone = true;
        else if (auto* top = getTopLevelComponent())
            if (auto* peer = top->getPeer()) { peer->setCurrentRenderingEngine (ren.getIntValue()); auditRendererDone = true; }
    }
    {
        static const bool wiggle = juce::SystemStats::getEnvironmentVariable ("AXONE_WIGGLE", {}).isNotEmpty();
        if (wiggle && ++auditTick > 90)   // apres l'ouverture
        {
            const float t = (float) auditTick / 30.0f;
            if (auto* p = proc.apvts.getParameter ("l1_depth")) p->setValueNotifyingHost (0.5f + 0.45f * std::sin (t * 2.3f));
            if (auto* p = proc.apvts.getParameter ("l1_phase")) p->setValueNotifyingHost (0.5f + 0.45f * std::sin (t * 1.7f));
        }
        static const bool tabs3 = juce::SystemStats::getEnvironmentVariable ("AXONE_TABCLICK", {}).isNotEmpty();   // audit : onglets LFO cliques
        if (tabs3 && ++auditTick > 90 && auditTick % 8 == 0) selectSource (Params::kNumEnvs + (auditTick / 8) % Params::kNumLfos);
        // AXONE_FPSLOG=1 : images de l'oscilloscope par seconde (toutes les 2 s, %TEMP%\axone_fps.txt) ;
        // AXONE_LATECHORD=n : accord tenu au tic n (audit du lot 4 : silence puis son)
        static const bool fpsLog = juce::SystemStats::getEnvironmentVariable ("AXONE_FPSLOG", {}).isNotEmpty();
        static const int lateChord = juce::SystemStats::getEnvironmentVariable ("AXONE_LATECHORD", "0").getIntValue();
        if (lateChord > 0 && tick == lateChord) proc.testChord = 1;
        if (fpsLog && scope != nullptr && tick % 60 == 0)
        {
            static int lastFrames = 0; static double lastMs = 0.0;
            const int f = scope->framesDrawn.load();
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (lastMs > 0.0)
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_fps.txt")
                    .appendText ("tic " + juce::String (tick) + " : " + juce::String ((f - lastFrames) * 1000.0 / (now - lastMs), 1) + " images/s\n");
            lastFrames = f; lastMs = now;
        }
        // AXONE_MODTEST=1 : LFO 1 -> position table 1 ; 2 : + niveau -80 % ; 3 : puis retire ; 4 : niveau qui bouge (audit)
        // 1.1.88 : AXONE_ARPSTRESS=1 : stress de la page Arpegiateur (reglages en rafale, ouverture / fermeture, theme)
        static const bool arpStress = juce::SystemStats::getEnvironmentVariable ("AXONE_ARPSTRESS", {}).isNotEmpty();
        if (arpStress && tick > 90)
        {
            static juce::Random rnd (777);
            auto set = [this] (const juce::String& id, float v) { if (auto* q = proc.apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            for (int j = 0; j < 4; ++j)
                switch (rnd.nextInt (9))
                {
                    case 0: set ("arp_scale", (float) rnd.nextInt ((int) Params::arpScales().size())); break;
                    case 1: set ("arp_root", (float) rnd.nextInt (12)); break;
                    case 2: set ("arp_s" + juce::String (1 + rnd.nextInt (Params::kArpSteps)), (float) (rnd.nextInt (Params::kArpRows + 1) - 1)); break;
                    case 3: set ("arp_v" + juce::String (1 + rnd.nextInt (Params::kArpSteps)), 0.05f + 0.95f * rnd.nextFloat()); break;
                    case 4: set ("arp_len", (float) (1 + rnd.nextInt (Params::kArpSteps))); break;
                    case 5: set ("arp_rate", (float) rnd.nextInt (6)); break;
                    case 6: set ("arp_dir", (float) rnd.nextInt (4)); break;
                    case 7: set ("arp_gate", 0.05f + 0.9f * rnd.nextFloat()); break;
                    default: set ("arp_swing", 0.5f * rnd.nextFloat()); break;
                }
            if (tick % 45 == 0) fadeArp (! arpOpen());
            if (tick % 200 == 0) applyTheme (! proc.darkMode);
            if (tick % 20 == 0) proc.kbState.noteOn (1, 48 + rnd.nextInt (24), 0.8f);
            if (tick % 20 == 10) proc.kbState.allNotesOff (1);
            if (tick % 20 == 11) for (int n : { 48, 55, 60, 64 }) proc.kbState.noteOn (1, n, 0.8f);
        }
        static const int modTest = juce::SystemStats::getEnvironmentVariable ("AXONE_MODTEST", "0").getIntValue();
        if (modTest > 0 && ++auditTick > 60)
        {
            static int slot = -1;
            if (slot < 0) slot = proc.addMod (SynthEngine::srcLfo0, Params::modTargetIndex ("o1_pos"), 0.5f);
            else if (modTest == 2 && auditTick == 75) proc.setModAmount (slot, -0.8f);
            else if (modTest == 3 && auditTick == 75) proc.removeMod (slot);
            else if (modTest == 4) proc.setModAmount (slot, 0.6f * std::sin ((float) auditTick / 9.0f));
            else if (modTest == 5 && auditTick % 3 == 0)   // ajout / retrait en boucle (~10 par seconde)
            {
                static int extra = -1;
                if (extra < 0) extra = proc.addMod (SynthEngine::srcLfo0 + 1, Params::modTargetIndex ("o2_pos"), 0.4f);
                else { proc.removeMod (extra); extra = -1; }
            }
            else if (modTest == 9)   // 1.1.71 : mega stress de l'interface (muet : MASTER au minimum)
            {
                static juce::Random rnd (4242);
                auto* master = proc.apvts.getParameter ("master");
                const auto& all = proc.getParameters();
                for (int j = 0; j < 3; ++j)
                {
                    auto* q = all[rnd.nextInt (all.size())];
                    if (q != master) q->setValueNotifyingHost (rnd.nextFloat());
                }
                if (auditTick % 4 == 0)
                    switch (rnd.nextInt (18))
                    {
                        case 0:  openBrowser(); break;
                        case 1:  if (browser->isVisible()) closeBrowser(); break;
                        case 2:  fadePatch (! patchOpen()); break;
                        case 3:  setStudioMode (! studioOpen()); break;
                        case 4:  if (padOpen()) closePad(); else openPad(); break;
                        case 5:
                        case 6:  if (proc.fxShown.load() > 0) openFx (proc.fxAt (rnd.nextInt (proc.fxShown.load()))); break;
                        case 7:  closeFx(); break;
                        case 8:  { const int id = proc.addFxType (rnd.nextInt (Fx::kCount)); if (id >= 0 && rnd.nextBool()) openFx (id); break; }
                        case 9:  if (proc.fxShown.load() > 0) { const int id = proc.fxAt (rnd.nextInt (proc.fxShown.load())); if (fxOpen() && fxWin->fxId == id) closeFx(); proc.removeFx (id); } break;
                        case 10: if (proc.fxShown.load() > 1)
                                 {
                                     int o[Fx::kSlots];
                                     for (int s = 0; s < Fx::kSlots; ++s) o[s] = proc.fxAt (s);
                                     std::swap (o[rnd.nextInt (proc.fxShown.load())], o[rnd.nextInt (proc.fxShown.load())]);
                                     proc.setFxOrder (o);
                                 }
                                 break;
                        case 11: proc.addMod (rnd.nextInt (Params::kNumSources), rnd.nextInt (Params::modTargets().size()), rnd.nextFloat() * 2.0f - 1.0f); break;
                        case 12: proc.removeMod (rnd.nextInt (SynthEngine::kSlots)); break;
                        case 13:
                        {
                            juce::Array<juce::File> fs;
                            AxoneProcessor::presetRoot().findChildFiles (fs, juce::File::findFiles, true, "*.axpreset");
                            if (! fs.isEmpty()) { proc.loadPreset (fs[rnd.nextInt (fs.size())]); updatePresetLabels(); fillTableBox (0); fillTableBox (1); }
                            break;
                        }
                        case 14: if (fxOpen()) fxWin->clickRandomChoice (rnd); break;
                        case 15: selectSource (rnd.nextInt (Params::kNumEnvs + Params::kNumLfos)); break;
                        case 16: if (options.isVisible()) closeOptions(); else if (rnd.nextInt (3) == 0) openOptions(); break;
                        default: if (rnd.nextInt (6) == 0) themeBtn.triggerClick(); break;
                    }
                if (master != nullptr && master->getValue() > 0.0f) master->setValueNotifyingHost (0.0f);
                if (auditTick % 300 == 0)
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_modtest.txt")
                        .replaceWithText (juce::String (auditTick) + " tics, toujours vivant\n");
            }
            else if (modTest == 8)   // 1.1.64 : boutons de modele des effets en rafale, fenetres ouvertes
            {
                static juce::Random rnd (99);
                if (auditTick % 40 == 0 || ! fxOpen())
                {
                    const int type = rnd.nextInt (Fx::kCount);
                    if (! proc.isFxShown (type)) proc.addFx (type);
                    openFx (type);
                }
                else if (auditTick % 2 == 0) fxWin->clickRandomChoice (rnd);
                if (auditTick % 300 == 0)
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_modtest.txt")
                        .replaceWithText (juce::String (auditTick) + " tics, toujours vivant\n");
            }
            else if (modTest == 7 && auditTick == 64)   // 1.1.62 : pastilles sur deux lignes (capture)
            {
                const int E1 = 0, E2 = 1, L1 = SynthEngine::srcLfo0, L2 = SynthEngine::srcLfo0 + 1, M3 = Params::kNumEnvs + Params::kNumLfos + 2, M10 = Params::kNumEnvs + Params::kNumLfos + 9;
                for (auto [src, id, a2] : std::vector<std::tuple<int, const char*, float>> {
                         { E1, "o1_pos", 0.4f }, { L2, "o1_pos", -0.25f }, { M3, "o1_pos", 0.6f }, { M10, "o1_pos", 0.2f },
                         { L1, "o1_bend", 0.35f }, { E2, "o1_bend", -0.2f }, { M3, "o1_bend", 0.5f },
                         { M3, "o1_phase", 0.3f }, { L2, "o1_phase", 0.45f } })
                    proc.addMod (src, Params::modTargetIndex (id), a2);
            }
            else if (modTest == 6 && auditTick % 2 == 0)   // 1.1.62 : effets sous assignations en rafale (recherche des crashs)
            {
                static juce::Random rnd (1234);
                static juce::Array<int> mine;
                static const juce::StringArray fxT { "eq_f1", "eq_g2", "eq_out", "ch_rate", "ch_depth", "ch_delay", "ch_fb", "ch_mix",
                                                     "dl_tl", "dl_tr", "dl_fb", "dl_mix", "dl_width", "dl_haas", "rv_size", "rv_decay", "rv_pre",
                                                     "rv_mix", "ds_drive", "ds_tone", "ds_mix", "cp_input", "cp_attack", "cp_release", "cp_knee",
                                                     "cp_expand", "cp_output", "cp_mix", "cp_hpf", "cp_bellf", "cp_bellg" };
                const int a = rnd.nextInt (100);
                if (a < 30)
                {
                    const int src = rnd.nextInt (Params::kNumSources);
                    const int s = proc.addMod (src, Params::modTargetIndex (Fx::pid (fxT[rnd.nextInt (fxT.size())], rnd.nextInt (Fx::kInst))), rnd.nextFloat() * 2.0f - 1.0f);
                    if (s >= 0) mine.add (s);
                }
                else if (a < 45 && ! mine.isEmpty()) proc.setModAmount (mine[rnd.nextInt (mine.size())], rnd.nextFloat() * 2.0f - 1.0f);
                else if (a < 55 && ! mine.isEmpty()) { const int i = rnd.nextInt (mine.size()); proc.removeMod (mine[i]); mine.remove (i); }
                else if (a < 65) { if (proc.fxShown.load() > 0) openFx (proc.fxAt (rnd.nextInt (proc.fxShown.load()))); }
                else if (a < 70) closeFx();
                else if (a < 75) proc.addFxType (rnd.nextInt (Fx::kCount));   // 1.1.62 : copies comprises
                else if (a < 78) { if (proc.fxShown.load() > 0) { const int id = proc.fxAt (rnd.nextInt (proc.fxShown.load())); if (fxOpen() && fxWin->fxId == id) closeFx(); proc.removeFx (id); } }
                else if (a < 90)
                {
                    if (auto* p = proc.apvts.getParameter ("m" + juce::String (1 + rnd.nextInt (Params::kNumMacros))))
                        p->setValueNotifyingHost (rnd.nextFloat());
                }
                else if (a < 93)
                {
                    juce::Array<juce::File> fs;
                    AxoneProcessor::presetRoot().getChildFile (TR ("Usine")).findChildFiles (fs, juce::File::findFiles, true, "*.axpreset");
                    if (! fs.isEmpty()) { proc.loadPreset (fs[rnd.nextInt (fs.size())]); updatePresetLabels(); fillTableBox (0); fillTableBox (1); mine.clear(); }
                }
                else if (a < 96) fadePatch (! patchOpen());
                if (auditTick % 300 == 0)
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_modtest.txt")
                        .replaceWithText (juce::String (auditTick) + " tics, toujours vivant\n");
            }
        }
    }
    static const juce::String tst = juce::SystemStats::getEnvironmentVariable ("AXONE_TEST", {});   // audit : couper une partie
    if (! tst.contains ("notempo")) tempo->tick();
    if (tick % 60 == 0) proc.savePrefsIfChanged();   // reglages d'affichage du poste
    if (proc.macroNameVersion.load() != lastMacroNameV) { lastMacroNameV = proc.macroNameVersion.load(); updateMacroLabels(); }
    if (rawLink[0] == nullptr) cacheTickParams();
    {
        const int t0 = (int) rawFType[0]->load(), t1 = (int) rawFType[1]->load();
        if ((t0 == 6) != (lastFiltType[0] == 6) || (t1 == 6) != (lastFiltType[1] == 6)) { lastFiltType[0] = t0; lastFiltType[1] = t1; resized(); repaint (filterPanel.translated (kOx, 0)); }
    }
    if ((tick & 3) == 0) syncRoute();
    undoBtn.setEnabled (proc.undoManager.canUndo());
    redoBtn.setEnabled (proc.undoManager.canRedo());
    static const bool prof = juce::SystemStats::getEnvironmentVariable ("AXONE_PROFILE", {}).isNotEmpty();   // audit
    static double profT[8] {}; static int profN = 0;
    auto pnow = [] { return juce::Time::getMillisecondCounterHiRes(); };
    double pt = pnow();
    proc.engine.previewMods (liveMods);   // Lot 2 : une fois par tic (avant : une fois par molette)
    if (! tst.contains ("nolive")) forEachKnob ([&] (ModKnob* k) { k->tickLive (liveMods); });   // valeurs modulees (macros, LFO) : la bille bouge
    if (prof) { profT[0] += pnow() - pt; pt = pnow(); }
    for (int o = 0; o < 2; ++o)   // LINK change par un preset, l'hote, annuler...
    {
        const int st = (rawLink[o]->load() > 0.5f ? 256 : 0) | juce::roundToInt (rawLkMask[o]->load());
        if (st != osc[o].shownLink) updateTableKnobs (o);
    }
    if (patchOpen()) patch->refreshIfChanged();
    if (! tst.contains ("nometer")) meter->tick();
    {
        const bool working = proc.clipLevel.load() > 0.02f;
        if (working != (bool) softClipBtn.getProperties()["hot"])
        {
            softClipBtn.getProperties().set ("hot", working);
            if (working) softClipBtn.setColour (juce::TextButton::textColourOnId, Soft::coral);
            else softClipBtn.removeColour (juce::TextButton::textColourOnId);
        }
    }
    const int mv = proc.modVersion.load();
    if (mv != lastModV)
    {
        lastModV = mv;
        forEachKnob ([&] (ModKnob* k) { k->refresh (false); });   // Lot 2 : seulement les molettes dont les pastilles changent
        for (auto* t : tabs)
        {
            int n = 0;
            for (auto& s : proc.engine.slots) if (s.src.load() == t->src && s.target.load() >= 0) ++n;
            t->count = n;
            t->repaint();
        }
        for (int gi = 0; gi < grips.size(); ++gi)
        {
            auto* gr = grips[gi];
            int n = 0;
            for (auto& sl : proc.engine.slots) if (sl.src.load() == gr->src && sl.target.load() >= 0) ++n;
            gr->count = n;
            gr->repaint();
            badges[gi]->count = n;
            badges[gi]->repaint();
            // macro sans assignation : grisee (on voit d'un coup d'oeil celles qui servent)
            auto* k = macroKnobs[(size_t) gi];
            k->setAlpha (n > 0 ? 1.0f : 0.4f);
            k->slider.getProperties().set ("litColour", (juce::int64) (n > 0 ? Soft::source (gr->src) : Soft::muted).getARGB());
            k->repaint();
        }
        targets->repaint();
    }
    const int av = proc.amtVersion.load();
    if (av != lastAmtV)
    {
        lastAmtV = av;
        forEachKnob ([&] (ModKnob* k) { if (k->hasChips()) k->repaint(); });   // Lot 2 : seules les molettes modulees changent
        targets->repaint();
    }
    const int cv = proc.ccVersion.load(), lp = proc.learnParam.load();
    if (cv != lastCcV || lp != lastLearn)
    {
        lastCcV = cv;
        lastLearn = lp;
        forEachKnob ([&] (ModKnob* k) { k->repaint(); });
        repaint (370, 58, 520, 20);
        if (options.isVisible()) options.setState (optionsState());
    }

    if (prof) { profT[1] += pnow() - pt; pt = pnow(); }
    if (! tst.contains ("nouni") && uni->needsRepaint()) uni->repaint();
    if (prof) { profT[2] += pnow() - pt; pt = pnow(); }
    for (auto& f : filt) if (f.view->needsRepaint (liveMods)) f.view->repaint();
    if (prof) { profT[3] += pnow() - pt; pt = pnow(); }
    if (! tst.contains ("nosrc") && srcView->needsRepaint (liveMods)) srcView->repaint();
    if (prof)
    {
        profT[4] += pnow() - pt;
        if (++profN % 150 == 0)
        {
            juce::String o;
            const char* names[] { "tickLive (140 knobs)", "LINK, patch, meter, versions", "uni needsRepaint", "filtres needsRepaint", "source needsRepaint" };
            for (int i = 0; i < 5; ++i) o << names[i] << " : " << juce::String (profT[i] / profN, 3) << " ms/tic" << juce::newLine;
            if (auto* peer = getPeer()) { const double t0 = pnow(); peer->performAnyPendingRepaintsNow(); o << "repeint en attente : " << juce::String (pnow() - t0, 3) << " ms" << juce::newLine; }
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_prof.txt").replaceWithText (o);
        }
    }

    {
        const int shape = (int) rawSShape->load();
        static const int value[] { 0, 3, 1, 2 };
        for (int i = 0; i < 4; ++i) subShape[i]->setToggleState (value[i] == shape, juce::dontSendNotification);
        scopeStereo.setToggleState (proc.scopeStereo && ! proc.scopeUnison, juce::dontSendNotification);
        scopeMono.setToggleState (! proc.scopeStereo && ! proc.scopeUnison, juce::dontSendNotification);
        scopeUni.setToggleState (proc.scopeUnison, juce::dontSendNotification);
        const bool monoMode = rawMono->load() > 0.5f;
        monoModeBtn.setToggleState (monoMode, juce::dontSendNotification);
        polyModeBtn.setToggleState (! monoMode, juce::dontSendNotification);
        themeBtn.setToggleState (proc.darkMode, juce::dontSendNotification);
    }
    for (int l = 0; l < Params::kNumLfos; ++l)
    {
        const bool s = rawSync[l]->load() > 0.5f;
        if (s != lastSync[l]) { lastSync[l] = s; updateSourcePanel(); }
    }
    if (tick % 6 == 0)
    {
        updateSourcePanel();
        for (auto* t : tabs) t->repaint();
    }
    if (proc.presetVersion.load() != lastPresetV)
    {
        lastPresetV = proc.presetVersion.load();
        updatePresetLabels();
        fillTableBox (0);
        fillTableBox (1);
        forEachKnob ([&] (ModKnob* k) { k->refresh(); });
    }
    const int poly = proc.engine.activeVoices.load();
    if (poly != lastPoly) { lastPoly = poly; repaint (tempo->getRight(), 18, 110, 44); }
}

//==============================================================================
AxoneOptions::State AxonePanel::optionsState() const
{
    AxoneOptions::State s;
    s.waveStyle = proc.waveStyle;
    s.wood = proc.woodStyle;
    s.language = proc.uiLanguage;
    s.pedals = proc.pedalStyle;
    s.knobs = proc.knobStyle;
    s.dark = proc.darkMode;
    s.light = proc.lightView;
    s.tooltips = proc.tooltipsOn;
    s.tune = proc.tuneA4;
    s.lineWidth = proc.scopeHost.oscLineWidth;
    s.persist = proc.scopeHost.oscPersistAmt;
    {
        const double sr = proc.scopeHost.getCurrentSampleRate() > 0.0 ? proc.scopeHost.getCurrentSampleRate() : 48000.0;
        const double ms = proc.scopeHost.oscTimeDiv * 1000.0 / sr;
        static const double opts[] { 20.0, 25.0, 30.0, 40.0 };
        int best = 0;
        for (int i = 1; i < 4; ++i) if (std::abs (opts[i] - ms) < std::abs (opts[best] - ms)) best = i;
        s.timeWin = best;
    }
    {
        const int br = (int) proc.apvts.getRawParameterValue ("bendrange")->load();
        s.bendRange = br <= 2 ? 0 : br <= 7 ? 1 : br <= 12 ? 2 : 3;
    }
    s.learn = learnMode;
    s.authorName = proc.authorName;
    s.authorSite = proc.authorSite;
    int n = 0;
    for (int i = 0; i < proc.getParameters().size(); ++i) if (proc.ccFor (i) >= 0) ++n;
    s.ccCount = n;
    return s;
}

void AxonePanel::setLearn (bool on)
{
    learnMode = on;
    forEachKnob ([&] (ModKnob* k) { k->setLearnMode (on); });
    if (! on) proc.learnParam.store (-1);
    repaint();
}

// survol de la pastille d'une macro : ses molettes surlignees + la liste de ses cibles
void AxonePanel::showAssignments (int src, juce::Component* badge)
{
    proc.uiHighlightSrc.store (badge != nullptr ? src : -1);
    forEachKnob ([&] (ModKnob* k) { k->repaint(); });
    if (badge == nullptr) { assignList.reset(); return; }
    juce::StringArray lines;
    for (auto& sl : proc.engine.slots)
        if (sl.src.load() == src && sl.target.load() >= 0)
        {
            const int a = juce::roundToInt (sl.amt.load() * 100.0f);
            lines.add (Params::displayName (Params::modTargets()[sl.target.load()]) + "  " + (a > 0 ? "+" : "") + juce::String (a) + " %");
        }
    if (lines.isEmpty()) { assignList.reset(); return; }
    if (assignList == nullptr)
    {
        assignList = std::make_unique<AssignList>();
        assignList->setInterceptsMouseClicks (false, false);
        assignList->setOpaque (false);
        assignList->addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses
                                  | juce::ComponentPeer::windowIgnoresMouseClicks);
        assignList->setAlwaysOnTop (true);
    }
    assignList->lines = lines;
    assignList->col = Soft::source (src);
    const int mi = src - SynthEngine::srcMacro0;
    assignList->title = proc.macroNames[mi].isNotEmpty() ? proc.macroNames[mi] : "MACRO " + juce::String (mi + 1);
    // a la taille de la fenetre (echelle d'Axone)
    const float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    int w = 180;
    for (auto& l : lines) w = juce::jmax (w, juce::roundToInt (juce::GlyphArrangement::getStringWidth (Soft::font (13.5f), l)) + 70);
    const int h = 16 + 20 + 26 + lines.size() * 20 + 4;
    assignList->scale = sc;
    const auto b = badge->getScreenBounds();
    assignList->setBounds (b.getRight() + juce::roundToInt (6.0f * sc), b.getY() - juce::roundToInt (12.0f * sc),
                           juce::roundToInt ((float) w * sc), juce::roundToInt ((float) h * sc));
    assignList->setVisible (true);
    assignList->repaint();
}

void AxonePanel::doUndo (bool redo)
{
    proc.endGesture();
    const bool done = redo ? proc.undoManager.redo() : proc.undoManager.undo();
    if (done) { fillTableBox (0); fillTableBox (1); repaint(); }
}

// Page About : passe devant tout ; les ecrans OpenGL sont suspendus comme pour la page des presets.
// Rien ne touche au moteur : le son continue.
void AxonePanel::openAbout()
{
    if (themeFade != nullptr) themeFade->finish();
    closePad();
    if (options.isVisible()) closeOptions();
    parkTables (true);
    scope->setSuspended (true);
    if (auto* gm = merlinGpu()) gm->setSuspended (true);
    about.setVisible (true);
    about.refresh();
    about.toFront (false);
}

void AxonePanel::closeAbout()
{
    about.setVisible (false);
    applyScopeMode();
    parkTables (coverOpen());
}

bool AxonePanel::keyPressed (const juce::KeyPress& k)
{
    if (about.isVisible() && k.getKeyCode() == juce::KeyPress::escapeKey) { closeAbout(); return true; }
    const auto m = k.getModifiers();
    if (m.isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')) { doUndo (m.isShiftDown()); return true; }
    if (m.isCommandDown() && (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')) { doUndo (true); return true; }
    return false;
}

void AxonePanel::initSound()
{
    if (proc.loadInitPreset()) { fillTableBox (0); fillTableBox (1); updatePresetLabels(); return; }   // le son Init d'usine
    for (auto* p : proc.getParameters())
        p->setValueNotifyingHost (p->getDefaultValue());
    for (int i = 0; i < SynthEngine::kSlots; ++i) proc.removeMod (i);
    for (int s = 0; s < 4; ++s) proc.loadTable (s, AxoneProcessor::defaultTable (s));
    fillTableBox (0);
    fillTableBox (1);
}

// Le tiroir passe devant la droite de la fenetre : les ecrans OpenGL (rien ne
// peut etre peint par-dessus) sont suspendus tant qu'il est ouvert.
void AxonePanel::showLanguageOptions()
{
    openOptions();
    options.showPage (5);
}

void AxonePanel::openOptions()
{
    options.setState (optionsState());
    scope->setSuspended (true);   // seul l'oscilloscope est sous le tiroir : les tables d'onde continuent
    if (auto* gm = merlinGpu()) gm->setSuspended (true);
    options.setVisible (true);
    options.toFront (true);
    options.grabKeyboardFocus();
    optionsBtn.setToggleState (true, juce::dontSendNotification);
}

void AxonePanel::closeOptions()
{
    options.setVisible (false);
    applyScopeMode();
    for (auto& u : osc) u.view->setSuspended (tablesParked);   // 1.1.58
    optionsBtn.setToggleState (false, juce::dontSendNotification);
}

//==============================================================================
void AxonePanel::updatePresetLabels()
{
    nameBtn.setButtonText (proc.presetName.isEmpty() ? juce::String ("Init") : proc.presetName);
    if (infoBtn != nullptr) infoBtn->repaint();
    if (stars != nullptr) stars->repaint();
    catBtn.setButtonText (proc.presetFilter.isEmpty() ? juce::String (TR ("Tous")) + U8 (" \xe2\x96\xbe") : proc.presetFilter + U8 (" \xe2\x96\xbe"));
    catBtn.setColour (juce::TextButton::textColourOffId, proc.presetFilter.isEmpty() ? Soft::ink : PresetBrowser::categoryColour (proc.presetFilter));
    if (proc.presetFilter.isEmpty()) catBtn.getProperties().remove ("hdrInk");
    else catBtn.getProperties().set ("hdrInk", (juce::int64) PresetBrowser::categoryColour (proc.presetFilter).getARGB());
}

void AxonePanel::testMouse (juce::Component& c, juce::Point<float> local, int clicks, float dragDx)
{
    auto* peer = getPeer();
    if (peer == nullptr) return;
    auto p = peer->getComponent().getLocalPoint (&c, local);
    {
        auto* hit = peer->getComponent().getComponentAt (p.roundToInt());
        lastHit = juce::String ("pt ") + juce::String (p.x, 1) + "," + juce::String (p.y, 1) + " peer " + typeid (peer->getComponent()).name()
                + " hit " + (hit != nullptr ? juce::String (typeid (*hit).name()) : juce::String ("aucun"));
    }
    auto t = juce::Time::currentTimeMillis();
    const auto none = juce::ModifierKeys(), left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
    auto send = [&] (juce::Point<float> q, juce::ModifierKeys m)
    {
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, q, m, juce::MouseInputSource::defaultPressure,
                                juce::MouseInputSource::defaultOrientation, t);
        t += 40;
    };
    send (p, none);
    for (int i = 0; i < clicks; ++i)
    {
        send (p, left);
        if (dragDx != 0.0f)
        {
            for (int s = 1; s <= 6; ++s) send (p.translated (dragDx * (float) s / 6.0f, 0.0f), left);
            p = p.translated (dragDx, 0.0f);
        }
        send (p, none);
    }
}

void AxonePanel::runClickTest (juce::StringArray steps, juce::String log)
{
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_clicks.txt");
    if (steps.isEmpty()) { file.replaceWithText (log); return; }
    const auto step = steps[0].trim();
    steps.remove (0);
    const auto kind = step.upToFirstOccurrenceOf (":", false, false), arg = step.fromFirstOccurrenceOf (":", false, false);
    ModKnob* k = nullptr;
    for (auto* x : allKnobs) if (x->paramId() == arg && x->isShowing()) { k = x; break; }
    if (kind == "v" && k != nullptr)  testMouse (*k, k->valuePoint(), 1);
    if (kind == "dv" && k != nullptr) testMouse (*k, k->valuePoint(), 2);
    if (kind == "dn" && k != nullptr) testMouse (*k, k->namePoint(), 2);
    if (kind == "du" && uni != nullptr) testMouse (*uni, uni->handlePoint(), 2);
    if (kind == "gu" && uni != nullptr) testMouse (*uni, uni->handlePoint(), 1, (float) arg.getIntValue());
    if (kind == "away") testMouse (*this, { 600.0f, 600.0f }, 1);   // fond (sous les enveloppes)
    if (kind == "load") { proc.loadPreset (juce::File (arg)); updatePresetLabels(); }
    if (kind == "save") showSaveDialog (&saveBtn);
    if (kind == "savetest")   // meme appel que le panneau Enregistrer (note, auteur et site des options)
    {
        proc.savePreset (arg, "Bass", proc.presetNote, proc.authorName, proc.authorSite);
        updatePresetLabels();
    }
    if (kind == "snapsave")   // panneau Enregistrer dessine dans une image (%TEMP%xone_save.png)
    {
        PresetSavePanel panel (proc, {});
        panel.setLookAndFeel (&getLookAndFeel());
        auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_save.png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
    }
    if (kind == "about") testMouse (logoHit, logoHit.getLocalBounds().getCentre().toFloat(), 1);
    if (kind == "closeabout" && about.isVisible()) testMouse (about, { 6.0f, 6.0f }, 1);
    if (kind == "lang" && options.onLanguage) options.onLanguage (arg.getIntValue());   // essai : change de langue a chaud
    if (kind == "browser") openBrowser();
    // 1.1.58 : fenetres d'effet et patch, fermes par un vrai clic sur leur croix
    if (kind == "fx") openFx (juce::jlimit (0, Fx::kCount - 1, arg.getIntValue()));
    if (kind == "closefx" && fxOpen()) testMouse (fxWin->crossButton(), fxWin->crossButton().getLocalBounds().getCentre().toFloat(), 1);
    if (kind == "patch") fadePatch (true);
    if (kind == "closepatch" && patchOpen()) testMouse (patch->crossButton(), patch->crossButton().getLocalBounds().getCentre().toFloat(), 1);
    if (kind == "closebrowser" && browser != nullptr && browser->isVisible()) closeBrowser();
    if (kind == "opts") { openOptions(); options.showPage (arg.getIntValue()); }
    if (kind == "info" && infoBtn != nullptr) testMouse (*infoBtn, infoBtn->getLocalBounds().getCentre().toFloat(), 1);
    if (kind == "type") { if (auto* f = juce::Component::getCurrentlyFocusedComponent()) if (auto* ed = dynamic_cast<juce::TextEditor*> (f)) { ed->setText (arg); if (ed->onReturnKey) ed->onReturnKey(); } }
    juce::Component::SafePointer<AxonePanel> safe (this);
    juce::Timer::callAfterDelay (700, [safe, steps, log, step, k] () mutable
    {
        if (safe == nullptr) return;
        juce::String r = step + "  ->  [" + safe->lastHit + "]";
        if (k != nullptr && safe->allKnobs.contains (k)) r << "  saisie " << (k->isEditingValue() ? "OUVERTE" : "fermee") << "  valeur " << k->slider.getTextFromValue (k->slider.getValue());
        r << "  renommer macro " << (safe->macroEdit.isVisible() ? "OUVERT" : "ferme");
        if (safe->uni != nullptr) r << "  unisson saisie " << (safe->uni->isEditing() ? "OUVERTE" : "fermee") << "  coupure "
                                    << juce::String (safe->proc.apvts.getRawParameterValue ("u_cut")->load(), 1) << " Hz";
        if (auto* f = juce::Component::getCurrentlyFocusedComponent()) r << "  focus " << f->getName() << "/" << typeid (*f).name();
        safe->runClickTest (steps, log + r + juce::newLine);
    });
}

// 1.1.48 : bulle de la fiche du son charge (clic ailleurs : elle se ferme)
void AxonePanel::showPresetInfo()
{
    if (infoBtn == nullptr) return;   // 1.1.55 : bouton retire de l'en-tete
    auto bubble = std::make_unique<PresetInfoBubble> (proc);
    bubble->setLookAndFeel (&getLookAndFeel());
    juce::CallOutBox::launchAsynchronously (std::move (bubble), infoBtn->getScreenBounds(), nullptr);
}

void AxonePanel::stepPreset (int dir)
{
    const auto list = proc.presetList();   // meme ordre que le navigateur
    if (list.empty()) return;
    int idx = -1;
    const auto cur = proc.presetTarget();   // 1.1.75 : clics rapides : a partir du son demande
    for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].file == cur) idx = i;
    idx = idx < 0 ? (dir > 0 ? 0 : (int) list.size() - 1) : (idx + dir + (int) list.size()) % (int) list.size();
    proc.loadPresetSmooth (list[(size_t) idx].file, [safe = juce::Component::SafePointer<AxonePanel> (this)]
    {
        if (safe == nullptr) return;
        safe->updatePresetLabels();
        if (safe->browser->isVisible()) safe->browser->refresh();
    });
}

void AxonePanel::showCategoryMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader (TR (U8 ("Th\xc3\xa8me parcouru par les fl\xc3\xa8" "ches")));
    m.addItem (1, TR ("Tous"), true, proc.presetFilter.isEmpty());
    const auto& cats = AxoneProcessor::presetCategories();
    for (int i = 0; i < cats.size(); ++i) m.addItem (10 + i, cats[i], true, proc.presetFilter == cats[i]);
    m.addSeparator();
    m.addItem (2, TR (U8 ("Sauvegarder le son\xe2\x80\xa6")));
    m.addItem (3, TR (U8 ("Importer des sons\xe2\x80\xa6")));
    juce::Component::SafePointer<AxonePanel> safe (this);
    m.setLookAndFeel (&look);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&catBtn), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 2) { safe->showSaveDialog (&safe->catBtn); return; }
        if (r == 3) { safe->browser->importFiles(); return; }
        safe->proc.presetFilter = r == 1 ? juce::String() : AxoneProcessor::presetCategories()[r - 10];
        safe->updatePresetLabels();
        if (safe->browser->isVisible()) safe->browser->refresh();
    });
}

void AxonePanel::showSaveDialog (juce::Component* anchor)
{
    // panneau Soft (comme les panneaux de modulation et de LINK) a la place de l'AlertWindow
    juce::Component::SafePointer<AxonePanel> safe (this);
    auto panel = std::make_unique<PresetSavePanel> (proc, [safe] (const juce::File& f)
    {
        if (safe == nullptr) return;
        safe->proc.presetFile = f;
        safe->updatePresetLabels();
        if (safe->browser->isVisible()) safe->browser->refresh();
    });
    panel->setLookAndFeel (&getLookAndFeel());
    auto* a = anchor != nullptr ? anchor : static_cast<juce::Component*> (&saveBtn);
    juce::CallOutBox::launchAsynchronously (std::move (panel), a->getScreenBounds(), nullptr);
}

// 1.1.72 : le son en cours part dans la section "Presets dev" du Hub
void AxonePanel::showHubSend (juce::Component* anchor)
{
    auto panel = std::make_unique<HubSendPanel> (proc);
    panel->setLookAndFeel (&getLookAndFeel());
    const auto test = juce::SystemStats::getEnvironmentVariable ("AXONE_HUBSEND", {});
    if (test.isNotEmpty())   // essais : le panneau dans la fenetre (une bulle se ferme sans le premier plan)
    {
        hubTest = std::move (panel);
        addAndMakeVisible (*hubTest);
        hubTest->setCentrePosition (getWidth() / 2, getHeight() / 2);
        juce::Component::SafePointer<HubSendPanel> safe (hubTest.get());
        if (test == "send")
        {
            juce::Timer::callAfterDelay (1000, [safe] { if (safe != nullptr) safe->send(); });
            juce::Timer::callAfterDelay (4000, [safe]
            {
                if (safe != nullptr)
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_hubsend.txt").replaceWithText (safe->statusText());
            });
        }
        return;
    }
    juce::CallOutBox::launchAsynchronously (std::move (panel), anchor->getScreenBounds(), nullptr);
}

// Le navigateur passe devant les ecrans des tables (OpenGL) : suspendus pendant ce temps
void AxonePanel::openBrowser()
{
    closePad();
    if (options.isVisible()) closeOptions();
    parkTables (true);   // 1.1.58 : avant, seulement suspendus : ils passaient devant la page des presets
    browser->setVisible (true);
    updateSrcGl();
    // 1.1.64 : la page des presets ne prend plus le clavier (Ableton garde le clavier MIDI) ;
    // un clic dans la recherche le donne
    browser->toFront (false);
    browser->refresh();
    nameBtn.setToggleState (true, juce::dontSendNotification);
}

void AxonePanel::closeBrowser()
{
    browser->setVisible (false);
    updateSrcGl();
    parkTables (coverOpen());
    if (patchOpen()) patch->toFront (false);
    if (studioOpen()) studio->toFront (false);
    if (arpOpen()) arpPage->toFront (false);
    nameBtn.setToggleState (false, juce::dontSendNotification);
}

//==============================================================================
// Oscilloscope : MONO / STEREO (ecran OpenGL) ou UNISSON (une ligne par voix)
void AxonePanel::applyScopeMode()
{
    const int mod = proc.scopeModule;
    const bool u = proc.scopeUnison && mod == 0;
    scope->setSuspended (u || mod > 0 || options.isVisible());
    scope->setVisible (! u && mod == 0);
    uniScope->setVisible (u);
    uniScope->setActive (u, proc.lightView ? 30 : 60);
    // module de Merlin : cree a la demande, un seul a la fois, dans le cadre de l'oscilloscope
    if (mod != merlinShown)
    {
        if (merlinView != nullptr) { removeChildComponent (merlinView.get()); merlinView.reset(); }
        merlinShown = mod;
        auto& m = proc.merlin;
        switch (mod)
        {
            case 1: merlinView = std::make_unique<Merlin::GpuSpectrogramDisplay> (m, Merlin::GpuSpectrogramDisplay::Style::Crystal2); break;
            case 2: merlinView = std::make_unique<Merlin::GpuSpectrogramDisplay> (m, Merlin::GpuSpectrogramDisplay::Style::Stereogram); break;
            case 3: merlinView = std::make_unique<Merlin::MultibandCorrDisplay> (m); break;
            case 4: merlinView = std::make_unique<Merlin::SpectrumDisplayLeak> (m); break;
            case 5: merlinView = std::make_unique<Merlin::PanoramaLedDisplay> (m); break;
            case 6: merlinView = std::make_unique<Merlin::GpuSurfaceDisplay> (m); break;
            case 7: merlinView = std::make_unique<Merlin::GpuVectorscopeDisplay> (m, Merlin::GpuVectorscopeDisplay::Style::Phosphor); break;
            default: break;
        }
        if (merlinView != nullptr)
        {
            addAndMakeVisible (*merlinView);
            merlinView->setBounds (scope->getBounds());
            merlinView->addMouseListener (this, true);
            merlinView->addAndMakeVisible (merlinFrame);
            layoutFrames();
        }
    }
    proc.merlin.wanted = merlinView != nullptr;
    if (auto* gm = merlinGpu())
    {
        gm->setGraphics (proc.scopeHost.gpuMsaa, proc.scopeHost.gpuVsync, proc.lightView ? 30 : 60);
        gm->setSuspended (options.isVisible());
    }
}

void AxonePanel::setScopeModule (int m)
{
    proc.scopeModule = juce::jlimit (0, 7, m);
    if (m > 0) proc.scopeUnison = false;
    applyScopeMode();
}

// clic droit sur l'oscilloscope (ou le module affiche) : liste des modules de Merlin Alpha
void AxonePanel::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    const bool onScope = e.eventComponent == scope.get() || scope->isParentOf (e.eventComponent)
                      || e.eventComponent == uniScope.get()
                      || (merlinView != nullptr && (e.eventComponent == merlinView.get() || merlinView->isParentOf (e.eventComponent)));
    if (onScope) showScopeMenu();
}

void AxonePanel::showScopeMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Affichage");
    m.addItem (1, "Oscilloscope", true, proc.scopeModule == 0);
    m.addSeparator();
    m.addSectionHeader ("Modules de Merlin Alpha");
    m.addItem (11, "Spectrogramme Crystal 2", true, proc.scopeModule == 1);
    m.addItem (12, U8 ("St\xc3\xa9r\xc3\xa9ogramme"), true, proc.scopeModule == 2);
    m.addItem (13, U8 ("Corr\xc3\xa9lateur multibande"), true, proc.scopeModule == 3);
    m.addItem (14, "Spectrum", true, proc.scopeModule == 4);
    m.addItem (15, "Panorama LED", true, proc.scopeModule == 5);
    m.addItem (16, "Spectrogramme Surface", true, proc.scopeModule == 6);
    m.addItem (17, "Vectorscope", true, proc.scopeModule == 7);
    juce::Component::SafePointer<AxonePanel> safe (this);
    m.setLookAndFeel (&look);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                         .withTargetScreenArea (juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (1)), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        safe->setScopeModule (r == 1 ? 0 : r - 10);
    });
}

//==============================================================================
// Vue PATCH : passe devant la zone de gauche (oscillateurs, filtres, modulation).
// Les ecrans OpenGL des tables sont caches et suspendus pendant ce temps.
// Le graphe ENV / LFO passe par OpenGL (la bille du LFO ne coute presque rien) ;
// detache quand la vue PATCH ou le navigateur passent devant (rien ne se peint sur un ecran GL)
void AxonePanel::updateSrcGl()
{
    return;   // desactive (voir constructeur)
    const bool covered = patchOpen() || (browser != nullptr && browser->isVisible());
    if (covered && srcGl.isAttached()) srcGl.detach();
    else if (! covered && ! srcGl.isAttached() && srcView != nullptr) srcGl.attachTo (*srcView);
}

// fenetre d'un effet : sur la zone de gauche, les ecrans OpenGL des tables sont caches
void AxonePanel::openPad()
{
    if (themeFade != nullptr) themeFade->finish();
    if (fxOpen()) closeFx();
    if (patchOpen()) setPatchMode (false);
    if (studioOpen()) setStudioMode (false);
    if (arpOpen()) setArpMode (false);
    if (options.isVisible()) closeOptions();
    if (browser != nullptr && browser->isVisible()) closeBrowser();
    parkTables (true);
    xyPage->setVisible (true);
    xyPage->open();
    xyPage->toFront (false);
    xyBtn.setToggleState (true, juce::dontSendNotification);
}

void AxonePanel::closePad()
{
    if (! padOpen()) return;
    xyPage->shut();
    xyPage->setVisible (false);
    xyBtn.setToggleState (false, juce::dontSendNotification);
    parkTables (coverOpen());
}

void AxonePanel::openFx (int id)
{
    if (themeFade != nullptr) themeFade->finish();
    closePad();
    if (patchOpen()) setPatchMode (false);
    if (studioOpen()) setStudioMode (false);
    if (arpOpen()) setArpMode (false);
    if (options.isVisible()) closeOptions();
    if (browser != nullptr && browser->isVisible()) closeBrowser();
    parkTables (true);
    fxWin->open (id);
    fxWin->setVisible (true);
    fxWin->toFront (false);
    fxSlots->openFx = id;
    fxSlots->repaint();
}

// 1.1.59 : les ecrans restent a leur place (le panneau qui passe devant est peint par-dessus) ;
// suspendus, ils ne calculent plus d'images et gardent la derniere
void AxonePanel::parkTables (bool park)
{
    for (auto& u : osc)
    {
        u.view->setSuspended (park);
        if (! u.view->isVisible()) u.view->setVisible (true);
    }
    tablesParked = park;
}

juce::Image AxonePanel::fadeSnapshot (float sc)
{
    const bool op = isOpaque();
    setOpaque (false);   // image avec transparence : trous a la place des ecrans
    auto img = createComponentSnapshot (getLocalBounds(), true, sc);
    setOpaque (op);
    GlCompositor::fillHoles (img, *this, sc);
    return img;
}

void AxonePanel::closeFx()
{
    if (! fxOpen()) return;
    if (themeFade != nullptr) themeFade->finish();
    fxWin->close();
    fxWin->setVisible (false);
    fxSlots->openFx = -1;
    fxSlots->repaint();
    parkTables (coverOpen());
}

// PATCH en fondu : image du synthe et image du PATCH melangees (comme clair / sombre) ;
// les ecrans OpenGL des tables restent visibles pendant le fondu et se voilent / devoilent.
void AxonePanel::fadePatch (bool on)
{
    if (themeFade != nullptr) themeFade->finish();
    if (on == patchOpen()) return;
    float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
    sc = juce::jmax (0.25f, sc);
    if (! isShowing() || getWidth() <= 0) { setPatchMode (on); return; }
    // 1.1.59 : image d'avant (ecrans OpenGL compris) qui s'efface sur l'interface vivante
    juce::Image before = fadeSnapshot (sc);
    setPatchMode (on);
    themeFade = std::make_unique<ThemeFade>();
    themeFade->from = before;
    addAndMakeVisible (*themeFade);
    themeFade->setBounds (getLocalBounds());
    patchBtn.toFront (false);
    juce::Component::SafePointer<AxonePanel> safe (this);
    themeFade->onDone = [safe]
    {
        if (safe == nullptr) return;
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->themeFade.reset(); });
    };
    themeFade->start (300.0);
}

void AxonePanel::setPatchMode (bool on)
{
    if (on && fxOpen()) closeFx();
    if (on) closePad();
    if (on && options.isVisible()) closeOptions();
    if (on && browser->isVisible()) closeBrowser();
    if (on && studioOpen()) setStudioMode (false);
    if (on && arpOpen()) setArpMode (false);
    patch->setVisible (on);
    parkTables (coverOpen());
    if (on) { patch->toFront (false); patch->refreshIfChanged(); patch->repaint(); }
    patchBtn.setToggleState (on, juce::dontSendNotification);
    updateSrcGl();
}

// 1.1.60 : Studio de tables, meme fondu que le PATCH (image d'avant qui s'efface sur l'interface vivante)
void AxonePanel::fadeStudio (bool on)
{
    if (themeFade != nullptr) themeFade->finish();
    if (on == studioOpen()) return;
    float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
    sc = juce::jmax (0.25f, sc);
    if (! isShowing() || getWidth() <= 0) { setStudioMode (on); return; }
    juce::Image before = fadeSnapshot (sc);
    setStudioMode (on);
    themeFade = std::make_unique<ThemeFade>();
    themeFade->from = before;
    addAndMakeVisible (*themeFade);
    themeFade->setBounds (getLocalBounds());
    studioBtn.toFront (false);
    juce::Component::SafePointer<AxonePanel> safe (this);
    themeFade->onDone = [safe]
    {
        if (safe == nullptr) return;
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->themeFade.reset(); });
    };
    themeFade->start (300.0);
}

void AxonePanel::setStudioMode (bool on)
{
    if (on && patchOpen()) setPatchMode (false);
    if (on && arpOpen()) setArpMode (false);
    if (on && fxOpen()) closeFx();
    if (on) closePad();
    if (on && options.isVisible()) closeOptions();
    if (on && browser != nullptr && browser->isVisible()) closeBrowser();
    studio->setVisible (on);
    if (on) studio->toFront (false);
    parkTables (coverOpen());
    studioBtn.setToggleState (on, juce::dontSendNotification);
    updateSrcGl();
}

// 1.1.87 : page Arpegiateur
void AxonePanel::fadeArp (bool on)
{
    if (themeFade != nullptr) themeFade->finish();
    if (on == arpOpen()) return;
    float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
    sc = juce::jmax (0.25f, sc);
    if (! isShowing() || getWidth() <= 0) { setArpMode (on); return; }
    juce::Image before = fadeSnapshot (sc);
    setArpMode (on);
    themeFade = std::make_unique<ThemeFade>();
    themeFade->from = before;
    addAndMakeVisible (*themeFade);
    themeFade->setBounds (getLocalBounds());
    arpBtn.toFront (false);
    juce::Component::SafePointer<AxonePanel> safe (this);
    themeFade->onDone = [safe]
    {
        if (safe == nullptr) return;
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->themeFade.reset(); });
    };
    themeFade->start (300.0);
}

void AxonePanel::setArpMode (bool on)
{
    if (on && patchOpen()) setPatchMode (false);
    if (on && studioOpen()) setStudioMode (false);
    if (on && fxOpen()) closeFx();
    if (on) closePad();
    if (on && options.isVisible()) closeOptions();
    if (on && browser != nullptr && browser->isVisible()) closeBrowser();
    arpPage->setVisible (on);
    if (on) arpPage->toFront (false);
    parkTables (coverOpen());
    arpBtn.setToggleState (on, juce::dontSendNotification);
    updateSrcGl();
}

bool AxonePanel::coverOpen() const
{
    return patchOpen() || fxOpen() || padOpen() || studioOpen() || arpOpen() || (browser != nullptr && browser->isVisible());
}

// Menu ROUTAGE du panneau filtres = raccourci vers les cables F1 > F2 / F1 > sortie
void AxonePanel::applyRoute (int item)
{
    auto set = [this] (const char* id, float v)
    {
        if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    if (item == 1) { set ("f1_f2", 0.0f); set ("f2_f1", 0.0f); set ("f1_out", 1.0f); set ("f2_out", 1.0f); }
    if (item == 2) { set ("f1_f2", 1.0f); set ("f2_f1", 0.0f); set ("f1_out", 0.0f); set ("f2_out", 1.0f); }
}

void AxonePanel::syncRoute()
{
    auto v = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const bool par = v ("f1_f2") < 0.001f && v ("f2_f1") < 0.001f && v ("f1_out") > 0.999f && v ("f2_out") > 0.999f;
    const bool ser = v ("f1_f2") > 0.999f && v ("f2_f1") < 0.001f && v ("f1_out") < 0.001f && v ("f2_out") > 0.999f;
    const int id = par ? 1 : ser ? 2 : 3;
    if (route.getSelectedId() != id) route.setSelectedId (id, juce::dontSendNotification);
}

//==============================================================================
AxoneEditor::AxoneEditor (AxoneProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&look);
    glComp = std::make_unique<GlCompositor> (*this);   // avant le panneau : ses ecrans s'y rattachent en arrivant
    buildPanel();
    loadWood();
    // tailles fixes (1.1.29) : pas de poignee, l'hote ne peut pas tirer la fenetre ;
    // la taille se choisit dans Options > Taille (200 a 50 %, 1.1.49)
    setResizable (false, false);
    applySize (fixedScale());
    glComp->attach();
}

// Le synthe (AxonePanel) : cree a l'ouverture, refait quand la langue change
void AxoneEditor::buildPanel()
{
    Lang::set (proc.uiLanguage == 0 ? Lang::French : Lang::English);   // avant : les boutons prennent leur texte en naissant
    panel = std::make_unique<AxonePanel> (proc);
    addAndMakeVisible (*panel);
    panel->setBounds (0, 0, kW, kH);
    panel->setOpaque (true);
    // cadre bois : le synthe garde sa taille, la fenetre s'agrandit du bois tout autour
    panel->onWoodChanged = [this] { loadWood(); applySize (fixedScale()); repaint(); };
    panel->onScaleRequest = [this] (float) { applySize (fixedScale()); };
    panel->onLanguageChanged = [this]
    {
        juce::Component::SafePointer<AxoneEditor> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rebuildForLanguage(); });   // apres le clic
    };
}

// Meme chemin qu'une fermeture puis reouverture de la fenetre : les ecrans OpenGL sont liberes puis rattaches.
void AxoneEditor::rebuildForLanguage()
{
    if (glComp != nullptr) glComp->detach();
    panel.reset();
    glComp.reset();
    glComp = std::make_unique<GlCompositor> (*this);
    buildPanel();
    applySize (fixedScale());
    glComp->attach();
    panel->showLanguageOptions();
}

float AxoneEditor::fixedScale() const { return AxoneProcessor::kScale100 * (float) proc.windowPct / 100.0f; }

AxoneEditor::~AxoneEditor()
{
    if (glComp != nullptr) glComp->detach();   // libere les objets GL de tous les ecrans tant qu'ils existent
    setLookAndFeel (nullptr);
}

int AxoneEditor::totalW() const { return kW + (proc.woodStyle > 0 ? 2 * kWood : 0); }
int AxoneEditor::totalH() const { return kH + (proc.woodStyle > 0 ? 2 * kWood : 0); }

// taille Auto : calculee sur le synthe seul (le bois n'en change pas l'echelle, il agrandit la fenetre)
float AxoneEditor::autoScale() const
{
    float sc = 1.0f;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        sc = juce::jmin (1.0f, (float) (d->userBounds.getHeight() - 90) / (float) kH, (float) (d->userBounds.getWidth() - 40) / (float) kW);
    return sc;
}

void AxoneEditor::applySize (float s)
{
    const int tw = totalW(), th = totalH();
    const int w = juce::roundToInt ((float) tw * s), h = juce::roundToInt ((float) th * s);
    setResizeLimits (w, h, w, h);
    setSize (w, h);
    resized();
}

void AxoneEditor::resized()
{
    // l'echelle choisie (pas celle deduite de la fenetre arrondie : les ecrans OpenGL et leurs cadres tombent juste)
    const float s = fixedScale();
    if (panel == nullptr) return;
    panel->setBounds (0, 0, kW, kH);
    proc.uiScale = s;
    woodCache = {};
    const bool wood = proc.woodStyle > 0 && woodImage.isValid();
    const float m = wood ? (float) kWood * s : 0.0f;
    panel->setTransform (juce::AffineTransform::scale (s).translated (m, m));
    panelArea = wood ? juce::Rectangle<float> (m, m, (float) kW * s, (float) kH * s) : juce::Rectangle<float>();
}

void AxoneEditor::loadWood()
{
    // 1 = bois 4K de Sevenpack Alpha (chene clair), 2 = nouveau bois de Sunny (planches a noeud)
    if (proc.woodStyle == 1) woodImage = juce::ImageCache::getFromMemory (BinaryData::bois_wood_4k_jpg, BinaryData::bois_wood_4k_jpgSize);
    else if (proc.woodStyle == 2) woodImage = juce::ImageCache::getFromMemory (BinaryData::bois_sunny_v2_jpg, BinaryData::bois_sunny_v2_jpgSize);
    else woodImage = {};
    woodCache = {};
}

void AxoneEditor::paint (juce::Graphics& g)
{
    GlCompositor::excludeHoles (g, *this);   // 1.1.59 : les ecrans OpenGL sont dessous
    if (panelArea.isEmpty()) { g.fillAll (Soft::bg); return; }
    const float px = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! woodCache.isValid() || woodCache.getWidth() != juce::roundToInt ((float) getWidth() * px))
    {
        // bois en "cover" + vignette legere + ombre du synthe pose dessus (en cache)
        woodCache = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * px)), juce::jmax (1, juce::roundToInt ((float) getHeight() * px)), true);
        juce::Graphics wg (woodCache);
        wg.addTransform (juce::AffineTransform::scale (px));
        wg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        wg.drawImage (woodImage, getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
        juce::ColourGradient vignette (juce::Colours::transparentBlack, (float) getWidth() * 0.5f, (float) getHeight() * 0.5f,
                                       juce::Colours::black.withAlpha (0.30f), 0.0f, 0.0f, true);
        wg.setGradientFill (vignette);
        wg.fillAll();
        // machine posee sur le bois : meme ombre que Sevenpack Alpha (noir 55 %, rayon 18, 6 vers le bas)
        const float k = panelArea.getWidth() / (float) kW;
        juce::Path p; p.addRoundedRectangle (panelArea, 12.0f * k);
        FastShadow::draw (wg, juce::DropShadow (juce::Colours::black.withAlpha (0.55f), juce::jmax (2, juce::roundToInt (18.0f * k)), { 0, juce::roundToInt (6.0f * k) }), p);
    }
    g.drawImage (woodCache, getLocalBounds().toFloat());
}

// coins arrondis du synthe : le bois repasse par-dessus les 4 coins
void AxoneEditor::paintOverChildren (juce::Graphics& g)
{
    if (panelArea.isEmpty() || ! woodCache.isValid()) return;
    const float rad = 12.0f * panelArea.getWidth() / (float) kW;
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path corners;
        corners.addRectangle (panelArea);
        corners.addRoundedRectangle (panelArea, rad);
        corners.setUsingNonZeroWinding (false);
        g.reduceClipRegion (corners);
        g.drawImage (woodCache, getLocalBounds().toFloat());
    }
    // fin filet sombre au bord du synthe (comme le panneau de Sevenpack Alpha)
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (panelArea.reduced (0.5f), rad, 1.0f);
}
