#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include <set>
#include <optional>
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxUi.h"
#include "StudioGen.h"
#include "PresetBrowser.h"   // 1.1.62 : NamePanel (nom de la table a l'enregistrement)

// Studio de tables (1.1.60) : fenetre sur toute la zone de gauche (comme le PATCH), ouverte
// par le bouton STUDIO de l'en-tete. Segments cote a cote, chacun avec jusqu'a 4 calques de
// formes multiples melanges ; vue 3D, onde et harmoniques de l'image affichee ; ecoute en C ;
// enregistrement dans Mes tables et chargement direct dans un oscillateur.
// Tout est dessine ici (comme les fenetres d'effets) ; les zones cliquables sont des "Hit".
class TableStudio : public juce::Component, private juce::Timer
{
public:
    explicit TableStudio (AxoneProcessor& p) : proc (p), m (p.studioModel)
    {
        setOpaque (true);
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeBtn);
        for (auto* b : { &loadBtn, &saveBtn, &addSegBtn, &delSegBtn, &undoBtn, &redoBtn }) addAndMakeVisible (b);
        loadBtn.onClick = [this] { showLoadMenu(); };
        saveBtn.onClick = [this] { askSaveName(); };   // 1.1.62 : le nom est demande a chaque enregistrement
        addSegBtn.onClick = [this] { const auto before = m; addSegment(); commitUndo (before); };
        delSegBtn.onClick = [this] { const auto before = m; removeSegment(); commitUndo (before); };
        undoBtn.onClick = [this] { undo (false); };
        redoBtn.onClick = [this] { undo (true); };
        updateUndoButtons();
        nameEd.setText (m.name, juce::dontSendNotification);
        nameEd.setFont (Soft::mono (13.0f));
        nameEd.setJustification (juce::Justification::centredLeft);
        nameEd.setIndents (12, 0);
        nameEd.setInputRestrictions (60);
        nameEd.onTextChange = [this] { m.name = nameEd.getText(); };
        nameEd.onReturnKey = [this] { unfocusAllComponents(); };
        addAndMakeVisible (nameEd);
        styleEditor();
        dirtyBack = dirtyCur = true;
    }
    ~TableStudio() override { proc.studioPlay = false; }

    std::function<void()> onClose;
    std::function<void()> onTablesChanged;   // un fichier ecrit / une table chargee : l'editeur remplit ses menus

    void visibilityChanged() override
    {
        if (isVisible()) { proc.studioNote = 0; updateFreq(); dirtyBack = dirtyCur = true; startTimerHz (30); startDragSim(); }   // 1.1.85 : on repart toujours de C2
        else { stopTimer(); dragSim.stopTimer(); proc.studioPlay = false; sweep = false; pick = -1; }
    }

    void resized() override { rebuild(); }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        paintStudio (g);
        if (profiling)
        {
            paintMs += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
            ++paints;
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (now - profStart > 2000.0)
            {
                auto avg = [] (double ms, int n) { return juce::String (n > 0 ? ms / n : 0.0, 2); };
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_studio.txt")
                    .appendText (juce::String (paints) + " paints, " + avg (paintMs, paints) + " ms en moyenne, "
                                 + juce::String (paintMs / (now - profStart) * 100.0, 1) + " % du temps | fond fixe "
                                 + juce::String (frameCaches) + "x " + avg (frameMs, frameCaches) + " ms, calques "
                                 + juce::String (layerCaches) + "x " + avg (layerMs, layerCaches) + " ms | minuterie "
                                 + juce::String (ticks) + "x " + avg (tickMs, ticks) + " ms\n");
                paints = frameCaches = layerCaches = ticks = 0;
                paintMs = frameMs = layerMs = tickMs = 0.0;
                profStart = now;
            }
        }
    }

    //==========================================================================
    // 1.1.61 : FLUIDITE. Les reliefs (ombres floues) coutent cher : le flou de JUCE repasse sur
    // l'image autant de fois que son rayon (le fond de la fenetre seul : ~250 ms). Ils sont donc
    // peints dans deux images en cache :
    //  - frameImg : ce qui ne depend que de la taille, de l'echelle et du theme (fenetre,
    //    panneaux, puits des ecrans, titres) ;
    //  - bgImg = frameImg + ce qui change avec la structure (segments, cartes des calques,
    //    boutons de choix), refaite par rebuild() (clic, changement de calque, separateur).
    // Chaque image peinte ne dessine plus que le contenu vivant par-dessus : courbes, valeurs,
    // poignees, molettes, curseur.
    void paintStudio (juce::Graphics& g)
    {
        const float sc = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (! frameImg.isValid() || std::abs (sc - cacheScale) > 0.001f || frameW != getWidth() || frameH != getHeight()
            || frameSig != paletteSig())
            renderFrameCache (sc);
        if (layerDirty || ! bgImg.isValid()) renderLayerCache();
        g.drawImage (bgImg, getLocalBounds().toFloat());
        paintLive (g);
    }

    static juce::int64 paletteSig()
    {
        juce::int64 h = Soft::dark ? 1 : 2;
        for (auto c : { Soft::bg, Soft::shadow, Soft::light, Soft::accent, Soft::accentDk, Soft::ink, Soft::muted, Soft::insetBg, Soft::track, Soft::coral })
            h = h * 1000003 + (juce::int64) c.getARGB();
        return h;
    }

    void renderFrameCache (float sc)
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        cacheScale = sc; frameW = getWidth(); frameH = getHeight(); frameSig = paletteSig();
        frameImg = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) frameW * sc)),
                                juce::jmax (1, juce::roundToInt ((float) frameH * sc)), false, juce::SoftwareImageType());
        {
            juce::Graphics ig (frameImg);
            ig.addTransform (juce::AffineTransform::scale (sc));
            paintFrame (ig);
        }
        // poignee du curseur d'image, ombres comprises
        const int ts = juce::jmax (4, juce::roundToInt (kThumbBox * sc));
        thumbImg = juce::Image (juce::Image::ARGB, ts, ts, true, juce::SoftwareImageType());
        {
            juce::Graphics ig (thumbImg);
            ig.addTransform (juce::AffineTransform::scale (sc));
            const auto th = juce::Rectangle<float> (22.0f, 22.0f).withCentre ({ kThumbBox * 0.5f, kThumbBox * 0.5f });
            juce::Path p; p.addEllipse (th);
            FastShadow::draw (ig, juce::DropShadow (Soft::shadow, 6, { 2, 2 }), p);
            FastShadow::draw (ig, juce::DropShadow (Soft::light, 6, { -2, -2 }), p);
            ig.setColour (Soft::bg.brighter (Soft::dark ? 0.08f : 0.25f));
            ig.fillEllipse (th);
            ig.setColour (Soft::accent);
            ig.fillEllipse (th.withSizeKeepingCentre (7.0f, 7.0f));
        }
        layerDirty = viewsDirty = timelineDirty = true;
        if (profiling) { frameMs += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0; ++frameCaches; }
    }

    void renderViews()
    {
        viewsDirty = false;
        viewsArea = v3d.getUnion (vWave).getUnion (vSpec);
        viewsImg = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (viewsArea.getWidth() * cacheScale)),
                                juce::jmax (1, juce::roundToInt (viewsArea.getHeight() * cacheScale)), true, juce::SoftwareImageType());
        juce::Graphics ig (viewsImg);
        ig.addTransform (juce::AffineTransform::translation (-viewsArea.getX(), -viewsArea.getY()).scaled (cacheScale));
        drawViewsLive (ig);
    }

    void renderTimeline()
    {
        timelineDirty = false;
        timelineArea = sliderR.getUnion (barR).expanded (16.0f);
        timelineImg = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (timelineArea.getWidth() * cacheScale)),
                                   juce::jmax (1, juce::roundToInt (timelineArea.getHeight() * cacheScale)), true, juce::SoftwareImageType());
        juce::Graphics g (timelineImg);
        g.addTransform (juce::AffineTransform::translation (-timelineArea.getX(), -timelineArea.getY()).scaled (cacheScale));
        // limites des segments sur le curseur d'image
        const auto tr = sliderTrack();
        float total = 0.0f, acc = 0.0f;
        for (auto& s2 : m.segs) total += s2.share;
        g.setColour (Soft::muted.withAlpha (0.7f));
        for (size_t i = 0; i + 1 < m.segs.size(); ++i)
        {
            acc += m.segs[i].share / total;
            const float sx = sliderR.getX() + 12.0f + acc * (sliderR.getWidth() - 24.0f);
            g.fillRect (sx - 0.75f, tr.getY() - 6.0f, 1.5f, tr.getHeight() + 12.0f);
        }
        drawTimelineBlocks (g);
    }

    void renderLayerCache()
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        layerDirty = false;
        bgImg = frameImg.createCopy();
        {
            juce::Graphics ig (bgImg);
            ig.addTransform (juce::AffineTransform::scale (cacheScale));
            paintLayer (ig);
        }
        pickImg = {};
        if (pick >= 0 && popR.getWidth() > 0)
        {
            pickArea = popR.expanded (34.0f);
            pickImg = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (pickArea.getWidth() * cacheScale)),
                                   juce::jmax (1, juce::roundToInt (pickArea.getHeight() * cacheScale)), true, juce::SoftwareImageType());
            juce::Graphics ig (pickImg);
            ig.addTransform (juce::AffineTransform::translation (-pickArea.getX(), -pickArea.getY()).scaled (cacheScale));
            drawPicker (ig);
        }
        if (profiling) { layerMs += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0; ++layerCaches; }
    }

    // ---- fond fixe : taille, echelle, theme
    void paintFrame (juce::Graphics& g)
    {
        g.fillAll (Soft::bg);
        Soft::raised (g, getLocalBounds().toFloat().reduced (4.0f), 22.0f, 9);
        // en-tete
        g.setColour (Soft::accent);
        g.fillEllipse (28.0f, 32.0f, 14.0f, 14.0f);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (20.0f, true));
        g.drawText (TR ("Studio de tables"), juce::Rectangle<float> (52.0f, 22.0f, 200.0f, 34.0f), juce::Justification::centredLeft);
        label (g, TR ("IMAGES"), lblFrames, juce::Justification::centredRight);
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (11.0f));
        g.drawText (U8 ("\xc3\x97 2048"), lblSize, juce::Justification::centredLeft);
        // puits des trois ecrans et leurs titres
        Soft::inset (g, v3d, 16.0f, 5);
        g.setFont (Soft::font (11.0f, true));
        Soft::plateText (g, "3D", v3d.reduced (12.0f, 10.0f).toNearestInt(), juce::Justification::topLeft, Soft::muted);
        Soft::inset (g, vWave, 16.0f, 5);
        {
            const auto r = vWave.reduced (12.0f, 30.0f);
            g.setColour (Soft::track.withAlpha (0.6f));
            g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX(), r.getRight());
            g.drawVerticalLine (juce::roundToInt (r.getCentreX()), r.getY(), r.getBottom());
        }
        g.setFont (Soft::font (11.0f, true));
        Soft::plateText (g, "Onde", vWave.reduced (12.0f, 10.0f).toNearestInt(), juce::Justification::topLeft, Soft::muted);
        Soft::inset (g, vSpec, 16.0f, 5);
        {
            const auto r = specArea();
            const float bw = r.getWidth() / (float) kHarm;
            g.setColour (Soft::muted);
            g.setFont (Soft::mono (10.0f));
            for (int h : { 1, 8, 16, 32, 48 })
                g.drawText (juce::String (h), juce::Rectangle<float> (r.getX() + ((float) h - 0.5f) * bw - 14.0f, r.getBottom() + 4.0f, 28.0f, 16.0f), juce::Justification::centred, false);
        }
        g.setFont (Soft::font (11.0f, true));
        Soft::plateText (g, TR ("Harmoniques"), vSpec.reduced (12.0f, 10.0f).toNearestInt(), juce::Justification::topLeft, Soft::muted);
        // transport
        label (g, TR ("IMAGE"), lblImage, juce::Justification::centredLeft);
        Soft::inset (g, sliderTrack(), 6.0f, 3);
        label (g, "NOTE", lblNote, juce::Justification::centredRight);
        // ligne de la table
        label (g, "TABLE", lblTable, juce::Justification::centredLeft);
        Soft::inset (g, barR, 14.0f, 3);
        // panneaux
        Soft::raised (g, layerPanel, 18.0f, 6);
        Soft::raised (g, segCard, 18.0f, 6);
        Soft::raised (g, globCard, 18.0f, 6);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (14.0f, true));
        g.drawText (TR ("Sur toute la table"), juce::Rectangle<float> (globCard.getX() + 16.0f, globCard.getY() + 10.0f, 340.0f, 28.0f), juce::Justification::centredLeft);
    }

    // ---- structure : segments, cartes des calques, boutons de choix (refait par rebuild())
    void paintLayer (juce::Graphics& g)
    {
        const auto& seg = m.segs[(size_t) sel];
        g.setColour (segColour (sel));
        g.fillEllipse (layerPanel.getX() + 16.0f, layerPanel.getY() + 19.0f, 10.0f, 10.0f);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (14.0f, true));
        g.drawText (TR (U8 ("Calques de \xc2\xab ")) + seg.name + U8 (" \xc2\xbb"), juce::Rectangle<float> (layerPanel.getX() + 34.0f, layerPanel.getY() + 10.0f, 360.0f, 28.0f), juce::Justification::centredLeft);
        for (auto& c : cards) drawCardStatic (g, c);
        if (addLayerR.getWidth() > 0)
        {
            juce::Path p; p.addRoundedRectangle (addLayerR, 14.0f);
            juce::Path dashed;
            const float dl[] { 7.0f, 5.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, p, dl, 2);
            g.setColour (Soft::track);
            g.fillPath (dashed);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (13.0f, true));
            g.drawText (TR ("+ Calque"), addLayerR, juce::Justification::centred);
        }
        g.setColour (Soft::ink);
        g.setFont (Soft::font (14.0f, true));
        g.drawText (U8 ("Segment \xc2\xab ") + seg.name + U8 (" \xc2\xbb"), juce::Rectangle<float> (segCard.getX() + 16.0f, segCard.getY() + 10.0f, 340.0f, 28.0f), juce::Justification::centredLeft);
        for (auto& c : choices) drawChoice (g, c);
    }

    // ---- contenu vivant, a chaque image
    void paintLive (juce::Graphics& g)
    {
        if (viewsDirty || ! viewsImg.isValid()) renderViews();
        g.drawImage (viewsImg, viewsArea);
        if (timelineDirty || ! timelineImg.isValid()) renderTimeline();
        g.drawImage (timelineImg, timelineArea);
        // curseur d'image
        {
            const auto tr = sliderTrack();
            const float u = m.frames > 1 ? (float) proc.studioFrame / (float) (m.frames - 1) : 0.0f;
            const float x = sliderR.getX() + 12.0f + u * (sliderR.getWidth() - 24.0f);
            if (x > tr.getX() + 1.0f)
            {
                g.setColour (Soft::accent);
                g.fillRoundedRectangle (tr.withRight (x), 6.0f);
            }
            g.drawImage (thumbImg, juce::Rectangle<float> (kThumbBox, kThumbBox).withCentre ({ x, tr.getCentreY() }));
        }
        // tete de lecture sur la ligne de la table
        {
            const float u = m.frames > 1 ? (float) proc.studioFrame / (float) (m.frames - 1) : 0.0f;
            const auto in = barR.reduced (4.0f);
            g.setColour (Soft::accent);
            g.fillRoundedRectangle (in.getX() + u * in.getWidth() - 1.0f, barR.getY() - 4.0f, 2.0f, barR.getHeight() + 8.0f, 1.0f);
        }
        // message d'etat / aide du panneau des calques
        g.setColour (status.isNotEmpty() ? Soft::accentDk : Soft::muted);
        g.setFont (Soft::font (status.isNotEmpty() ? 12.0f : 10.5f, status.isNotEmpty()));
        g.drawText (status.isNotEmpty() ? status : TR (U8 ("m\xc3\xa9lange de haut en bas \xc2\xb7 4 calques max")),
                    juce::Rectangle<float> (layerPanel.getRight() - 360.0f, layerPanel.getY() + 10.0f, 340.0f, 28.0f), juce::Justification::centredRight);
        for (auto& c : cards) drawCardLive (g, c);
        for (auto& k : knobs) drawKnob (g, k);
        if (pick >= 0 && pickImg.isValid()) g.drawImage (pickImg, pickArea);
    }

    //==========================================================================
    void mouseDown (const juce::MouseEvent& e) override
    {
        gestureStart = m;   // 1.1.62 : annuler / retablir (un pas par geste)
        gestureOpen = true;
        const auto pos = e.position;
        if (nameEd.hasKeyboardFocus (true)) unfocusAllComponents();
        if (pick >= 0 && ! popR.contains (pos)) { pick = -1; rebuild(); repaint(); return; }
        active.reset();
        for (int i = (int) hits.size(); --i >= 0;)
            if (hits[(size_t) i].r.contains (pos))
            {
                active = hits[(size_t) i];   // copie : les actions peuvent reconstruire la liste
                if (active->down) active->down (e);
                break;
            }
        if (needRebuild) { needRebuild = false; rebuild(); }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (active && active->drag) { active->drag (e); dirtyBack = dirtyCur = true; repaint(); }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (active && active->drag) { rebuild (true); repaint(); }   // un glisser ne change que des valeurs et la ligne de la table
        active.reset();
        if (gestureOpen) { gestureOpen = false; commitUndo (gestureStart); }
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        for (int i = (int) hits.size(); --i >= 0;)
            if (hits[(size_t) i].r.contains (e.position))
            {
                auto h = hits[(size_t) i];
                if (h.dbl) { h.dbl(); dirtyBack = dirtyCur = true; rebuild(); repaint(); }
                return;
            }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        auto cursorType = juce::MouseCursor::NormalCursor;
        for (int i = (int) hits.size(); --i >= 0;)
            if (hits[(size_t) i].r.contains (e.position)) { cursorType = hits[(size_t) i].cursor; break; }
        setMouseCursor (cursorType);
    }

