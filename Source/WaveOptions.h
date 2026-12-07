#pragma once
#include <JuceHeader.h>
#include "OptionsUi.h"
#include "AppMode.h"
#include "ScopeHost.h"   // ScopeHost::persistMs
#include "ColourPresets.h"

//==============================================================================
// Options de Wavecheck : même feuille que les Options de Merlin Alpha
// (OptionsUi), réduite à ce qui concerne l'oscilloscope.
//  - Oscilloscope : style, voies, rafraîchissement, rémanence, trait, tracé
//    (1.0.5 : plus de page Graphismes, réglages GPU par défaut 4x / 60 i/s)
//  - Langue, À propos (version ; plugin gratuit, sans licence depuis 1.0.8)
// 1.0.9 : tiroir (« oreille ») posé à droite de l'oscilloscope, qui reste
// visible et suit les réglages en direct ; onglets en haut, lignes compactes
// (contrôle sous son libellé). Se ferme avec la croix, Échap ou OPTIONS.
//==============================================================================
class WaveOptions : public juce::Component
{
public:
    // État affiché, relu à chaque ouverture (setState ne déclenche aucun rappel)
    struct State
    {
        int oscStyle = 0;
        bool oscSplit = false;
        int oscPersistAmt = 50;               // rémanence (phosphore) : fader 0..100
        int oscSkin = 0;                      // habillage : aucun, façade
        int oscDesign = 1;                    // design : classique, graphite, verre, flottant, onglets
        bool oscClipRed = true;               // 0 dB en rouge
        bool oscUltra = false;                // mode Ultra précision
        int densLook = 0;                     // rendu de la densité (1.0.32)
        int oscLineWidth = 20, oscTraceMode = 0;
        int oscRefreshHz = 60;               // 30, 40, 50 ou 60 /s
        int language = 0;
        juce::uint32 pal[7] {};
        std::vector<ColourPresets::Preset> presets;   // préréglages de couleurs (1.0.28 ; familles 1.0.31)               // couleurs du style courant (1.0.26)
    };

    WaveOptions()
    {
        setLookAndFeel (&laf);
        setWantsKeyboardFocus (true);
        for (int i = 0; i < kNumCategories; ++i)
        {
            auto* item = categoryItems.add (new OptionsUi::CategoryItem (TR (categories()[i].name), categories()[i].icon,
                                                                         juce::Colour (categories()[i].colour)));
            addAndMakeVisible (item);
            item->setCompact (true);
            item->onClick = [this, i] { showCategory (i); };
        }
        addAndMakeVisible (closeButton);
        closeButton.onClick = [this] { if (onDismiss) onDismiss(); };
        addAndMakeVisible (viewport);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        for (auto& p : pages)
            p.setCompact (true);
        buildPages();
        showCategory (kScopePage);
    }

    ~WaveOptions() override { setLookAndFeel (nullptr); }

    // Langue changée : pages reconstruites dans la langue courante
    void retranslate()
    {
        for (int i = 0; i < kNumCategories; ++i)
            categoryItems[i]->setButtonText (TR (categories()[i].name));
        for (auto& p : pages)
            p.clear();
        buildPages();
        resized();
        showCategory (currentCategory);
        repaint();
    }

