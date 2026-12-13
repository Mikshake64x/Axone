#pragma once
#include <JuceHeader.h>
#include "PresetBrowser.h"
#include "HubSync.h"

//==============================================================================
// 1.1.72 : "Envoyer au Hub" - le son en cours, ses tables perso, des tags et une note.
class HubSendPanel : public juce::Component
{
public:
    explicit HubSendPanel (AxoneProcessor& p) : proc (p), developer (HubSync::isDeveloper())
    {
        patch = proc.makePatch (proc.presetName, proc.presetCategory);
        if (proc.presetAuthor.isNotEmpty()) patch.setProperty ("author", proc.presetAuthor, nullptr);
        if (proc.presetSite.isNotEmpty()) patch.setProperty ("site", proc.presetSite, nullptr);
        tables = HubSync::customTables (patch);
        auto all = HubSync::defaultTags();
        for (auto& t : HubSync::config().tags) all.addIfNotAlreadyThere (t);
        for (auto& t : all) addChip (t);

        newTagBtn.onClick = [this] { newTag.setVisible (true); newTag.grabKeyboardFocus(); newTagBtn.setVisible (false); };
        addAndMakeVisible (newTagBtn);
        for (auto* ed : { &newTag, &note, &pseudo })
        {
            ed->setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            ed->setColour (juce::TextEditor::textColourId, Soft::ink);
            ed->setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
        }
        // sans cle developpeur : qui envoie (retenu pour la fois suivante)
        pseudo.setFont (Soft::font (14.5f, true));
        pseudo.setInputRestrictions (40);
        pseudo.setIndents (10, 0);
        pseudo.setJustification (juce::Justification::centredLeft);
        pseudo.setTextToShowWhenEmpty (TR (U8 ("Ton pseudo")), Soft::muted);
        const auto saved = HubSync::config().pseudo;
        const auto forced = juce::SystemStats::getEnvironmentVariable ("AXONE_PSEUDO", {});   // essais
        pseudo.setText (forced.isNotEmpty() ? forced : saved.isNotEmpty() ? saved : proc.authorName, juce::dontSendNotification);
        pseudo.applyColourToAllText (Soft::ink);
        addChildComponent (pseudo);
        pseudo.setVisible (! developer);

        newTag.setFont (Soft::font (13.5f, true));
        newTag.setInputRestrictions (24);
        newTag.setTextToShowWhenEmpty (TR (U8 ("Nom du tag, puis Entr\xc3\xa9" "e")), Soft::muted);
        newTag.onReturnKey = [this]
        {
            const auto t = newTag.getText().trim().toLowerCase();
            newTag.clear();
            newTag.setVisible (false);
            newTagBtn.setVisible (true);
            if (t.isEmpty()) return;
            HubSync::rememberTag (t);
            for (auto* c : chips) if (c->getName() == t) { c->setToggleState (true, juce::dontSendNotification); repaint(); return; }
            addChip (t)->setToggleState (true, juce::dontSendNotification);
            layout();
        };
        newTag.onEscapeKey = [this] { newTag.setVisible (false); newTagBtn.setVisible (true); };
        addChildComponent (newTag);

        note.setMultiLine (true, true);
        note.setReturnKeyStartsNewLine (true);
        note.setInputRestrictions (400);
        note.setFont (Soft::font (14.0f));
        note.setTextToShowWhenEmpty (TR (U8 ("Ce qu'il faut essayer\xe2\x80\xa6")), Soft::muted);
        note.setText (proc.presetNote, juce::dontSendNotification);
        note.applyColourToAllText (Soft::ink);
        addAndMakeVisible (note);

        cancel.onClick = [this] { close(); };
        ok.onClick = [this] { send(); };
        ok.setColour (juce::TextButton::textColourOffId, Soft::accentDk);
        addAndMakeVisible (cancel);
        addAndMakeVisible (ok);
        layout();
    }
    ~HubSendPanel() override { setLookAndFeel (nullptr); }

