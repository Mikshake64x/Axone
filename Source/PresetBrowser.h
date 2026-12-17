#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "HubSync.h"
#include "BlockBrowser.h"

//==============================================================================
// Etoiles de notation (0..5). Clic sur une etoile : note ; reclic sur la meme : 0.
namespace Stars
{
    inline juce::Path star (juce::Rectangle<float> r)
    {
        juce::Path p;
        p.addStar (r.getCentre(), 5, r.getWidth() * 0.22f, r.getWidth() * 0.5f, 0.0f);
        return p;
    }
    inline void draw (juce::Graphics& g, juce::Rectangle<float> area, int stars, int hover = 0)
    {
        const float s = juce::jmin (area.getHeight(), area.getWidth() / 5.0f);
        for (int i = 0; i < 5; ++i)
        {
            const auto r = juce::Rectangle<float> (area.getX() + (float) i * s, area.getCentreY() - s * 0.5f, s, s).reduced (s * 0.08f);
            const bool lit = i < (hover > 0 ? hover : stars);
            auto p = star (r);
            if (lit)
            {
                g.setColour (juce::Colour (0xfff0a93a).withAlpha (hover > 0 && i >= stars ? 0.6f : 1.0f));
                g.fillPath (p);
            }
            else
            {
                g.setColour (Soft::muted.withAlpha (hover > 0 ? 0.8f : 0.45f));
                g.strokePath (p, juce::PathStrokeType (1.2f));
            }
        }
    }
    // etoile visee (1..5) ou 0 : memes cases que le dessin (area = zone dessinee),
    // avec une marge de clic en hauteur et un peu a gauche / a droite
    inline int hit (juce::Rectangle<float> area, juce::Point<float> p)
    {
        const float s = juce::jmin (area.getHeight(), area.getWidth() / 5.0f);
        const auto row = juce::Rectangle<float> (area.getX(), area.getCentreY() - s * 0.5f, s * 5.0f, s);
        if (! row.expanded (4.0f, 8.0f).contains (p)) return 0;
        return juce::jlimit (1, 5, 1 + (int) std::floor ((p.x - row.getX()) / s));
    }
}

// Etoiles du preset charge (barre du haut)
class StarBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StarBar (AxoneProcessor& p) : proc (p) { setTooltip (TR (U8 ("Note du pr\xc3\xa9r\xc3\xa9glage charg\xc3\xa9 (reclic sur la m\xc3\xaame \xc3\xa9toile : aucune)"))); }
    std::function<void()> onChanged;
    void paint (juce::Graphics& g) override
    {
        if (! proc.presetFile.existsAsFile()) { setAlpha (0.35f); } else setAlpha (1.0f);
        Stars::draw (g, area(), AxoneProcessor::presetRating (proc.presetFile), hover);
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = Stars::hit (area(), e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = 0; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! proc.presetFile.existsAsFile()) return;
        const int h = Stars::hit (area(), e.position);
        if (h == 0) return;
        AxoneProcessor::setPresetRating (proc.presetFile, h == AxoneProcessor::presetRating (proc.presetFile) ? 0 : h);
        repaint();
        if (onChanged) onChanged();
    }
private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (2.0f, 6.0f); }
    AxoneProcessor& proc;
    int hover = 0;
};

//==============================================================================
// 1.1.82 : confirmation au dessin des panneaux Axone (bulle, creux), a la place de l'AlertWindow de JUCE.
class ConfirmPanel : public juce::Component
{
public:
    ConfirmPanel (const juce::String& titleText, const juce::String& messageText, const juce::String& okText, const juce::String& cancelText)
        : title (titleText), message (messageText)
    {
        ok.setButtonText (okText);
        cancel.setButtonText (cancelText);
        ok.setColour (juce::TextButton::textColourOffId, Soft::saveRed());
        ok.onClick = [this] { auto cb = onOk; close(); if (cb) cb(); };
        cancel.onClick = [this] { close(); };
        for (auto* b : { &cancel, &ok }) addAndMakeVisible (b);
        setWantsKeyboardFocus (true);
        setSize (380, 176);
    }
    ~ConfirmPanel() override { setLookAndFeel (nullptr); }
    std::function<void()> onOk;
    void parentHierarchyChanged() override
    {
        if (isShowing()) juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ConfirmPanel> (this)] { if (safe != nullptr) safe->grabKeyboardFocus(); });
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::returnKey) { ok.triggerClick(); return true; }
        if (k == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (16.0f, true));
        g.drawText (title, 16, 12, getWidth() - 32, 26, juce::Justification::centredLeft);
        Soft::inset (g, juce::Rectangle<float> (16.0f, 46.0f, (float) getWidth() - 32.0f, 60.0f), 14.0f, 3);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (14.0f));
        g.drawFittedText (message, 28, 50, getWidth() - 56, 52, juce::Justification::centredLeft, 3);
    }
    void resized() override
    {
        const int w = (getWidth() - 32 - 8) / 2;
        cancel.setBounds (16, 126, w, 36);
        ok.setBounds (24 + w, 126, w, 36);
    }
private:
    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    juce::String title, message;
    juce::TextButton cancel, ok;
};

//==============================================================================
// Navigateur de preregalges par theme : themes a gauche, tableau a droite.
// En-tetes cliquables (Nom, Theme, Auteur, Etoiles, Date) : clic = classer,
// reclic = inverser. Clic sur une ligne = ecouter, double-clic = charger et
// fermer, clic sur les etoiles = noter.
// Petit panneau "un nom" (nouvelle section) : meme dessin que les panneaux de modulation.
class NamePanel : public juce::Component
{
public:
    NamePanel (const juce::String& titleText, const juce::String& hint, const juce::String& okText) : title (titleText)
    {
        name.setFont (Soft::font (16.0f, true));
        name.setIndents (12, 0);
        name.setJustification (juce::Justification::centredLeft);
        name.setInputRestrictions (24);
        name.setTextToShowWhenEmpty (hint, Soft::muted);
        name.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::textColourId, Soft::ink);
        name.onReturnKey = [this] { accept(); };
        name.onEscapeKey = [this] { close(); };
        addAndMakeVisible (name);
        cancel.onClick = [this] { close(); };
        ok.setButtonText (okText);
        ok.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        ok.onClick = [this] { accept(); };
        for (auto* b : { &cancel, &ok }) addAndMakeVisible (b);
        setSize (360, 168);
    }
    ~NamePanel() override { setLookAndFeel (nullptr); }
    void setInitialText (const juce::String& t) { name.setText (t, false); name.selectAll(); }   // 1.1.62 : Studio de tables
    std::function<bool (const juce::String&)> onOk;   // faux : nom refuse (deja pris, vide)
    void parentHierarchyChanged() override
    {
        if (isShowing()) juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<NamePanel> (this)] { if (safe != nullptr) safe->name.grabKeyboardFocus(); });
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (16.0f, true));
        g.drawText (title, 16, 12, getWidth() - 32, 26, juce::Justification::centredLeft);
        Soft::inset (g, juce::Rectangle<float> (16.0f, 46.0f, (float) getWidth() - 32.0f, 44.0f), 14.0f, 3);
        if (refused)
        {
            g.setColour (Soft::coral);
            g.setFont (Soft::font (12.5f, true));
            g.drawText (TR (U8 ("Ce nom est vide ou d\xc3\xa9j\xc3\xa0 pris.")), 16, 94, getWidth() - 32, 16, juce::Justification::centredLeft);
        }
    }
    void resized() override
    {
        name.setBounds (22, 50, getWidth() - 44, 36);
        const int w = (getWidth() - 32 - 8) / 2;
        cancel.setBounds (16, 118, w, 36);
        ok.setBounds (24 + w, 118, w, 36);
    }