    void setState (const State& s)
    {
        oscStyleSeg.setSelected (juce::jlimit (0, 3, s.oscStyle));
        colStyleSeg.setSelected (juce::jlimit (0, 3, s.oscStyle));
        for (int i = 0; i < kNumColours; ++i)
            colourChips[i].setColour (juce::Colour (s.pal[i]));
        presetBrowser.presets = s.presets;
        for (int i = 0; i < kNumColours; ++i) presetBrowser.live[(size_t) i] = s.pal[i];
        if (presetBrowser.indexOf (presetBrowser.current) < 0) presetBrowser.current.clear();
        {   // la hauteur suit le nombre de vignettes
            const int h = PresetBrowser::heightFor ((int) s.presets.size());
            pages[kColourPage].setControlHeight (presetBrowser, h);   // toujours : resized() s'en sert aussi
            if (h != presetBrowser.getHeight() && viewport.getWidth() > 40)
                pages[kColourPage].layout (viewport.getWidth() - viewport.getScrollBarThickness());
        }
        presetBrowser.repaint();
        oscSplitSeg.setSelected (s.oscSplit ? 1 : 0);
        if (! persistSlider.isMouseButtonDown (true))
            persistSlider.setValue (juce::jlimit (0, 100, s.oscPersistAmt));
        if (! oscWidthSlider.isMouseButtonDown (true))
            oscWidthSlider.setValue (juce::jlimit (0, 100, s.oscLineWidth));
        skinSeg.setSelected (juce::jlimit (0, 1, s.oscSkin));
        designSeg.setSelected (juce::jlimit (0, 4, s.oscDesign));
        clipSwitch.setOn (s.oscClipRed);
        ultraSwitch.setOn (s.oscUltra);
        densLookSeg.setSelected (juce::jlimit (0, 3, s.densLook));
        {   // le plus proche des quatre choix (60 = chaque image)
            const int hz = s.oscRefreshHz <= 0 ? 60 : s.oscRefreshHz;
            int best = 0;
            for (int i = 1; i < kNumRefresh; ++i)
                if (std::abs (refreshValues[i] - hz) < std::abs (refreshValues[best] - hz)) best = i;
            refreshSeg.setSelected (best);
        }
        pages[kLanguagePage].setChoice (s.language);
    }

    void showCategory (int index)
    {
        currentCategory = juce::jlimit (0, kNumCategories - 1, index);
        for (int i = 0; i < kNumCategories; ++i)
            categoryItems[i]->setToggleState (i == currentCategory, juce::dontSendNotification);
        viewport.setViewedComponent (&pages[currentCategory], false);
        pages[currentCategory].sendLookAndFeelChange();
        viewport.setViewPosition (0, 0);
    }

    // largeur du tiroir (l'éditeur s'élargit d'autant à l'ouverture)
    static constexpr int kDrawerWidth = 360;

    void resized() override
    {
        auto b = getLocalBounds();
        titleArea = b.removeFromTop (44);
        closeButton.setBounds (juce::Rectangle<int> (26, 26).withCentre ({ titleArea.getRight() - 22, titleArea.getCentreY() }));
        auto tabs = b.removeFromTop (30).reduced (10, 0);
        const int n = categoryItems.size(), gap = 4;
        const int tw = (tabs.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
        for (auto* item : categoryItems)
        {
            item->setBounds (tabs.removeFromLeft (tw));
            tabs.removeFromLeft (gap);
        }
        b.removeFromTop (6);
        b.removeFromBottom (6);
        viewport.setBounds (b);
        for (auto& p : pages)
            p.layout (viewport.getWidth() - viewport.getScrollBarThickness());
    }

    void paint (juce::Graphics& g) override
    {
        const auto th = OptionsUi::Theme::current();
        g.fillAll (th.bg);
        g.setColour (th.sep);
        g.fillRect (0, 0, 1, getHeight());   // bord contre l'oscilloscope
        auto t = titleArea.withTrimmedLeft (14).withTrimmedRight (44);
        g.setColour (th.fg);
        g.setFont (OptionsUi::font (17.0f, 2));
        g.drawText (TR ("Options"), t, juce::Justification::centredLeft, true);
        const float titleW = juce::GlyphArrangement::getStringWidth (OptionsUi::font (17.0f, 2), TR ("Options"));
        g.setColour (th.muted);
        g.setFont (OptionsUi::font (11.5f));
        g.drawText (appName() + " " + appVersionLabel(), t.withTrimmedLeft (juce::roundToInt (titleW) + 10),
                    juce::Justification::centredLeft, true);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && onDismiss) { onDismiss(); return true; }
        return false;
    }