    // pour les outils de test aussi
    void send()
    {
        if (sending || sent) return;
        HubSync::Message m;
        m.name = proc.presetName;
        m.category = proc.presetCategory;
        m.note = note.getText().trim();
        m.author = developer ? proc.presetAuthor : pseudo.getText().trim();
        if (! developer)
        {
            if (m.author.isEmpty()) { setStatus (TR (U8 ("\xc3\x89" "cris ton pseudo.")), Soft::coral); pseudo.grabKeyboardFocus(); return; }
            HubSync::remember ("pseudo", m.author);
            m.sender = HubSync::senderId();
        }
        for (auto* c : chips) if (c->getToggleState()) m.tags.add (c->getName());
        auto copy = patch.createCopy();
        if (m.note.isNotEmpty()) copy.setProperty ("note", m.note, nullptr);
        copy.setProperty ("tags", m.tags.joinIntoString (","), nullptr);
        const auto error = HubSync::makePackage (copy, m.package, m.tables);
        if (error.isNotEmpty()) { done (error); return; }
        sending = true;
        ok.setEnabled (false);
        setStatus (TR (U8 ("Envoi en cours\xe2\x80\xa6")), Soft::muted);
        if (proc.hubJobs == nullptr)
            proc.hubJobs = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withNumberOfThreads (1));
        juce::Component::SafePointer<HubSendPanel> safe (this);
        proc.hubJobs->addJob ([safe, m, c = HubSync::config()]
        {
            const auto result = HubSync::send (c, m);
            juce::MessageManager::callAsync ([safe, result] { if (safe != nullptr) safe->done (result); });
        });
    }
    juce::String statusText() const { return status; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (17.0f, true));
        g.drawText (TR ("Envoyer au Hub"), 16, 12, 200, 24, juce::Justification::centredLeft);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (13.0f));
        g.drawText (TR ("visible par tous dans le Hub"), 16, 12, getWidth() - 32, 24, juce::Justification::centredRight);

        label (g, TR ("SON"), 46);
        const juce::Rectangle<float> son (16.0f, 64.0f, (float) getWidth() - 32.0f, 40.0f);
        Soft::inset (g, son, 14.0f, 3);
        g.setColour (PresetBrowser::categoryColour (proc.presetCategory));
        g.fillEllipse (son.getX() + 14.0f, son.getCentreY() - 5.0f, 10.0f, 10.0f);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (15.0f, true));
        g.drawText (proc.presetName, son.withTrimmedLeft (34.0f).withTrimmedRight (90.0f), juce::Justification::centredLeft, true);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (13.0f));
        g.drawText (proc.presetCategory, son.withTrimmedRight (14.0f), juce::Justification::centredRight, true);

        if (! developer)
        {
            label (g, TR ("TON PSEUDO"), 114);
            Soft::inset (g, juce::Rectangle<float> (16.0f, 132.0f, (float) getWidth() - 32.0f, 36.0f), 14.0f, 3);
        }
        label (g, TR ("CE QUI PART"), filesY());
        const juce::Rectangle<float> box (16.0f, (float) filesY() + 18.0f, (float) getWidth() - 32.0f, (float) filesH());
        Soft::inset (g, box, 14.0f, 3);
        int y = filesY() + 24;
        fileRow (g, y, true, TR ("Le preset"), {});
        y += kFileRow;
        for (auto& t : tables)
        {
            fileRow (g, y, true, t.entry, TR ("table perso : ") + t.slots.joinIntoString (TR (" et ")));
            y += kFileRow;
        }
        if (tables.empty()) fileRow (g, y, false, TR (U8 ("Tables d\xc3\xa9j\xc3\xa0 dans Axone")), TR (U8 ("rien d'autre \xc3\xa0 envoyer")));

        label (g, "TAGS", tagsY());
        if (newTag.isVisible()) Soft::inset (g, newTag.getBounds().toFloat().expanded (2.0f, 0.0f), 12.0f, 2);
        label (g, TR ("NOTE POUR LE TEST"), noteY());
        Soft::inset (g, juce::Rectangle<float> (16.0f, (float) noteY() + 18.0f, (float) getWidth() - 32.0f, 70.0f), 14.0f, 3);
        g.setColour (statusColour);
        g.setFont (Soft::font (13.0f, true));
        g.drawFittedText (status, 16, noteY() + 94, getWidth() - 32, 20, juce::Justification::centred, 1, 0.7f);
    }