private:
    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    void accept()
    {
        if (onOk && onOk (name.getText())) close();
        else { refused = true; repaint(); name.grabKeyboardFocus(); }
    }
    juce::String title;
    juce::TextEditor name;
    juce::TextButton cancel { TR ("Annuler") }, ok;
    bool refused = false;
};

class PresetBrowser : public juce::Component
{
    // champ de recherche : fleches / Entree / Echap pilotent la liste
    struct SearchBox : public juce::TextEditor
    {
        std::function<bool (const juce::KeyPress&)> onKey;
        bool keyPressed (const juce::KeyPress& k) override { if (onKey && onKey (k)) return true; return juce::TextEditor::keyPressed (k); }
    };
public:
    static juce::Colour categoryColour (const juce::String& c)
    {
        static const std::map<juce::String, juce::uint32> m {
            { "Bass", 0xffd6456a }, { "Pluck", 0xffc27a00 }, { "Pad", 0xff4f46e5 }, { "Synth", 0xff0e8c83 }, { "Lead", 0xffa23bc9 },
            { "Drone", 0xff1c7ed6 }, { "Keys", 0xff2f9e44 }, { "FX", 0xff6e7480 }, { "Arp", 0xffe8590c }, { "Hub", 0xff8fa61f }, { "Init", 0xff7c8799 } };
        auto it = m.find (c);
        return it != m.end() ? juce::Colour (it->second) : Soft::muted;
    }

    explicit PresetBrowser (AxoneProcessor& p) : proc (p)
    {
        // sections : celles d'usine, celles de l'utilisateur (+ Section, clic droit : supprimer), sans section
        addSectionBtn.onClick = [this] { askNewSection(); };
        addAndMakeVisible (addSectionBtn);
        header.owner = this;
        addAndMakeVisible (header);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&list, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        list.owner = this;
        info.owner = this;
        info.setup();
        addAndMakeVisible (info);
        for (auto* b : { &delBtn, &folderBtn, &closeBtn, &importBtn, &saveBtn }) addAndMakeVisible (b);
        // 1.1.31 : enregistrer le son en cours, importer des .axpreset (copies dans le dossier des sons)
        saveBtn.onClick = [this] { if (onSave) onSave (&saveBtn); };
        // 1.1.73 : envoyer le son choisi a Side Key System (tout le monde, voir HubSync.h)
        addAndMakeVisible (sendBtn);
        sendBtn.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        sendBtn.onClick = [this] { if (onSend) onSend (&sendBtn); };
        importBtn.onClick = [this] { importPresets(); };
        {   // 1.1.75 : Sauvegarder en rouge, les autres comme l'en-tete
            saveBtn.getProperties().set ("hdr", 2);
            for (auto* b : { &importBtn, &sendBtn, &folderBtn, &closeBtn, &delBtn }) b->getProperties().set ("hdr", 1);
            delBtn.getProperties().set ("hdrInk", (juce::int64) Soft::saveRed().getARGB());
        }
        search.setTextToShowWhenEmpty (TR (U8 ("Chercher un son\xe2\x80\xa6 (nom, th\xc3\xa8me ou auteur)")), Soft::muted);
        search.setFont (Soft::font (16.0f));
        search.setIndents (34, 0);
        search.setJustification (juce::Justification::centredLeft);   // texte centre en hauteur (loupe, croix)
        search.onTextChange = [this] { refresh(); };
        search.onKey = [this] (const juce::KeyPress& k) { return handleKey (k); };
        addAndMakeVisible (search);
        clearBtn.onClick = [this] { search.clear(); refresh(); search.grabKeyboardFocus(); };
        clearBtn.setTooltip (TR ("Effacer la recherche"));
        addAndMakeVisible (clearBtn);
        viewport.setWantsKeyboardFocus (false);
        list.setWantsKeyboardFocus (false);
        list.setTooltip (TR (U8 ("clic : \xc3\xa9" "couter \xc2\xb7 double-clic ou Entr\xc3\xa9" "e : charger et fermer \xc2\xb7 \xe2\x86\x91 \xe2\x86\x93 : son pr\xc3\xa9" "c\xc3\xa9" "dent / suivant \xc2\xb7 clic sur les \xc3\xa9toiles : noter")));
        delBtn.onClick = [this] { deleteSelected(); };
        folderBtn.onClick = [] { AxoneProcessor::presetRoot().startAsProcess(); };
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        // 1.1.85 : Sons / Blocs ; le bouton enfonce est le mode actif
        for (auto* b : { &modeSons, &modeBlocs }) { b->setClickingTogglesState (false); addAndMakeVisible (b); }
        modeSons.setToggleState (true, juce::dontSendNotification);
        modeSons.onClick = [this] { setBlocksMode (false); };
        modeBlocs.onClick = [this] { setBlocksMode (true); };
        addChildComponent (blocks);
        blocks.onLoaded = [this] { if (onLoaded) onLoaded(); };
        if (juce::SystemStats::getEnvironmentVariable ("AXONE_BLOCKS", {}).isNotEmpty())   // capture d'ecran (tests)
        {
            if (proc.blockList().empty()) proc.saveBlock ("Filtres sales + LFO", AxoneProcessor::kBlkFilters | AxoneProcessor::kBlkEnvs | AxoneProcessor::kBlkLfos | AxoneProcessor::kBlkMods);
            blocks.reload();
            setBlocksMode (true);
        }
        setWantsKeyboardFocus (true);
        addMouseListener (this, true);   // 1.1.82 : voir takeKeys()
        // 1.1.71 : l'ecran cache derriere continue de s'animer ; sans ca, toute la page (87 lignes de
        // texte) etait repeinte 30 fois par seconde. Gardee en image : repeinte seulement au besoin.
        setBufferedToImage (true);
    }

    std::function<void()> onClose, onLoaded;
    std::function<void (juce::Component*)> onSave;   // ouvre le panneau Enregistrer sous ce bouton
    std::function<void (juce::Component*)> onSend;   // 1.1.72 : ouvre le panneau Envoyer au Hub

    void focusSearch() { search.grabKeyboardFocus(); }
    void importFiles() { importPresets(); }   // aussi depuis le menu des themes de l'en-tete

