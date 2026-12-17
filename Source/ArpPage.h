#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxUi.h"
#include "Widgets.h"

//==============================================================================
// 1.1.87 : page ARPEGIATEUR (meme principe que PATCH et STUDIO : elle prend la place de la zone de gauche).
// Les notes tenues au clavier sont rejouees pas a pas, transposees des degres de la gamme choisie.
// Gammes : flecheS < > et pastilles ; grille : une case par pas, les lignes portent le nom des notes de la gamme.
class ArpPage : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onClose;

    explicit ArpPage (AxoneProcessor& p) : proc (p), stepper { Stepper (p, "arp_rate", TR ("VITESSE")), Stepper (p, "arp_dir", TR ("SENS")), Stepper (p, "arp_len", TR ("PAS")) }
    {
        setOpaque (true);
        bindRaw();
        closeX.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeX);
        onBtn.getProperties().set ("power", true);
        onBtn.setClickingTogglesState (true);
        onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "arp_on", onBtn);
        addAndMakeVisible (onBtn);
        for (auto& s : stepper) addAndMakeVisible (s);
        // 1.1.90 : DUREE et SWING en molettes comme celles du synthe : une macro (ou un LFO) peut s'y brancher
        gateKnob = std::make_unique<ModKnob> (p, "arp_gate", TR (U8 ("DUR\xc3\x89" "E")), 56);
        swingKnob = std::make_unique<ModKnob> (p, "arp_swing", "SWING", 56);
        addAndMakeVisible (*gateKnob); addAndMakeVisible (*swingKnob);
        for (auto* b : { &scalePrev, &scaleNext, &rootPrev, &rootNext, &tempoMinus, &tempoPlus, &tapBtn, &stylePrev, &styleNext }) addAndMakeVisible (b);
        stylePrev.onClick = [this] { stepStyle (-1); };
        styleNext.onClick = [this] { stepStyle (1); };
        scalePrev.onClick = [this] { stepScale (-1); };
        scaleNext.onClick = [this] { stepScale (1); };
        rootPrev.onClick = [this] { stepRoot (-1); };
        rootNext.onClick = [this] { stepRoot (1); };
        tempoMinus.onClick = [this] { setTempo (ld (rw.tempo) - 1.0f); };
        tempoPlus.onClick = [this] { setTempo (ld (rw.tempo) + 1.0f); };
        tapBtn.onClick = [this] { tap(); };
        tapBtn.setTooltip (TR (U8 ("Tape le tempo en rythme (version autonome)")));
        startTimerHz (30);
    }
    ~ArpPage() override { stopTimer(); warm.stopThread (4000); }
    std::vector<ModKnob*> modKnobs() { return { gateKnob.get(), swingKnob.get() }; }   // l'editeur les met a jour avec les autres molettes

    void paint (juce::Graphics& g) override
    {
        ProfPaint prof;
        // 1.1.88 : tout ce qui ne bouge pas (reliefs, ombres, titres, gammes, noms des lignes) est dessine une fois
        // dans une image a la resolution de l'ecran ; la grille et les vitesses ont leur propre image, ou seules
        // les colonnes qui changent sont refaites (au pas suivant : 2 colonnes sur 16).
        // Avant : ~60 ombres floues et 176 cases recalculees a chaque pas (et a chaque image de l'ecran derriere).
        // Les images sont calees sur les pixels de l'ecran (meme fraction de pixel que la page) : la copie est
        // exacte, aussi nette que le dessin direct d'avant, a toutes les tailles (83 %, Windows 125 %...).
        const float sc = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto off = deviceFrac();
        const int key = bgKey();
        if (! bgCache.isValid() || ! samePx (bgScale, bgOff, sc, off) || bgSig != key)
        {
            renderBackground (sc, off, key);
            bgNative = juce::NativeImageType().convert (bgCache);
        }
        updateStrips();
        {   // copie au pixel pres : pas de reechantillonnage
            juce::Graphics::ScopedSaveState ss (g);
            g.addTransform (juce::AffineTransform::translation (-off.x, -off.y).scaled (1.0f / sc));
            g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
            for (int c = 0; c < Params::kArpSteps; ++c)   // la grille : une bande toute prete par colonne
                g.drawImageAt (stripNat[c][stripLit[c]], layerPhys.getX() + stripX[c], layerPhys.getY());
            g.excludeClipRegion (layerPhys);   // les bandes couvrent deja leur zone
            g.drawImageAt (bgNative, 0, 0);
        }
        // noms des lignes : les notes reellement jouees a partir de la note tenue (sans note tenue : depuis la tonique)
        if (g.clipRegionIntersects (rowLabels()))
        {
            const float ch = cellH();
            const int rt = root();
            g.setFont (Soft::font (14.5f, true));   // noms des notes : decales du cadre, plus gros (1.1.90)
            for (int r = 0; r < Params::kArpRows; ++r)
            {
                const int n = rowNote (r);
                g.setColour (((n - rt) % 12 + 12) % 12 == 0 ? Soft::accent : Soft::muted);
                g.drawText (noteName (n), juce::Rectangle<float> (gridArea.getX() - 74.0f, gridArea.getY() + (float) (Params::kArpRows - 1 - r) * ch, 56.0f, ch), juce::Justification::centredRight);
            }
        }
        // tempo
        {
            g.setColour (standalone() ? Soft::ink : Soft::muted);
            g.setFont (Soft::mono (16.0f));
            const int bpm = standalone() ? juce::roundToInt (ld (rw.tempo)) : juce::roundToInt ((float) proc.hostBpm.load());
            g.drawText (juce::String (bpm) + " BPM", tempoVal, juce::Justification::centred);
        }
        // note qui joue
        {
            const int note = shownNote, st = shownOff;
            g.setColour (note >= 0 ? Soft::accent : Soft::muted);
            g.setFont (Soft::mono (16.0f));
            g.drawText (note >= 0 ? noteName (note) + "  " + (st >= 0 ? "+" : "") + juce::String (st) + " st" : juce::String (U8 ("\xe2\x80\x94")),
                        readout, juce::Justification::centred);
        }
    }

    void lookAndFeelChanged() override { frameCache = {}; bgCache = {}; repaint(); }   // theme clair / sombre
    void visibilityChanged() override { if (isVisible()) { lastSig = 0; shownStep = -2; shownBase = -2; } }   // (une autre langue refait toute l'interface)

    void resized() override
    {
        frameCache = {}; bgCache = {};
        closeX.setBounds (getWidth() - 14 - 38, 12, 38, 38);
        const int x0 = 34;
        // ligne 1 : ON, tempo, reglages
        onBtn.setBounds (x0, 70, 92, 44);
        tempoArea = { x0 + 120, 88, 300, 30 };
        tempoMinus.setBounds (tempoArea.getX(), 84, 36, 36);
        tempoVal = { tempoArea.getX() + 40, 84, 108, 36 };
        tempoPlus.setBounds (tempoVal.getRight() + 4, 84, 36, 36);
        tapBtn.setBounds (tempoPlus.getRight() + 8, 84, 56, 36);
        tempoArea = { tempoArea.getX(), 84, tapBtn.getRight() - tempoArea.getX(), 36 };
        readout = { tapBtn.getRight() + 34, 84, 170, 36 };
        stylePrev.setBounds (readout.getRight() + 34, 84, 38, 36);
        styleBox = { stylePrev.getRight() + 6, 84, juce::jlimit (120, 330, getWidth() - 34 - 44 - (stylePrev.getRight() + 6)), 36 };
        styleNext.setBounds (styleBox.getRight() + 6, 84, 38, 36);
        // ligne 2 : cinq reglages
        const int sw = 190;
        for (int i = 0; i < 3; ++i) stepper[i].setBounds (x0 + i * (sw + 10), 148, sw, 44);
        // molettes DUREE et SWING : en haut a droite, a cote de la gamme
        const int kx = x0 + 3 * (sw + 10) + 30, kw = 96;
        gateKnob->setBounds (kx, 130, kw, gateKnob->preferredHeight());
        swingKnob->setBounds (kx + kw + 20, 130, kw, swingKnob->preferredHeight());
        // gamme : flèches, nom, tonique
        scalePrev.setBounds (x0, 226, 38, 44);
        scaleBox = { x0 + 44, 226, 330, 44 };
        scaleNext.setBounds (scaleBox.getRight() + 6, 226, 38, 44);
        rootPrev.setBounds (scaleNext.getRight() + 28, 226, 38, 44);
        rootBox = { rootPrev.getRight() + 6, 226, 80, 44 };
        rootNext.setBounds (rootBox.getRight() + 6, 226, 38, 44);
        chipsArea = { x0, 292, getWidth() - 2 * x0, 4 * 34 };
        // grille
        gridArea = { 34.0f + 64.0f, 292.0f + 4.0f * 34.0f + 56.0f, (float) getWidth() - 2.0f * 34.0f - 64.0f - 8.0f, 0.0f };
        gridArea.setHeight (juce::jmax (120.0f, (float) getHeight() - gridArea.getY() - 180.0f));
        velArea = { gridArea.getX(), gridArea.getBottom() + 44.0f, gridArea.getWidth(), juce::jmax (50.0f, (float) getHeight() - gridArea.getBottom() - 44.0f - 46.0f) };
    }

    void selectStyle (int i) { applyStyle (i); }   // tests (AXONE_ARPSTYLE)
    void mouseDown (const juce::MouseEvent& e) override { dragging = 0; hit (e, true); }
    void mouseDrag (const juce::MouseEvent& e) override { hit (e, false); }
    void mouseUp (const juce::MouseEvent&) override { dragging = 0; }