private:
    AxoneProcessor& proc;
    Studio::Model& m;
    FxUi::CloseCross closeBtn;
    juce::TextButton loadBtn { TR (U8 ("Charger dans\xe2\x80\xa6")) }, saveBtn { TR ("Enregistrer") }, addSegBtn { "+ Segment" }, delSegBtn { TR ("Retirer") };
    juce::TextEditor nameEd;
    juce::TextButton undoBtn { U8 ("\xe2\x86\xb6") }, redoBtn { U8 ("\xe2\x86\xb7") };
    bool combPage = juce::SystemStats::getEnvironmentVariable ("AXONE_COMB", {}).isNotEmpty();   // 1.1.70 : page HYPERCOMB

    // ---- 1.1.62 : annuler / retablir (copies de la table, 100 pas)
    std::vector<Studio::Model> undoStack, redoStack;
    Studio::Model gestureStart;
    bool gestureOpen = false;
    static juce::String modelSig (const Studio::Model& x)
    {
        juce::String s;
        s << x.frames << ";" << x.fold << ";" << x.bend << ";" << x.crush << ";" << x.xf
          << ";" << x.comb << ";" << x.combTeeth << ";" << x.combStack << ";" << x.combMove;
        for (auto& g : x.segs)
        {
            s << "|" << g.name << ";" << g.share << ";" << g.dir << ";" << g.trans << ";" << g.phase << ";" << g.motion << ";" << (int) g.inv << (int) g.mir;
            for (auto& l : g.layers)
                s << "[" << (int) l.on << ";" << l.shape << ";" << l.mode << ";" << l.c0 << ";" << l.c1 << ";" << l.w0 << ";" << l.w1 << ";" << l.x0 << ";" << l.x1 << ";" << l.gain;
        }
        return s;
    }
    void commitUndo (const Studio::Model& before)
    {
        if (modelSig (before) == modelSig (m)) return;
        undoStack.push_back (before);
        if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
        redoStack.clear();
        updateUndoButtons();
    }
    void undo (bool redo)
    {
        auto& from = redo ? redoStack : undoStack;
        auto& to = redo ? undoStack : redoStack;
        if (from.empty()) return;
        const auto keepName = m.name;
        to.push_back (m);
        m = from.back();
        from.pop_back();
        m.name = keepName;   // le nom reste celui du champ
        sel = juce::jlimit (0, (int) m.segs.size() - 1, sel);
        pick = -1;
        changed();
        rebuild();
        updateUndoButtons();
    }
    void updateUndoButtons()
    {
        undoBtn.setEnabled (! undoStack.empty());
        redoBtn.setEnabled (! redoStack.empty());
    }
    // ---- 1.1.62 : Enregistrer demande le nom de la table
    void askSaveName()
    {
        auto panel = std::make_unique<NamePanel> (TR (U8 ("Enregistrer la table")), TR (U8 ("Nom de la table")), TR (U8 ("Enregistrer")));
        panel->setInitialText (nameEd.getText().trim().isNotEmpty() ? nameEd.getText().trim() : juce::String (TR ("Ma table")));
        juce::Component::SafePointer<TableStudio> safe (this);
        panel->onOk = [safe] (const juce::String& n)
        {
            if (safe == nullptr || n.trim().isEmpty()) return false;
            safe->nameEd.setText (n.trim(), juce::sendNotification);
            safe->saveTable (true);
            return true;
        };
        panel->setLookAndFeel (&getLookAndFeel());
        juce::CallOutBox::launchAsynchronously (std::move (panel), saveBtn.getScreenBounds(), nullptr);
    }

    // verification : AXONE_STUDIOPROF=1 ecrit le temps de paint dans %TEMP%\axone_studio.txt ;
    // AXONE_STUDIODRAG=knob|range|frame|seg simule un glisser continu (60 /s)
    struct DragSim : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } dragSim;
    bool profiling = juce::SystemStats::getEnvironmentVariable ("AXONE_STUDIOPROF", {}).isNotEmpty();
    int paints = 0, frameCaches = 0, layerCaches = 0, ticks = 0;
    double frameMs = 0.0, layerMs = 0.0, tickMs = 0.0;
    double paintMs = 0.0, profStart = juce::Time::getMillisecondCounterHiRes();
    void startDragSim()
    {
        const auto mode = juce::SystemStats::getEnvironmentVariable ("AXONE_STUDIODRAG", {});
        if (mode.isEmpty()) return;
        dragSim.fn = [this, mode]
        {
            const float u = 0.5f + 0.5f * std::sin ((float) juce::Time::getMillisecondCounterHiRes() * 0.002f);
            if (mode == "frame")
            {
                proc.studioFrame = juce::roundToInt (u * (float) (m.frames - 1));
                dirtyCur = true;
                repaint();
                return;
            }
            if (mode == "seg")
            {
                if (m.segs.size() < 2) addSegment();
                const float sum = m.segs[0].share + m.segs[1].share;
                m.segs[0].share = sum * (0.25f + 0.5f * u);
                m.segs[1].share = sum - m.segs[0].share;
                rebuild (true);   // comme le glisser d'un separateur
                dirtyBack = dirtyCur = true;
                return;
            }
            if (mode == "range") m.segs[(size_t) sel].layers[0].c1 = 1.0f + 7.0f * u;
            else m.fold = u;
            dirtyBack = dirtyCur = true;
            repaint();
        };
        dragSim.startTimerHz (60);
    }

    int sel = 0, pick = -1, pickFam = 0;
    bool sweep = false, needRebuild = false, dirtyBack = true, dirtyCur = true, lastDark = false;
    juce::String status;
    double statusUntil = 0.0;
    std::set<juce::String> writtenFiles;   // fichiers ecrits par le studio (les reecrire ne demande rien)

    // ---- 1.1.61 : images en cache (voir paintStudio)
    static constexpr float kThumbBox = 40.0f;
    juce::Image frameImg, bgImg, thumbImg, pickImg;
    juce::Rectangle<float> pickArea;
    float cacheScale = 0.0f;
    int frameW = 0, frameH = 0;
    juce::int64 frameSig = 0;
    bool layerDirty = true, viewsDirty = true, timelineDirty = true;
    juce::Image viewsImg, timelineImg;
    juce::Rectangle<float> viewsArea, timelineArea;

    // ---- affichage : images de fond (vue 3D) et image courante, a 256 points
    static constexpr int kDisp = 256, kBack = 40, kHarm = 48;
    std::vector<std::vector<float>> back;
    std::vector<float> backPos;
    std::vector<float> cur = std::vector<float> (kDisp, 0.0f);
    float spec[kHarm] {};

    // ---- geometrie
    juce::Rectangle<float> lblFrames, lblSize, v3d, vWave, vSpec, lblImage, sliderR, lblNote, lblTable, barR,
                           layerPanel, segCard, globCard, addLayerR, popR;
    struct Choice { juce::Rectangle<float> r; juce::String text; bool on = false, mono = false; juce::Colour led; bool hasLed = false; };
    struct Knob { juce::Rectangle<float> r; juce::String label; float* v = nullptr; float a = 0, b = 1, def = 0; bool bip = false;
                  // 1.1.61 : image de la molette (ombres comprises), refaite seulement quand sa valeur change
                  mutable juce::Image img; mutable float imgPos = -1.0f, imgScale = 0.0f; mutable juce::int64 imgSig = 0;
                  std::function<juce::String (float)> fmt; juce::Colour col; bool small = false; };
    struct Range { juce::Rectangle<float> labelR, valueR, track; juce::String name; float* v0 = nullptr; float* v1 = nullptr; float a = 0, b = 1;
                   bool active = true; std::function<juce::String (float)> fmt; };
    struct Card { juce::Rectangle<float> r, led, shape, mini, remove; int li = 0; Range ranges[3]; };
    struct Block { juce::Rectangle<float> r; int si = 0; };
    struct Hit
    {
        juce::Rectangle<float> r;
        std::function<void (const juce::MouseEvent&)> down, drag;
        std::function<void()> dbl;
        juce::MouseCursor::StandardCursorType cursor = juce::MouseCursor::PointingHandCursor;
    };
    std::vector<Choice> choices;
    std::vector<Knob> knobs;
    std::vector<Card> cards;
    std::vector<Block> blocks;
    std::vector<juce::Rectangle<float>> dividers;
    std::vector<Hit> hits;
    std::optional<Hit> active;
    std::vector<std::pair<juce::Rectangle<float>, int>> famR, shapeR;   // selecteur de forme

    //==========================================================================
    static juce::Colour layerColour (int i)
    {
        static const juce::uint32 l[] { 0xff0e8c83, 0xff7048e8, 0xffc27a00, 0xffc2255c }, d[] { 0xff3cc6ba, 0xffb197fc, 0xfff0a83a, 0xfff783ac };
        return juce::Colour ((Soft::dark ? d : l)[i & 3]);
    }
    static juce::Colour segColour (int i)
    {
        static const juce::uint32 l[] { 0xff1c7ed6, 0xffb08900, 0xff2b8a3e, 0xffae3ec9 }, d[] { 0xff74c0fc, 0xffffd43b, 0xff8ce99a, 0xffe599f7 };
        return juce::Colour ((Soft::dark ? d : l)[i & 3]);
    }
    static juce::String comma (float x, int dec) { return juce::String (x, dec).replaceCharacter ('.', ','); }
    static juce::String count (float x) { return std::abs (x - std::round (x)) < 0.05f ? juce::String (juce::roundToInt (x)) : comma (x, 1); }
    static juce::String pct (float x) { return juce::String (juce::roundToInt (x * 100.0f)) + " %"; }
    static juce::String sgn (float x) { return (x > 0.004f ? "+" : "") + comma (x, 2); }

    void styleEditor()
    {
        lastDark = Soft::dark;
        nameEd.setColour (juce::TextEditor::backgroundColourId, Soft::insetBg);
        nameEd.setColour (juce::TextEditor::textColourId, Soft::ink);
        nameEd.setColour (juce::TextEditor::outlineColourId, Soft::track);
        nameEd.setColour (juce::TextEditor::focusedOutlineColourId, Soft::accent);
        nameEd.setColour (juce::TextEditor::highlightColourId, Soft::accent.withAlpha (0.3f));
        nameEd.setColour (juce::CaretComponent::caretColourId, Soft::ink);
        nameEd.applyColourToAllText (Soft::ink);
    }
    void label (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j)
    {
        g.setColour (Soft::muted);
        g.setFont (Soft::font (11.0f, true));
        g.drawText (t, r, j);
    }
    void setStatus (const juce::String& s) { status = s; statusUntil = juce::Time::getMillisecondCounterHiRes() + 4000.0; repaint(); }
    void changed() { dirtyBack = dirtyCur = true; }

    //==========================================================================
    // geometrie et zones cliquables, refaites a chaque changement de structure (pas pendant un glisser)
    void rebuild (bool timelineOnly = false)
    {
        const float W = (float) getWidth(), H = (float) getHeight();
        if (W < 400.0f) return;
        sel = juce::jlimit (0, (int) m.segs.size() - 1, sel);
        choices.clear(); knobs.clear(); cards.clear(); blocks.clear(); dividers.clear(); hits.clear(); famR.clear(); shapeR.clear();
        addLayerR = {}; popR = {};

        // ---- en-tete
        closeBtn.setBounds (juce::roundToInt (W) - 28 - 38, 21, 38, 38);
        saveBtn.setBounds (closeBtn.getX() - 12 - 124, 22, 124, 36);
        loadBtn.setBounds (saveBtn.getX() - 10 - 132, 22, 132, 36);
        redoBtn.setBounds (loadBtn.getX() - 10 - 36, 22, 36, 36);   // 1.1.62 : annuler / retablir
        undoBtn.setBounds (redoBtn.getX() - 4 - 36, 22, 36, 36);
        nameEd.setBounds (246, 24, 190, 34);
        lblFrames = { 440.0f, 24.0f, 62.0f, 34.0f };
        static const int frameOpts[] { 32, 64, 128, 256 };
        for (int i = 0; i < 4; ++i)
        {
            const int n = frameOpts[i];
            addChoice ({ 510.0f + (float) i * 52.0f, 24.0f, 48.0f, 34.0f }, juce::String (n), m.frames == n, true, [this, n]
            {
                const float t = m.frames > 1 ? (float) proc.studioFrame / (float) (m.frames - 1) : 0.0f;
                m.frames = n;
                proc.studioFrame = juce::roundToInt (t * (float) (n - 1));
                changed(); needRebuild = true;
            });
        }
        lblSize = { 718.0f, 24.0f, 70.0f, 34.0f };

        // ---- ecrans
        v3d = { 24.0f, 74.0f, 540.0f, 262.0f };
        vWave = { 578.0f, 74.0f, 290.0f, 262.0f };
        vSpec = { 882.0f, 74.0f, W - 24.0f - 882.0f, 262.0f };

        // ---- transport
        lblImage = { 24.0f, 350.0f, 60.0f, 40.0f };
        sliderR = { 86.0f, 350.0f, 540.0f, 40.0f };
        {
            Hit h; h.r = sliderR; h.cursor = juce::MouseCursor::LeftRightResizeCursor;
            h.down = [this] (const juce::MouseEvent& e) { frameFromX (e.position.x); };
            h.drag = [this] (const juce::MouseEvent& e) { frameFromX (e.position.x); };
            hits.push_back (h);
        }
        {
            Choice c; c.r = { 640.0f, 352.0f, 132.0f, 36.0f }; c.text = TR ("Balayage"); c.on = sweep; c.hasLed = true; c.led = sweep ? Soft::accent : Soft::track;
            choices.push_back (c);
            Hit h; h.r = c.r; h.down = [this] (const juce::MouseEvent&) { sweep = ! sweep; needRebuild = true; };
            hits.push_back (h);
        }
        // 1.1.85 : Balayage, Play, puis la note (C2 au depart)
        lblNote = { 892.0f, 350.0f, 54.0f, 40.0f };
        static const char* notes[] { "C2", "C3", "C4", "C5" };
        for (int i = 0; i < 4; ++i)
            addChoice ({ 950.0f + (float) i * 50.0f, 352.0f, 46.0f, 36.0f }, notes[i], proc.studioNote == i, true, [this, i]
            {
                proc.studioNote = i; updateFreq(); needRebuild = true;
            });
        {
            const bool on = proc.studioPlay.load();
            Choice c; c.r = { 780.0f, 352.0f, 104.0f, 36.0f }; c.text = on ? "Stop" : "Play"; c.on = on; c.hasLed = true;
            c.led = on ? Soft::accent : Soft::track;
            choices.push_back (c);
            Hit h; h.r = c.r; h.down = [this] (const juce::MouseEvent&)
            {
                const bool on2 = ! proc.studioPlay.load();
                if (on2) { updateFreq(); pushPreview(); }
                proc.studioPlay = on2;
                needRebuild = true;
            };
            hits.push_back (h);
        }

        // ---- ligne de la table : segments cote a cote, separateurs a glisser
        lblTable = { 24.0f, 404.0f, 60.0f, 58.0f };
        delSegBtn.setBounds (juce::roundToInt (W) - 24 - 104, 413, 104, 40);
        addSegBtn.setBounds (delSegBtn.getX() - 8 - 128, 413, 128, 40);
        addSegBtn.setEnabled (m.segs.size() < (size_t) Studio::kMaxSegs);
        delSegBtn.setEnabled (m.segs.size() > 1);
        barR = { 86.0f, 404.0f, (float) addSegBtn.getX() - 12.0f - 86.0f, 58.0f };
        {
            const auto in = barR.reduced (4.0f);
            float total = 0.0f;
            for (auto& s : m.segs) total += s.share;
            float x = in.getX();
            for (int i = 0; i < (int) m.segs.size(); ++i)
            {
                const float w = in.getWidth() * m.segs[(size_t) i].share / total;
                Block bl; bl.r = { x, in.getY(), w, in.getHeight() }; bl.si = i;
                blocks.push_back (bl);
                Hit h; h.r = bl.r.reduced (2.0f, 0.0f); h.down = [this, i] (const juce::MouseEvent&) { sel = i; pick = -1; needRebuild = true; };
                hits.push_back (h);
                x += w;
                if (i + 1 < (int) m.segs.size())
                {
                    const auto d = juce::Rectangle<float> (x - 6.0f, in.getY() + 4.0f, 12.0f, in.getHeight() - 8.0f);
                    dividers.push_back (d);
                    Hit hd; hd.r = d; hd.cursor = juce::MouseCursor::LeftRightResizeCursor;
                    auto st = std::make_shared<std::pair<float, float>>();
                    const float span = in.getWidth();
                    hd.down = [this, i, st] (const juce::MouseEvent&) { *st = { m.segs[(size_t) i].share, m.segs[(size_t) i + 1].share }; };
                    hd.drag = [this, i, st, span, total] (const juce::MouseEvent& e)
                    {
                        const float sum = st->first + st->second, mn = 0.06f * total;
                        const float a = juce::jlimit (mn, sum - mn, st->first + (float) e.getDistanceFromDragStartX() / span * total);
                        m.segs[(size_t) i].share = a;
                        m.segs[(size_t) i + 1].share = sum - a;
                        rebuild (true);   // 1.1.61 : seule la ligne de la table change
                    };
                    hits.push_back (hd);
                }
            }
        }

        // ---- calques du segment choisi
        layerPanel = { 24.0f, 478.0f, 736.0f, H - 24.0f - 478.0f };
        auto& seg = m.segs[(size_t) sel];
        float cy = layerPanel.getY() + 46.0f;
        for (int li = 0; li < (int) seg.layers.size(); ++li)
        {
            buildCard (li, { layerPanel.getX() + 16.0f, cy, layerPanel.getWidth() - 32.0f, 92.0f });
            cy += 102.0f;
        }
        if (seg.layers.size() < (size_t) Studio::kMaxLayers)
        {
            addLayerR = { layerPanel.getX() + 16.0f, cy, layerPanel.getWidth() - 32.0f, 46.0f };
            Hit h; h.r = addLayerR; h.down = [this] (const juce::MouseEvent&)
            {
                auto& s = m.segs[(size_t) sel];
                if (s.layers.size() >= (size_t) Studio::kMaxLayers) return;
                s.layers.push_back (Studio::Model::layer ("tri", 1, 3, 1, 1, 0, 0, 0.6f, Studio::M_ADD));
                changed(); needRebuild = true;
            };
            hits.push_back (h);
        }

        // ---- reglages du segment
        segCard = { 776.0f, 478.0f, W - 24.0f - 776.0f, 262.0f };
        {
            const float x0 = segCard.getX() + 16.0f, w = segCard.getWidth() - 32.0f;
            const juce::String dirs[] { TR ("Avant"), TR (U8 ("Arri\xc3\xa8re")), TR ("Aller-retour") };
            for (int i = 0; i < 3; ++i)
                addChoice ({ x0 + (float) i * (w + 8.0f) / 3.0f, segCard.getY() + 46.0f, (w - 16.0f) / 3.0f, 34.0f }, dirs[i], seg.dir == i, false,
                           [this, i] { m.segs[(size_t) sel].dir = i; changed(); needRebuild = true; });
            const juce::String trans[] { TR (U8 ("Gliss\xc3\xa9")), TR ("Fondu"), TR (U8 ("Compress\xc3\xa9")) };
            for (int i = 0; i < 3; ++i)
                addChoice ({ x0 + (float) i * (w + 8.0f) / 3.0f, segCard.getY() + 88.0f, (w - 16.0f) / 3.0f, 34.0f }, trans[i], seg.trans == i, false,
                           [this, i] { m.segs[(size_t) sel].trans = i; changed(); needRebuild = true; });
            const float cw = w / 4.0f, ky = segCard.getY() + 134.0f;
            addKnob ({ x0, ky, cw, 96.0f }, "PHASE", &seg.phase, 0.0f, 1.0f, 0.0f, false, [] (float v) { return juce::String (juce::roundToInt (v * 360.0f)) + U8 ("\xc2\xb0"); }, Soft::accent);
            addKnob ({ x0 + cw, ky, cw, 96.0f }, TR ("MOUVEMENT"), &seg.motion, -4.0f, 4.0f, 0.0f, true, sgn, Soft::accent);
            auto toggle = [this] (juce::Rectangle<float> r, const juce::String& t, bool on, std::function<void()> act)
            {
                Choice c; c.r = r; c.text = t; c.on = on; c.hasLed = true; c.led = on ? Soft::accent : Soft::track;
                choices.push_back (c);
                Hit h; h.r = r; h.down = [act] (const juce::MouseEvent&) { act(); };
                hits.push_back (h);
            };
            toggle ({ x0 + 2.0f * cw + 4.0f, ky + 26.0f, cw - 8.0f, 36.0f }, TR ("Inverser"), seg.inv, [this] { m.segs[(size_t) sel].inv = ! m.segs[(size_t) sel].inv; changed(); needRebuild = true; });
            toggle ({ x0 + 3.0f * cw + 4.0f, ky + 26.0f, cw - 8.0f, 36.0f }, TR ("Miroir"), seg.mir, [this] { m.segs[(size_t) sel].mir = ! m.segs[(size_t) sel].mir; changed(); needRebuild = true; });
        }
        // ---- sur toute la table
        globCard = { 776.0f, 754.0f, W - 24.0f - 776.0f, H - 24.0f - 754.0f };
        // 1.1.70 : deux pages de 4 knobs ; le bouton HYPERCOMB passe de l'une a l'autre
        addChoice ({ globCard.getRight() - 156.0f, globCard.getY() + 10.0f, 140.0f, 28.0f }, "HYPERCOMB", combPage, false,
                   [this] { combPage = ! combPage; needRebuild = true; });
        if (combPage)
        {
            const float x0 = globCard.getX() + 16.0f, cw = (globCard.getWidth() - 32.0f) / 4.0f, ky = globCard.getY() + 48.0f;
            addKnob ({ x0, ky, cw, 96.0f }, TR ("DOSAGE"), &m.comb, 0.0f, 1.0f, 0.0f, false, [] (float v) { return v < 0.005f ? juce::String ("Off") : pct (v); }, Soft::accent);
            addKnob ({ x0 + cw, ky, cw, 96.0f }, TR (U8 ("\xc3\x89" "CART")), &m.combTeeth, 2.0f, 32.0f, 6.0f, false, [] (float v) { return juce::String (v, 1).replaceCharacter ('.', ','); }, Soft::accent);
            addKnob ({ x0 + 2.0f * cw, ky, cw, 96.0f }, TR ("PEIGNES"), &m.combStack, 1.0f, 4.0f, 2.0f, false, [] (float v) { return juce::String (juce::roundToInt (v)); }, Soft::accent);
            addKnob ({ x0 + 3.0f * cw, ky, cw, 96.0f }, TR ("BALAYAGE"), &m.combMove, 0.0f, 1.0f, 0.5f, false, pct, Soft::accent);
        }
        else
        {
            const float x0 = globCard.getX() + 16.0f, cw = (globCard.getWidth() - 32.0f) / 4.0f, ky = globCard.getY() + 48.0f;
            addKnob ({ x0, ky, cw, 96.0f }, "FOLD", &m.fold, 0.0f, 1.0f, 0.0f, false, [] (float v) { return v < 0.005f ? juce::String ("Off") : pct (v); }, Soft::accent);
            addKnob ({ x0 + cw, ky, cw, 96.0f }, "BEND", &m.bend, -1.0f, 1.0f, 0.0f, true, [] (float v) { return std::abs (v) < 0.01f ? juce::String ("0") : sgn (v); }, Soft::accent);
            addKnob ({ x0 + 2.0f * cw, ky, cw, 96.0f }, "CRUSH", &m.crush, 16.0f, 2.0f, 16.0f, false, [] (float v) { return v > 15.5f ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " bits"; }, Soft::accent);
            addKnob ({ x0 + 3.0f * cw, ky, cw, 96.0f }, TR (U8 ("FONDU SEG.")), &m.xf, 0.0f, 0.5f, 0.15f, false, pct, Soft::accent);
        }

        // ---- selecteur de forme (par-dessus tout, en dernier)
        if (pick >= 0 && pick < (int) cards.size())
        {
            const auto& c = cards[(size_t) pick];
            const float pw = 600.0f, ph = 12.0f + 8.0f * 34.0f + 8.0f;
            const float py = pick == 0 ? c.shape.getBottom() + 6.0f : c.r.getY() + 4.0f - ph;
            popR = { c.r.getX() + 6.0f, py, pw, ph };
            hits.push_back ({ popR, {}, {}, {}, juce::MouseCursor::NormalCursor });   // le fond du selecteur prend le clic
            for (int f = 0; f < Studio::kFamilies; ++f)
            {
                const juce::Rectangle<float> r (popR.getX() + 12.0f, popR.getY() + 12.0f + (float) f * 34.0f, 178.0f, 30.0f);
                famR.push_back ({ r, f });
                Hit h; h.r = r; h.down = [this, f] (const juce::MouseEvent&) { pickFam = f; needRebuild = true; };
                hits.push_back (h);
            }
            const auto& S = Studio::shapes();
            int n = 0;
            const float gx = popR.getX() + 202.0f, gw = (popR.getRight() - 12.0f - gx - 8.0f) / 2.0f;
            for (int si = 0; si < (int) S.size(); ++si)
            {
                if (S[(size_t) si].fam != pickFam) continue;
                const juce::Rectangle<float> r (gx + (float) (n % 2) * (gw + 8.0f), popR.getY() + 12.0f + (float) (n / 2) * 34.0f, gw, 30.0f);
                shapeR.push_back ({ r, si });
                Hit h; h.r = r; h.down = [this, si, li = pick] (const juce::MouseEvent&) { setShape (li, si); pick = -1; needRebuild = true; };
                hits.push_back (h);
                ++n;
            }
        }
        timelineDirty = true;
        if (! timelineOnly) layerDirty = true;
        repaint();
    }

    void addChoice (juce::Rectangle<float> r, const juce::String& t, bool on, bool mono, std::function<void()> act)
    {
        Choice c; c.r = r; c.text = t; c.on = on; c.mono = mono;
        choices.push_back (c);
        Hit h; h.r = r; h.down = [act] (const juce::MouseEvent&) { act(); };
        hits.push_back (h);
    }

    // molette : glisser vers le haut / le bas (200 px = toute la course), double-clic = valeur de depart
    void addKnob (juce::Rectangle<float> area, const juce::String& lab, float* v, float a, float b, float def, bool bip,
                  std::function<juce::String (float)> fmt, juce::Colour col, bool small = false)
    {
        Knob k; k.r = area; k.label = lab; k.v = v; k.a = a; k.b = b; k.def = def; k.bip = bip; k.fmt = fmt; k.col = col; k.small = small;
        knobs.push_back (k);
        const float ks = small ? 44.0f : 56.0f;
        Hit h; h.r = juce::Rectangle<float> (ks + 8.0f, ks + 8.0f).withCentre ({ area.getCentreX(), area.getY() + ks * 0.5f });
        h.cursor = juce::MouseCursor::UpDownResizeCursor;
        auto start = std::make_shared<float> (0.0f);
        h.down = [v, start] (const juce::MouseEvent&) { *start = *v; };
        h.drag = [v, start, a, b] (const juce::MouseEvent& e)
        {
            const float u0 = (*start - a) / (b - a);
            const float u = juce::jlimit (0.0f, 1.0f, u0 - (float) e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 800.0f : 200.0f));
            *v = a + u * (b - a);
        };
        h.dbl = [v, def] { *v = def; };
        hits.push_back (h);
    }

    void buildCard (int li, juce::Rectangle<float> r)
    {
        auto& seg = m.segs[(size_t) sel];
        auto& l = seg.layers[(size_t) li];
        const auto& S = Studio::shapes()[(size_t) l.shape];
        Card c; c.r = r; c.li = li;
        const float x = r.getX(), y = r.getY();
        c.led = { x + 10.0f, y + 12.0f, 26.0f, 26.0f };
        c.shape = { x + 42.0f, y + 9.0f, 128.0f, 32.0f };
        c.mini = { x + 180.0f, y + 10.0f, 60.0f, 72.0f };
        c.remove = { x + r.getWidth() - 30.0f, y + 34.0f, 24.0f, 26.0f };
        {
            Hit h; h.r = c.led; h.down = [this, li] (const juce::MouseEvent&) { auto& L = m.segs[(size_t) sel].layers[(size_t) li]; L.on = ! L.on; changed(); needRebuild = true; };
            hits.push_back (h);
            Hit hs; hs.r = c.shape; hs.down = [this, li, f = S.fam] (const juce::MouseEvent&) { pick = pick == li ? -1 : li; pickFam = f; needRebuild = true; };
            hits.push_back (hs);
            Hit hr; hr.r = c.remove; hr.down = [this, li] (const juce::MouseEvent&)
            {
                auto& s = m.segs[(size_t) sel];
                if (s.layers.size() <= 1) return;
                s.layers.erase (s.layers.begin() + li);
                pick = -1; changed(); needRebuild = true;
            };
            hits.push_back (hr);
        }
        // melange avec les calques du dessus (le premier est la base)
        if (li > 0)
        {
            static const char* modes[] { "+", "\xc3\x97", "min", "max", "AM" };
            for (int k = 0; k < 5; ++k)
                addChoice ({ x + 10.0f + (float) k * 32.0f, y + 52.0f, 30.0f, 28.0f }, U8 (modes[k]), l.mode == k, true,
                           [this, li, k] { m.segs[(size_t) sel].layers[(size_t) li].mode = k; changed(); needRebuild = true; });
        }
        // faders a deux poignees : debut (pleine) et fin (anneau) du segment
        auto pf = [&S]
        {
            const float span = S.pb - S.pa;
            if (span <= 1.01f) return S.pa < 0.0f ? std::function<juce::String (float)> ([] (float v) { return comma (v, 2); })
                                                  : std::function<juce::String (float)> ([] (float v) { return pct (v); });
            if (span >= 20.0f) return std::function<juce::String (float)> ([] (float v) { return juce::String (juce::roundToInt (v)); });
            return std::function<juce::String (float)> (count);
        }();
        struct Def { juce::String name; float* v0; float* v1; float a, b; bool active; std::function<juce::String (float)> fmt; };
        const Def defs[3] { { TR ("COMPTE"), &l.c0, &l.c1, 1.0f, 16.0f, true, count },
                            { TR ("LARGEUR"), &l.w0, &l.w1, 0.05f, 1.0f, true, [] (float v) { return comma (v, 2); } },
                            { S.pname != nullptr ? TR (U8 (S.pname)) : TR (U8 ("R\xc3\x89GLAGE")), &l.x0, &l.x1, S.pa, S.pb, S.pname != nullptr, pf } };
        for (int k = 0; k < 3; ++k)
        {
            const float rx = x + 252.0f + (float) k * 122.0f;
            auto& R = c.ranges[k];
            R.name = defs[k].name; R.v0 = defs[k].v0; R.v1 = defs[k].v1; R.a = defs[k].a; R.b = defs[k].b; R.active = defs[k].active; R.fmt = defs[k].fmt;
            R.labelR = { rx, y + 8.0f, 112.0f, 18.0f };
            R.valueR = { rx, y + 26.0f, 112.0f, 18.0f };
            R.track = { rx, y + 50.0f, 112.0f, 30.0f };
            if (! R.active) continue;
            Hit h; h.r = R.track.expanded (4.0f, 0.0f); h.cursor = juce::MouseCursor::LeftRightResizeCursor;
            auto st = std::make_shared<std::pair<float*, float>>();
            const auto tr = R.track; const float a = R.a, b = R.b;
            float* p0 = R.v0; float* p1 = R.v1;
            h.down = [st, tr, a, b, p0, p1] (const juce::MouseEvent& e)
            {
                const float x0 = trackX (tr, a, b, *p0), x1 = trackX (tr, a, b, *p1);
                // la poignee la plus proche ; superposees : celle de fin si on part vers la droite... on choisit la fin
                float* p = std::abs (e.position.x - x1) <= std::abs (e.position.x - x0) ? p1 : p0;
                *st = { p, *p };
            };
            h.drag = [st, tr, a, b] (const juce::MouseEvent& e)
            {
                const float len = tr.getWidth() - 16.0f;
                const float u0 = (st->second - a) / (b - a);
                const float u = juce::jlimit (0.0f, 1.0f, u0 + (float) e.getDistanceFromDragStartX() / (e.mods.isShiftDown() ? len * 4.0f : len));
                *st->first = a + u * (b - a);
            };
            h.dbl = [p0, p1, k, a]
            {
                // double-clic : debut = fin (plus de mouvement), COMPTE revient a 1
                if (k == 0) { *p0 = 1.0f; *p1 = 1.0f; } else *p1 = *p0;
                juce::ignoreUnused (a);
            };
            hits.push_back (h);
        }
        cards.push_back (c);
        addKnob ({ x + r.getWidth() - 86.0f, y + 6.0f, 56.0f, 86.0f }, TR ("NIVEAU"), &l.gain, 0.0f, 1.0f, 1.0f, false, pct, layerColour (li), true);
    }
    static float trackX (juce::Rectangle<float> tr, float a, float b, float v)
    {
        return tr.getX() + 8.0f + juce::jlimit (0.0f, 1.0f, (v - a) / (b - a)) * (tr.getWidth() - 16.0f);
    }

    void setShape (int li, int si)
    {
        auto& l = m.segs[(size_t) sel].layers[(size_t) li];
        const auto& S = Studio::shapes()[(size_t) si];
        l.shape = si;
        if (S.pname != nullptr) { l.x0 = S.pd; l.x1 = S.pa + (S.pb - S.pa) * 0.85f; }
        changed();
    }

    void frameFromX (float px)
    {
        const float u = juce::jlimit (0.0f, 1.0f, (px - sliderR.getX() - 12.0f) / (sliderR.getWidth() - 24.0f));
        proc.studioFrame = juce::roundToInt (u * (float) (m.frames - 1));
        dirtyCur = true;
    }

    void addSegment()
    {
        if (m.segs.size() >= (size_t) Studio::kMaxSegs) return;
        auto& last = m.segs.back();
        const float h = last.share * 0.5f;
        last.share = h;
        Studio::Segment s;
        s.name = "Segment " + juce::String ((int) m.segs.size() + 1);
        s.share = h;
        s.layers = { Studio::Model::layer ("sin", 1, 6, 1, 1, 0, 0, 1, Studio::M_ADD) };
        m.segs.push_back (s);
        sel = (int) m.segs.size() - 1;
        pick = -1;
        changed(); rebuild();
    }
    void removeSegment()
    {
        if (m.segs.size() < 2) return;
        const float gone = m.segs[(size_t) sel].share;
        m.segs.erase (m.segs.begin() + sel);
        sel = juce::jmax (0, sel - 1);
        m.segs[(size_t) sel].share += gone;
        pick = -1;
        changed(); rebuild();
    }

    //==========================================================================
    // ecoute : note de la touche choisie (C2..C5), accordee comme le synthe (Options > Accordage)
    void updateFreq()
    {
        static const float f[] { 65.406f, 130.813f, 261.626f, 523.251f };
        proc.studioFreq = f[juce::jlimit (0, 3, proc.studioNote)] * proc.tuneA4 / 440.0f;
    }
    void pushPreview()
    {
        std::vector<float> fr ((size_t) Wavetable::N);
        Studio::renderFrame (m, juce::jlimit (0, m.frames - 1, proc.studioFrame), Wavetable::N, fr.data());
        proc.setStudioPreview (Wavetable::fromFrames (fr, 1, "studio", "studio"));
    }

    void timerCallback() override
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        tick();
        if (profiling) { tickMs += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0; ++ticks; }
    }
    void tick()
    {
        if (Soft::dark != lastDark) { styleEditor(); rebuild(); }
        if (status.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() > statusUntil) { status = {}; repaint(); }
        if (sweep && m.frames > 1)
        {
            proc.studioFrame = (proc.studioFrame + juce::jmax (1, m.frames / 90)) % m.frames;
            dirtyCur = true;
        }
        if (! dirtyBack && ! dirtyCur) return;
        viewsDirty = true;
        const int N = juce::jmax (1, m.frames);
        proc.studioFrame = juce::jlimit (0, N - 1, proc.studioFrame);
        if (dirtyBack)
        {
            const int LN = juce::jmin (N, kBack);
            back.assign ((size_t) LN, std::vector<float> (kDisp, 0.0f));
            backPos.assign ((size_t) LN, 0.0f);
            for (int j = 0; j < LN; ++j)
            {
                const int fi = LN > 1 ? juce::roundToInt ((float) j * (float) (N - 1) / (float) (LN - 1)) : 0;
                Studio::renderFrame (m, fi, kDisp, back[(size_t) j].data());
                backPos[(size_t) j] = N > 1 ? (float) fi / (float) (N - 1) : 0.0f;
            }
        }
        Studio::renderFrame (m, proc.studioFrame, kDisp, cur.data());
        // harmoniques de l'image affichee
        float mx = 1e-9f;
        for (int h = 1; h <= kHarm; ++h)
        {
            double a = 0.0, bb = 0.0;
            for (int k = 0; k < kDisp; ++k)
            {
                const double ph = juce::MathConstants<double>::twoPi * h * k / kDisp;
                a += cur[(size_t) k] * std::cos (ph); bb += cur[(size_t) k] * std::sin (ph);
            }
            spec[h - 1] = (float) std::hypot (a, bb);
            mx = juce::jmax (mx, spec[h - 1]);
        }
        for (auto& s : spec) s /= mx;
        if (proc.studioPlay.load()) pushPreview();
        dirtyBack = dirtyCur = false;
        repaint (v3d.getSmallestIntegerContainer().expanded (2));
        repaint (vWave.getSmallestIntegerContainer().expanded (2));
        repaint (vSpec.getSmallestIntegerContainer().expanded (2));
        repaint (sliderR.getSmallestIntegerContainer().expanded (2));
        repaint (barR.getSmallestIntegerContainer().expanded (6));
        repaint (layerPanel.getSmallestIntegerContainer());
    }

    //==========================================================================
    // enregistrement : %APPDATA%\SideKeySystem\Axone\Tables\<nom>.wav (Mes tables)
    juce::File saveTable (bool announce)
    {
        auto name = nameEd.getText().trim();
        if (name.isEmpty()) name = TR ("Ma table");
        m.name = name;
        const auto folder = Wavetable::userFolder();
        auto f = folder.getChildFile (juce::File::createLegalFileName (name) + ".wav");
        // un fichier qui n'a pas ete ecrit par le studio (une table importee) n'est jamais ecrase
        if (f.existsAsFile() && writtenFiles.count (f.getFullPathName()) == 0)
            f = folder.getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav", false);
        const int N = juce::jmax (1, m.frames);
        std::vector<float> data ((size_t) N * Wavetable::N);
        for (int fi = 0; fi < N; ++fi) Studio::renderFrame (m, fi, Wavetable::N, data.data() + (size_t) fi * Wavetable::N);
        if (! Studio::writeWav (f, data, Wavetable::N))
        {
            setStatus (TR (U8 ("Impossible d'\xc3\xa9" "crire ")) + f.getFileName());
            return {};
        }
        writtenFiles.insert (f.getFullPathName());
        if (announce) setStatus (TR (U8 ("Enregistr\xc3\xa9" "e dans Mes tables : ")) + f.getFileNameWithoutExtension());
        if (onTablesChanged) onTablesChanged();
        return f;
    }

    void showLoadMenu()
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        menu.addSectionHeader (TR ("Charger la table dans"));
        menu.addItem (1, "OSC 1 · Table 1");
        menu.addItem (3, "OSC 1 · Table 2");
        menu.addItem (2, "OSC 2 · Table 1");
        menu.addItem (4, "OSC 2 · Table 2");
        juce::Component::SafePointer<TableStudio> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadBtn), [safe] (int id)
        {
            if (safe == nullptr || id <= 0) return;
            const auto f = safe->saveTable (false);
            if (f == juce::File()) return;
            const int slot = id - 1;   // 0 OSC 1 T1, 1 OSC 2 T1, 2 OSC 1 T2, 3 OSC 2 T2
            if (safe->proc.loadTable (slot, f.getFullPathName()))
            {
                static const char* where[] { "OSC 1 \xc2\xb7 Table 1", "OSC 2 \xc2\xb7 Table 1", "OSC 1 \xc2\xb7 Table 2", "OSC 2 \xc2\xb7 Table 2" };
                safe->setStatus (TR (U8 ("Charg\xc3\xa9" "e dans ")) + U8 (where[slot]));
                if (safe->onTablesChanged) safe->onTablesChanged();
            }
        });
    }

    //==========================================================================
    // dessin
    void drawChoice (juce::Graphics& g, const Choice& c)
    {
        Soft::choiceFace (g, c.r.reduced (1.0f), c.on, false);
        auto t = c.r;
        if (c.hasLed)
        {
            const float d = 9.0f;
            const float tw = juce::GlyphArrangement::getStringWidth (Soft::font (12.5f, true), c.text);
            const float x0 = c.r.getCentreX() - (tw + d + 8.0f) * 0.5f;
            g.setColour (c.led);
            g.fillEllipse (x0, c.r.getCentreY() - d * 0.5f, d, d);
            t = c.r.withLeft (x0 + d + 8.0f).withWidth (tw + 4.0f);
        }
        g.setColour (c.on ? Soft::accentDk : Soft::ink);
        g.setFont (c.mono ? Soft::mono (11.5f) : Soft::font (12.5f, true));
        g.drawText (c.text, t, c.hasLed ? juce::Justification::centredLeft : juce::Justification::centred, false);
    }

    void drawKnob (juce::Graphics& g, const Knob& k)
    {
        const float ks = k.small ? 44.0f : 56.0f;
        const auto r = juce::Rectangle<float> (ks, ks).withCentre ({ k.r.getCentreX(), k.r.getY() + ks * 0.5f });
        const float pos = juce::jlimit (0.0f, 1.0f, (*k.v - k.a) / (k.b - k.a));
        // cadran (ombres comprises) en image, refaite seulement quand la valeur change ; textes en direct (nets)
        const auto area = r.expanded (24.0f);
        const juce::int64 sig = frameSig * 31 + Soft::knobStyle;
        if (! k.img.isValid() || pos != k.imgPos || k.imgScale != cacheScale || k.imgSig != sig)
        {
            k.imgPos = pos; k.imgScale = cacheScale; k.imgSig = sig;
            k.img = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (area.getWidth() * cacheScale)),
                                 juce::jmax (1, juce::roundToInt (area.getHeight() * cacheScale)), true, juce::SoftwareImageType());
            juce::Graphics ig (k.img);
            ig.addTransform (juce::AffineTransform::translation (-area.getX(), -area.getY()).scaled (cacheScale));
            if (Soft::knobStyle >= 1 && Soft::knobStyle <= 3) Soft::realKnob (ig, r, pos, k.bip, true, k.col, Soft::knobStyle);
            else Soft::alphaKnob (ig, r, pos, k.bip, true, k.col);
        }
        g.drawImage (k.img, area);
        float ty = r.getBottom() + 1.0f;
        if (! k.small)
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (10.5f, true));
            g.drawText (k.label, juce::Rectangle<float> (k.r.getX() - 6.0f, ty, k.r.getWidth() + 12.0f, 16.0f), juce::Justification::centred, false);
            ty += 17.0f;
        }
        g.setColour (Soft::ink);
        g.setFont (Soft::mono (11.0f));
        g.drawText (k.fmt (*k.v), juce::Rectangle<float> (k.r.getX() - 10.0f, ty, k.r.getWidth() + 20.0f, 16.0f), juce::Justification::centred, false);
    }

    static juce::Path wavePath (const std::vector<float>& v, juce::Rectangle<float> r, float amp)
    {
        juce::Path p;
        const int n = (int) v.size();
        for (int k = 0; k <= n; ++k)
        {
            const float x = r.getX() + (float) k / (float) n * r.getWidth();
            const float y = r.getCentreY() - v[(size_t) (k % n)] * amp;
            if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    }
    juce::Path iconPath (int shape, juce::Rectangle<float> r, float p) const
    {
        juce::Path path;
        for (int k = 0; k <= 48; ++k)
        {
            const double u = k == 48 ? 0.99999 : (double) k / 48.0;
            const float y = juce::jlimit (-1.2f, 1.2f, Studio::fn (shape, u, p));
            const float x = r.getX() + (float) k / 48.0f * r.getWidth(), yy = r.getCentreY() - y * r.getHeight() * 0.42f;
            if (k == 0) path.startNewSubPath (x, yy); else path.lineTo (x, yy);
        }
        return path;
    }

    juce::Rectangle<float> specArea() const { return vSpec.reduced (14.0f, 0.0f).withTrimmedTop (40.0f).withTrimmedBottom (30.0f); }
    juce::Rectangle<float> sliderTrack() const { return sliderR.withSizeKeepingCentre (sliderR.getWidth(), 12.0f); }

    void drawViewsLive (juce::Graphics& g)
    {
        const auto stroke = [] (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
        // 3D : de l'arriere vers l'avant, chaque image masque celles de derriere ; l'image affichee en couleur
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (v3d.reduced (3.0f).toNearestInt());
            const float N = (float) juce::jmax (1, m.frames - 1);
            const float fpos = (float) proc.studioFrame / N;
            const float bx0 = v3d.getX() + 22.0f, by0 = v3d.getBottom() - 56.0f, Wv = v3d.getWidth() * 0.68f, A = v3d.getHeight() * 0.16f;
            const float dx = v3d.getWidth() * 0.26f, dy = v3d.getHeight() * 0.46f;
            auto drawLine = [&] (const std::vector<float>& v, float pos, bool current)
            {
                const float bx = bx0 + pos * dx, by = by0 - pos * dy;
                juce::Path p;
                for (int k = 0; k <= 128; ++k)
                {
                    const float y = v[(size_t) juce::jmin (kDisp - 1, k * 2)];
                    const float x = bx + (float) k / 128.0f * Wv, yy = by - y * A;
                    if (k == 0) p.startNewSubPath (x, yy); else p.lineTo (x, yy);
                }
                juce::Path fill (p);
                fill.lineTo (bx + Wv, by + A + 4.0f); fill.lineTo (bx, by + A + 4.0f); fill.closeSubPath();
                g.setColour (Soft::insetBg);
                g.fillPath (fill);
                g.setColour (current ? Soft::accent : Soft::muted.withAlpha (0.5f));
                if (current) g.strokePath (p, stroke (2.4f));
                else g.strokePath (p, juce::PathStrokeType (1.0f));
            };
            bool curDone = false;
            for (int j = (int) back.size() - 1; j >= 0; --j)
            {
                if (! curDone && backPos[(size_t) j] < fpos) { drawLine (cur, fpos, true); curDone = true; }
                drawLine (back[(size_t) j], backPos[(size_t) j], false);
            }
            if (! curDone) drawLine (cur, fpos, true);
        }

        // onde de l'image affichee
        {
            const auto r = vWave.reduced (12.0f, 30.0f);
            auto p = wavePath (cur, r, r.getHeight() * 0.5f);
            juce::Path f (p);
            f.lineTo (r.getRight(), r.getCentreY()); f.lineTo (r.getX(), r.getCentreY()); f.closeSubPath();
            g.setColour (Soft::accent.withAlpha (0.14f));
            g.fillPath (f);
            g.setColour (Soft::accent);
            g.strokePath (p, stroke (2.4f));
        }
        g.setFont (Soft::mono (11.0f));
        Soft::plateText (g, juce::String (proc.studioFrame + 1) + " / " + juce::String (m.frames), vWave.reduced (12.0f, 10.0f).toNearestInt(), juce::Justification::topRight, Soft::ink);

        // harmoniques (dB, 60 dB de plage)
        {
            const auto r = specArea();
            const float bw = r.getWidth() / (float) kHarm;
            for (int h = 0; h < kHarm; ++h)
            {
                const float db = juce::jmax (-60.0f, 20.0f * std::log10 (spec[h] + 1e-9f));
                const float hh = juce::jmax (2.0f, (db + 60.0f) / 60.0f * r.getHeight());
                g.setColour (Soft::accent.withAlpha (h % 2 ? 0.75f : 1.0f));
                g.fillRoundedRectangle (r.getX() + (float) h * bw + bw * 0.15f, r.getBottom() - hh, bw * 0.7f, hh, 1.5f);
            }
        }
    }

    void drawTimelineBlocks (juce::Graphics& g)
    {
        const auto& S = Studio::shapes();
        for (auto& bl : blocks)
        {
            const auto r = bl.r.reduced (2.0f, 0.0f);
            const bool on = bl.si == sel;
            if (on) Soft::inset (g, r, 11.0f, 3, Soft::bg);
            else { juce::Path p; p.addRoundedRectangle (r, 11.0f); FastShadow::draw (g, juce::DropShadow (Soft::shadow, 6, { 2, 2 }), p); FastShadow::draw (g, juce::DropShadow (Soft::light, 6, { -2, -2 }), p); g.setColour (Soft::bg); g.fillPath (p); }
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (r.reduced (8.0f, 2.0f).toNearestInt());
            const auto& seg = m.segs[(size_t) bl.si];
            g.setColour (segColour (bl.si));
            g.fillEllipse (r.getX() + 12.0f, r.getY() + 12.0f, 9.0f, 9.0f);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (12.5f, true));
            g.drawText (seg.name, juce::Rectangle<float> (r.getX() + 27.0f, r.getY() + 4.0f, r.getWidth() - 32.0f, 22.0f), juce::Justification::centredLeft, false);
            juce::StringArray parts;
            for (auto& l : seg.layers) if (l.on) parts.add (TR (U8 (S[(size_t) l.shape].name)));
            g.setColour (Soft::muted);
            g.setFont (Soft::font (10.5f));
            g.drawText (parts.isEmpty() ? juce::String ("vide") : parts.joinIntoString (" + "), juce::Rectangle<float> (r.getX() + 12.0f, r.getY() + 25.0f, r.getWidth() - 16.0f, 18.0f), juce::Justification::centredLeft, false);
        }
        g.setColour (Soft::muted);
        for (auto& d : dividers) g.fillRoundedRectangle (d.withSizeKeepingCentre (4.0f, d.getHeight()), 2.0f);
    }

    // carte d'un calque : partie fixe (en cache) ...
    void drawCardStatic (juce::Graphics& g, const Card& c)
    {
        const auto& seg = m.segs[(size_t) sel];
        const auto& l = seg.layers[(size_t) c.li];
        const auto col = layerColour (c.li);
        juce::Graphics::ScopedSaveState ss (g);
        if (! l.on) g.setOpacity (0.55f);
        {
            juce::Path p; p.addRoundedRectangle (c.r, 14.0f);
            FastShadow::draw (g, juce::DropShadow (Soft::shadow, 8, { 3, 3 }), p);
            FastShadow::draw (g, juce::DropShadow (Soft::light, 8, { -3, -3 }), p);
            g.setColour (Soft::bg);
            g.fillPath (p);
        }
        // allume / coupe
        Soft::choiceFace (g, c.led, false, false);
        g.setColour (l.on ? col : Soft::track);
        g.fillEllipse (c.led.withSizeKeepingCentre (9.0f, 9.0f));
        // forme
        Soft::choiceFace (g, c.shape, pick == c.li, false);
        const auto& S = Studio::shapes()[(size_t) l.shape];
        g.setColour (col);
        g.strokePath (iconPath (l.shape, { c.shape.getX() + 8.0f, c.shape.getY() + 9.0f, 22.0f, 14.0f }, S.pd), juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (Soft::ink);
        g.setFont (Soft::font (12.5f, true));
        g.drawFittedText (TR (U8 (S.name)), juce::Rectangle<int> ((int) c.shape.getX() + 36, (int) c.shape.getY(), (int) c.shape.getWidth() - 52, (int) c.shape.getHeight()), juce::Justification::centredLeft, 1, 0.75f);
        {
            juce::Path a;
            const float ax = c.shape.getRight() - 13.0f, ay = c.shape.getCentreY();
            a.startNewSubPath (ax - 4.0f, ay - 2.0f); a.lineTo (ax, ay + 2.5f); a.lineTo (ax + 4.0f, ay - 2.0f);
            g.setColour (Soft::muted);
            g.strokePath (a, juce::PathStrokeType (1.6f));
        }
        if (c.li == 0)
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (10.0f, true));
            g.drawText (TR (U8 ("BASE DU M\xc3\x89LANGE")), juce::Rectangle<float> (c.r.getX() + 12.0f, c.r.getY() + 54.0f, 160.0f, 24.0f), juce::Justification::centredLeft, false);
        }
        Soft::inset (g, c.mini, 10.0f, 3);   // puits de l'apercu
        for (auto& R : c.ranges)
        {
            const float op = R.active ? 1.0f : 0.35f;
            g.setColour (Soft::muted.withMultipliedAlpha (op));
            g.setFont (Soft::font (10.5f, true));
            g.drawText (R.name, R.labelR, juce::Justification::centredLeft, false);
            Soft::inset (g, R.track.withSizeKeepingCentre (R.track.getWidth(), 8.0f), 4.0f, 2);
        }
        // retirer
        if (seg.layers.size() > 1)
        {
            Soft::choiceFace (g, c.remove, false, false);
            const auto cc = c.remove.getCentre();
            juce::Path x;
            x.startNewSubPath (cc.x - 4.0f, cc.y - 4.0f); x.lineTo (cc.x + 4.0f, cc.y + 4.0f);
            x.startNewSubPath (cc.x + 4.0f, cc.y - 4.0f); x.lineTo (cc.x - 4.0f, cc.y + 4.0f);
            g.setColour (Soft::coral);
            g.strokePath (x, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // ... et partie vivante (apercu, valeurs, poignees)
    void drawCardLive (juce::Graphics& g, const Card& c)
    {
        const auto& seg = m.segs[(size_t) sel];
        const auto& l = seg.layers[(size_t) c.li];
        const auto col = layerColour (c.li);
        juce::Graphics::ScopedSaveState ss (g);
        if (! l.on) g.setOpacity (0.55f);
        // apercu du calque seul (milieu du segment)
        {
            juce::Path p;
            const auto r = c.mini.reduced (5.0f, 8.0f);
            Studio::Layer one = l; one.gain = 1.0f;
            for (int k = 0; k <= 72; ++k)
            {
                const float y = juce::jlimit (-1.2f, 1.2f, Studio::layerValue (one, std::fmod ((double) k / 72.0, 1.0), 0.5f, seg.trans));
                const float x = r.getX() + (float) k / 72.0f * r.getWidth(), yy = r.getCentreY() - y * r.getHeight() * 0.45f;
                if (k == 0) p.startNewSubPath (x, yy); else p.lineTo (x, yy);
            }
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        // faders debut -> fin
        for (auto& R : c.ranges)
        {
            const float op = R.active ? 1.0f : 0.35f;
            g.setColour (Soft::ink.withMultipliedAlpha (op));
            g.setFont (Soft::mono (11.0f));
            g.drawText (R.active ? R.fmt (*R.v0) + U8 (" \xe2\x86\x92 ") + R.fmt (*R.v1) : U8 ("\xe2\x80\x94"), R.valueR, juce::Justification::centredLeft, false);
            if (! R.active) continue;
            const auto tr = R.track.withSizeKeepingCentre (R.track.getWidth(), 8.0f);
            const float xa = trackX (R.track, R.a, R.b, *R.v0), xb = trackX (R.track, R.a, R.b, *R.v1);
            g.setColour (col);
            g.fillRoundedRectangle (juce::jmin (xa, xb) - 2.0f, tr.getY() + 1.0f, std::abs (xb - xa) + 4.0f, tr.getHeight() - 2.0f, 3.0f);
            const float cy = tr.getCentreY();
            g.setColour (col);
            g.fillEllipse (xa - 7.0f, cy - 7.0f, 14.0f, 14.0f);                 // debut : pleine
            g.setColour (Soft::bg);
            g.fillEllipse (xb - 6.0f, cy - 6.0f, 12.0f, 12.0f);                 // fin : anneau
            g.setColour (col);
            g.drawEllipse (xb - 6.0f, cy - 6.0f, 12.0f, 12.0f, 2.6f);
        }
    }

    void drawPicker (juce::Graphics& g)
    {
        juce::Path p; p.addRoundedRectangle (popR, 16.0f);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.6f : 0.28f), 22, { 0, 8 }), p);
        g.setColour (Soft::bg);
        g.fillPath (p);
        g.setColour (Soft::track);
        g.strokePath (p, juce::PathStrokeType (1.0f));
        const auto& S = Studio::shapes();
        const int curShape = pick >= 0 && pick < (int) m.segs[(size_t) sel].layers.size() ? m.segs[(size_t) sel].layers[(size_t) pick].shape : -1;
        for (auto& [r, f] : famR)
        {
            Soft::choiceFace (g, r, f == pickFam, false);
            int n = 0;
            for (auto& s : S) if (s.fam == f) ++n;
            g.setColour (f == pickFam ? Soft::accentDk : Soft::ink);
            g.setFont (Soft::font (12.5f, true));
            g.drawText (TR (U8 (Studio::familyName (f))), r.reduced (10.0f, 0.0f), juce::Justification::centredLeft, false);
            g.setColour (Soft::muted);
            g.setFont (Soft::mono (10.5f));
            g.drawText (juce::String (n), r.reduced (10.0f, 0.0f), juce::Justification::centredRight, false);
        }
        const auto col = layerColour (juce::jmax (0, pick));
        for (auto& [r, si] : shapeR)
        {
            const bool on = si == curShape;
            Soft::choiceFace (g, r, on, false);
            g.setColour (on ? col : Soft::muted);
            g.strokePath (iconPath (si, { r.getX() + 10.0f, r.getY() + 8.0f, 24.0f, 14.0f }, S[(size_t) si].pd), juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (on ? Soft::accentDk : Soft::ink);
            g.setFont (Soft::font (12.5f, true));
            g.drawFittedText (TR (U8 (S[(size_t) si].name)), juce::Rectangle<int> ((int) r.getX() + 42, (int) r.getY(), (int) r.getWidth() - 48, (int) r.getHeight()), juce::Justification::centredLeft, 1, 0.75f);
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TableStudio)
};