    void refresh()
    {
        rebuildSections();
        items = proc.presetList();
        sendBtn.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        // recherche : nom ou theme, sans tenir compte des majuscules ni des accents
        const auto q = fold (search.getText().trim());
        if (q.isNotEmpty())
        {
            std::vector<AxoneProcessor::PresetInfo> kept;
            for (auto& it : items)
                if (fold (it.name).contains (q) || fold (it.category).contains (q) || fold (it.author).contains (q)) kept.push_back (it);
            items.swap (kept);
        }
        clearBtn.setVisible (search.getText().isNotEmpty() && ! blocksMode);
        // champ transparent : le creux et la loupe dessines derriere restent visibles (theme clair / sombre)
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent.withAlpha (0.5f));
        search.setColour (juce::TextEditor::textColourId, Soft::ink);
        search.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
        search.setColour (juce::CaretComponent::caretColourId, Soft::accent);
        search.setTextToShowWhenEmpty (TR (U8 ("Chercher un son\xe2\x80\xa6 (nom, th\xc3\xa8me ou auteur)")), Soft::muted);
        for (auto* b : catBtns)
            b->setToggleState (b->filter == proc.presetFilter, juce::dontSendNotification);
        selected = -1;
        for (int i = 0; i < (int) items.size(); ++i)
            if (items[(size_t) i].file == proc.presetFile) selected = i;
        list.setSize (juce::jmax (10, viewport.getWidth() - viewport.getScrollBarThickness()), juce::jmax (10, (int) items.size() * kRow + 8));
        delBtn.setEnabled (selected >= 0 && ! items[(size_t) selected].factory);
        info.update();
        header.repaint();
        list.repaint();
        if (blocksMode) hideSonsParts();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (12.0f);
        juce::Path p; p.addRoundedRectangle (r, 24.0f);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.6f : 0.28f), 30, { 0, 10 }), p);
        g.setColour (Soft::bg);
        g.fillPath (p);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (25.0f, true));
        g.drawText (TR (U8 ("Pr\xc3\xa9r\xc3\xa9glages")), 40, 28, 300, 32, juce::Justification::centredLeft);
        // champ de recherche en creux, loupe, nombre de sons trouves
        if (blocksMode)
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (15.0f, true));
            const int n = blocks.count();
            g.drawText (juce::String (n) + (n > 1 ? TR (" blocs") : TR (" bloc")), 232, 30, 160, 30, juce::Justification::centredLeft);
            return;
        }
        Soft::inset (g, search.getBounds().toFloat().expanded (2.0f), 16.0f, 3);
        {
            const auto sb = search.getBounds().toFloat();
            const juce::Point<float> c (sb.getX() + 18.0f, sb.getCentreY() - 1.0f);
            g.setColour (Soft::muted);
            g.drawEllipse (c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f, 2.0f);
            g.drawLine (c.x + 4.5f, c.y + 4.5f, c.x + 9.0f, c.y + 9.0f, 2.2f);
        }
        g.setColour (Soft::muted);
        g.setFont (Soft::font (15.0f, true));
        g.drawText (juce::String ((int) items.size()) + ((int) items.size() > 1 ? TR (" sons") : TR (" son")),
                    search.getRight() + 12, 30, 110, 30, juce::Justification::centredLeft);
        Soft::inset (g, viewport.getBounds().getUnion (header.getBounds()).toFloat().expanded (4.0f), 14.0f, 4);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (32);
        r.removeFromTop (44);
        auto bottom = r.removeFromBottom (48);
        closeBtn.setBounds (bottom.removeFromRight (124));
        bottom.removeFromRight (10);
        folderBtn.setBounds (bottom.removeFromRight (200));
        bottom.removeFromRight (10);
        delBtn.setBounds (bottom.removeFromRight (140));
        importBtn.setBounds (bottom.removeFromLeft (130));
        bottom.removeFromLeft (10);
        saveBtn.setBounds (bottom.removeFromLeft (150));
        sendBtn.setBounds (bottom.withTrimmedLeft (10).withTrimmedRight (10).removeFromLeft (150));
        r.removeFromBottom (12);
        blocks.setBounds (r);
        modeBlocs.setBounds (getWidth() - 32 - 104, 28, 104, 34);
        modeSons.setBounds (modeBlocs.getX() - 8 - 104, 28, 104, 34);
        auto left = r.removeFromLeft (150);
        layoutSections (left);
        r.removeFromLeft (16);
        info.setBounds (r.removeFromBottom (112));   // 1.1.48 : fiche du son (auteur, site, note)
        r.removeFromBottom (14);
        r = r.reduced (4);
        search.setBounds (232, 28, juce::jmin (440, getWidth() - 400), 34);
        clearBtn.setBounds (search.getRight() - 32, search.getY() + 3, 28, 28);
        header.setBounds (r.removeFromTop (36));
        viewport.setBounds (r);
        refresh();
    }

    bool keyPressed (const juce::KeyPress& k) override { return handleKey (k); }

    // 1.1.82 : la page ne prend pas le clavier a l'ouverture (Ableton garde le clavier MIDI, 1.1.64),
    // mais des que la souris est dessus ou qu'on clique, les fleches haut / bas parcourent les sons
    void mouseEnter (const juce::MouseEvent&) override { takeKeys(); }
    void mouseMove (const juce::MouseEvent&) override { takeKeys(); }
    void mouseDown (const juce::MouseEvent&) override { takeKeys(); }
    void takeKeys()
    {
        if (isShowing() && ! hasKeyboardFocus (true)) grabKeyboardFocus();
    }

    // fleches : son precedent / suivant (charge tout de suite) ; Entree : charger et
    // fermer ; Echap : vider la recherche, puis fermer
    bool handleKey (const juce::KeyPress& k)
    {
        if (blocksMode)   // 1.1.85 : onglet Blocs : seule la touche Echap agit (fermer)
        {
            if (k == juce::KeyPress::escapeKey && onClose) { onClose(); return true; }
            return false;
        }
        if (k == juce::KeyPress::upKey || k == juce::KeyPress::downKey)
        {
            if (items.empty()) return true;
            const int n = (int) items.size();
            int i = selected < 0 ? (k == juce::KeyPress::downKey ? 0 : n - 1)
                                 : juce::jlimit (0, n - 1, selected + (k == juce::KeyPress::downKey ? 1 : -1));
            select (i);
            return true;
        }
        if (k == juce::KeyPress::returnKey)
        {
            if (selected < 0 && ! items.empty()) select (0);
            if (onClose) onClose();
            return true;
        }
        if (k == juce::KeyPress::escapeKey)
        {
            if (search.getText().isNotEmpty()) { search.clear(); refresh(); }
            else if (onClose) onClose();
            return true;
        }
        return false;
    }

