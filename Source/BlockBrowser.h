#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"

//==============================================================================
// 1.1.85 : onglet "Blocs" de la fenetre Preregalages. Un bloc est une partie d'un son (filtres,
// enveloppes, LFO, macros, effets, assignations) : on le sauve depuis le son en cours et on le
// recharge sur un autre son ; le reste du son (oscillateurs, unisson, volume...) ne bouge pas.
class BlockPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BlockPanel (AxoneProcessor& p) : proc (p)
    {
        list.setModel (this);
        list.setRowHeight (52);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
        list.getViewport()->setScrollBarThickness (8);
        addAndMakeVisible (list);
        name.setTextToShowWhenEmpty (TR (U8 ("Nom du bloc\xe2\x80\xa6")), Soft::muted);
        name.setFont (Soft::font (15.0f));
        name.setJustification (juce::Justification::centredLeft);
        name.setIndents (10, 0);
        name.onReturnKey = [this] { saveCurrent(); };
        addAndMakeVisible (name);
        for (auto* b : { &saveBtn, &loadBtn, &delBtn }) addAndMakeVisible (b);
        for (auto* b : { &replaceBtn, &mergeBtn }) { b->setClickingTogglesState (false); addAndMakeVisible (b); }
        saveBtn.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        loadBtn.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        delBtn.setColour (juce::TextButton::textColourOffId, Soft::saveRed());
        saveBtn.onClick = [this] { saveCurrent(); };
        loadBtn.onClick = [this] { loadSelected(); };
        delBtn.onClick = [this] { deleteSelected(); };
        replaceBtn.onClick = [this] { merge = false; syncMode(); };
        mergeBtn.onClick = [this] { merge = true; syncMode(); };
        syncMode();
        reload();
    }
    ~BlockPanel() override { list.setModel (nullptr); }

    std::function<void()> onLoaded;

    void reload()
    {
        blocks = proc.blockList();
        list.updateContent();
        list.repaint();
        loadBtn.setEnabled (list.getSelectedRow() >= 0);
        delBtn.setEnabled (list.getSelectedRow() >= 0);
        repaint();
    }
    int count() const { return (int) blocks.size(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        Soft::inset (g, listArea.toFloat().expanded (4.0f), 14.0f, 4);
        // volet de droite : ce qu'on sauve / charge
        {
            juce::Path p; p.addRoundedRectangle (panelArea.toFloat(), 16.0f);
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 12, { 4, 4 }), p);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 12, { -4, -4 }), p);
            g.setColour (Soft::bg); g.fillPath (p);
        }
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText (TR (U8 ("BLOC \xc3\x80 SAUVER OU CHARGER")), panelArea.getX() + 16, panelArea.getY() + 10, panelArea.getWidth() - 32, 20, juce::Justification::centredLeft);
        for (int i = 0; i < kParts; ++i)
        {
            const auto r = rowRect (i).toFloat();
            const bool on = (checks & kPart[i].bit) != 0;
            const auto box = juce::Rectangle<float> (r.getX() + 2.0f, r.getCentreY() - 9.0f, 18.0f, 18.0f);
            Soft::inset (g, box, 5.0f, 2);
            if (on)
            {
                juce::Path t;
                t.startNewSubPath (box.getX() + 4.5f, box.getCentreY());
                t.lineTo (box.getX() + 8.0f, box.getBottom() - 5.0f);
                t.lineTo (box.getRight() - 4.0f, box.getY() + 5.0f);
                g.setColour (Soft::accent);
                g.strokePath (t, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour (Soft::ink);
            g.setFont (Soft::font (14.0f, true));
            g.drawText (TR (U8 (kPart[i].name)), (int) box.getRight() + 10, (int) r.getY(), 120, (int) r.getHeight(), juce::Justification::centredLeft);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f));
            g.drawFittedText (TR (U8 (kPart[i].hint)), (int) box.getRight() + 128, (int) r.getY(), (int) r.getRight() - (int) box.getRight() - 128, (int) r.getHeight(),
                              juce::Justification::centredRight, 1, 0.75f);
        }
        if (blocks.empty())
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (14.0f));
            g.drawFittedText (TR (U8 ("Aucun bloc pour l'instant.\nCoche ce que tu veux garder, donne un nom,\npuis sauve le son en cours comme bloc.")),
                              listArea.reduced (20), juce::Justification::centred, 4, 0.8f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        panelArea = r.removeFromRight (372);
        r.removeFromRight (14);
        listArea = r.reduced (4);
        list.setBounds (listArea);
        auto p = panelArea.reduced (16, 0);
        p.removeFromTop (36);
        partsTop = p.getY();
        p.removeFromTop (kParts * kPartH + 8);
        name.setBounds (p.removeFromTop (34));
        p.removeFromTop (8);
        saveBtn.setBounds (p.removeFromTop (40));
        p.removeFromTop (14);
        loadBtn.setBounds (p.removeFromTop (40));
        p.removeFromTop (8);
        {
            auto row = p.removeFromTop (36);
            replaceBtn.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
            row.removeFromLeft (8);
            mergeBtn.setBounds (row);
        }
        p.removeFromTop (14);
        delBtn.setBounds (p.removeFromTop (36));
        name.setColour (juce::TextEditor::backgroundColourId, Soft::insetBg);
        name.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        name.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent.withAlpha (0.5f));
        name.setColour (juce::TextEditor::textColourId, Soft::ink);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < kParts; ++i)
            if (rowRect (i).contains (e.getPosition())) { checks ^= kPart[i].bit; repaint(); return; }
    }