    std::function<void()> onDismiss;
    // Oscilloscope
    std::function<void (int)>   onOscStyleSelected;      // 0 tube, 1 numérique, 2 vintage, 3 rempli
    std::function<void (bool)>  onOscSplitSelected;
    std::function<void (int)>   onOscPersistAmtChanged;   // 0..100
    std::function<void (int)>   onOscLineWidthChanged;   // 0..100
    std::function<void (int)>   onOscSkinSelected;       // 0 aucun, 1 façade, 2 cadre, 3 ivoire
    std::function<void (int)>   onOscDesignSelected;     // 0 classique .. 4 onglets
    std::function<void (bool)>  onOscClipRedChanged;
    std::function<void (bool)>  onOscUltraChanged;
    std::function<void (int)>   onDensLookSelected;      // 0 lumineux, 1 phosphore, 2 thermique, 3 réactif
    std::function<void (int)>   onOscRefreshSelected;    // Hz, 0 = à chaque image
    // Couleurs (1.0.26) : 0 fond, 1 grille, 2 L, 3 R, 4 Mid, 5 Side ; reset = celles d'origine du style
    std::function<void (int, juce::Colour)> onColourChanged;
    std::function<void()>       onColoursReset;
    // préréglages de couleurs (1.0.28) : rappel, enregistrement, suppression par nom
    std::function<void (const juce::String&)> onPresetLoad, onPresetSave, onPresetDelete;
    // Langue
    std::function<void (int)>   onLanguageSelected;

private:
    static constexpr int kNumCategories = 4;
    enum { kScopePage, kColourPage, kLanguagePage, kAboutPage };
    // rafraîchissement de la trace (1.0.12) : quatre choix, 60 = chaque image
    static constexpr int kNumRefresh = 4;
    static constexpr int refreshValues[kNumRefresh] = { 30, 40, 50, 60 };

    struct CategoryDef { const char* name; OptionsUi::Icon icon; juce::uint32 colour; };
    static const CategoryDef* categories()
    {
        using OptionsUi::Icon;
        static const CategoryDef cats[kNumCategories] =
        {
            { "Oscilloscope", Icon::phase, 0xff30b0c7 },
            { "Couleurs",     Icon::palette, 0xffff9f0a },
            { "Langue",       Icon::globe, 0xff30b0c7 },
            { "\xc3\x80 propos", Icon::info, 0xff8e8e93 },
        };
        return cats;
    }

    void buildPages()
    {
        buildScopePage();
        buildColourPage();
        buildLanguagePage();
        buildAboutPage();
        for (int i = 0; i < kNumCategories; ++i)
            categoryItems[i]->setCount (pages[i].getNumVisibleRows());
    }