private:
    static constexpr int kRow = 46;

    // colonnes : x et largeur dans une ligne de largeur w
    struct Cols { juce::Rectangle<int> theme, name, author, stars, date; };
    static Cols columns (int w, int y, int h)
    {
        Cols c;
        int x = 10;
        c.theme = { x, y, 96, h };  x += 102;
        const int right = w - 8;
        c.date = { right - 112, y, 112, h };
        c.stars = { c.date.getX() - 146, y, 138, h };
        c.author = { c.stars.getX() - 176, y, 168, h };   // 1.1.48 : vrais noms d'auteur
        c.name = { x, y, c.author.getX() - 6 - x, h };
        return c;
    }

    struct Header : public juce::Component
    {
        PresetBrowser* owner = nullptr;
        juce::Rectangle<int> cell (int col) const
        {
            const auto c = columns (getWidth() - owner->viewport.getScrollBarThickness(), 0, getHeight());
            const juce::Rectangle<int> r[] { c.name, c.theme, c.author, c.stars, c.date };
            return r[col];
        }
        void paint (juce::Graphics& g) override
        {
            static const char* names[] { "Nom", "\x54\x68\xc3\xa8me", "Auteur", "\xc3\x89toiles", "Date" };
            for (int i = 0; i < 5; ++i)
            {
                const auto r = cell (i);
                const bool on = owner->proc.presetSortCol == i;
                if (hover == i) { g.setColour (Soft::bg.withAlpha (0.8f)); g.fillRoundedRectangle (r.toFloat().expanded (4.0f, -2.0f), 8.0f); }
                g.setColour (on ? Soft::accent : Soft::muted);
                g.setFont (Soft::font (15.5f, true));
                juce::String t = TR (U8 (names[i]));
                g.drawText (t, r, juce::Justification::centredLeft);
                if (on)
                {
                    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), t);
                    const float ax = (float) r.getX() + tw + 10.0f, ay = (float) r.getCentreY();
                    juce::Path a;
                    if (owner->proc.presetSortDesc) a.addTriangle (ax - 5.0f, ay - 3.0f, ax + 5.0f, ay - 3.0f, ax, ay + 4.0f);
                    else                            a.addTriangle (ax - 5.0f, ay + 3.0f, ax + 5.0f, ay + 3.0f, ax, ay - 4.0f);
                    g.fillPath (a);
                }
            }
            g.setColour (Soft::track);
            g.fillRect (6, getHeight() - 1, getWidth() - 12, 1);
        }
        int colAt (juce::Point<int> p) const { for (int i = 0; i < 5; ++i) if (cell (i).expanded (4, 0).contains (p)) return i; return -1; }
        void mouseMove (const juce::MouseEvent& e) override { const int h = colAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
        void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            const int c = colAt (e.getPosition());
            if (c < 0) return;
            auto& p = owner->proc;
            if (p.presetSortCol == c) p.presetSortDesc = ! p.presetSortDesc;
            else { p.presetSortCol = c; p.presetSortDesc = false; }
            owner->refresh();
        }
        int hover = -1;
    };

    struct List : public juce::Component, public juce::SettableTooltipClient
    {
        PresetBrowser* owner = nullptr;
        void paint (juce::Graphics& g) override
        {
            auto& it = owner->items;
            for (int i = 0; i < (int) it.size(); ++i)
            {
                const int y = 4 + i * kRow;
                auto r = juce::Rectangle<int> (4, y, getWidth() - 8, kRow - 4);
                if (! g.clipRegionIntersects (r.expanded (0, 4))) continue;   // 1.1.71 : seulement les lignes visibles
                const auto& p = it[(size_t) i];
                const bool cur = p.file == owner->proc.presetFile;
                if (i == owner->selected)
                {
                    g.setColour (Soft::bg);
                    g.fillRoundedRectangle (r.toFloat(), 9.0f);
                }
                const auto c = columns (getWidth(), y, kRow - 4);
                g.setColour (categoryColour (p.category));
                g.setFont (Soft::font (14.0f, true));
                g.drawText (p.category.toUpperCase(), c.theme, juce::Justification::centredLeft);
                g.setColour (cur ? Soft::accent : Soft::ink);
                g.setFont (Soft::font (18.0f, true));
                const bool hasNote = p.note.isNotEmpty();
                const auto nameR = hasNote ? c.name.withTrimmedRight (54) : c.name;
                g.drawText (p.name, nameR, juce::Justification::centredLeft, true);
                if (hasNote)   // 1.1.48 : ce son a une note
                {
                    const float tw = juce::jmin ((float) nameR.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), p.name));
                    const juce::Rectangle<float> tag ((float) nameR.getX() + tw + 8.0f, (float) c.name.getCentreY() - 8.0f, 42.0f, 16.0f);
                    g.setColour (Soft::accent);
                    g.drawRoundedRectangle (tag.reduced (0.75f), 5.0f, 1.5f);
                    g.setFont (Soft::font (10.5f, true));
                    g.drawText ("NOTE", tag, juce::Justification::centred);
                }
                g.setColour (Soft::muted);
                g.setFont (Soft::font (15.0f));
                g.drawFittedText (p.author.isNotEmpty() ? p.author : p.factory ? juce::String (TR ("Usine")) : juce::String (TR ("Utilisateur")),
                                  c.author, juce::Justification::centredLeft, 1, 0.8f);
                Stars::draw (g, starArea (c), p.stars, hoverRow == i ? hoverStar : 0);
                g.setColour (Soft::muted);
                g.setFont (Soft::mono (14.0f));
                if (! p.factory) g.drawText (p.date.formatted ("%d/%m/%Y"), c.date, juce::Justification::centredLeft);
            }
        }
        static juce::Rectangle<float> starArea (const Cols& c) { return c.stars.toFloat().reduced (0.0f, 9.0f); }
        int rowAt (int y) const { return (y - 4) / kRow; }
        int starAt (int row, juce::Point<float> pos) const
        {
            const auto c = columns (getWidth(), 4 + row * kRow, kRow - 4);
            return Stars::hit (starArea (c), pos);
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int row = rowAt (e.y);
            const int s = (row >= 0 && row < (int) owner->items.size()) ? starAt (row, e.position) : 0;
            if (row != hoverRow || s != hoverStar) { hoverRow = row; hoverStar = s; repaint(); }
        }
        void mouseExit (const juce::MouseEvent&) override { hoverRow = -1; hoverStar = 0; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            const int i = rowAt (e.y);
            if (i < 0 || i >= (int) owner->items.size()) return;
            auto& item = owner->items[(size_t) i];
            if (const int s = starAt (i, e.position); s > 0)
            {
                // noter sans charger le son
                item.stars = s == item.stars ? 0 : s;
                AxoneProcessor::setPresetRating (item.file, item.stars);
                ratedClick = true;
                if (owner->proc.presetSortCol == 3) owner->refresh(); else repaint();
                if (owner->onLoaded) owner->onLoaded();
                return;
            }
            ratedClick = false;
            owner->selected = i;
            owner->delBtn.setEnabled (! item.factory);
            repaint();
            owner->proc.loadPresetSmooth (item.file, [safe = juce::Component::SafePointer<PresetBrowser> (owner)]   // 1.1.75 : sans clic
            {
                if (safe == nullptr) return;
                if (safe->onLoaded) safe->onLoaded();
                safe->info.update();
                safe->list.repaint();
            });
        }
        void mouseDoubleClick (const juce::MouseEvent&) override { if (! ratedClick && owner->onClose) owner->onClose(); }
        int hoverRow = -1, hoverStar = 0;
        bool ratedClick = false;
    };

    // 1.1.48 : fiche du son choisi sous la liste : nom, auteur, site (clic : navigateur web), note
    struct InfoStrip : public juce::Component
    {
        PresetBrowser* owner = nullptr;
        juce::Rectangle<float> siteHit;
        juce::String siteUrl;
        // 1.1.58 : auteur et site modifiables pour les sons de l'utilisateur (pas l'usine)
        juce::TextButton editBtn;
        juce::TextEditor authorEd, siteEd;
        bool editing = false;
        juce::File editFile;

        const AxoneProcessor::PresetInfo* current() const
        {
            return owner->selected >= 0 && owner->selected < (int) owner->items.size() ? &owner->items[(size_t) owner->selected] : nullptr;
        }
        void setup()
        {
            editBtn.setButtonText (TR ("Modifier"));
            editBtn.onClick = [this] { if (editing) commit(); else startEdit(); };
            addChildComponent (editBtn);
            for (auto* e : { &authorEd, &siteEd })
            {
                addChildComponent (*e);
                e->setFont (Soft::font (14.0f));
                e->setColour (juce::TextEditor::backgroundColourId, Soft::bg.darker (0.04f));
                e->setColour (juce::TextEditor::outlineColourId, Soft::track);
                e->setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent);
                e->setColour (juce::TextEditor::textColourId, Soft::ink);
                e->onReturnKey = [this] { commit(); };
                e->onEscapeKey = [this] { endEdit(); };
            }
            authorEd.setTextToShowWhenEmpty (TR ("ton nom"), Soft::muted);
            siteEd.setTextToShowWhenEmpty (TR ("ton site"), Soft::muted);
        }
        // selection changee : bouton visible pour un son de l'utilisateur, edition abandonnee
        void update()
        {
            if (editing) endEdit();
            const auto* p = current();
            editBtn.setVisible (p != nullptr && ! p->factory);
            repaint();
        }
        void startEdit()
        {
            const auto* p = current();
            if (p == nullptr || p->factory) return;
            editFile = p->file;
            authorEd.setText (p->author, false);
            siteEd.setText (p->site, false);
            for (auto* e : { &authorEd, &siteEd }) { e->applyColourToAllText (Soft::ink); e->setVisible (true); }
            editing = true;
            editBtn.setButtonText ("OK");
            authorEd.grabKeyboardFocus();
            repaint();
        }
        void commit()
        {
            if (! editing) return;
            const auto a = authorEd.getText().trim(), st = siteEd.getText().trim();
            if (AxoneProcessor::setPresetAuthor (editFile, a, st))
            {
                for (auto& it : owner->items) if (it.file == editFile) { it.author = a; it.site = st; }
                if (owner->proc.presetFile == editFile) { owner->proc.presetAuthor = a; owner->proc.presetSite = st; }
            }
            endEdit();
            owner->list.repaint();
        }
        void endEdit()
        {
            editing = false;
            for (auto* e : { &authorEd, &siteEd }) e->setVisible (false);
            editBtn.setButtonText (TR ("Modifier"));
            repaint();
        }
        void resized() override
        {
            auto r = getLocalBounds().toFloat().reduced (16.0f, 10.0f);
            auto left = r.removeFromLeft (juce::jmin (320.0f, r.getWidth() * 0.4f));
            const auto label = left.removeFromTop (16.0f);
            editBtn.setBounds (juce::Rectangle<float> (label.getRight() - 78.0f, label.getY() - 3.0f, 78.0f, 22.0f).toNearestInt());
            left.removeFromTop (28.0f);
            authorEd.setBounds (left.removeFromTop (22.0f).withTrimmedLeft (34.0f).reduced (0.0f, 1.0f).toNearestInt());
            siteEd.setBounds (left.removeFromTop (22.0f).reduced (0.0f, 1.0f).toNearestInt());
        }
        void paint (juce::Graphics& g) override
        {
            siteHit = {};
            const AxoneProcessor::PresetInfo* p = current();
            auto r = getLocalBounds().toFloat();
            Soft::raised (g, r.reduced (7.0f), 14.0f, 3);
            r = r.reduced (16.0f, 10.0f);
            auto left = r.removeFromLeft (juce::jmin (320.0f, r.getWidth() * 0.4f));
            g.setColour (Soft::muted);
            g.setFont (Soft::font (11.5f, true));
            g.drawText (TR ("FICHE DU SON"), left.removeFromTop (16.0f), juce::Justification::centredLeft);
            if (p == nullptr)
            {
                g.setFont (Soft::font (14.0f));
                g.drawText (TR (U8 ("Choisis un son pour voir sa fiche.")), left.removeFromTop (28.0f), juce::Justification::centredLeft);
                return;
            }
            {
                auto row = left.removeFromTop (28.0f);
                g.setColour (PresetBrowser::categoryColour (p->category));
                g.fillEllipse (row.removeFromLeft (12.0f).withSizeKeepingCentre (11.0f, 11.0f));
                row.removeFromLeft (8.0f);
                g.setColour (Soft::ink);
                g.setFont (Soft::font (19.0f, true));
                g.drawFittedText (p->name, row.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            }
            {
                auto row = left.removeFromTop (22.0f);
                g.setColour (Soft::muted);
                g.setFont (Soft::font (14.0f));
                const juce::String par (TR ("par "));
                g.drawText (par, row, juce::Justification::centredLeft);
                const float pw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), par);
                g.setColour (Soft::ink);
                g.setFont (Soft::font (14.0f, true));
                if (! editing)
                    g.drawFittedText (p->author.isNotEmpty() ? p->author : U8 ("\xe2\x80\x94"), row.withTrimmedLeft (pw).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            }
            if (p->site.isNotEmpty() && ! editing)
            {
                auto row = left.removeFromTop (22.0f);
                g.setColour (Soft::accent);
                g.setFont (Soft::font (14.0f, true));
                const auto txt = p->site + U8 (" \xe2\x86\x97");
                const float w = juce::jmin (row.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), txt));
                g.drawText (txt, row, juce::Justification::centredLeft, true);
                g.fillRect (row.getX(), row.getCentreY() + 8.0f, w - 14.0f, 1.0f);   // souligne
                siteHit = row.withWidth (w);
                siteUrl = p->site;
            }
            // note dans un creux
            auto well = r.withTrimmedLeft (14.0f);
            Soft::inset (g, well, 12.0f, 3);
            well = well.reduced (14.0f, 8.0f);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (11.5f, true));
            g.drawText ("NOTE", well.removeFromTop (16.0f), juce::Justification::centredLeft);
            g.setColour (p->note.isNotEmpty() ? Soft::ink : Soft::muted);
            g.setFont (Soft::font (14.5f));
            g.drawFittedText (p->note.isNotEmpty() ? p->note : TR (U8 ("Pas de note pour ce son.")), well.toNearestInt(),
                              juce::Justification::topLeft, 4, 0.9f);
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (siteHit.contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (siteHit.contains (e.position) && siteUrl.isNotEmpty()) openSite (siteUrl);
        }
    };

