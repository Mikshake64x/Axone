#pragma once
#include <JuceHeader.h>
#include "OptionsUi.h"
#include "AppMode.h"
#include "Params.h"

//==============================================================================
// Options d'Axone : tiroir a droite, meme design que Merlin Alpha / Sevenpack
// (OptionsUi : onglets, cartes de reglages, interrupteurs, choix coches).
// Pages : Design, Affichage, Oscilloscope, Jeu, MIDI, A propos.
//==============================================================================
class AxoneOptions : public juce::Component
{
public:
    struct State
    {
        int waveStyle = 0;
        int windowSize = 2;        // indice dans AxoneProcessor::windowPcts() (200, 195... 100... 50 %)
        int wood = 1;              // 0 sans, 1 Classic, 2 New
        int pedals = 0;            // 1.1.68 : 0 par effet, 1 A, 2 B
        int language = 1;          // 1.1.81 : 0 francais, 1 anglais
        int logo = 0;              // 1.1.65 : 0 le nom (B), 1 pastille + nom (D)
        int knobs = 0;             // 0 Soft, 1 Aluminium, 2 Soft-touch (1.1.38)
        bool dark = false, light = false, tooltips = true;
        float tune = 440.0f;
        int lineWidth = 20, persist = 0, timeWin = 2;   // 20 / 25 / 30 / 40 ms
        int bendRange = 0;         // +-2, 7, 12, 24
        bool learn = false;
        int ccCount = 0;
        juce::String authorName, authorSite;   // 1.1.48 : auteur des sons enregistres
    };

    static constexpr int kDrawerWidth = 400;

    AxoneOptions()
    {
        setLookAndFeel (&laf);
        setWantsKeyboardFocus (true);
        for (int i = 0; i < kNumPages; ++i)
        {
            auto* item = tabs.add (new OptionsUi::CategoryItem (TR (U8 (pageDefs()[i].name)), pageDefs()[i].icon, juce::Colour (pageDefs()[i].colour)));
            addAndMakeVisible (item);
            item->setCompact (true);
            item->onClick = [this, i] { showPage (i); };
        }
        addAndMakeVisible (closeButton);
        closeButton.onClick = [this] { if (onDismiss) onDismiss(); };
        addAndMakeVisible (viewport);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        for (auto& p : pages) p.setCompact (true);
        build();
        showPage (0);
    }

    ~AxoneOptions() override { setLookAndFeel (nullptr); }

    void setState (const State& s)
    {
        pages[kDesign].setChoice (s.waveStyle == 2 ? 1 : 0);   // lignes : Standard, Neon
        pages[kLang].setChoice (juce::jlimit (0, 1, s.language));
        woodSeg.setSelected (juce::jlimit (0, 2, s.wood));
        logoSeg.setSelected (juce::jlimit (0, 1, s.logo));
        pedalSeg.setSelected (juce::jlimit (0, 2, s.pedals));
        knobSeg.setSelected (juce::jlimit (0, 3, s.knobs));
        darkSwitch.setOn (s.dark);
        lightSwitch.setOn (s.light);
        if (! tuneSlider.isMouseButtonDown (true)) tuneSlider.setValue (s.tune);
        tipSwitch.setOn (s.tooltips);
        if (! widthSlider.isMouseButtonDown (true)) widthSlider.setValue (s.lineWidth);
        if (! persistSlider.isMouseButtonDown (true)) persistSlider.setValue (s.persist);
        timeSeg.setSelected (juce::jlimit (0, 3, s.timeWin));
        bendSeg.setSelected (juce::jlimit (0, 3, s.bendRange));
        learnSwitch.setOn (s.learn);
        if (! authorEdit.hasKeyboardFocus (true)) authorEdit.setText (s.authorName, juce::dontSendNotification);
        if (! siteEdit.hasKeyboardFocus (true)) siteEdit.setText (s.authorSite, juce::dontSendNotification);
        styleFields();
        pages[kMidi].setRowSubtitle (TR (U8 ("Contr\xc3\xb4leurs assign\xc3\xa9s")),
                                     s.ccCount == 0 ? TR (U8 ("Aucun pour l'instant"))
                                                    : juce::String (s.ccCount) + (s.ccCount > 1 ? TR (U8 (" molettes pilot\xc3\xa9" "es par un CC")) : TR (U8 (" molette pilot\xc3\xa9" "e par un CC"))));
    }