    // 1.0.25 : trois groupes — Apparence (à quoi ressemble l'écran), Trace
    // (comment le signal est dessiné), Mesure (outils Ultra). Tracé retiré :
    // toujours « précis » (chaque échantillon).
    void buildScopePage()
    {
        using OptionsUi::Icon;
        auto& p = pages[kScopePage];
        oscStyleSeg.setLabels ({ TR ("Tube"), TR ("Numérique"), TR ("Vintage"), TR ("Rempli") });
        oscSplitSeg.setLabels ({ TR ("Superposées"), TR ("Séparées") });
        designSeg.setLabels ({ TR ("Classique"), TR ("Graphite"), TR ("Verre"), TR ("Flottant"), TR ("Onglets") });
        skinSeg.setLabels ({ TR ("Aucun"), TR ("Façade") });

        p.addGroup (TR ("Apparence"));
        p.addRow (Icon::window, juce::Colour (0xff0a84ff), TR ("Design"),
                  TR ("Disposition : commandes en bas, AMP à gauche, TIME en bas"), &designSeg, designSeg.getIdealWidth());
        p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR ("Style de l'écran"), TR ("Couleurs et quadrillage de l'écran"),
                  &oscStyleSeg, oscStyleSeg.getIdealWidth());
        p.addRow (Icon::window, juce::Colour (0xff8e8e93), TR ("Habillage"),
                  TR ("Design Classique seulement : plastique blanc autour de l'écran"), &skinSeg, skinSeg.getIdealWidth());
        p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR ("Voies gauche et droite"),
                  TR ("En stéréo : sur le même écran ou l'une au-dessus de l'autre"), &oscSplitSeg, oscSplitSeg.getIdealWidth());

        p.addGroup (TR ("Trace"));
        p.addRow (Icon::timer, juce::Colour (0xff30b0c7), TR ("Rafraîchissement de la trace"),
                  TR ("Nouvelles formes par seconde : moins = plus lisible"), &refreshSeg, refreshSeg.getIdealWidth());
        persistSlider.setRange (0.0, 100.0, 1.0, 50.0);
        persistSlider.setDefault (50.0);
        persistSlider.formatValue = [] (double v)
        {
            const float ms = ScopeHost::persistMs (juce::roundToInt (v));
            return ms <= 0.f ? TR ("Off") : ms < 1000.f ? juce::String (juce::roundToInt (ms)) + " ms"
                                                        : juce::String (ms / 1000.f, 1) + " s";
        };
        p.addRow (Icon::glass, juce::Colour (0xff30b0c7), TR ("Rémanence"),
                  TR ("Traînée de phosphore, de Off à 2 s · double-clic : 200 ms"), &persistSlider, 260);
        oscWidthSlider.setDefault (20.0);
        p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR ("Épaisseur du trait"),
                  TR ("0 = le plus fin · double-clic : valeur d'origine"), &oscWidthSlider, 260);
        p.addRow (Icon::target, juce::Colour (0xffff453a), TR ("0 dB en rouge"),
                  TR ("Les passages de la trace qui atteignent 0 dBFS s'affichent en rouge"), &clipSwitch, 44, 26);

        p.addGroup (TR ("Mesure"));
        p.addRow (Icon::spark, juce::Colour (0xffffb454), TR ("Mode Ultra précision"),
                  TR ("Outils en bas : déclenchement, HD, historique, zone, gabarit, densité (aussi par le bouton ULTRA)"),
                  &ultraSwitch, 44, 26);
        densLookSeg.setLabels ({ TR ("Lumineux"), TR ("Phosphore"), TR ("Thermique"), TR ("Réactif") });
        p.addRow (Icon::spark, juce::Colour (0xffff9f0a), TR ("Rendu de la densité"),
                  TR ("Bouton DENSITÉ du mode Ultra : couleurs et durée de la traînée"), &densLookSeg, densLookSeg.getIdealWidth());
        densLookSeg.onChange = [this] (int i) { if (onDensLookSelected) onDensLookSelected (i); };

        oscStyleSeg.onChange = [this] (int i) { if (onOscStyleSelected) onOscStyleSelected (i); };
        skinSeg.onChange = [this] (int i) { if (onOscSkinSelected) onOscSkinSelected (i); };
        designSeg.onChange = [this] (int i) { if (onOscDesignSelected) onOscDesignSelected (i); };
        clipSwitch.onChange = [this] (bool on) { if (onOscClipRedChanged) onOscClipRedChanged (on); };
        ultraSwitch.onChange = [this] (bool on) { if (onOscUltraChanged) onOscUltraChanged (on); };
        oscSplitSeg.onChange = [this] (int i) { if (onOscSplitSelected) onOscSplitSelected (i == 1); };
        persistSlider.onValueChange = [this] { if (onOscPersistAmtChanged) onOscPersistAmtChanged (juce::roundToInt (persistSlider.getValue())); };
        oscWidthSlider.onValueChange = [this] { if (onOscLineWidthChanged) onOscLineWidthChanged (juce::roundToInt (oscWidthSlider.getValue())); };
        refreshSeg.onChange = [this] (int i) { if (onOscRefreshSelected) onOscRefreshSelected (refreshValues[i]); };
    }

    // 1.0.26 : couleurs de l'écran, une palette par style
    void buildColourPage()
    {
        using OptionsUi::Icon;
        auto& p = pages[kColourPage];
        colStyleSeg.setLabels ({ TR ("Tube"), TR ("Numérique"), TR ("Vintage"), TR ("Rempli") });
        p.addGroup (TR ("Style"), TR ("Chaque style d'écran garde ses propres couleurs."));
        p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR ("Style de l'écran"), TR ("Les couleurs ci-dessous sont celles de ce style"),
                  &colStyleSeg, colStyleSeg.getIdealWidth());

        p.addGroup (TR ("Préréglages"), TR ("Gardés sur cet ordinateur, communs au plugin et à l'appli. Un préréglage s'applique au style choisi."));
        p.addRow (Icon::stack, juce::Colour (0xff0a84ff), TR ("Rappeler"), TR ("Flèches ou vignettes : les couleurs s'appliquent tout de suite"),
                  &presetBrowser, 300, PresetBrowser::heightFor ((int) presetBrowser.presets.size()));
        presetSaver.save.setButtonText (TR ("Enregistrer"));
        presetSaver.ed.setTextToShowWhenEmpty (TR ("Nom du préréglage"), OptionsUi::Theme::current().muted);
        p.addRow (Icon::check, juce::Colour (0xff30d158), TR ("Enregistrer les couleurs"),
                  TR ("Garde les couleurs actuelles dans « Mes couleurs » (même nom : remplacé)"), &presetSaver, 300, 30);
        presetBrowser.setWantsKeyboardFocus (true);
        presetBrowser.onPick = [this] (const juce::String& n) { presetBrowser.grabKeyboardFocus(); if (onPresetLoad) onPresetLoad (n); };
        presetBrowser.onDelete = [this] (const juce::String& n) { presetBrowser.current.clear(); if (onPresetDelete) onPresetDelete (n); };
        auto doSave = [this]
        {
            const auto n = presetSaver.ed.getText().trim();
            if (n.isEmpty()) { presetSaver.ed.grabKeyboardFocus(); return; }
            presetBrowser.current = n;
            presetSaver.ed.clear();
            if (onPresetSave) onPresetSave (n);
        };
        presetSaver.save.onClick = doSave;
        presetSaver.ed.onReturnKey = doSave;

        p.addGroup (TR ("Écran"));
        p.addRow (Icon::window, juce::Colour (0xff636366), TR ("Fond de l'écran"), TR ("Couleur derrière la grille"), &colourChips[0], 56, 26);
        p.addRow (Icon::stack, juce::Colour (0xff8e8e93), TR ("Grille"), TR ("Quadrillage et repères · transparence réglable"), &colourChips[1], 56, 26);

        p.addGroup (TR ("Traces"));
        p.addRow (Icon::phase, juce::Colour (0xff30b0c7), TR ("Trace L"), TR ("Voie gauche"), &colourChips[2], 56, 26);
        p.addRow (Icon::phase, juce::Colour (0xff0a84ff), TR ("Trace R"), TR ("Voie droite"), &colourChips[3], 56, 26);
        p.addRow (Icon::phase, juce::Colour (0xffbf5af2), TR ("Trace MONO"), TR ("Voie L+R du mode MONO (bouton CHANNELS)"), &colourChips[6], 56, 26);
        p.addRow (Icon::phase, juce::Colour (0xff30d158), TR ("Trace Mid"), TR ("(L+R)/2 : voies M/S (bouton CHANNELS)"), &colourChips[4], 56, 26);
        p.addRow (Icon::phase, juce::Colour (0xffff9f0a), TR ("Trace Side"), TR ("(L-R)/2 : voies M/S (bouton CHANNELS)"), &colourChips[5], 56, 26);

        p.addGroup ({});
        p.addRow (Icon::back, juce::Colour (0xffff453a), TR ("Couleurs d'origine"), TR ("Remet les couleurs de base du style choisi"),
                  &resetColoursBtn, 80);
        resetColoursBtn.setButtonText (TR ("Reset"));

        colourChips[1].setWithAlpha (true);
        colStyleSeg.onChange = [this] (int i) { presetBrowser.current.clear(); if (onOscStyleSelected) onOscStyleSelected (i); };
        for (int i = 0; i < kNumColours; ++i)
            colourChips[i].onPicked = [this, i] (juce::Colour c)
            {
                presetBrowser.live[(size_t) i] = c.getARGB();
                presetBrowser.current.clear();
                presetBrowser.repaint();
                if (onColourChanged) onColourChanged (i, c);
            };
        resetColoursBtn.onClick = [this] { presetBrowser.current.clear(); if (onColoursReset) onColoursReset(); };
    }

    void buildLanguagePage()
    {
        auto& p = pages[kLanguagePage];
        p.addGroup (TR ("Langue de l'interface"),
                    TR ("Appliquée tout de suite. Les termes techniques (LUFS, True Peak, RMS, dB, Hz…) restent en anglais."));
        static const char* const names[Lang::Count] = { "Français", "Anglais", "Allemand", "Italien", "Espagnol",
                                                        "Portugais (Brésil)", "Russe", "Japonais", "Chinois simplifié", "Coréen", "Arabe" };
        static const juce::uint32 colours[Lang::Count] = { 0xff0a84ff, 0xffff453a, 0xffff9f0a, 0xff30b158, 0xffd4a20a,
                                                           0xff34c759, 0xff5e5ce6, 0xffff375f, 0xffff6961, 0xff30b0c7, 0xff1f9d8b };
        for (int i = 0; i < Lang::Count; ++i)
            p.addChoiceRow (Lang::code (i), juce::Colour (colours[i]), Lang::nativeName (i), TR (names[i]),
                            i == Lang::current(), [this, i] { if (onLanguageSelected) onLanguageSelected (i); });
    }

    void buildAboutPage()
    {
        using OptionsUi::Icon;
        auto& p = pages[kAboutPage];
        p.addGroup ({});
        p.addRow (Icon::scope, juce::Colour (0xff30b0c7), appName(), TR ("Version") + " " + appVersionLabel());
        p.addRow (Icon::key, juce::Colour (0xffffcc00), "Side Key System", "sidekeysystem.com");
        p.addRow (Icon::check, juce::Colour (0xff30d158), TR ("Gratuit"), TR ("Aucune clé, aucune activation"));
    }

    // Déclaré en premier : détruit en dernier, après tous les contrôles
    OptionsUi::LookAndFeel laf;
    juce::SharedResourcePointer<OptionsUi::IconSet> icons;

    OptionsUi::Segmented oscStyleSeg { { "Tube", "Numerique", "Vintage", "Rempli" } };
    OptionsUi::Segmented oscSplitSeg { { "Superposees", "Separees" } };
    OptionsUi::ValueSlider persistSlider;   // rémanence 0..100 (Off .. 2 s)
    OptionsUi::ValueSlider oscWidthSlider;
    OptionsUi::Segmented skinSeg { { "Aucun", "Facade" } };   // habillage
    OptionsUi::Segmented designSeg { { "Classique", "Graphite", "Verre", "Flottant", "Onglets" } };   // design
    OptionsUi::Switch clipSwitch;                                                // 0 dB en rouge
    OptionsUi::Switch ultraSwitch;                                               // mode Ultra précision
    OptionsUi::Segmented densLookSeg { { "Lumineux", "Phosphore", "Thermique", "Reactif" } };   // rendu de la densité
    OptionsUi::Segmented refreshSeg { { "30 i/s", "40 i/s", "50 i/s", "60 i/s" } };   // rafraîchissement de la trace
    // Couleurs (1.0.26)
    OptionsUi::Segmented colStyleSeg { { "Tube", "Numerique", "Vintage", "Rempli" } };
    // Préréglages de couleurs (1.0.31, proposition B) : grand aperçu des
    // couleurs, flèches précédent / suivant avec nom et famille, bande de
    // vignettes (un clic applique), Supprimer pour le préréglage choisi.
    class PresetBrowser : public juce::Component
    {
    public:
        std::vector<ColourPresets::Preset> presets;
        juce::String current;                       // préréglage choisi (vide : couleurs perso)
        ColourPresets::Colours7 live {};            // couleurs affichées par l'écran
        std::function<void (const juce::String&)> onPick, onDelete;

        static constexpr int kBigH = 132, kNavH = 40, kThumbH = 26, kGap = 5, kPerRow = 7, kDelH = 30;
        static int heightFor (int n)
        {
            const int rows = juce::jmax (1, (n + kPerRow - 1) / kPerRow);
            return kBigH + kNavH + rows * (kThumbH + kGap) + 6 + kDelH;
        }
        int indexOf (const juce::String& n) const
        {
            for (size_t i = 0; i < presets.size(); ++i) if (presets[i].name == n) return (int) i;
            return -1;
        }
        static juce::String familyName (const ColourPresets::Preset& p) { return p.family.isNotEmpty() ? TR (p.family) : TR ("Mes couleurs"); }

        static void drawScope (juce::Graphics& g, juce::Rectangle<float> r, const ColourPresets::Colours7& c, bool big)
        {
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip; clip.addRoundedRectangle (r, big ? 8.f : 4.f);
            g.reduceClipRegion (clip);
            g.setColour (juce::Colour (c[0])); g.fillRect (r);
            g.setColour (juce::Colour (c[1]));
            const int nx = big ? 10 : 5, ny = big ? 8 : 4;
            for (int i = 1; i < nx; ++i) g.fillRect (std::round (r.getX() + r.getWidth() * (float) i / (float) nx), r.getY(), 1.f, r.getHeight());
            for (int j = 1; j < ny; ++j) g.fillRect (r.getX(), std::round (r.getY() + r.getHeight() * (float) j / (float) ny), r.getWidth(), 1.f);
            auto wave = [&] (juce::Colour col, float ph, float a)
            {
                juce::Path p;
                for (int x = 0; x <= (int) r.getWidth(); ++x)
                {
                    const float t = (float) x / r.getWidth() * juce::MathConstants<float>::twoPi * 2.f;
                    const float y = r.getCentreY() - (std::sin (t + ph) * a + std::sin (3.f * t + ph) * a * 0.25f) * r.getHeight() * 0.4f;
                    if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
                }
                g.setColour (col); g.strokePath (p, juce::PathStrokeType (big ? 2.f : 1.2f));
            };
            wave (juce::Colour (c[3]), 1.1f, 0.55f);   // R
            wave (juce::Colour (c[2]), 0.f, 0.8f);     // L
        }

        juce::Rectangle<float> bigArea() const   { return { 0.f, 0.f, (float) getWidth(), (float) kBigH }; }
        juce::Rectangle<float> prevArea() const  { return { 0.f, (float) kBigH + 6.f, 30.f, 30.f }; }
        juce::Rectangle<float> nextArea() const  { return { (float) getWidth() - 30.f, (float) kBigH + 6.f, 30.f, 30.f }; }
        juce::Rectangle<float> thumbArea (int i) const
        {
            const float w = ((float) getWidth() - (float) (kPerRow - 1) * kGap) / (float) kPerRow;
            const int row = i / kPerRow, col = i % kPerRow;
            return { (float) col * (w + kGap), (float) (kBigH + kNavH + row * (kThumbH + kGap)), w, (float) kThumbH };
        }
        juce::Rectangle<float> delArea() const   { return { (float) getWidth() - 100.f, (float) getHeight() - kDelH + 2.f, 100.f, (float) kDelH - 4.f }; }

        void paint (juce::Graphics& g) override
        {
            const auto th = OptionsUi::Theme::current();
            drawScope (g, bigArea(), live, true);
            // flèches
            for (auto r : { prevArea(), nextArea() })
            {
                g.setColour (th.field.contrasting (r.contains (mouse) ? 0.08f : 0.f)); g.fillEllipse (r);
                g.setColour (th.fg);
                juce::Path a; const auto c = r.getCentre(); const float d = r == prevArea() ? 1.f : -1.f;
                a.startNewSubPath (c.x + 2.5f * d, c.y - 5.f); a.lineTo (c.x - 2.5f * d, c.y); a.lineTo (c.x + 2.5f * d, c.y + 5.f);
                g.strokePath (a, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            // nom, famille, rang (survol : nom de la vignette)
            const int sel = indexOf (current), show = hover >= 0 ? hover : sel;
            auto t = juce::Rectangle<float> (36.f, (float) kBigH + 4.f, (float) getWidth() - 72.f, 34.f);
            g.setColour (th.fg); g.setFont (OptionsUi::font (14.f, 1));
            g.drawText (show >= 0 ? presets[(size_t) show].name : TR ("Couleurs perso"), t.removeFromTop (18.f), juce::Justification::centred, true);
            g.setColour (th.muted); g.setFont (OptionsUi::font (11.5f));
            g.drawText (show >= 0 ? familyName (presets[(size_t) show]) + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (show + 1) + " / " + juce::String ((int) presets.size())
                                  : TR ("Choisis une vignette ou une flèche"), t, juce::Justification::centred, true);
            // vignettes
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                const auto r = thumbArea (i);
                drawScope (g, r, presets[(size_t) i].pal, false);
                if (i == sel)        { g.setColour (th.accent); g.drawRoundedRectangle (r.expanded (1.5f), 5.f, 2.f); }
                else if (i == hover) { g.setColour (th.fg.withAlpha (0.6f)); g.drawRoundedRectangle (r.expanded (1.f), 5.f, 1.f); }
            }
            // Supprimer (préréglage choisi)
            if (sel >= 0)
            {
                const auto r = delArea();
                g.setColour (th.field.contrasting (r.contains (mouse) ? 0.06f : 0.f)); g.fillRoundedRectangle (r, 7.f);
                g.setColour (juce::Colour (0xffff453a)); g.setFont (OptionsUi::font (12.5f, 1));
                g.drawText (TR ("Supprimer"), r, juce::Justification::centred, false);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            mouse = e.position;
            int h = -1;
            for (int i = 0; i < (int) presets.size(); ++i) if (thumbArea (i).contains (mouse)) { h = i; break; }
            hover = h;
            setMouseCursor (h >= 0 || prevArea().contains (mouse) || nextArea().contains (mouse)
                            || (indexOf (current) >= 0 && delArea().contains (mouse)) ? juce::MouseCursor::PointingHandCursor
                                                                                       : juce::MouseCursor::NormalCursor);
            repaint();
        }
        void mouseExit (const juce::MouseEvent&) override { hover = -1; mouse = { -100.f, -100.f }; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto p = e.position;
            const int n = (int) presets.size();
            if (n > 0 && (prevArea().contains (p) || nextArea().contains (p)))
            {
                const int sel = indexOf (current), d = prevArea().contains (p) ? -1 : 1;
                pick (sel < 0 ? (d > 0 ? 0 : n - 1) : (sel + d + n) % n);
                return;
            }
            for (int i = 0; i < n; ++i) if (thumbArea (i).contains (p)) { pick (i); return; }
            if (indexOf (current) >= 0 && delArea().contains (p) && onDelete) onDelete (current);
        }
        // flèches du clavier quand le navigateur a le focus
        bool keyPressed (const juce::KeyPress& k) override
        {
            const int n = (int) presets.size(), sel = indexOf (current);
            if (n == 0) return false;
            if (k == juce::KeyPress::leftKey)  { pick (sel < 0 ? n - 1 : (sel - 1 + n) % n); return true; }
            if (k == juce::KeyPress::rightKey) { pick (sel < 0 ? 0 : (sel + 1) % n); return true; }
            return false;
        }

    private:
        void pick (int i)
        {
            current = presets[(size_t) i].name;
            live = presets[(size_t) i].pal;
            repaint();
            if (onPick) onPick (current);
        }
        int hover = -1;
        juce::Point<float> mouse { -100.f, -100.f };
    };
    struct PresetSaver : public juce::Component
    {
        PresetSaver()
        {
            const auto th = OptionsUi::Theme::current();
            ed.setColour (juce::TextEditor::backgroundColourId, th.field);
            ed.setColour (juce::TextEditor::textColourId, th.fg);
            ed.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            ed.setColour (juce::TextEditor::focusedOutlineColourId, th.accent);
            ed.setColour (juce::CaretComponent::caretColourId, th.fg);
            ed.setFont (OptionsUi::font (13.0f));
            ed.setJustification (juce::Justification::centredLeft);
            ed.setIndents (8, 0);
            ed.setInputRestrictions (40);
            addAndMakeVisible (ed); addAndMakeVisible (save);
        }
        void resized() override { auto b = getLocalBounds(); save.setBounds (b.removeFromRight (92)); b.removeFromRight (6); ed.setBounds (b); }
        juce::TextEditor ed;
        OptionsUi::PillButton save { "Enregistrer" };
    };
    PresetBrowser presetBrowser;
    PresetSaver presetSaver;

    static constexpr int kNumColours = 7;
    OptionsUi::ColourChip colourChips[kNumColours];   // 0 fond, 1 grille (avec transparence), 2 L, 3 R, 4 Mid, 5 Side, 6 MONO
    OptionsUi::PillButton resetColoursBtn { "Reset" };

    OptionsUi::Page pages[kNumCategories];
    juce::OwnedArray<OptionsUi::CategoryItem> categoryItems;
    OptionsUi::CloseButton closeButton;
    juce::Viewport viewport;
    int currentCategory = 0;

    juce::Rectangle<int> titleArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveOptions)
};