public:
    // ouvre un site dans le navigateur web (ajoute https:// s'il manque)
    static void openSite (juce::String site)
    {
        site = site.trim();
        if (site.isEmpty()) return;
        if (! site.containsIgnoreCase ("://")) site = "https://" + site;
        juce::URL (site).launchInDefaultBrowser();
    }
private:

    void select (int i)
    {
        if (i < 0 || i >= (int) items.size()) return;
        selected = i;
        proc.loadPresetSmooth (items[(size_t) i].file, [safe = juce::Component::SafePointer<PresetBrowser> (this)]   // 1.1.75 : sans clic
        {
            if (safe == nullptr) return;
            if (safe->onLoaded) safe->onLoaded();
            safe->info.update();
            safe->list.repaint();
        });
        delBtn.setEnabled (! items[(size_t) i].factory);
        const int y = 4 + i * kRow, vh = viewport.getViewHeight(), vy = viewport.getViewPositionY();
        if (y < vy) viewport.setViewPosition (0, y - 4);
        else if (y + kRow > vy + vh) viewport.setViewPosition (0, y + kRow - vh + 4);
        if (onLoaded) onLoaded();
        list.repaint();
        info.update();
    }

    static juce::String fold (const juce::String& s)
    {
        return s.toLowerCase()
                .replaceCharacters (U8 ("\xc3\xa9\xc3\xa8\xc3\xaa\xc3\xab\xc3\xa0\xc3\xa2\xc3\xa4\xc3\xae\xc3\xaf\xc3\xb4\xc3\xb6\xc3\xb9\xc3\xbb\xc3\xbc\xc3\xa7"),
                                    "eeeeaaaiioouuuc");
    }

    // bouton d'une section : clic = filtrer ; clic droit sur une section de l'utilisateur = la supprimer
    struct SectionButton : public juce::TextButton
    {
        SectionButton (const juce::String& text, const juce::String& f) : juce::TextButton (text), filter (f) { setClickingTogglesState (false); }
        juce::String filter;
        std::function<void()> onRightClick;
        // 1.1.75 : chaque section porte sa couleur : barre + teinte, la choisie en couleur pleine
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            const float rad = juce::jmin (12.0f, r.getHeight() * 0.5f);
            const auto col = filter.isEmpty() ? Soft::accent
                           : AxoneProcessor::isUserSection (filter) ? Soft::accentDk : PresetBrowser::categoryColour (filter);
            const bool on = getToggleState();
            if (on)
            {
                juce::Path p; p.addRoundedRectangle (r, rad);
                FastShadow::draw (g, juce::DropShadow (col.withAlpha (0.45f), 8, { 0, 2 }), p);
                g.setGradientFill (juce::ColourGradient (col.brighter (0.10f), r.getX(), r.getY(), col.darker (0.22f), r.getX(), r.getBottom(), false));
                g.fillPath (p);
                g.setColour (juce::Colours::white);
            }
            else
            {
                getLookAndFeel().drawButtonBackground (g, *this, {}, over, down);
                g.setColour (col.withAlpha (Soft::dark ? 0.16f : 0.10f));
                g.fillRoundedRectangle (r, rad);
                g.setColour (col);
                g.fillRoundedRectangle (r.getX() + 7.0f, r.getY() + 8.0f, 4.0f, r.getHeight() - 16.0f, 2.0f);
                g.setColour (Soft::ink);
            }
            g.setFont (Soft::font (14.0f, true));
            g.drawText (getButtonText(), r.toNearestInt(), juce::Justification::centred, false);
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
            juce::TextButton::mouseDown (e);
        }
    };

    void rebuildSections()
    {
        const auto sections = AxoneProcessor::presetSections();
        bool loose = false;   // des sons sans section ?
        for (auto& f : AxoneProcessor::presetRoot().findChildFiles (juce::File::findFiles, false, "*.axpreset")) { juce::ignoreUnused (f); loose = true; break; }
        const auto key = sections.joinIntoString ("|") + (loose ? "|-" : "");
        if (key == sectionsKey) return;
        sectionsKey = key;
        // le filtre d'une section supprimee : retour a Tous
        if (proc.presetFilter.isNotEmpty() && ! sections.contains (proc.presetFilter) && ! (loose && proc.presetFilter == AxoneProcessor::kNoSection))
            proc.presetFilter = {};
        catBtns.clear();
        auto add = [this] (const juce::String& text, const juce::String& filter)
        {
            auto* b = catBtns.add (new SectionButton (text == "Usine" ? TR ("Usine") : text, filter));
            b->onClick = [this, filter] { proc.presetFilter = filter; refresh(); if (onLoaded) onLoaded(); };
            if (AxoneProcessor::isUserSection (filter))
            {
                b->setColour (juce::TextButton::textColourOffId, Soft::accentDk);
                b->onRightClick = [this, filter] { askDeleteSection (filter); };
            }
            addAndMakeVisible (b);
        };
        add (TR ("Tous"), {});
        for (auto& c : sections) add (c, c);
        if (loose) add (TR ("Sans section"), AxoneProcessor::kNoSection);
        if (! getLocalBounds().isEmpty()) resized();
    }

    void layoutSections (juce::Rectangle<int> left)
    {
        const int n = catBtns.size() + 1;   // + bouton "+ Section"
        const int h = juce::jlimit (26, 44, (left.getHeight() - (n - 1) * 4) / juce::jmax (1, n));
        for (auto* b : catBtns) { b->setBounds (left.removeFromTop (h)); left.removeFromTop (4); }
        addSectionBtn.setBounds (left.removeFromTop (h));
    }

    void askNewSection()
    {
        auto panel = std::make_unique<NamePanel> (TR (U8 ("Nouvelle section")), TR (U8 ("Nom de la section")), TR (U8 ("Cr\xc3\xa9" "er")));
        juce::Component::SafePointer<PresetBrowser> safe (this);
        panel->onOk = [safe] (const juce::String& name)
        {
            if (safe == nullptr) return false;
            if (! AxoneProcessor::createSection (name)) return false;
            safe->proc.presetFilter = juce::File::createLegalFileName (name.trim());
            safe->refresh();
            return true;
        };
        panel->setLookAndFeel (&getLookAndFeel());
        juce::CallOutBox::launchAsynchronously (std::move (panel), addSectionBtn.getScreenBounds(), nullptr);
    }

    void askDeleteSection (const juce::String& name)
    {
        juce::PopupMenu m;
        m.addSectionHeader (name);
        m.addItem (1, TR (U8 ("Supprimer la section (ses sons restent, sans section)")));
        juce::Component::SafePointer<PresetBrowser> safe (this);
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                             .withTargetScreenArea (juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (1)), [safe, name] (int r)
        {
            if (r != 1 || safe == nullptr) return;
            AxoneProcessor::deleteSection (name);
            if (safe->proc.presetFilter == name) safe->proc.presetFilter = {};
            safe->refresh();
        });
    }

    void importPresets()
    {
        chooser = std::make_unique<juce::FileChooser> (TR (U8 ("Importer des sons (.axpreset)")),
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.axpreset");
        juce::Component::SafePointer<PresetBrowser> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            for (auto& f : fc.getResults())
            {
                auto xml = juce::XmlDocument::parse (f);
                if (xml == nullptr || ! xml->hasTagName ("AxonePatch")) continue;   // pas un son d'Axone
                juce::String c = xml->getStringAttribute ("category");
                // une section qui existe (usine ou utilisateur), sinon sans section
                auto dir = AxoneProcessor::presetSections().contains (c) ? AxoneProcessor::presetRoot().getChildFile (c) : AxoneProcessor::presetRoot();
                dir.createDirectory();
                f.copyFileTo (dir.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".axpreset", false));
                AxoneProcessor::presetsChanged();   // 1.1.75 : liste gardee en memoire
            }
            safe->refresh();
        });
    }

    void deleteSelected()
    {
        if (selected < 0 || items[(size_t) selected].factory) return;
        const auto f = items[(size_t) selected].file;
        juce::Component::SafePointer<PresetBrowser> safe (this);
        auto panel = std::make_unique<ConfirmPanel> (TR (U8 ("Supprimer le pr\xc3\xa9r\xc3\xa9glage")),
                                                     U8 ("\xc2\xab ") + f.getFileNameWithoutExtension() + TR (U8 (" \xc2\xbb ira dans la corbeille.")),
                                                     TR ("Supprimer"), TR ("Annuler"));
        panel->onOk = [safe, f]
        {
            if (safe != nullptr) { f.moveToTrash(); AxoneProcessor::presetsChanged(); safe->refresh(); }
        };
        panel->setLookAndFeel (&getLookAndFeel());
        juce::CallOutBox::launchAsynchronously (std::move (panel), delBtn.getScreenBounds(), nullptr);
    }

    AxoneProcessor& proc;
    juce::OwnedArray<SectionButton> catBtns;
    juce::TextButton addSectionBtn { "+ Section" };
    juce::String sectionsKey;
    Header header;
    juce::Viewport viewport;
    List list;
    InfoStrip info;
    juce::TextButton delBtn { TR ("Supprimer") }, folderBtn { TR ("Ouvrir le dossier") }, closeBtn { TR ("Fermer") }, clearBtn { "x" };
    juce::TextButton importBtn { TR ("Importer") }, saveBtn { TR ("Sauvegarder") }, sendBtn { TR ("Envoyer au Hub") };
    juce::TextButton modeSons { TR ("Sons") }, modeBlocs { TR ("Blocs") };   // 1.1.85 : sons entiers / blocs (parties d'un son)
    BlockPanel blocks { proc };
    bool blocksMode = false;

    void setBlocksMode (bool on)
    {
        blocksMode = on;
        modeSons.setToggleState (! on, juce::dontSendNotification);
        modeBlocs.setToggleState (on, juce::dontSendNotification);
        blocks.setVisible (on);
        for (auto* b : { &delBtn, &folderBtn, &importBtn, &saveBtn, &sendBtn }) b->setVisible (! on);
        search.setVisible (! on);
        for (auto* c : { (juce::Component*) &addSectionBtn, (juce::Component*) &header, (juce::Component*) &viewport, (juce::Component*) &info })
            c->setVisible (! on);
        if (on) { hideSonsParts(); blocks.reload(); blocks.toFront (false); }
        else refresh();
        repaint();
    }
    void hideSonsParts()   // onglet Blocs : les boutons de sections (recrees par refresh) ne passent pas devant
    {
        for (auto* b : catBtns) b->setVisible (false);
        clearBtn.setVisible (false);
    }
    std::unique_ptr<juce::FileChooser> chooser;
    SearchBox search;
    std::vector<AxoneProcessor::PresetInfo> items;
    int selected = -1;
};