    void showPage (int index)
    {
        current = juce::jlimit (0, kNumPages - 1, index);
        for (int i = 0; i < kNumPages; ++i)
            tabs[i]->setToggleState (i == current, juce::dontSendNotification);
        viewport.setViewedComponent (&pages[current], false);
        pages[current].sendLookAndFeelChange();
        viewport.setViewPosition (0, 0);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        titleArea = b.removeFromTop (48);
        closeButton.setBounds (juce::Rectangle<int> (26, 26).withCentre ({ titleArea.getRight() - 22, titleArea.getCentreY() }));
        auto t = b.removeFromTop (30).reduced (10, 0);
        const int gap = 3, n = tabs.size();
        const int tw = (t.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
        for (auto* it : tabs) { it->setBounds (t.removeFromLeft (tw)); t.removeFromLeft (gap); }
        b.removeFromTop (6);
        b.removeFromBottom (6);
        viewport.setBounds (b);
        for (auto& p : pages) p.layout (viewport.getWidth() - viewport.getScrollBarThickness());
    }

    void paint (juce::Graphics& g) override
    {
        const auto th = OptionsUi::Theme::current();
        g.fillAll (th.bg);
        g.setColour (th.sep);
        g.fillRect (0, 0, 1, getHeight());
        auto t = titleArea.withTrimmedLeft (16).withTrimmedRight (44);
        g.setColour (th.fg);
        g.setFont (OptionsUi::font (18.0f, 2));
        g.drawText ("Options", t, juce::Justification::centredLeft, true);
        const float w = juce::GlyphArrangement::getStringWidth (OptionsUi::font (18.0f, 2), "Options");
        g.setColour (th.muted);
        g.setFont (OptionsUi::font (12.5f));
        g.drawText ("Axone " + juce::String (ProjectInfo::versionString), t.withTrimmedLeft (juce::roundToInt (w) + 10), juce::Justification::centredLeft, true);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && onDismiss) { onDismiss(); return true; }
        return false;
    }

    std::function<void()> onDismiss;
    std::function<void (int)> onLanguage, onWaveStyle, onWindowSize, onLineWidth, onPersist, onTimeWin, onBendRange, onWood, onKnobs, onLogo, onPedals;
    std::function<void (bool)> onDark, onLight, onTooltips, onLearn;
    std::function<void (float)> onTune;
    std::function<void (const juce::String&, const juce::String&)> onAuthor;   // nom, site
    std::function<void()> onForgetCcs, onInitSound, onOpenTables, onAbout;

private:
    enum { kDesign, kDisplay, kScope, kPlay, kMidi, kLang, kAbout, kNumPages };
    struct PageDef { const char* name; OptionsUi::Icon icon; juce::uint32 colour; };
    static const PageDef* pageDefs()
    {
        using OptionsUi::Icon;
        static const PageDef d[kNumPages] = {
            { "Design",    Icon::brush,   0xffbf5af2 },
            { "Affichage", Icon::window,  0xff0a84ff },
            { "Oscillo",   Icon::scope,   0xff30b0c7 },
            { "Jeu",       Icon::music,   0xffff9f0a },
            { "MIDI",      Icon::fader,   0xff30d158 },
            { "Langue",    Icon::globe,   0xff4f46e5 },
            { "Infos",     Icon::info,    0xff8e8e93 },
        };
        return d;
    }