private:
    struct Part { int bit; const char* name; const char* hint; };
    static constexpr int kParts = 6, kPartH = 40;
    static constexpr Part kPart[kParts] {
        { AxoneProcessor::kBlkFilters, "Filtres 1 et 2", "type, coupure, r\xc3\xa9sonance, routage" },
        { AxoneProcessor::kBlkEnvs,    "Enveloppes",     "les 4 ENV" },
        { AxoneProcessor::kBlkLfos,    "LFO",            "les 6 LFO" },
        { AxoneProcessor::kBlkFx,      "Effets",         "tout le multi-effet" },
        { AxoneProcessor::kBlkMacros,  "Macros",         "noms et valeurs" },
        { AxoneProcessor::kBlkMods,    "Assignations",   "c\xc3\xa2" "bles vers ces blocs" } };

    juce::Rectangle<int> rowRect (int i) const { return { panelArea.getX() + 16, partsTop + i * kPartH, panelArea.getWidth() - 32, kPartH }; }

    static juce::String partsText (int parts)
    {
        juce::StringArray s;
        for (auto& p : kPart) if (parts & p.bit) s.add (TR (U8 (p.name)));
        return s.joinIntoString (" \xc2\xb7 ");
    }

    int getNumRows() override { return (int) blocks.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) blocks.size()) return;
        auto r = juce::Rectangle<float> (4.0f, 2.0f, (float) w - 8.0f, (float) h - 4.0f);
        if (selected) { g.setColour (Soft::accent.withAlpha (0.16f)); g.fillRoundedRectangle (r, 10.0f); }
        g.setColour (Soft::ink);
        g.setFont (Soft::font (16.0f, true));
        g.drawText (blocks[(size_t) row].name, 14, 4, w - 28, 24, juce::Justification::centredLeft);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.5f));
        g.drawFittedText (partsText (blocks[(size_t) row].parts), 14, 28, w - 28, 20, juce::Justification::centredLeft, 1, 0.8f);
    }
    void selectedRowsChanged (int row) override
    {
        loadBtn.setEnabled (row >= 0);
        delBtn.setEnabled (row >= 0);
        if (row >= 0 && row < (int) blocks.size()) name.setText (blocks[(size_t) row].name, false);
    }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { loadSelected(); }

    void syncMode()
    {
        replaceBtn.setToggleState (! merge, juce::dontSendNotification);
        mergeBtn.setToggleState (merge, juce::dontSendNotification);
    }
    void saveCurrent()
    {
        const auto n = name.getText().trim();
        if (n.isEmpty()) { name.grabKeyboardFocus(); return; }
        if (checks == 0) return;
        if (proc.saveBlock (n, checks))
        {
            reload();
            for (int i = 0; i < (int) blocks.size(); ++i)
                if (blocks[(size_t) i].name == n) list.selectRow (i);
        }
    }
    void loadSelected()
    {
        const int row = list.getSelectedRow();
        if (row < 0 || row >= (int) blocks.size() || checks == 0) return;
        proc.loadBlockSmooth (blocks[(size_t) row].file, checks, merge, [safe = juce::Component::SafePointer<BlockPanel> (this)]
                              { if (safe != nullptr && safe->onLoaded) safe->onLoaded(); });
    }
    void deleteSelected()
    {
        const int row = list.getSelectedRow();
        if (row < 0 || row >= (int) blocks.size()) return;
        proc.deleteBlock (blocks[(size_t) row].file);
        reload();
    }

    AxoneProcessor& proc;
    juce::ListBox list;
    juce::TextEditor name;
    juce::TextButton saveBtn { TR (U8 ("Sauver le son actuel comme bloc")) }, loadBtn { TR (U8 ("Charger sur le son actuel")) },
                     delBtn { TR (U8 ("Supprimer le bloc")) }, replaceBtn { TR ("Remplacer") }, mergeBtn { TR ("Fusionner") };
    std::vector<AxoneProcessor::BlockInfo> blocks;
    juce::Rectangle<int> listArea, panelArea;
    int partsTop = 0;
    int checks = AxoneProcessor::kBlkFilters | AxoneProcessor::kBlkEnvs | AxoneProcessor::kBlkLfos | AxoneProcessor::kBlkMods;
    bool merge = false;
};