//==============================================================================
// Enregistrer un son (1.1.31) : panneau au dessin des panneaux de modulation et
// de LINK (bulle, creux, cases en relief) a la place de l'ancienne AlertWindow.
class PresetSavePanel : public juce::Component
{
public:
    PresetSavePanel (AxoneProcessor& p, std::function<void (const juce::File&)> saved) : proc (p), onSaved (std::move (saved))
    {
        name.setFont (Soft::font (16.0f, true));
        name.setIndents (12, 0);
        name.setJustification (juce::Justification::centredLeft);
        name.setInputRestrictions (40);
        name.setTextToShowWhenEmpty (TR ("Nom du son"), Soft::muted);
        name.setText (proc.presetName == "Init" ? juce::String() : proc.presetName, juce::dontSendNotification);
        name.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::textColourId, Soft::ink);
        name.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
        name.applyColourToAllText (Soft::ink);   // 1.1.48 : le nom repris etait ecrit en blanc (couleur posee apres le texte)
        name.onTextChange = [this] { repaint(); };
        name.onReturnKey = [this] { save(); };
        name.onEscapeKey = [this] { close(); };
        addAndMakeVisible (name);
        cat = proc.presetCategory.isNotEmpty() ? proc.presetCategory : proc.presetFilter.isNotEmpty() ? proc.presetFilter : juce::String ("Synth");
        for (auto& c : AxoneProcessor::presetSections())
        {
            auto* b = cats.add (new CatChip (c));
            b->onClick = [this, c] { cat = c; sync(); };
            addAndMakeVisible (b);
        }
        cancel.onClick = [this] { close(); };
        ok.onClick = [this] { save(); };
        ok.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        for (auto* b : { &cancel, &ok }) addAndMakeVisible (b);
        // 1.1.48 : note (comment jouer le son, quelle macro tourner...) et auteur (repris des options)
        note.setMultiLine (true, true);
        note.setReturnKeyStartsNewLine (true);
        note.setInputRestrictions (400);
        note.setFont (Soft::font (14.0f));
        note.setTextToShowWhenEmpty (TR (U8 ("Ex. : M1 ouvre le filtre, M2 ajoute la distorsion.")), Soft::muted);
        if (proc.presetName != "Init") note.setText (proc.presetNote, juce::dontSendNotification);   // on reprend la note du son
        note.onTextChange = [this] { repaint(); };
        note.onEscapeKey = [this] { close(); };
        for (auto* ed : { &note, &ovAuthor, &ovSite })
        {
            ed->setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::textColourId, Soft::ink);
            ed->setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
        }
        for (auto* ed : { &ovAuthor, &ovSite })
        {
            ed->setFont (Soft::font (14.5f, true));
            ed->setInputRestrictions (60);
            ed->setIndents (10, 0);
            ed->setJustification (juce::Justification::centredLeft);
            ed->onReturnKey = [this] { save(); };
            ed->onEscapeKey = [this] { close(); };
        }
        ovAuthor.setTextToShowWhenEmpty (TR ("Nom"), Soft::muted);
        ovSite.setTextToShowWhenEmpty ("site", Soft::muted);
        ovSite.setColour (juce::TextEditor::textColourId, Soft::accent);
        note.applyColourToAllText (Soft::ink);
        addAndMakeVisible (note);
        addChildComponent (ovAuthor);
        addChildComponent (ovSite);
        overrideBtn.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        overrideBtn.onClick = [this]
        {
            override_ = ! override_;
            if (override_) { ovAuthor.setText (proc.authorName, false); ovSite.setText (proc.authorSite, false); ovAuthor.grabKeyboardFocus(); }
            syncAuthor();
        };
        addAndMakeVisible (overrideBtn);
        syncAuthor();
        sync();
        setSize (440, buttonsY() + 36 + 12);
    }
    ~PresetSavePanel() override { setLookAndFeel (nullptr); }

    void parentHierarchyChanged() override
    {
        if (isShowing()) juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PresetSavePanel> (this)]
        {
            if (safe != nullptr) { safe->name.grabKeyboardFocus(); safe->name.selectAll(); }
        });
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        auto r = getLocalBounds().reduced (16, 12);
        auto head = r.removeFromTop (26);
        g.setColour (PresetBrowser::categoryColour (cat));
        g.fillEllipse (head.removeFromLeft (14).toFloat().withSizeKeepingCentre (12.0f, 12.0f));
        head.removeFromLeft (8);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (16.0f, true));
        const juce::String title (TR ("Enregistrer"));
        g.drawText (title, head, juce::Justification::centredLeft);
        const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title)) + 8;
        g.setColour (Soft::muted);
        g.setFont (Soft::font (14.0f));
        g.drawFittedText (TR ("le son en cours"), head.withTrimmedLeft (tw), juce::Justification::centredLeft, 1, 0.7f);
        g.setFont (Soft::font (12.0f, true));
        g.drawText (TR ("NOM"), 16, 48, 200, 16, juce::Justification::centredLeft);
        g.drawText (TR (U8 ("TH\xc3\x88ME")), 16, 122, 200, 16, juce::Justification::centredLeft);
        Soft::inset (g, juce::Rectangle<float> (16.0f, 66.0f, (float) getWidth() - 32.0f, 44.0f), 14.0f, 3);
        Soft::inset (g, juce::Rectangle<float> (16.0f, 140.0f, (float) getWidth() - 32.0f, (float) wellH()), 14.0f, 3);
        // 1.1.48 : note et auteur
        g.setColour (Soft::accentDk);
        g.setFont (Soft::font (12.0f, true));
        g.drawText ("NOTE", 16, noteY(), 60, 16, juce::Justification::centredLeft);
        g.drawText (TR ("AUTEUR"), 16, authorY(), 70, 18, juce::Justification::centredLeft);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f));
        g.drawText (TR (U8 ("comment le jouer, quelle macro tourner\xe2\x80\xa6")), 60, noteY(), 260, 16, juce::Justification::centredLeft);
        g.drawText (juce::String (note.getTotalNumChars()) + " / 400", getWidth() - 96, noteY(), 80, 16, juce::Justification::centredRight);
        g.drawText (override_ ? TR (U8 ("seulement pour ce son")) : TR (U8 ("repris des options")), 76, authorY(), 160, 18, juce::Justification::centredLeft);
        Soft::inset (g, juce::Rectangle<float> (16.0f, (float) noteY() + 20.0f, (float) getWidth() - 32.0f, 72.0f), 14.0f, 3);
        if (override_)
        {
            const float w = ((float) getWidth() - 32.0f - 8.0f) / 2.0f;
            Soft::inset (g, juce::Rectangle<float> (16.0f, (float) authorY() + 24.0f, w, 40.0f), 14.0f, 3);
            Soft::inset (g, juce::Rectangle<float> (24.0f + w, (float) authorY() + 24.0f, w, 40.0f), 14.0f, 3);
        }
        else
        {
            const juce::Rectangle<float> box (16.0f, (float) authorY() + 24.0f, (float) getWidth() - 32.0f, 40.0f);
            Soft::inset (g, box, 14.0f, 3);
            auto t = box.reduced (14.0f, 0.0f);
            if (proc.authorName.isEmpty() && proc.authorSite.isEmpty())
            {
                g.setColour (Soft::muted);
                g.setFont (Soft::font (13.5f));
                g.drawFittedText (TR (U8 ("Aucun auteur : r\xc3\xa8gle-le dans Options > Jeu")), t.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            }
            else
            {
                g.setFont (Soft::font (14.5f, true));
                const juce::String a = proc.authorName.isNotEmpty() ? proc.authorName : U8 ("\xe2\x80\x94");
                g.setColour (Soft::ink);
                g.drawText (a, t, juce::Justification::centredLeft, true);
                const float aw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), a);
                if (proc.authorSite.isNotEmpty())
                {
                    g.setColour (Soft::muted);
                    g.drawText (U8 ("\xc2\xb7"), t.withTrimmedLeft (aw + 8.0f), juce::Justification::centredLeft, true);
                    g.setColour (Soft::accent);
                    g.drawText (proc.authorSite, t.withTrimmedLeft (aw + 22.0f), juce::Justification::centredLeft, true);
                }
            }
        }
        // meme nom dans ce theme : il sera remplace
        if (target().existsAsFile())
        {
            g.setColour (Soft::coral);
            g.setFont (Soft::font (12.5f, true));
            g.drawFittedText (TR (U8 ("Ce nom existe d\xc3\xa9j\xc3\xa0 dans ")) + cat + TR (U8 (" : il sera remplac\xc3\xa9.")),
                              16, 140 + wellH() + 4, getWidth() - 32, 16, juce::Justification::centredLeft, 1, 0.8f);
        }
    }
    void resized() override
    {
        name.setBounds (22, 70, getWidth() - 44, 36);
        const int cw = (getWidth() - 40) / 3;
        for (int i = 0; i < cats.size(); ++i)
            cats[i]->setBounds (20 + (i % 3) * cw, 144 + (i / 3) * 50, cw, 50);
        note.setBounds (26, noteY() + 24, getWidth() - 52, 64);
        overrideBtn.setBounds (getWidth() - 16 - 168, authorY() - 3, 168, 24);
        {
            const int fw = (getWidth() - 32 - 8) / 2;
            ovAuthor.setBounds (20, authorY() + 26, fw - 8, 36);
            ovSite.setBounds (28 + fw, authorY() + 26, fw - 8, 36);
        }
        const int w = (getWidth() - 32 - 8) / 2;
        cancel.setBounds (16, buttonsY(), w, 36);
        ok.setBounds (24 + w, buttonsY(), w, 36);
    }