    void build()
    {
        using OptionsUi::Icon;
        // ---- Design : vue des frames
        {
            auto& p = pages[kDesign];
            p.addGroup (TR (U8 ("Vue des frames")), TR (U8 ("Pour les deux oscillateurs. Tout est dessin\xc3\xa9 par la carte graphique (OpenGL).")));
            struct S { const char* badge; juce::uint32 col; const char* title; const char* sub; };
            static const S styles[] = {
                { "ST", 0xff8e8e93, "Standard",      "Frames empil\xc3\xa9" "es en diagonale, frame jou\xc3\xa9" "e en couleur" },
                { "NE", 0xff30b0c7, "N\xc3\xa9on",   "\xc3\x89" "cran sombre, traits lumineux" },
            };   // Maillage, Cristal et Cristal clair retires en 1.1.19 (anciens reglages -> Standard)
            static const int styleOf[] { 0, 2 };   // ligne -> style de GpuWaveView
            for (int i = 0; i < 2; ++i)
                p.addChoiceRow (styles[i].badge, juce::Colour (styles[i].col), TR (U8 (styles[i].title)), TR (U8 (styles[i].sub)), i == 0,
                                [this, i] { pages[kDesign].setChoice (i); if (onWaveStyle) onWaveStyle (styleOf[i]); });
            p.addGroup ("Logo", TR (U8 ("Le logo de Sunny en haut \xc3\xa0 gauche.")));
            p.addRow (Icon::palette, juce::Colour (0xff5e5ce6), "Logo", TR (U8 ("Nom : le mot seul \xc2\xb7 Pastille : rond + mot")), &logoSeg, logoSeg.getIdealWidth());
            logoSeg.onChange = [this] (int i) { if (onLogo) onLogo (i); };
            p.addGroup (TR (U8 ("P\xc3\xa9" "dales")), TR (U8 ("Le look du multi-effet. Mix : EQ et Distorsion en B, les autres en A.")));
            p.addRow (Icon::palette, juce::Colour (0xffff2d55), TR (U8 ("P\xc3\xa9" "dales")), TR (U8 ("A : n\xc3\xa9opunk \xc2\xb7 B : soft")), &pedalSeg, pedalSeg.getIdealWidth());
            pedalSeg.onChange = [this] (int i) { if (onPedals) onPedals (i); };
            p.addGroup (TR ("Cadre"), TR (U8 ("Le bois de Sevenpack Alpha (bois de Sunny) autour du synth\xc3\xa9.")));
            p.addRow (Icon::palette, juce::Colour (0xffa2845e), TR ("Bois"), TR (U8 ("Classic : ch\xc3\xaane clair \xc2\xb7 New : planches")), &woodSeg, woodSeg.getIdealWidth());
            woodSeg.onChange = [this] (int i) { if (onWood) onWood (i); };
            p.addGroup ("Knobs", TR (U8 ("Soft : les knobs d'origine \xc2\xb7 Aluminium : capuchon bross\xc3\xa9, jupe molet\xc3\xa9" "e \xc2\xb7 Soft-touch : caoutchouc mat, anneau de valeur \xc2\xb7 Chrome : m\xc3\xa9tal poli, point lumineux.")));
            p.addRow (Icon::fader, juce::Colour (0xff5e5ce6), TR ("Style des knobs"), TR (U8 ("Pour tous les knobs du synth\xc3\xa9")), &knobSeg, knobSeg.getIdealWidth());
            knobSeg.onChange = [this] (int i) { if (onKnobs) onKnobs (i); };
        }
        // ---- Affichage
        {
            auto& p = pages[kDisplay];
            p.addGroup (TR (U8 ("Fen\xc3\xaatre")));
            p.addRow (Icon::theme, juce::Colour (0xff2d3340), TR (U8 ("Th\xc3\xa8me sombre")), TR (U8 ("Aussi par les boutons Clair / Sombre en haut")), &darkSwitch, 44, 26);
            p.addRow (Icon::gauge, juce::Colour (0xff30d158), TR (U8 ("Vue l\xc3\xa9g\xc3\xa8re")), TR (U8 ("\xc3\x89" "crans OpenGL \xc3\xa0 30 i/s au lieu de 60 (oscilloscope, tables)")), &lightSwitch, 44, 26);
            // taille de la fenetre : menu de l'en-tete (1.1.29)
            darkSwitch.onChange = [this] (bool b) { if (onDark) onDark (b); };
            lightSwitch.onChange = [this] (bool b) { if (onLight) onLight (b); };
        }
        // ---- Oscilloscope
        {
            auto& p = pages[kScope];
            p.addGroup ("Trace");
            widthSlider.setDefault (50.0);
            p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR (U8 ("\xc3\x89" "paisseur du trait")), TR (U8 ("Double-clic : valeur d'origine")), &widthSlider, 240);
            persistSlider.setRange (0.0, 100.0, 1.0, 50.0);
            persistSlider.setDefault (35.0);   // 100 ms
            persistSlider.formatValue = [] (double v)
            {
                const float ms = v <= 0.0 ? 0.0f : 20.0f * std::pow (100.0f, (float) v / 100.0f);
                return ms <= 0.0f ? juce::String ("Off") : ms < 1000.0f ? juce::String (juce::roundToInt (ms)) + " ms" : juce::String (ms / 1000.0f, 1) + " s";
            };
            p.addRow (Icon::glass, juce::Colour (0xff30b0c7), TR (U8 ("R\xc3\xa9manence")), TR (U8 ("Tra\xc3\xae" "n\xc3\xa9" "e de phosphore, Off \xc3\xa0 2 s")), &persistSlider, 240);
            p.addGroup (TR (U8 ("Fen\xc3\xaatre de temps")), TR (U8 ("Valeur \xc3\xa0 l'ouverture ; le curseur TIME la change en direct.")));
            p.addRow (Icon::timer, juce::Colour (0xffff9f0a), TR (U8 ("Dur\xc3\xa9" "e affich\xc3\xa9" "e")), TR (U8 ("30 ms : sons brefs et basses lisibles")), &timeSeg, timeSeg.getIdealWidth());
            widthSlider.onValueChange = [this] { if (onLineWidth) onLineWidth (juce::roundToInt (widthSlider.getValue())); };
            persistSlider.onValueChange = [this] { if (onPersist) onPersist (juce::roundToInt (persistSlider.getValue())); };
            timeSeg.onChange = [this] (int i) { if (onTimeWin) onTimeWin (i); };
        }
        // ---- Jeu
        {
            auto& p = pages[kPlay];
            p.addGroup (TR ("Clavier"));
            p.addRow (Icon::music, juce::Colour (0xffff9f0a), TR ("Plage du pitch bend"), TR (U8 ("Demi-tons, vers le haut et vers le bas")), &bendSeg, bendSeg.getIdealWidth());
            tuneSlider.setRange (415.0, 466.0, 0.5, 440.0);
            tuneSlider.setDefault (440.0);
            tuneSlider.formatValue = [] (double v) { return juce::String (v, v == std::floor (v) ? 0 : 1) + " Hz"; };
            p.addRow (Icon::fidelity, juce::Colour (0xffff9f0a), TR ("Accordage"), TR (U8 ("Fr\xc3\xa9quence du La : 432, 440, 442 Hz\xe2\x80\xa6 \xc2\xb7 double-clic : 440")), &tuneSlider, 240);
            tuneSlider.onValueChange = [this] { if (onTune) onTune ((float) tuneSlider.getValue()); };
            p.addGroup (TR ("Son"), TR (U8 ("Init remet tous les r\xc3\xa9glages, les modulations et les tables de base.")));
            p.addRow (Icon::back, juce::Colour (0xffff453a), TR (U8 ("Son de d\xc3\xa9part")), TR (U8 ("Repartir d'un son neutre")), &initBtn, 80);
            bendSeg.onChange = [this] (int i) { if (onBendRange) onBendRange (i); };
            initBtn.onClick = [this] { if (onInitSound) onInitSound(); };
            // 1.1.48 : auteur des sons, repris a chaque enregistrement
            p.addGroup (TR ("Auteur des sons"), TR (U8 ("Repris dans chaque son que tu enregistres. Les sons d\xc3\xa9j\xc3\xa0 enregistr\xc3\xa9s gardent leur auteur.")));
            p.addRow (Icon::key, juce::Colour (0xffbf5af2), TR ("Nom"), TR (U8 ("Ton nom ou ton label")), &authorEdit, 190);
            p.addRow (Icon::window, juce::Colour (0xff0a84ff), "Site", TR (U8 ("Ex. : monsite.fr")), &siteEdit, 190);
            for (auto* ed : { &authorEdit, &siteEdit })
            {
                ed->setInputRestrictions (60);
                ed->setIndents (8, 0);
                ed->setJustification (juce::Justification::centredLeft);
                ed->onTextChange = [this] { if (onAuthor) onAuthor (authorEdit.getText().trim(), siteEdit.getText().trim()); };
                ed->onReturnKey = [ed] { ed->giveAwayKeyboardFocus(); };
            }
            authorEdit.setTextToShowWhenEmpty (TR (U8 ("Ton nom")), juce::Colours::grey);
            siteEdit.setTextToShowWhenEmpty ("monsite.fr", juce::Colours::grey);
            styleFields();
        }
        // ---- MIDI
        {
            auto& p = pages[kMidi];
            p.addGroup ("MIDI Learn", TR (U8 ("Clic droit sur une molette : MIDI Learn ou oublier son CC.")));
            p.addRow (Icon::fader, juce::Colour (0xff30d158), TR ("Mode MIDI Learn"), TR (U8 ("Clique une molette puis bouge un contr\xc3\xb4leur")), &learnSwitch, 44, 26);
            p.addRow (Icon::stack, juce::Colour (0xff0a84ff), TR (U8 ("Contr\xc3\xb4leurs assign\xc3\xa9s")), TR (U8 ("Aucun pour l'instant")));
            p.addRow (Icon::close, juce::Colour (0xffff453a), TR ("Tout oublier"), TR (U8 ("Retire tous les CC assign\xc3\xa9s")), &forgetBtn, 80);
            learnSwitch.onChange = [this] (bool b) { if (onLearn) onLearn (b); };
            forgetBtn.onClick = [this] { if (onForgetCcs) onForgetCcs(); };
        }
        // ---- Langue
        {
            auto& p = pages[kLang];
            p.addGroup (TR (U8 ("Langue de l'interface")), TR (U8 ("La langue du synth\xc3\xa9, des Options et de la page des presets.")));
            p.addChoiceRow ("FR", juce::Colour (0xff4f46e5), U8 ("Fran\xc3\xa7" "ais"), TR (U8 ("Les noms des presets ne changent pas.")), false,
                            [this] { pages[kLang].setChoice (0); if (onLanguage) onLanguage (0); });
            p.addChoiceRow ("EN", juce::Colour (0xff0a84ff), "English", TR (U8 ("Les noms des presets ne changent pas.")), false,
                            [this] { pages[kLang].setChoice (1); if (onLanguage) onLanguage (1); });
        }
        // ---- Infos
        {
            auto& p = pages[kAbout];
            p.addGroup ({});
            p.addRow (Icon::spectrum, juce::Colour (0xff5e5ce6), "Axone", "Version " + juce::String (ProjectInfo::versionString) + " beta");
            p.addRow (Icon::key, juce::Colour (0xffffcc00), "Side Key System", "sidekeysystem.com");
            p.addGroup (TR ("Tables d'onde"));
            p.addRow (Icon::folder, juce::Colour (0xff0a84ff), TR ("Mes tables"), TR (U8 ("Les .wav import\xc3\xa9s y sont copi\xc3\xa9s")), &tablesBtn, 80);
            tablesBtn.onClick = [this] { if (onOpenTables) onOpenTables(); };
            p.addRow (Icon::info, juce::Colour (0xff4f46e5), "About", TR (U8 ("Le duo, le projet et les fonctions")), &aboutBtn, 80);
            aboutBtn.onClick = [this] { if (onAbout) onAbout(); };
        }
        for (int i = 0; i < kNumPages; ++i) tabs[i]->setCount (pages[i].getNumVisibleRows());
    }

    // champs de texte aux couleurs du theme des options (clair / sombre)
    void styleFields()
    {
        const auto th = OptionsUi::Theme::current();
        for (auto* ed : { &authorEdit, &siteEdit })
        {
            ed->setFont (OptionsUi::font (13.5f));
            ed->setColour (juce::TextEditor::backgroundColourId, th.field);
            ed->setColour (juce::TextEditor::textColourId, th.fg);
            ed->setColour (juce::TextEditor::outlineColourId, th.edge);
            ed->setColour (juce::TextEditor::focusedOutlineColourId, th.accent);
            ed->setColour (juce::TextEditor::highlightColourId, th.accent.withAlpha (0.3f));
            ed->setColour (juce::CaretComponent::caretColourId, th.accent);
            ed->applyFontToAllText (OptionsUi::font (13.5f));
            ed->applyColourToAllText (th.fg);
        }
    }

    // declare en premier : detruit en dernier
    OptionsUi::LookAndFeel laf;
    juce::SharedResourcePointer<OptionsUi::IconSet> icons;

    OptionsUi::Segmented woodSeg { { TR ("Sans"), "Classic", "New" } };
    OptionsUi::Segmented logoSeg { { TR ("Nom"), TR ("Pastille") } };
    OptionsUi::Segmented pedalSeg { { "Mix", "A", "B" } };
    OptionsUi::Segmented knobSeg { { "Soft", "Aluminium", "Soft-touch", "Chrome" } };
    OptionsUi::Switch darkSwitch, lightSwitch, tipSwitch, learnSwitch;
    OptionsUi::ValueSlider widthSlider, persistSlider, tuneSlider;
    OptionsUi::Segmented timeSeg { { "20 ms", "25 ms", "30 ms", "40 ms" } };
    OptionsUi::Segmented bendSeg { { U8 ("\xc2\xb1" "2"), U8 ("\xc2\xb1" "7"), U8 ("\xc2\xb1" "12"), U8 ("\xc2\xb1" "24") } };
    OptionsUi::PillButton initBtn { "Init" }, forgetBtn { TR ("Oublier") }, tablesBtn { TR ("Ouvrir") }, aboutBtn { TR ("Ouvrir") };
    juce::TextEditor authorEdit, siteEdit;

    OptionsUi::Page pages[kNumPages];
    juce::OwnedArray<OptionsUi::CategoryItem> tabs;
    OptionsUi::CloseButton closeButton;
    juce::Viewport viewport;
    int current = 0;
    juce::Rectangle<int> titleArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AxoneOptions)
};