private:
    static constexpr int kFileRow = 36;

    struct TagChip : public juce::Button
    {
        explicit TagChip (const juce::String& n) : juce::Button (n) { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat().reduced (1.5f);
            const auto col = HubSync::tagColour (getName());
            const bool on = getToggleState();
            g.setColour (on ? col : col.withAlpha (over ? 0.22f : 0.10f));
            g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (col.withAlpha (on ? 1.0f : 0.75f));
            g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.2f);
            g.setColour (on ? juce::Colour (0xff14161c) : Soft::ink);
            g.setFont (Soft::font (13.0f, true));
            g.drawText (getName(), r, juce::Justification::centred, false);
        }
    };

    TagChip* addChip (const juce::String& t)
    {
        auto* c = chips.add (new TagChip (t));
        addAndMakeVisible (c);
        return c;
    }

    int filesH() const { return 12 + kFileRow * (1 + juce::jmax (1, (int) tables.size())); }
    int filesY() const { return developer ? 114 : 176; }   // le pseudo prend une rangee
    int tagsY() const { return filesY() + 18 + filesH() + 12; }
    int noteY() const { return tagsY() + 24 + chipRows * 32 + 6; }

    // les tags a la suite, autant de rangees qu'il faut
    void layout()
    {
        const int width = 440;
        int x = 16, y = tagsY() + 22;
        chipRows = 1;
        auto place = [&] (juce::Component& c, int w)
        {
            if (x + w > width - 16) { x = 16; y += 32; ++chipRows; }
            c.setBounds (x, y, w, 28);
            x += w + 6;
        };
        pseudo.setBounds (22, 134, width - 44, 32);
        for (auto* c : chips)
            place (*c, juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (Soft::font (13.0f, true)), c->getName())) + 26);
        place (newTagBtn, 104);
        newTag.setBounds (newTagBtn.getX(), newTagBtn.getY(), juce::jmin (190, width - 16 - newTagBtn.getX()), 28);
        if (newTag.getWidth() < 150) newTag.setBounds (width - 16 - 190, newTagBtn.getY(), 190, 28);
        note.setBounds (26, noteY() + 22, width - 52, 62);
        const int w = (width - 32 - 8) / 2;
        cancel.setBounds (16, noteY() + 118, w, 36);
        ok.setBounds (24 + w, noteY() + 118, w, 36);
        setSize (width, noteY() + 118 + 36 + 12);
        repaint();
    }

    static void label (juce::Graphics& g, const juce::String& text, int y)
    {
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText (text, 16, y, 240, 16, juce::Justification::centredLeft);
    }

    void fileRow (juce::Graphics& g, int y, bool goes, const juce::String& title, const juce::String& detail)
    {
        const juce::Rectangle<float> tick (28.0f, (float) y + 9.0f, 18.0f, 18.0f);
        g.setColour (goes ? Soft::accent : Soft::muted.withAlpha (0.3f));
        g.fillRoundedRectangle (tick, 5.0f);
        g.setColour (juce::Colours::white);
        juce::Path mark;
        if (goes) { mark.startNewSubPath (tick.getX() + 4.0f, tick.getCentreY()); mark.lineTo (tick.getX() + 7.5f, tick.getBottom() - 5.0f); mark.lineTo (tick.getRight() - 4.0f, tick.getY() + 5.0f); }
        else      { mark.startNewSubPath (tick.getX() + 5.0f, tick.getCentreY()); mark.lineTo (tick.getRight() - 5.0f, tick.getCentreY()); }
        g.strokePath (mark, juce::PathStrokeType (2.0f));
        const int w = getWidth() - 74;
        g.setColour (goes ? Soft::ink : Soft::muted);
        g.setFont (Soft::font (14.0f, true));
        g.drawText (title, 56, y + (detail.isEmpty() ? 8 : 2), w, 18, juce::Justification::centredLeft, true);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f));
        g.drawText (detail, 56, y + 19, w, 15, juce::Justification::centredLeft, true);
    }

    void setStatus (const juce::String& text, juce::Colour colour)
    {
        status = text;
        statusColour = colour;
        repaint();
    }

    void done (const juce::String& error)
    {
        sending = false;
        sent = error.isEmpty();
        if (sent)
        {
            setStatus (TR (U8 ("Envoy\xc3\xa9 : tout le monde le voit dans le Hub.")), Soft::accentDk);
            ok.setVisible (false);
            cancel.setButtonText (TR ("Fermer"));
        }
        else
        {
            setStatus (error, Soft::coral);
            ok.setEnabled (true);
        }
    }

    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }

    AxoneProcessor& proc;
    const bool developer;
    juce::TextEditor pseudo;
    juce::ValueTree patch;
    std::vector<HubSync::Table> tables;
    juce::OwnedArray<TagChip> chips;
    juce::TextButton newTagBtn { TR ("+ Nouveau tag") }, cancel { TR ("Annuler") }, ok { TR ("Envoyer") };
    juce::TextEditor newTag, note;
    juce::String status;
    juce::Colour statusColour;
    int chipRows = 1;
    bool sending = false, sent = false;
};