private:
    // case d'un theme : en relief quand elle est choisie (comme Liees / Independantes)
    struct CatChip : public juce::Button
    {
        explicit CatChip (const juce::String& n) : juce::Button (n) { setClickingTogglesState (false); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (4.0f);
            const bool on = getToggleState();
            Soft::choiceFace (g, r, on, over);   // 1.1.36 : choisi = enfonce, les autres en relief
            const auto col = PresetBrowser::categoryColour (getName());
            auto dot = juce::Rectangle<float> (r.getX() + 12.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f);
            g.setColour (on ? col : col.withAlpha (0.55f));
            if (on) g.fillEllipse (dot); else g.drawEllipse (dot.reduced (0.7f), 1.5f);
            g.setColour (on ? Soft::ink : Soft::muted);
            g.setFont (Soft::font (13.5f, true));
            g.drawText (getName(), r.withTrimmedLeft (30.0f), juce::Justification::centredLeft, false);
        }
    };

    int wellH() const { return ((cats.size() + 2) / 3) * 50 + 8; }   // creux des sections (3 par rangee)
    int noteY() const    { return 140 + wellH() + 26; }   // 1.1.48 : NOTE puis AUTEUR sous les themes
    int authorY() const  { return noteY() + 20 + 72 + 14; }
    int buttonsY() const { return authorY() + 24 + 40 + 18; }
    void syncAuthor()
    {
        ovAuthor.setVisible (override_);
        ovSite.setVisible (override_);
        overrideBtn.setButtonText (override_ ? TR (U8 ("Reprendre les options")) : TR (U8 ("Changer pour ce son")));
        repaint();
    }

    juce::File target() const
    {
        const auto clean = juce::File::createLegalFileName (name.getText().trim());
        return clean.isEmpty() ? juce::File() : AxoneProcessor::presetRoot().getChildFile (cat).getChildFile (clean + ".axpreset");
    }
    void sync()
    {
        for (auto* b : cats) b->setToggleState (b->getName() == cat, juce::dontSendNotification);
        repaint();
    }
    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    void save()
    {
        const auto n = name.getText().trim();
        if (n.isEmpty()) { name.grabKeyboardFocus(); return; }
        const auto author = override_ ? ovAuthor.getText().trim() : proc.authorName;
        const auto site = override_ ? ovSite.getText().trim() : proc.authorSite;
        if (proc.savePreset (n, cat, note.getText(), author, site))
        {
            const auto f = target();
            if (onSaved) onSaved (f);
            close();
        }
    }

    AxoneProcessor& proc;
    std::function<void (const juce::File&)> onSaved;
    juce::TextEditor name;
    juce::String cat;
    juce::OwnedArray<CatChip> cats;
    juce::TextButton cancel { TR ("Annuler") }, ok { TR ("Enregistrer") };
    juce::TextEditor note, ovAuthor, ovSite;
    juce::TextButton overrideBtn;
    bool override_ = false;
};