private:
    //----------------------------------------------------------------------------
    // 1.1.88 : AXONE_ARPPROF=1 : temps de paint de la page, cumule, dans %TEMP%\axone_arp.txt (toutes les 2 s)
    struct ProfPaint
    {
        static bool on() { static const bool b = juce::SystemStats::getEnvironmentVariable ("AXONE_ARPPROF", {}).isNotEmpty(); return b; }
        double t0 = on() ? juce::Time::getMillisecondCounterHiRes() : 0.0;
        juce::int64 c0 = on() ? cpuNow() : 0;
       #if JUCE_WINDOWS
        static juce::int64 cpuNow()
        {
            using Fn = int (__stdcall*) (void*, juce::int64*, juce::int64*, juce::int64*, juce::int64*);
            static juce::DynamicLibrary lib ("kernel32.dll");
            static auto fn = (Fn) lib.getFunction ("GetThreadTimes");
            juce::int64 cr = 0, ex = 0, k = 0, u = 0;
            if (fn != nullptr) fn ((void*) (juce::pointer_sized_int) -2, &cr, &ex, &k, &u);   // -2 : le fil courant
            return k + u;
        }
       #else
        static juce::int64 cpuNow() { return 0; }
       #endif
        ~ProfPaint()
        {
            if (! on()) return;
            static double sum = 0.0, maxMs = 0.0, since = 0.0, cpu = 0.0; static int n = 0;
            const double now = juce::Time::getMillisecondCounterHiRes(), d = now - t0;
            cpu += (double) (cpuNow() - c0) / 10000.0;
            sum += d; maxMs = juce::jmax (maxMs, d); ++n;
            if (since == 0.0) since = now;
            if (now - since > 2000.0)
            {
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_arp.txt")
                    .appendText (juce::String (n) + " paints, total " + juce::String (sum, 1) + " ms, moyen " + juce::String (sum / n, 2)
                                 + " ms, max " + juce::String (maxMs, 2) + " ms / 2 s, temps CPU du fil " + juce::String (cpu, 1) + " ms\n");
                sum = maxMs = cpu = 0.0; n = 0; since = now;
            }
        }
    };

    struct ProfOnce
    {
        const char* what; double t0 = juce::Time::getMillisecondCounterHiRes();
        explicit ProfOnce (const char* w) : what (w) {}
        ~ProfOnce()
        {
            if (ProfPaint::on())
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("axone_arp.txt")
                    .appendText (juce::String (what) + " refait en " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 1) + " ms\n");
        }
    };

    //----------------------------------------------------------------------------
    // reglage a fleches : < valeur >
    class Stepper : public juce::Component
    {
    public:
        Stepper (AxoneProcessor& p, const juce::String& paramId, const juce::String& title) : proc (p), id (paramId), label (title)
        {
            prev.setButtonText ("<"); next.setButtonText (">");
            addAndMakeVisible (prev); addAndMakeVisible (next);
            prev.onClick = [this] { nudge (-1); };
            next.onClick = [this] { nudge (1); };
        }
        void resized() override { prev.setBounds (0, 16, 34, getHeight() - 16); next.setBounds (getWidth() - 34, 16, 34, getHeight() - 16); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (12.0f, true));
            g.drawText (label, 0, 0, getWidth(), 15, juce::Justification::centredLeft);
            const auto r = juce::Rectangle<float> (38.0f, 16.0f, (float) getWidth() - 76.0f, (float) getHeight() - 16.0f);
            Soft::inset (g, r, 11.0f, 3);
            g.setColour (Soft::ink);
            g.setFont (Soft::font (15.5f, true));
            if (auto* q = proc.apvts.getParameter (id)) g.drawFittedText (TR (q->getCurrentValueAsText()), r.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
        }
    private:
        void nudge (int d)
        {
            auto* q = proc.apvts.getParameter (id);
            if (q == nullptr) return;
            const auto& range = q->getNormalisableRange();
            const bool choice = dynamic_cast<juce::AudioParameterChoice*> (q) != nullptr, integer = dynamic_cast<juce::AudioParameterInt*> (q) != nullptr;
            float v = q->convertFrom0to1 (q->getValue());
            if (choice) { const int n = (int) range.end + 1; v = (float) (((int) std::lround (v) + d + n) % n); }
            else if (integer) v = juce::jlimit (range.start, range.end, std::round (v) + (float) d);
            else v = juce::jlimit (range.start, range.end, v + 0.05f * (float) d);
            q->beginChangeGesture();
            q->setValueNotifyingHost (q->convertTo0to1 (v));
            q->endChangeGesture();
            repaint();
        }
        AxoneProcessor& proc;
        juce::String id, label;
        juce::TextButton prev, next;
    };

    //----------------------------------------------------------------------------
    AxoneProcessor& proc;
    Stepper stepper[3];
    std::unique_ptr<ModKnob> gateKnob, swingKnob;
    juce::TextButton stylePrev { "<" }, styleNext { ">" };   // 1.1.89 : styles d'arpeges tout prets
    juce::Rectangle<int> styleBox;
    int styleIdx = -1, shownBase = -2, tonicMask = 0;
    juce::TextButton onBtn { "ON" }, scalePrev { "<" }, scaleNext { ">" }, rootPrev { "<" }, rootNext { ">" }, tempoMinus { "-" }, tempoPlus { "+" }, tapBtn { "Tap" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    FxUi::CloseCross closeX;
    juce::Rectangle<int> tempoArea, tempoVal, readout, scaleBox, rootBox, chipsArea;
    juce::Rectangle<float> gridArea, velArea;
    int idleTicks = 0;
    int lastSig = 0, dragging = 0, shownStep = -1, shownNote = -1, shownOff = 0;
    float stepperVal[3] { -1.0f, -1.0f, -1.0f };
    juce::Array<juce::int64> taps;
    juce::Image frameCache;       // 1.1.88 : cadre (ombres), en pixels de l'ecran
    float frameScale = 0.0f;
    juce::Point<float> frameOff, bgOff;   // fraction de pixel de l'ecran du coin de la page
    int frameSig = 0;
    juce::Image bgCache;          // 1.1.88 : cadre + gamme, en pixels de l'ecran
    // Les images a copier sur l'ecran sont "natives" (Direct2D sous Windows, CoreGraphics sur Mac) : envoyees une fois
    // a la carte graphique, puis seulement copiees (une image en memoire serait renvoyee a chaque dessin)
    juce::Image bgNative;
    juce::Rectangle<int> layerPhys;   // zone de la grille et des vitesses dans bgCache (pixels de l'ecran)
    juce::Image stripNat[Params::kArpSteps][2];   // 1.1.88 : chaque colonne toute prete : normale / pas qui joue
    juce::int64 stripKey[Params::kArpSteps][2] {};
    int stripX[Params::kArpSteps] {}, stripLit[Params::kArpSteps] {};
    bool stripsValid = false;
    float bgScale = 0.0f;
    int bgSig = 0;
    // 1.1.88 : parametres lus par pointeur (avant : recherche par nom et chaines creees ~50 fois par tic)
    struct Raw
    {
        std::atomic<float> *on = nullptr, *scale = nullptr, *root = nullptr, *len = nullptr, *tempo = nullptr;
        std::atomic<float>* st[Params::kArpSteps] {};
        std::atomic<float>* v[Params::kArpSteps] {};
        std::atomic<float>* stepper[3] {};
    } rw;
    void bindRaw()
    {
        auto g = [this] (const juce::String& id) { return proc.apvts.getRawParameterValue (id); };
        rw.on = g ("arp_on"); rw.scale = g ("arp_scale"); rw.root = g ("arp_root"); rw.len = g ("arp_len"); rw.tempo = g ("arp_tempo");
        for (int c = 0; c < Params::kArpSteps; ++c) { rw.st[c] = g ("arp_s" + juce::String (c + 1)); rw.v[c] = g ("arp_v" + juce::String (c + 1)); }
        const char* ids[] { "arp_rate", "arp_dir", "arp_len" };
        for (int i = 0; i < 3; ++i) rw.stepper[i] = g (ids[i]);
    }
    // images en memoire (pas Direct2D) : copiees a chaque pas, elles coutent 4 fois moins (mesure 1.1.88)
    static const juce::ImageType& imgType() { static juce::SoftwareImageType sw; return sw; }
    static float ld (const std::atomic<float>* a) { return a != nullptr ? a->load (std::memory_order_relaxed) : 0.0f; }

    bool standalone() const { return proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone; }
    void setParam (const juce::String& id, float v)
    {
        if (auto* q = proc.apvts.getParameter (id))
        {
            const float nv = q->convertTo0to1 (v);
            if (std::abs (q->getValue() - nv) < 1.0e-6f) return;
            q->beginChangeGesture(); q->setValueNotifyingHost (nv); q->endChangeGesture();
        }
    }
    int scaleIndex() const { return juce::jlimit (0, (int) Params::arpScales().size() - 1, juce::roundToInt (ld (rw.scale))); }
    const Params::ArpScale& scaleNow() const { return Params::arpScales()[(size_t) scaleIndex()]; }
    int root() const { return juce::jlimit (0, 11, juce::roundToInt (ld (rw.root))); }
    int stepRow (int c) const { return juce::roundToInt (ld (rw.st[c])); }
    void stepScale (int d) { const int n = (int) Params::arpScales().size(); setParam ("arp_scale", (float) ((scaleIndex() + d + n) % n)); repaint(); }
    void stepRoot (int d) { setParam ("arp_root", (float) ((root() + d + 12) % 12)); repaint(); }
    void setTempo (float v) { if (standalone()) { setParam ("arp_tempo", juce::jlimit (40.0f, 240.0f, v)); repaint (tempoVal); } }
    void tap()
    {
        if (! standalone()) return;
        const auto now = juce::Time::currentTimeMillis();
        while (! taps.isEmpty() && now - taps.getFirst() > 2500) taps.remove (0);
        taps.add (now);
        if (taps.size() > 1)
        {
            const double d = (double) (taps.getLast() - taps.getFirst()) / (double) (taps.size() - 1);
            setTempo ((float) juce::jlimit (40.0, 240.0, 60000.0 / juce::jmax (1.0, d)));
        }
    }
    static juce::String pitchClass (int n)
    {
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((n % 12) + 12) % 12];
    }
    static juce::String noteName (int midi) { return pitchClass (midi) + juce::String (midi / 12 - 2); }   // 60 = C3

    float cellW() const { return gridArea.getWidth() / (float) Params::kArpSteps; }
    float cellH() const { return gridArea.getHeight() / (float) Params::kArpRows; }
    juce::Rectangle<int> chipRect (int i) const
    {
        const int cols = 6, w = (chipsArea.getWidth() - (cols - 1) * 8) / cols;
        return { chipsArea.getX() + (i % cols) * (w + 8), chipsArea.getY() + (i / cols) * 34, w, 28 };
    }

    // 1.1.89 : styles d'arpeges
    void applyStyle (int i)
    {
        const auto& all = Params::arpStyles();
        if (i < 0 || i >= (int) all.size()) return;
        const auto& st = all[(size_t) i];
        styleIdx = i;
        setParam ("arp_scale", (float) st.scale); setParam ("arp_rate", (float) st.rate); setParam ("arp_dir", (float) st.dir);
        setParam ("arp_len", (float) st.len); setParam ("arp_gate", st.gate); setParam ("arp_swing", st.swing);
        for (int c = 0; c < Params::kArpSteps; ++c)
        {
            setParam ("arp_s" + juce::String (c + 1), c < st.len ? (float) st.steps[c] : -1.0f);   // au-dela de la longueur : cases vides
            setParam ("arp_v" + juce::String (c + 1), st.acc[c % 4]);
        }
        bgCache = {};
        repaint();
    }
    void stepStyle (int d)
    {
        const int n = (int) Params::arpStyles().size();
        applyStyle (styleIdx < 0 ? (d > 0 ? 0 : n - 1) : (styleIdx + d + n) % n);
    }
    void showStyleMenu()
    {
        juce::PopupMenu m;
        const auto& all = Params::arpStyles();
        for (int i = 0; i < (int) all.size(); ++i) m.addItem (i + 1, TR (juce::String::fromUTF8 (all[(size_t) i].name)), true, i == styleIdx);
        m.setLookAndFeel (&getLookAndFeel());   // meme habillage que le menu des themes (a cote du preset)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (styleBox)).withMinimumWidth (styleBox.getWidth()),
                         [safe = juce::Component::SafePointer<ArpPage> (this)] (int r) { if (safe != nullptr && r > 0) safe->applyStyle (r - 1); });
    }

    void hit (const juce::MouseEvent& e, bool down)
    {
        const auto p = e.position;
        if (down && styleBox.toFloat().contains (p)) { showStyleMenu(); return; }
        if (down)
            for (int i = 0; i < (int) Params::arpScales().size(); ++i)
                if (chipRect (i).toFloat().contains (p)) { setParam ("arp_scale", (float) i); repaint(); return; }   // fond refait (gamme)
        const float cw = cellW(), ch = cellH();
        if (gridArea.expanded (0.0f, 2.0f).contains (p) && (down || dragging == 1))
        {
            dragging = 1;
            const int c = juce::jlimit (0, Params::kArpSteps - 1, (int) ((p.x - gridArea.getX()) / cw));
            const int r = juce::jlimit (0, Params::kArpRows - 1, Params::kArpRows - 1 - (int) ((p.y - gridArea.getY()) / ch));
            const bool same = stepRow (c) == r;
            setParam ("arp_s" + juce::String (c + 1), same && down ? -1.0f : (float) r);   // clic sur la case allumee : silence
            repaintColumn (c);
        }
        else if (velArea.expanded (0.0f, 6.0f).contains (p) && (down || dragging == 2))
        {
            dragging = 2;
            const int c = juce::jlimit (0, Params::kArpSteps - 1, (int) ((p.x - velArea.getX()) / cw));
            setParam ("arp_v" + juce::String (c + 1), juce::jlimit (0.05f, 1.0f, 1.0f - (p.y - velArea.getY()) / velArea.getHeight()));
            repaintColumn (c);
        }
    }

    // une colonne de la grille et sa barre de vitesse
    void repaintColumn (int c)
    {
        if (c < 0 || c >= Params::kArpSteps) return;
        const float cw = cellW(), x = gridArea.getX() + (float) c * cw;
        repaint (juce::Rectangle<float> (x - 3.0f, gridArea.getY() - 3.0f, cw + 6.0f, gridArea.getHeight() + 6.0f).getSmallestIntegerContainer());
        repaint (juce::Rectangle<float> (x, velArea.getY() - 1.0f, cw, velArea.getHeight() + 2.0f).getSmallestIntegerContainer());
    }

    // ce qui change le cadre : theme, mode autonome / hote ; le fond : en plus, gamme et tonique
    int frameKey() const { return ((Soft::dark ? 1 : 0) * 2 + (standalone() ? 1 : 0)) + 4 * (int) (Soft::bg.getARGB() & 0xffffff); }
    int bgKey() const { return (frameKey() * 31 + scaleIndex() * 12 + root()) * 31 + styleIdx + 1; }

    juce::Rectangle<int> rowLabels() const { return juce::Rectangle<float> (gridArea.getX() - 76.0f, gridArea.getY(), 64.0f, gridArea.getHeight()).getSmallestIntegerContainer(); }
    // note jouee par la ligne r : la note tenue la plus grave placee dans la gamme, puis r degres plus haut
    int rowNote (int r) const
    {
        const auto& sc = scaleNow();
        const int rt = root(), base = shownBase >= 0 ? shownBase : 48 + rt;
        return Arp::noteAtDegree (sc, rt, Arp::degreeOf (sc, rt, base) + r);
    }

    // contenu d'une colonne : ligne allumee, vitesse, pas actif (le pas qui joue est l'autre variante de la bande)
    juce::int64 columnContent (int c, int len) const
    {
        const juce::int64 row = stepRow (c) + 2, vel = juce::roundToInt (juce::jlimit (0.0f, 1.0f, ld (rw.v[c])) * 100000.0f);
        return ((row * 200003 + vel) * 2 + (c < len ? 1 : 0)) * 1024 + tonicMask + 1;
    }

    // bord gauche de la colonne c dans la zone de la grille : les colonnes se partagent la largeur sans recouvrement
    int columnEdge (int c) const { return (int) std::floor ((gridArea.getX() + (float) c * cellW()) * bgScale + bgOff.x) - layerPhys.getX(); }

    void updateStrips()
    {
        const auto layer = gridArea.expanded (4.0f).getUnion (velArea.expanded (2.0f));
        const auto lp = (layer * bgScale + bgOff).getSmallestIntegerContainer().getIntersection (bgCache.getBounds());
        if (! stripsValid || lp != layerPhys)
        {
            layerPhys = lp; stripsValid = true;
            for (int c = 0; c < Params::kArpSteps; ++c) for (int v = 0; v < 2; ++v) { stripNat[c][v] = {}; stripKey[c][v] = 0; }
        }
        const int len = juce::roundToInt (ld (rw.len));
        tonicMask = 0;   // lignes qui tombent sur la tonique : en couleur
        for (int r = 0; r < Params::kArpRows; ++r) if (((rowNote (r) - root()) % 12 + 12) % 12 == 0) tonicMask |= 1 << r;
        for (int c = 0; c < Params::kArpSteps; ++c)
        {
            const auto content = columnContent (c, len);
            const int lit = shownStep == c && c < len ? 1 : 0;
            // tranche de la colonne (la premiere et la derniere vont jusqu'aux bords de la zone)
            const int x0 = c == 0 ? 0 : columnEdge (c), x1 = c == Params::kArpSteps - 1 ? layerPhys.getWidth() : columnEdge (c + 1);
            stripX[c] = x0; stripLit[c] = lit;
            auto& img = stripNat[c][lit];
            if (x1 > x0 && (! img.isValid() || stripKey[c][lit] != content || img.getWidth() != x1 - x0))
            {
                // la bande est dessinee une fois ; ensuite, au passage du pas, ce n'est qu'une copie
                stripKey[c][lit] = content;
                juce::Image sw (juce::Image::RGB, x1 - x0, juce::jmax (1, layerPhys.getHeight()), false, imgType());
                {
                    juce::Graphics sg (sw);
                    sg.drawImageAt (bgCache, -(layerPhys.getX() + x0), -layerPhys.getY());   // le fond sous la bande
                    sg.addTransform (juce::AffineTransform::scale (bgScale).translated (bgOff.x - (float) (layerPhys.getX() + x0), bgOff.y - (float) layerPhys.getY()));
                    drawColumn (sg, c, len, lit == 1);
                }
                img = juce::NativeImageType().convert (sw);
            }
        }
    }

    void drawColumn (juce::Graphics& g, int c, int len, bool lit) const
    {
        const float cw = cellW(), ch = cellH(), x = gridArea.getX() + (float) c * cw;
        const bool active = c < len;
        const int row = stepRow (c);
        const auto stepCol = Soft::source (0);
        for (int r = 0; r < Params::kArpRows; ++r)
        {
            const float y = gridArea.getY() + (float) (Params::kArpRows - 1 - r) * ch;
            const auto cell = juce::Rectangle<float> (x, y, cw, ch).reduced (2.0f);
            // comme avant (setOpacity remplacait l'alpha de la couleur) : meme rendu
            g.setColour ((row == r ? Soft::accent : ((tonicMask >> r) & 1) != 0 ? Soft::track.withAlpha (0.75f) : Soft::track.withAlpha (0.4f)).withAlpha (active ? 1.0f : 0.35f));
            g.fillRoundedRectangle (cell, 5.0f);
            if (lit) { g.setColour (stepCol); g.drawRoundedRectangle (cell.expanded (1.0f), 5.0f, 2.0f); }
        }
        const auto col = juce::Rectangle<float> (velArea.getX() + (float) c * cw + 3.0f, velArea.getY(), cw - 6.0f, velArea.getHeight());
        g.setColour (Soft::track.withAlpha (0.55f));
        g.fillRoundedRectangle (col, 5.0f);
        const float v = juce::jlimit (0.0f, 1.0f, ld (rw.v[c]));
        g.setColour (lit ? stepCol : Soft::coral.withAlpha (active ? 1.0f : 0.35f));
        g.fillRoundedRectangle (col.withTop (col.getBottom() - col.getHeight() * v), 5.0f);
    }

    // cadre fixe : tous les reliefs et ombres floues (le plus cher, ~90 ms) ; refait seulement pour une autre taille
    // ou un autre theme. Il est prepare d'avance sur un fil a part, page fermee : l'ouverture ne l'attend pas.
    struct FrameGeo
    {
        int w = 0, h = 0;
        juce::Rectangle<int> tempoArea, tempoVal, readout, scaleBox, rootBox, styleBox;
        juce::Rectangle<float> gridArea, velArea;
        bool standalone = false;
        juce::String title, hostTempo, gamme, tonique, pas, velocite, style;   // textes deja traduits (pas de Lang sur l'autre fil)
    };
    FrameGeo frameGeo() const
    {
        FrameGeo f;
        f.w = getWidth(); f.h = getHeight();
        f.tempoArea = tempoArea; f.tempoVal = tempoVal; f.readout = readout; f.scaleBox = scaleBox; f.rootBox = rootBox; f.styleBox = styleBox;
        f.style = TR ("STYLE");
        f.gridArea = gridArea; f.velArea = velArea; f.standalone = standalone();
        f.title = TR (U8 ("ARP\xc3\x89GIATEUR")); f.hostTempo = TR (U8 ("tempo de l'h\xc3\xb4te"));
        f.gamme = TR ("GAMME"); f.tonique = TR ("TONIQUE");
        f.pas = TR (U8 ("PAS \xc2\xb7 une case par pas, chaque ligne est une note de la gamme (la tonique en couleur)"));
        f.velocite = TR (U8 ("V\xc3\x89LOCIT\xc3\x89"));
        return f;
    }

    static juce::Image drawFrame (const FrameGeo& f, float sc, juce::Point<float> off)
    {
        juce::Image img (juce::Image::RGB, juce::jmax (1, (int) std::ceil ((float) f.w * sc + off.x)), juce::jmax (1, (int) std::ceil ((float) f.h * sc + off.y)), false, imgType());
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (sc).translated (off));
        g.fillAll (Soft::bg);
        Soft::inset (g, juce::Rectangle<float> (0.0f, 0.0f, (float) f.w, (float) f.h).reduced (2.0f), 22.0f, 5);
        g.setColour (Soft::ink);
        g.setFont (Soft::font (21.0f, true).withExtraKerningFactor (0.1f));
        g.drawText (f.title, 34, 18, 300, 34, juce::Justification::centredLeft);

        // tempo
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText ("TEMPO", f.tempoArea.getX(), f.tempoArea.getY() - 16, 120, 16, juce::Justification::centredLeft);
        Soft::inset (g, f.tempoVal.toFloat(), 11.0f, 3);
        if (! f.standalone)
        {
            g.setColour (Soft::muted);
            g.setFont (Soft::font (11.0f));
            g.drawText (f.hostTempo, f.tempoArea.getX(), f.tempoArea.getBottom() + 1, 230, 15, juce::Justification::centredLeft);
        }
        // note qui joue
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText ("NOTE", f.readout.getX(), f.readout.getY() - 16, 80, 16, juce::Justification::centredLeft);
        Soft::inset (g, f.readout.toFloat(), 11.0f, 3);
        // style
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText (f.style, f.styleBox.getX(), f.styleBox.getY() - 16, 120, 16, juce::Justification::centredLeft);
        Soft::inset (g, f.styleBox.toFloat(), 12.0f, 3);
        // gamme et tonique : les cadres
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText (f.gamme, f.scaleBox.getX(), f.scaleBox.getY() - 16, 120, 16, juce::Justification::centredLeft);
        g.drawText (f.tonique, f.rootBox.getX(), f.rootBox.getY() - 16, 120, 16, juce::Justification::centredLeft);
        Soft::inset (g, f.scaleBox.toFloat(), 12.0f, 3);
        Soft::inset (g, f.rootBox.toFloat(), 12.0f, 3);
        // grille : cadre et numeros de pas ; vitesses : cadre
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        Soft::inset (g, f.gridArea.expanded (8.0f, 8.0f).toFloat(), 14.0f, 4);
        const float cw = f.gridArea.getWidth() / (float) Params::kArpSteps;
        g.setFont (Soft::font (14.0f, true));   // numeros des pas : sous le cadre, plus gros (1.1.90)
        for (int c = 0; c < Params::kArpSteps; ++c)
        {
            g.setColour (c % 4 == 0 ? Soft::ink : Soft::muted);
            g.drawText (juce::String (c + 1), juce::Rectangle<float> (f.gridArea.getX() + (float) c * cw, f.gridArea.getBottom() + 12.0f, cw, 20.0f), juce::Justification::centred);
        }
        g.setColour (Soft::muted);
        Soft::inset (g, f.velArea.expanded (8.0f, 6.0f).toFloat(), 12.0f, 3);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (15.0f, true));   // VELOCITE sous le cadre, plus gros (1.1.90)
        g.drawText (f.velocite, (int) f.velArea.getX(), (int) f.velArea.getBottom() + 10, 240, 22, juce::Justification::centredLeft);
        return img;
    }

    void renderFrame (float sc, juce::Point<float> off, int key)
    {
        ProfOnce po ("cadre");
        frameScale = sc; frameOff = off; frameSig = key;
        frameCache = drawFrame (frameGeo(), sc, off);
    }

    // decalage des images par rapport aux pixels de l'ecran. Mesure (1.1.88) : le coin de la page tombe sur un pixel
    // entier a toutes les tailles essayees (80, 100, 115 %), le calage se fait donc a 0 ; garde pour un ecran ou il en irait autrement
    juce::Point<float> deviceFrac() const { return {}; }
    static bool samePx (float s0, juce::Point<float> o0, float s1, juce::Point<float> o1)
    {
        return std::abs (s0 - s1) < 0.001f && std::abs (o0.x - o1.x) < 0.004f && std::abs (o0.y - o1.y) < 0.004f;
    }

    // echelle d'affichage de la page (meme calcul que le fondu d'ouverture)
    float displayScale() const
    {
        float sc = juce::Component::getApproximateScaleFactorForComponent (this);
        if (auto* peer = getPeer()) sc *= (float) peer->getPlatformScaleFactor();
        return juce::jmax (0.25f, sc);
    }

    // page fermee : prepare le cadre sur un fil a part (une fois, puis a chaque changement de taille / theme)
    void warmFrame()
    {
        if (getWidth() <= 0 || getPeer() == nullptr || warm.isThreadRunning()) return;
        const float sc = displayScale();
        const auto off = deviceFrac();
        const int key = frameKey();
        if (frameCache.isValid() && samePx (frameScale, frameOff, sc, off) && frameSig == key) return;
        if (warm.failedKey == key && samePx (warm.failedScale, warm.failedOff, sc, off)) return;   // deja tente pour cette taille
        warm.geo = frameGeo(); warm.scale = sc; warm.off = off; warm.key = key;
        warm.startThread (juce::Thread::Priority::low);
    }

    struct Warm : public juce::Thread
    {
        explicit Warm (ArpPage& o) : juce::Thread ("Axone arp frame"), owner (o) {}
        FrameGeo geo; float scale = 1.0f; juce::Point<float> off; int key = 0, failedKey = 0; float failedScale = 0.0f; juce::Point<float> failedOff;
        void run() override
        {
            auto img = drawFrame (geo, scale, off);
            if (threadShouldExit()) return;
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ArpPage> (&owner), img, s = scale, o = off, k = key]
            {
                if (safe == nullptr) return;
                safe->warm.failedKey = k; safe->warm.failedScale = s; safe->warm.failedOff = o;   // ne pas relancer en boucle
                if (safe->frameKey() != k) return;   // theme change entre-temps
                if (safe->frameCache.isValid() && samePx (safe->frameScale, safe->frameOff, s, o) && safe->frameSig == k) return;
                safe->frameCache = img; safe->frameScale = s; safe->frameOff = o; safe->frameSig = k; safe->bgCache = {};
            });
        }
        ArpPage& owner;
    };
    Warm warm { *this };

    // fond = cadre + ce qui suit la gamme et la tonique (noms, pastilles des gammes, noms des lignes) : refait a chaque
    // changement de gamme, sans recalculer les grandes ombres
    void renderBackground (float sc, juce::Point<float> off, int key)
    {
        const int fk = frameKey();
        if (! frameCache.isValid() || ! samePx (frameScale, frameOff, sc, off) || frameSig != fk) renderFrame (sc, off, fk);
        ProfOnce po ("fond");
        bgScale = sc; bgOff = off; bgSig = key;
        stripsValid = false;   // bandes refaites sur le nouveau fond
        bgCache = frameCache.createCopy();   // (un juce::Image est partage : la copie garde le cadre intact)
        juce::Graphics g (bgCache);
        g.addTransform (juce::AffineTransform::scale (sc).translated (off));

        const auto& sc0 = scaleNow();
        // style choisi
        {
            const auto& st = Params::arpStyles();
            g.setColour (styleIdx >= 0 ? Soft::ink : Soft::muted);
            g.setFont (Soft::font (16.0f, true));
            g.drawFittedText (styleIdx >= 0 ? TR (juce::String::fromUTF8 (st[(size_t) styleIdx].name)) : TR ("Choisir un style"),
                              styleBox.reduced (10, 0), juce::Justification::centred, 1, 0.8f);
        }
        g.setColour (Soft::ink);
        g.setFont (Soft::font (18.0f, true));
        g.drawText (TR (juce::String::fromUTF8 (sc0.name)), scaleBox.withTrimmedBottom (14), juce::Justification::centred);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (11.5f));
        juce::String notes;
        for (int d : sc0.steps) notes << (notes.isEmpty() ? "" : "  ") << pitchClass (root() + d);
        g.drawFittedText (notes, scaleBox.withTrimmedTop (scaleBox.getHeight() - 20).reduced (8, 0), juce::Justification::centred, 1, 0.8f);
        g.setColour (Soft::accent);
        g.setFont (Soft::font (22.0f, true));
        g.drawText (pitchClass (root()), rootBox, juce::Justification::centred);

        // toutes les gammes d'un coup
        const int cur = scaleIndex();
        for (int i = 0; i < (int) Params::arpScales().size(); ++i)
        {
            const auto r = chipRect (i).toFloat();
            if (i == cur) { g.setColour (Soft::accent); g.fillRoundedRectangle (r, 9.0f); }
            else Soft::raised (g, r, 9.0f, 3);
            g.setColour (i == cur ? (Soft::dark ? juce::Colour (0xff15172e) : juce::Colours::white) : Soft::ink);
            g.setFont (Soft::font (12.5f, true));
            g.drawFittedText (TR (juce::String::fromUTF8 (Params::arpScales()[(size_t) i].name)), r.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
        }
    }

    void timerCallback() override
    {
        if (! isShowing()) { if (++idleTicks % 15 == 0) warmFrame(); return; }   // page fermee : le cadre se prepare (2 fois/s au plus)
        // pas qui joue : seules ses deux colonnes (celle quittee, la nouvelle) et la note sont refaites
        const int step = proc.arp.stepNow.load(), note = proc.arp.noteNow.load(), off = proc.arp.offsetNow.load();
        if (step != shownStep) { repaintColumn (shownStep); repaintColumn (step); shownStep = step; }
        if (note != shownNote || off != shownOff) { shownNote = note; shownOff = off; repaint (readout); }
        // note tenue la plus grave : les noms des lignes et la ligne de tonique suivent
        if (const int base = proc.arp.baseNote.load (std::memory_order_relaxed); base != shownBase)
        {
            shownBase = base;
            repaint (rowLabels().getUnion (gridArea.expanded (4.0f).getSmallestIntegerContainer()));
        }

        // reglages : signature sans chaine ni recherche par nom
        int sig = juce::roundToInt (ld (rw.on)) + 3 * scaleIndex() + 97 * root() + 31 * juce::roundToInt (ld (rw.len));
        for (int c = 0; c < Params::kArpSteps; ++c) sig = sig * 31 + stepRow (c) + juce::roundToInt (ld (rw.v[c]) * 100.0f);
        sig += juce::roundToInt (ld (rw.tempo)) * 5 + (int) proc.hostBpm.load();
        if (sig != lastSig) { lastSig = sig; repaint(); }
        for (int i = 0; i < 3; ++i)
            if (const float v = ld (rw.stepper[i]); v != stepperVal[i]) { stepperVal[i] = v; stepper[i].repaint(); }
    }
};