//==============================================================================
// 1.1.48 : bouton "i" a cote du nom du son (en-tete) : colore quand le son a une note
class PresetInfoButton : public juce::Button
{
public:
    explicit PresetInfoButton (AxoneProcessor& p) : juce::Button ("info"), proc (p) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        const float d = juce::jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (d, d);
        juce::Path c; c.addEllipse (r);
        if (getToggleState() || down) { Soft::inset (g, r, d * 0.5f, 2); }
        else
        {
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 5, { 2, 2 }), c);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 5, { -2, -2 }), c);
            g.setColour (Soft::bg);
            g.fillPath (c);
        }
        const bool hasNote = proc.presetNote.isNotEmpty();
        g.setColour (hasNote ? Soft::accent : (over ? Soft::ink : Soft::muted));
        g.setFont (juce::FontOptions ("Georgia", d * 0.6f, juce::Font::bold | juce::Font::italic));
        g.drawText ("i", r, juce::Justification::centred);
    }
private:
    AxoneProcessor& proc;
};

// bulle de la fiche du son charge : nom, auteur, note, site (clic : navigateur web)
class PresetInfoBubble : public juce::Component
{
public:
    explicit PresetInfoBubble (AxoneProcessor& p) : proc (p)
    {
        const float w = 380.0f - 32.0f;
        noteH = 0;
        if (noteText().isNotEmpty())
        {
            juce::AttributedString as;
            as.append (noteText(), Soft::font (14.0f), Soft::ink);
            as.setWordWrap (juce::AttributedString::byWord);
            juce::TextLayout tl;
            tl.createLayout (as, w);
            noteH = (int) std::ceil (tl.getHeight());
        }
        setSize (380, 12 + 26 + 22 + 8 + juce::jmax (20, noteH) + (proc.presetSite.isNotEmpty() ? 30 : 0) + 14);
    }
    ~PresetInfoBubble() override { setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        auto r = getLocalBounds().toFloat().reduced (16.0f, 12.0f);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (16.0f, true));
        g.drawFittedText (proc.presetName.isEmpty() ? juce::String ("Init") : proc.presetName, r.removeFromTop (26.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        {
            auto row = r.removeFromTop (22.0f);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (13.5f));
            g.drawText (TR ("par "), row, juce::Justification::centredLeft);
            const float pw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), TR ("par "));
            g.setColour (Soft::ink);
            g.setFont (Soft::font (13.5f, true));
            g.drawText (proc.presetAuthor.isNotEmpty() ? proc.presetAuthor : U8 ("\xe2\x80\x94"), row.withTrimmedLeft (pw), juce::Justification::centredLeft, true);
        }
        r.removeFromTop (8.0f);
        {
            auto box = r.removeFromTop ((float) juce::jmax (20, noteH));
            if (noteText().isNotEmpty())
            {
                juce::AttributedString as;
                as.append (noteText(), Soft::font (14.0f), Soft::ink);
                as.setWordWrap (juce::AttributedString::byWord);
                juce::TextLayout tl;
                tl.createLayout (as, box.getWidth());
                tl.draw (g, box);
            }
            else
            {
                g.setColour (Soft::muted);
                g.setFont (Soft::font (14.0f));
                g.drawText (TR (U8 ("Pas de note pour ce son.")), box, juce::Justification::centredLeft);
            }
        }
        siteHit = {};
        if (proc.presetSite.isNotEmpty())
        {
            r.removeFromTop (8.0f);
            auto row = r.removeFromTop (22.0f);
            g.setColour (Soft::accent);
            g.setFont (Soft::font (13.5f, true));
            const auto txt = proc.presetSite + U8 (" \xe2\x86\x97");
            const float w = juce::jmin (row.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), txt));
            g.drawText (txt, row, juce::Justification::centredLeft, true);
            g.fillRect (row.getX(), row.getCentreY() + 8.0f, w - 14.0f, 1.0f);
            siteHit = row.withWidth (w);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (siteHit.contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (siteHit.contains (e.position)) PresetBrowser::openSite (proc.presetSite);
    }
private:
    juce::String noteText() const { return proc.presetNote.trim(); }
    AxoneProcessor& proc;
    int noteH = 0;
    juce::Rectangle<float> siteHit;
};
