#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxPedal.h"
#include "Widgets.h"
#include "FxGl.h"

//==============================================================================
// Interface du multi-effet (1.1.23) :
//  - Slots  : les 4 cases du panneau Multi-effet (glisser = changer l'ordre,
//             rond = marche / arret, clic = ouvrir la fenetre de l'effet) ;
//  - Window : la fenetre d'un effet, posee sur la zone de gauche (comme la vue
//             PATCH : les ecrans OpenGL des tables sont caches pendant ce temps).
//==============================================================================
namespace FxUi
{
// 1.1.58 : croix de fermeture (en relief, enfoncee au clic), a la place du bouton "Fermer"
class CloseCross : public juce::Button
{
public:
    CloseCross() : juce::Button ("Fermer") { setTitle (juce::String::fromUTF8 ("Fermer")); setWantsKeyboardFocus (false); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced (3.0f);
        if (down) Soft::inset (g, b, 10.0f, 3);
        else Soft::raised (g, b, 10.0f, 4);
        const auto c = b.getCentre();
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.2f;
        g.setColour (over ? Soft::accent : Soft::ink);
        juce::Path x;
        x.startNewSubPath (c.x - r, c.y - r); x.lineTo (c.x + r, c.y + r);
        x.startNewSubPath (c.x + r, c.y - r); x.lineTo (c.x - r, c.y + r);
        g.strokePath (x, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

inline juce::Colour colour (int id)
{
    static const juce::uint32 light[] { 0xff0e8c83, 0xffa23bc9, 0xffc27a00, 0xff1c7ed6, 0xffd23a40, 0xff2b8a4e };
    static const juce::uint32 dark[]  { 0xff3cc6ba, 0xffc77dff, 0xfff0a83a, 0xff5aa9f0, 0xffff7a7f, 0xff5fd38a };
    juce::ignoreUnused (light, dark);   // 1.1.68 : les couleurs des pedales
    const auto& s = Pedal::skin (Fx::typeOf (id));
    return juce::Colour (Soft::dark ? s.bright : s.top);
}
// 1.1.62 : les copies portent leur numero ("Delay 2")
inline juce::String instSuffix (int id) { return Fx::instOf (id) > 0 ? " " + juce::String (Fx::instOf (id) + 1) : juce::String(); }
inline juce::String name (int id)
{
    static const char* n[] { "EQ 3 bandes", "Chorus", "Delay", "Reverb", "Distorsion", "Compresseur" };
    const int t = Fx::typeOf (id);
    return juce::String (t < Fx::kFirstMore ? n[t] : Fx::moreDef (t).name) + instSuffix (id);
}
inline juce::String shortName (int id)   // cases du panneau (1.1.47 : 5 colonnes, plus etroites)
{
    static const char* n[] { "EQ", "CHORUS", "DELAY", "REVERB", "DISTO", "COMP" };
    const int t = Fx::typeOf (id);
    return juce::String (t < Fx::kFirstMore ? n[t] : Fx::moreDef (t).shortName) + instSuffix (id);
}
inline juce::String onId (int id) { return Fx::onPid (id); }
// 1.1.62 : exemplaire de la fenetre d'effet ouverte. Ses graphes et ses ecrans lisent les reglages
// par leur nom de base ("dl_fb") : pv / txt / setParam les redirigent vers la copie ("dl2_fb").
inline std::atomic<int> winInst { 0 };
inline juce::String mapId (const juce::String& id)
{
    const int k = winInst.load (std::memory_order_relaxed);
    if (k <= 0 || id.length() < 4 || id[2] != '_') return id;
    static const juce::StringArray fxPre { "eq", "ch", "dl", "rv", "ds", "cp" };
    return fxPre.contains (id.substring (0, 2)) ? Fx::pid (id, k) : id;
}
inline float pvRaw (AxoneProcessor& p, const juce::String& id)
{
    auto* a = p.apvts.getRawParameterValue (id);
    return a != nullptr ? a->load() : 0.0f;
}
inline juce::String txtRaw (AxoneProcessor& p, const juce::String& id)
{
    auto* q = p.apvts.getParameter (id);
    return q != nullptr ? q->getCurrentValueAsText() : juce::String();
}
inline float pv (AxoneProcessor& p, const juce::String& id) { return pvRaw (p, mapId (id)); }
inline juce::String txt (AxoneProcessor& p, const juce::String& id) { return txtRaw (p, mapId (id)); }
inline void setParam (AxoneProcessor& p, const juce::String& id, float v)
{
    if (auto* q = p.apvts.getParameter (mapId (id)))
    {
        q->beginChangeGesture();
        q->setValueNotifyingHost (q->convertTo0to1 (v));
        q->endChangeGesture();
    }
}
inline void setParamRaw (AxoneProcessor& p, const juce::String& id, float v)   // 1.1.62 : sans redirection
{
    if (auto* q = p.apvts.getParameter (id))
    {
        q->beginChangeGesture();
        q->setValueNotifyingHost (q->convertTo0to1 (v));
        q->endChangeGesture();
    }
}
inline juce::String summary (AxoneProcessor& p, int id)
{
    // 1.1.62 : les reglages de CET exemplaire (pas ceux de la fenetre ouverte)
    const int k = Fx::instOf (id);
    auto pq = [&p, k] (const char* b) { return pvRaw (p, Fx::pid (b, k)); };
    auto tq = [&p, k] (const char* b) { return txtRaw (p, Fx::pid (b, k)); };
    if (pvRaw (p, onId (id)) < 0.5f) return U8 ("\xc3\xa9teint \xc2\xb7 son direct");
    if (const int t = Fx::typeOf (id); t >= Fx::kFirstMore)
    {
        const auto& d = Fx::moreDef (t);
        const juce::String pre = juce::String (d.prefix) + "_";
        auto q = [&] (const char* key) { return txtRaw (p, Fx::pid (pre + key, k)); };
        if (t == Fx::SPLIT) return q ("mode") + U8 (" \xc2\xb7 ") + q ("na") + " / " + q ("nb");
        return q ("mode") + U8 (" \xc2\xb7 ") + q (d.knobs[0].key);
    }
    switch (Fx::typeOf (id))
    {
        case 0:
        {
            auto g = [&pq] (const char* key) { const float v = pq (key); return std::abs (v) < 0.05f ? juce::String ("0") : (v > 0 ? juce::String ("+") : U8 ("\xe2\x88\x92")) + juce::String (std::abs (v), 1).replaceCharacter ('.', ','); };
            return "G " + g ("eq_g1") + U8 (" \xc2\xb7 M ") + g ("eq_g2") + U8 (" \xc2\xb7 A ") + g ("eq_g3");
        }
        case 1: return tq ("ch_voices") + U8 (" \xc2\xb7 ") + tq ("ch_rate");
        case 2: return tq ("dl_mode") + U8 (" \xc2\xb7 ") + (pq ("dl_mode") > 3.5f ? tq ("dl_haas") : pq ("dl_sync") > 0.5f ? tq ("dl_nl") : tq ("dl_tl"));
        case 4: return tq ("ds_type") + U8 (" \xc2\xb7 ") + tq ("ds_drive");
        case 5: return tq ("cp_ratio") + U8 (" \xc2\xb7 ") + tq ("cp_char");
        default: return tq ("rv_model") + U8 (" \xc2\xb7 ") + tq ("rv_decay");
    }
}
// petit dessin de chaque effet (trace dans une boite de 110 x 40)
inline juce::Path icon (int id, juce::Rectangle<float> r)
{
    id = Fx::typeOf (id);   // 1.1.62 : meme dessin pour les copies
    juce::Path s;
    if (id == 0)
    {
        s.startNewSubPath (4, 30); s.cubicTo (22, 30, 28, 30, 38, 22); s.cubicTo (48, 14, 50, 8, 58, 8);
        s.cubicTo (66, 8, 70, 22, 78, 24); s.cubicTo (88, 26, 96, 14, 106, 14);
    }
    else if (id == 1)
    {
        for (int k = 0; k < 2; ++k)
            for (int x = 4; x <= 106; x += 2)
            {
                const float y = 20.0f + 4.0f * (float) k - 10.0f * std::sin (((float) x - 4.0f) / 102.0f * 12.566f + (float) k * 0.6f);
                if (x == 4) s.startNewSubPath ((float) x, y); else s.lineTo ((float) x, y);
            }
    }
    else if (id == 2)
    {
        for (int i = 0; i < 5; ++i) { const float x = 10.0f + 20.0f * (float) i; s.startNewSubPath (x, 36); s.lineTo (x, 6.0f + 5.5f * (float) i); }
    }
    else if (id == 4)   // distorsion : une courbe de saturation
    {
        s.startNewSubPath (4, 34); s.cubicTo (22, 34, 34, 32, 46, 22); s.cubicTo (58, 12, 72, 6, 106, 6);
    }
    else if (id == 5)   // compresseur : la courbe, droite puis aplatie au-dessus du seuil
    {
        s.startNewSubPath (4, 36); s.lineTo (50, 15); s.quadraticTo (60, 11, 106, 7);
    }
    else
    {
        const float xs[] { 4, 10, 15, 20, 24 }, ys[] { 6, 14, 10, 18, 15 };
        for (int i = 0; i < 5; ++i) { s.startNewSubPath (xs[i], 36); s.lineTo (xs[i], ys[i]); }
        s.startNewSubPath (24, 15); s.quadraticTo (40, 32, 106, 35);
    }
    s.applyTransform (juce::AffineTransform::fromTargetPoints (0.0f, 0.0f, r.getX(), r.getY(), 110.0f, 0.0f, r.getRight(), r.getY(), 0.0f, 40.0f, r.getX(), r.getBottom()));
    return s;
}

//==============================================================================
// Le panneau Multi-effet (1.1.47) : seulement les effets ajoutes, puis une case + qui ouvre
// la liste des effets. Glisser une case : l'ordre ; x ou clic droit : retirer l'effet.
class Slots : public juce::Component, private juce::Timer
{
public:
    explicit Slots (AxoneProcessor& p) : proc (p) { startTimerHz (8); }
    std::function<void (int)> onOpen;
    int openFx = -1;

    int shown() const { return juce::jlimit (0, (int) Fx::kSlots, proc.fxShown.load()); }
    void openAddMenu() { showAddMenu(); }   // verification (AXONE_FXMENU)
    juce::Rectangle<float> cardRect (int slot) const
    {
        const float gap = 8.0f, w = ((float) getWidth() - (float) (Fx::kSlots - 1) * gap) / (float) Fx::kSlots;
        return juce::Rectangle<float> ((float) slot * (w + gap), 0.0f, w, (float) getHeight()).reduced (3.0f);
    }
    // 1.1.68 : ledRect = le footswitch de la mini-pedale (allume / eteint)
    static juce::Rectangle<float> ledRect (juce::Rectangle<float> c) { return juce::Rectangle<float> (30.0f, 30.0f).withCentre ({ c.getCentreX(), c.getBottom() - 21.0f }); }
    static juce::Rectangle<float> removeRect (juce::Rectangle<float> c) { return { c.getRight() - 20.0f, c.getBottom() - 20.0f, 17.0f, 17.0f }; }
    int slotAt (float x) const
    {
        const int n = juce::jmax (1, shown());
        for (int s = 0; s < n; ++s) if (x < cardRect (s).getRight() + 4.0f) return s;
        return n - 1;
    }

    void paint (juce::Graphics& g) override
    {
        const int n = shown();
        for (int s = 0; s < n; ++s)
            if (! (dragging && s == dragFrom)) drawCard (g, s, cardRect (s), false);
        if (n < Fx::kSlots) drawPlus (g, cardRect (n));
        if (n == 0)
        {
            const auto c1 = cardRect (1);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (13.0f));
            g.drawFittedText (U8 ("Aucun effet : le son va droit au Master. Le + ajoute un effet."),
                              juce::Rectangle<float> (c1.getX() + 6.0f, c1.getY(), (float) getWidth() - c1.getX() - 6.0f, c1.getHeight()).toNearestInt(),
                              juce::Justification::centredLeft, 2, 0.9f);
        }
        if (dragging)
        {
            const int to = slotAt (dragX);
            const auto t = cardRect (to);
            g.setColour (colour (proc.fxAt (dragFrom)).withAlpha (0.6f));
            g.fillRoundedRectangle ((to > dragFrom ? t.getRight() + 1.0f : t.getX() - 5.0f), t.getY() + 6.0f, 4.0f, t.getHeight() - 12.0f, 2.0f);
            auto r = cardRect (dragFrom);
            r.setX (juce::jlimit (0.0f, (float) getWidth() - r.getWidth(), dragX - grabDx));
            drawCard (g, dragFrom, r, true);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int n = shown();
        dragging = false;
        downSlot = -1;
        plusDown = n < Fx::kSlots && cardRect (n).contains (e.position);
        if (plusDown || n == 0) return;
        downSlot = slotAt ((float) e.x);
        grabDx = (float) e.x - cardRect (downSlot).getX();
        if (e.mods.isPopupMenu()) { showCardMenu (proc.fxAt (downSlot)); downSlot = -1; }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (plusDown || downSlot < 0) return;
        if (! dragging && e.getDistanceFromDragStart() > 5) { dragging = true; dragFrom = downSlot; }
        if (dragging) { dragX = (float) e.x; repaint(); }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (plusDown)
        {
            plusDown = false;
            if (shown() < Fx::kSlots && cardRect (shown()).contains (e.position)) showAddMenu();
            return;
        }
        if (downSlot < 0 || shown() == 0) return;
        if (dragging)
        {
            dragging = false;
            const int to = slotAt ((float) e.x);
            if (to != dragFrom)
            {
                std::vector<int> o;
                for (int s = 0; s < Fx::kSlots; ++s) o.push_back (proc.fxAt (s));
                const int moved = o[(size_t) dragFrom];
                o.erase (o.begin() + dragFrom);
                o.insert (o.begin() + to, moved);
                proc.setFxOrder (o.data());
            }
            repaint();
            return;
        }
        const int id = proc.fxAt (downSlot);
        const auto c = cardRect (downSlot);
        if (removeRect (c).expanded (3.0f).contains (e.position)) removeEffect (id);
        else if (ledRect (c).expanded (4.0f).contains (e.position))
            setParamRaw (proc, onId (id), pvRaw (proc, onId (id)) > 0.5f ? 0.0f : 1.0f);
        else if (onOpen)
            onOpen (id);
        repaint();
    }

private:
    void removeEffect (int id)
    {
        if (openFx == id && onOpen) onOpen (id);   // sa fenetre se ferme
        proc.removeFx (id);
        repaint();
    }
    // la liste des effets, au style des menus d'Axone, rangee par famille
    void showAddMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Ajouter un effet");
        const std::vector<std::pair<juce::String, std::vector<int>>> groups {
            { "Saturation", { Fx::DISTORTION, Fx::SAT, Fx::FUZZ } },
            { "Filtres", { Fx::WAH, Fx::FILTER } },
            { U8 ("Dynamique et \xc3\xa9galisation"), { Fx::COMP, Fx::EQ, Fx::GEQ } },
            { "Modulation", { Fx::CHORUS, Fx::PHASER, Fx::FLANGER, Fx::DIMENSION } },
            { "Espace", { Fx::DELAY, Fx::RACK, Fx::REVERSE, Fx::REVERB } },
            { "Routage", { Fx::SPLIT } } };
        for (auto& gr : groups)
        {
            m.addSectionHeader (gr.first);
            for (int type : gr.second)
            {
                // 1.1.62 : jusqu'a 3 exemplaires du meme effet
                const int used = proc.fxTypeCount (type);
                if (used >= Fx::kInst) m.addItem (100 + type, name (type) + U8 ("  \xc2\xb7 3 sur 3"), false);
                else m.addColouredItem (100 + type, name (type) + (used > 0 ? U8 ("  \xc2\xb7 ") + juce::String (used + 1) + U8 ("e") : juce::String()), colour (type));
            }
        }
        m.setLookAndFeel (&getLookAndFeel());
        juce::Component::SafePointer<Slots> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cardRect (shown()).toNearestInt())),
                         [safe] (int r)
                         {
                             if (safe == nullptr || r < 100) return;
                             const int id = safe->proc.addFxType (r - 100);
                             if (id < 0) return;
                             if (safe->onOpen && safe->openFx != id) safe->onOpen (id);   // sa fenetre s'ouvre
                             safe->repaint();
                         });
    }
    void showCardMenu (int id)
    {
        juce::PopupMenu m;
        m.addSectionHeader (name (id));
        m.addItem (1, "Ouvrir");
        m.addItem (2, pvRaw (proc, onId (id)) > 0.5f ? U8 ("\xc3\x89teindre") : juce::String ("Allumer"));
        m.addSeparator();
        m.addItem (3, "Retirer " + name (id));
        m.setLookAndFeel (&getLookAndFeel());
        juce::Component::SafePointer<Slots> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, id] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1 && safe->onOpen && safe->openFx != id) safe->onOpen (id);
            else if (r == 2) setParamRaw (safe->proc, onId (id), pvRaw (safe->proc, onId (id)) > 0.5f ? 0.0f : 1.0f);
            else if (r == 3) safe->removeEffect (id);
            safe->repaint();
        });
    }

    void drawPlus (juce::Graphics& g, juce::Rectangle<float> r)
    {
        juce::Path p; p.addRoundedRectangle (r.reduced (1.0f), 14.0f);
        juce::Path dashed;
        const float d[] { 6.0f, 5.0f };
        juce::PathStrokeType (1.6f).createDashedStroke (dashed, p, d, 2);
        g.setColour (Soft::track);
        g.fillPath (dashed);
        const auto c = juce::Rectangle<float> (40.0f, 40.0f).withCentre ({ r.getCentreX(), r.getCentreY() - 12.0f });
        juce::Path cp; cp.addEllipse (c);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 6, { 2, 2 }), cp);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 6, { -2, -2 }), cp);
        g.setColour (Soft::bg);
        g.fillPath (cp);
        g.setColour (Soft::accent);
        const float k = 7.0f;
        g.fillRoundedRectangle (c.getCentreX() - k, c.getCentreY() - 1.3f, 2.0f * k, 2.6f, 1.3f);
        g.fillRoundedRectangle (c.getCentreX() - 1.3f, c.getCentreY() - k, 2.6f, 2.0f * k, 1.3f);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (12.0f, true));
        g.drawText ("Ajouter", juce::Rectangle<float> (r.getX(), c.getBottom() + 6.0f, r.getWidth(), 20.0f), juce::Justification::centred);
    }

    // 1.1.68 : une mini-pedale (style A : deux petits knobs ; B : un seul, plus gros)
    void drawCard (juce::Graphics& g, int slot, juce::Rectangle<float> r, bool lifted)
    {
        const int id = proc.fxAt (slot), type = Fx::typeOf (id);
        const bool on = pvRaw (proc, onId (id)) > 0.5f;
        const int st = Pedal::style (proc.pedalStyle, type);
        const float rad = st == 0 ? 12.0f : 18.0f;
        juce::Path p; p.addRoundedRectangle (r, rad);
        FastShadow::draw (g, juce::DropShadow (juce::Colours::black.withAlpha (Soft::dark ? 0.55f : 0.30f), lifted ? 14 : 7, { 2, lifted ? 7 : 4 }), p);
        Pedal::body (g, r, type, st, rad, 0.34f, ! on);
        const auto bright = juce::Colour (on ? Pedal::skin (type).bright : 0xffb0b4bd);
        auto miniKnob = [&] (juce::Point<float> c, float d, float pos)
        {
            const juce::Rectangle<float> e (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillEllipse (e.translated (1.0f, 2.0f));
            g.setColour (st == 0 ? juce::Colour (0xff1b1e26) : Soft::bg); g.fillEllipse (e);
            const float an = juce::degreesToRadians (-135.0f + 270.0f * pos);
            g.setColour (st == 0 ? bright : juce::Colour (on ? Pedal::skin (type).top : 0xff8d919b));
            g.drawLine (c.x + std::sin (an) * d * 0.12f, c.y - std::cos (an) * d * 0.12f, c.x + std::sin (an) * d * 0.40f, c.y - std::cos (an) * d * 0.40f, 2.4f);
        };
        const float h = r.getHeight();
        if (st == 0) { miniKnob ({ r.getX() + r.getWidth() * 0.30f, r.getY() + h * 0.17f }, h * 0.20f, 0.68f); miniKnob ({ r.getX() + r.getWidth() * 0.70f, r.getY() + h * 0.17f }, h * 0.20f, 0.35f); }
        else miniKnob ({ r.getCentreX(), r.getY() + h * 0.18f }, h * 0.27f, 0.6f);
        const auto plateR = juce::Rectangle<float> (r.getX() + 6.0f, r.getY() + h * 0.34f, r.getWidth() - 12.0f, h * 0.20f);
        g.setColour (st == 0 ? juce::Colour (0xff12141a) : Soft::bg);
        g.fillRoundedRectangle (plateR, 7.0f);
        g.setColour (st == 0 ? bright : Soft::ink);
        g.setFont (Soft::font (11.0f, true));
        g.drawFittedText (shortName (Fx::typeOf (id)) + (Fx::instOf (id) > 0 ? " " + juce::String (Fx::instOf (id) + 1) : juce::String()),
                          plateR.reduced (2.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        Pedal::led (g, { r.getCentreX(), r.getY() + h * 0.615f }, 8.0f, st == 0 ? bright : juce::Colours::white, on);
        Pedal::foot (g, ledRect (r), false, false);
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.setFont (Soft::mono (10.0f).boldened());
        g.drawText (juce::String (slot + 1), juce::Rectangle<float> (r.getX() + 6.0f, r.getBottom() - 19.0f, 14.0f, 15.0f), juce::Justification::centredLeft);
        const auto x = removeRect (r).getCentre();
        const float k = 3.5f;
        g.drawLine (x.x - k, x.y - k, x.x + k, x.y + k, 1.7f);
        g.drawLine (x.x - k, x.y + k, x.x + k, x.y - k, 1.7f);
        if (id == openFx) { g.setColour (Soft::ink); g.strokePath (p, juce::PathStrokeType (2.2f)); }
    }
    void timerCallback() override
    {
        // un effet allume ailleurs (hote, MIDI, annuler) entre dans le panneau (s'il reste une case)
        if (shown() < Fx::kSlots)
            for (int id = 0; id < Fx::kIds; ++id)
                if (! proc.isFxShown (id) && pvRaw (proc, onId (id)) > 0.5f) { proc.addFx (id, false); break; }
        juce::String s (proc.fx.orderPacked.load());
        s << "/" << shown() << (Soft::dark ? "d" : "l") << openFx << "p" << proc.pedalStyle;
        for (int i = 0; i < shown(); ++i) s << "|" << summary (proc, proc.fxAt (i));
        if (s != sig) { sig = s; repaint(); }
    }
    AxoneProcessor& proc;
    juce::String sig;
    int downSlot = -1, dragFrom = 0;
    float dragX = 0.0f, grabDx = 0.0f;
    bool dragging = false, plusDown = false;
};

//==============================================================================
// Choix en pastilles (parametre a liste), avec un sous-titre facultatif
class ChoiceSeg : public juce::Component
{
public:
    ChoiceSeg (AxoneProcessor& p, const juce::String& id)
        : att (*p.apvts.getParameter (id), [this] (float v) { cur = juce::roundToInt (v); repaint(); })
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter (id))) items = c->choices;
        att.sendInitialUpdate();
    }
    juce::StringArray items, subs;
    juce::Colour accent;
    bool vertical = false;   // 1.1.68 : choix empiles (cote d'une pedale)
    juce::Rectangle<float> cell (int i) const
    {
        const auto b = getLocalBounds().toFloat();
        const int n = juce::jmax (1, items.size());
        if (vertical)
        {
            const float h = (b.getHeight() - 5.0f * (float) (n - 1)) / (float) n;
            return { b.getX() + 3.0f, b.getY() + (h + 5.0f) * (float) i, b.getWidth() - 6.0f, h };
        }
        const float w = cellW();
        return { b.getX() + 3.0f + (w + kGap) * (float) i, b.getY() + 4.0f, w, b.getHeight() - 8.0f };
    }
    std::function<void (int)> onPicked;

    // 1.1.54 : le bouton choisi est ENFONCE (creux), les autres en relief. Avant : l'inverse,
    // le choix actif avait l'air relache.
    static constexpr float kGap = 7.0f;
    float cellW() const { const int n = juce::jmax (1, items.size()); return ((float) getWidth() - 6.0f - kGap * (float) (n - 1)) / (float) n; }
    void paint (juce::Graphics& g) override
    {
        const int n = juce::jmax (1, items.size());
        for (int i = 0; i < n; ++i)
        {
            auto c = cell (i);
            const bool on = i == cur;
            if (on) Soft::inset (g, c, 11.0f, 3);
            else
            {
                juce::Path p; p.addRoundedRectangle (c, 11.0f);
                FastShadow::draw (g, juce::DropShadow (Soft::shadow, 6, { 2, 2 }), p);
                FastShadow::draw (g, juce::DropShadow (Soft::light, 6, { -2, -2 }), p);
                g.setColour (Soft::bg); g.fillPath (p);
            }
            const bool two = subs.size() > i && subs[i].isNotEmpty();
            g.setColour (on ? accent : Soft::ink);
            g.setFont (Soft::font (13.0f, true));
            g.drawFittedText (items[i], (two ? c.withTrimmedBottom (c.getHeight() * 0.42f) : c).toNearestInt(), two ? juce::Justification::centredBottom : juce::Justification::centred, 1, 0.8f);
            if (two)
            {
                g.setColour (Soft::muted);
                g.setFont (Soft::font (10.5f));
                g.drawFittedText (subs[i], c.withTrimmedTop (c.getHeight() * 0.58f).toNearestInt(), juce::Justification::centredTop, 1, 0.8f);
            }
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int n = juce::jmax (1, items.size());
        if (vertical) pick (juce::jlimit (0, n - 1, (int) ((float) e.y / ((float) getHeight() / (float) n))));
        else pick (juce::jlimit (0, n - 1, (int) (((float) e.x - 3.0f + kGap * 0.5f) / (cellW() + kGap))));
    }
    void pick (int i)
    {
        att.setValueAsCompleteGesture ((float) i);
        if (onPicked) onPicked (i);
    }
private:
    int cur = 0;
    juce::ParameterAttachment att;
};

//==============================================================================
// Graphes : fond creux en cache (InsetView), redessin seulement si un reglage bouge
class Graph : public InsetView, private juce::Timer
{
public:
    explicit Graph (AxoneProcessor& p) : proc (p) { startTimerHz (25); }
    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        content (g, getLocalBounds().toFloat().reduced (14.0f, 12.0f));
    }
    virtual void content (juce::Graphics&, juce::Rectangle<float>) = 0;
    virtual juce::String sig() { return {}; }
    virtual bool animated() const { return false; }
protected:
    AxoneProcessor& proc;
    double fs() const { const double r = proc.getSampleRate(); return r > 1000.0 ? r : 48000.0; }
    static void gridText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j)
    {
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (10.5f));
        g.drawText (t, r, j);
    }
private:
    void timerCallback() override
    {
        if (! isShowing()) return;
        if (Soft::dark != wasDark) { wasDark = Soft::dark; invalidateBackground(); }
        const auto s = sig();
        if (animated() || s != last) { last = s; repaint(); }
    }
    juce::String last;
    bool wasDark = Soft::dark;
};

//------------------------------------------------------------------------------
class EqGraph : public Graph
{
public:
    using Graph::Graph;
    static juce::Colour bandColour (int b)
    {
        if (b == 0) return juce::Colour (Soft::dark ? 0xfff0b455 : 0xffb7791f);
        if (b == 1) return colour (0);
        return Soft::accent;
    }
    juce::String sig() override
    {
        juce::String s;
        for (auto* k : { "eq_t1", "eq_f1", "eq_g1", "eq_q1", "eq_f2", "eq_g2", "eq_q2", "eq_t3", "eq_f3", "eq_g3", "eq_q3", "eq_out", "eq_on" }) s << pv (proc, k) << ",";
        return s << drag;
    }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        area = r.withTrimmedLeft (30.0f).withTrimmedBottom (18.0f);
        const float f0[] { 30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        const char* ft[] { "30", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        for (int i = 0; i < 10; ++i)
        {
            const float x = fx (f0[i]);
            g.setColour (Soft::track.withAlpha (0.45f)); g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
            gridText (g, ft[i], { x - 20.0f, area.getBottom() + 2.0f, 40.0f, 14.0f }, juce::Justification::centred);
        }
        for (int db = -18; db <= 18; db += 6)
        {
            const float y = gy ((float) db);
            g.setColour (Soft::track.withAlpha (db == 0 ? 0.9f : 0.4f)); g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
            gridText (g, (db > 0 ? "+" : "") + juce::String (db), { r.getX(), y - 7.0f, 28.0f, 14.0f }, juce::Justification::centredLeft);
        }
        const bool on = pv (proc, "eq_on") > 0.5f;
        juce::Path total;
        const int N = 220;
        Fx::Biquad::Kind kinds[3] { Fx::Eq::kind1 ((int) pv (proc, "eq_t1")), Fx::Biquad::Peak, Fx::Eq::kind3 ((int) pv (proc, "eq_t3")) };
        for (int b = 0; b < 3; ++b)
        {
            juce::Path fill;
            fill.startNewSubPath (area.getX(), gy (0));
            for (int i = 0; i <= N; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, (double) i / N);
                fill.lineTo ((float) fx ((float) hz), gy ((float) bandDb (b, kinds[b], hz)));
            }
            fill.lineTo (area.getRight(), gy (0)); fill.closeSubPath();
            g.setColour (bandColour (b).withAlpha (on ? 0.16f : 0.07f));
            g.fillPath (fill);
        }
        for (int i = 0; i <= N; ++i)
        {
            const double hz = 20.0 * std::pow (1000.0, (double) i / N);
            double s = pv (proc, "eq_out");
            for (int b = 0; b < 3; ++b) s += bandDb (b, kinds[b], hz);
            const float x = fx ((float) hz), y = gy ((float) s);
            if (i == 0) total.startNewSubPath (x, y); else total.lineTo (x, y);
        }
        g.setColour (Soft::ink.withAlpha (on ? 1.0f : 0.45f));
        g.strokePath (total, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
        for (int b = 0; b < 3; ++b)
        {
            const auto c = handle (b, kinds[b]);
            g.setColour (Soft::bg); g.fillEllipse (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f);
            g.setColour (bandColour (b)); g.drawEllipse (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f, 2.6f);
            g.setFont (Soft::font (11.0f, true));
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f), juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = -1;
        Fx::Biquad::Kind kinds[3] { Fx::Eq::kind1 ((int) pv (proc, "eq_t1")), Fx::Biquad::Peak, Fx::Eq::kind3 ((int) pv (proc, "eq_t3")) };
        float best = 22.0f;
        for (int b = 0; b < 3; ++b)
        {
            const float d = handle (b, kinds[b]).getDistanceFrom (e.position);
            if (d < best) { best = d; drag = b; }
        }
        if (drag >= 0) for (auto* id : ids (drag)) if (auto* q = proc.apvts.getParameter (id)) q->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag < 0) return;
        const auto id = ids (drag);
        const float hz = (float) (20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) ((e.position.x - area.getX()) / area.getWidth()))));
        if (auto* q = proc.apvts.getParameter (id[0])) q->setValueNotifyingHost (q->convertTo0to1 (hz));
        const bool cut = (drag == 0 && (int) pv (proc, "eq_t1") == 2) || (drag == 2 && (int) pv (proc, "eq_t3") == 2);
        if (! cut)
        {
            const float db = juce::jlimit (-18.0f, 18.0f, 18.0f - (e.position.y - area.getY()) / area.getHeight() * 36.0f);
            if (auto* q = proc.apvts.getParameter (id[1])) q->setValueNotifyingHost (q->convertTo0to1 (db));
        }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (drag >= 0) for (auto* id : ids (drag)) if (auto* q = proc.apvts.getParameter (id)) q->endChangeGesture();
        drag = -1;
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        Fx::Biquad::Kind kinds[3] { Fx::Eq::kind1 ((int) pv (proc, "eq_t1")), Fx::Biquad::Peak, Fx::Eq::kind3 ((int) pv (proc, "eq_t3")) };
        for (int b = 0; b < 3; ++b)
            if (handle (b, kinds[b]).getDistanceFrom (e.position) < 24.0f)
            {
                const auto id = ids (b)[2];
                setParam (proc, id, juce::jlimit (0.3f, 10.0f, pv (proc, id) * std::exp (w.deltaY * 1.2f)));
                return;
            }
    }
private:
    static std::array<const char*, 3> ids (int b)
    {
        if (b == 0) return { "eq_f1", "eq_g1", "eq_q1" };
        if (b == 1) return { "eq_f2", "eq_g2", "eq_q2" };
        return { "eq_f3", "eq_g3", "eq_q3" };
    }
    double bandDb (int b, Fx::Biquad::Kind k, double hz)
    {
        const auto id = ids (b);
        const bool cut = k == Fx::Biquad::HighPass || k == Fx::Biquad::LowPass;
        return Fx::Biquad::magDb (k, fs(), pv (proc, id[0]), cut ? 0.0 : pv (proc, id[1]), pv (proc, id[2]), hz);
    }
    juce::Point<float> handle (int b, Fx::Biquad::Kind k)
    {
        const auto id = ids (b);
        const float f = pv (proc, id[0]);
        const bool cut = k == Fx::Biquad::HighPass || k == Fx::Biquad::LowPass;
        return { fx (f), juce::jlimit (area.getY(), area.getBottom(), gy (cut ? (float) bandDb (b, k, f) : pv (proc, id[1]))) };
    }
    float fx (float hz) const { return area.getX() + (std::log10 (hz) - std::log10 (20.0f)) / 3.0f * area.getWidth(); }
    float gy (float db) const { return area.getY() + (18.0f - juce::jlimit (-18.0f, 18.0f, db)) / 36.0f * area.getHeight(); }
    juce::Rectangle<float> area;
    int drag = -1;
};

//------------------------------------------------------------------------------
class RevGraph : public Graph
{
public:
    using Graph::Graph;
    juce::String sig() override
    {
        juce::String s;
        for (auto* k : { "rv_model", "rv_size", "rv_decay", "rv_pre", "rv_damp", "rv_width", "rv_on" }) s << pv (proc, k) << ",";
        return s;
    }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const int m = (int) pv (proc, "rv_model");
        const auto& md = Fx::Reverb::model (m);
        const float size = pv (proc, "rv_size"), decay = pv (proc, "rv_decay"), pre = pv (proc, "rv_pre") * 0.001f, damp = pv (proc, "rv_damp"), width = pv (proc, "rv_width");
        const float T = juce::jlimit (0.5f, 5.0f, pre + decay * 1.25f + 0.1f);
        const auto a = r.withTrimmedLeft (22.0f).withTrimmedBottom (18.0f);
        auto tx = [&] (float t) { return a.getX() + t / T * a.getWidth(); };
        const float step = T > 3.0f ? 1.0f : T > 1.2f ? 0.5f : 0.1f;
        for (float t = 0.0f; t <= T + 1.0e-4f; t += step)
        {
            g.setColour (Soft::track.withAlpha (0.4f)); g.drawVerticalLine ((int) tx (t), a.getY(), a.getBottom());
            gridText (g, t < 1.0f ? juce::String (juce::roundToInt (t * 1000.0f)) + " ms" : juce::String (t, 1).replaceCharacter ('.', ',') + " s",
                      { tx (t) - 30.0f, a.getBottom() + 2.0f, 60.0f, 14.0f }, juce::Justification::centred);
        }
        const float mid = a.getCentreY(), H = a.getHeight() * 0.44f;
        g.setColour (Soft::track); g.drawHorizontalLine ((int) mid, a.getX(), a.getRight());
        g.setColour (Soft::muted); g.setFont (Soft::font (12.0f, true));
        g.drawText ("G", juce::Rectangle<float> (r.getX(), mid - H * 0.6f - 8.0f, 20.0f, 16.0f), juce::Justification::centredLeft);
        g.drawText ("D", juce::Rectangle<float> (r.getX(), mid + H * 0.6f - 8.0f, 20.0f, 16.0f), juce::Justification::centredLeft);
        const auto col = colour (3);
        const auto bright = colour (2);
        g.setColour (col.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float> (a.getX(), a.getY(), tx (pre) - a.getX(), a.getHeight()));
        auto hash = [] (int i, int seed) { const double s = std::sin (i * 12.9898 + seed * 78.233) * 43758.5453; return (float) (s - std::floor (s)); };
        for (int lane = 0; lane < 2; ++lane)
        {
            const float sign = lane == 0 ? 1.0f : -1.0f;
            const float erEnd = pre + (md.erCount > 0 ? 0.012f + size * 0.05f * md.erSpanMs / 25.0f : 0.002f);
            juce::Path er;
            for (int i = 0; i < md.erCount; ++i)
            {
                float t = pre + 0.003f + ((float) i + hash (i, 0) * 0.8f) / (float) md.erCount * (erEnd - pre);
                if (lane == 1) t += (hash (i + 40, 1) - 0.5f) * 0.006f * width;
                float amp = (0.9f - 0.55f * (float) i / (float) md.erCount) * (0.75f + 0.25f * hash (i + 9, lane));
                if (md.slap && i == 0) amp = 1.0f;
                if (md.flutter) amp = 0.85f - 0.25f * (float) (i % 3) / 2.0f;
                er.startNewSubPath (tx (t), mid); er.lineTo (tx (t), mid - sign * amp * H);
            }
            const float t0 = md.erCount > 0 ? erEnd : pre;
            const float tailAmp = md.tail < 0.2f ? 0.12f : (md.erCount > 0 ? 0.62f : 0.95f);
            juce::Path tail, br;
            tail.startNewSubPath (tx (t0), mid);
            const int N = 160;
            for (int i = 0; i <= N; ++i)
            {
                const float t = t0 + (float) i / (float) N * (T - t0);
                const float ramp = i < 4 ? (float) i / 4.0f : 1.0f;
                const float env = tailAmp * std::exp (-6.9f * (t - t0) / juce::jmax (0.05f, decay)) * ramp;
                tail.lineTo (tx (t), mid - sign * env * (0.75f + 0.25f * hash (i, lane + 3)) * H);
                const float benv = tailAmp * std::exp (-6.9f * (t - t0) / juce::jmax (0.04f, decay * (1.0f - 0.85f * damp))) * ramp;
                if (i == 0) br.startNewSubPath (tx (t), mid - sign * benv * H * 0.9f); else br.lineTo (tx (t), mid - sign * benv * H * 0.9f);
            }
            tail.lineTo (tx (T), mid); tail.closeSubPath();
            g.setColour (col.withAlpha (0.25f)); g.fillPath (tail);
            g.setColour (col); g.strokePath (tail, juce::PathStrokeType (1.0f));
            const float dash[] { 4.0f, 3.0f };
            juce::Path dashed; juce::PathStrokeType (1.6f).createDashedStroke (dashed, br, dash, 2);
            g.setColour (bright); g.fillPath (dashed);
            g.setColour (Soft::ink); g.strokePath (er, juce::PathStrokeType (2.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        g.setColour (Soft::muted); g.setFont (Soft::mono (10.5f));
        g.drawText ("pre-delay " + juce::String (juce::roundToInt (pre * 1000.0f)) + " ms", juce::Rectangle<float> (a.getX() + 6.0f, a.getY() + 2.0f, 160.0f, 14.0f), juce::Justification::centredLeft);
    }
};

//------------------------------------------------------------------------------
class DlyGraph : public Graph
{
public:
    using Graph::Graph;
    juce::String sig() override
    {
        juce::String s (proc.hostBpm.load());
        for (auto* k : { "dl_mode", "dl_sync", "dl_link", "dl_nl", "dl_nr", "dl_tl", "dl_tr", "dl_fb", "dl_high", "dl_width", "dl_haas", "dl_on" }) s << "," << pv (proc, k);
        return s;
    }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const int m = (int) pv (proc, "dl_mode");
        const bool haas = m == 4, sync = pv (proc, "dl_sync") > 0.5f, link = pv (proc, "dl_link") > 0.5f;
        const double beat = 60000.0 / juce::jlimit (20.0, 400.0, proc.hostBpm.load() > 0 ? proc.hostBpm.load() : 120.0);
        const auto& nv = Fx::noteValues();
        const float tL = sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) pv (proc, "dl_nl"))].second * beat) : pv (proc, "dl_tl");
        const float tR = link ? tL : (sync ? (float) (nv[(size_t) juce::jlimit (0, 11, (int) pv (proc, "dl_nr"))].second * beat) : pv (proc, "dl_tr"));
        const float T = haas ? 40.0f : 2000.0f;
        const auto a = r.withTrimmedLeft (22.0f).withTrimmedBottom (18.0f);
        auto tx = [&] (float t) { return a.getX() + t / T * a.getWidth(); };
        for (float t = 0.0f; t <= T + 0.01f; t += haas ? 5.0f : 250.0f)
        {
            g.setColour (Soft::track.withAlpha (0.4f)); g.drawVerticalLine ((int) tx (t), a.getY(), a.getBottom());
            gridText (g, t >= 1000.0f ? juce::String (t / 1000.0f, 2).replaceCharacter ('.', ',') + " s" : juce::String (juce::roundToInt (t)) + " ms",
                      { tx (t) - 30.0f, a.getBottom() + 2.0f, 60.0f, 14.0f }, juce::Justification::centred);
        }
        const float mid = a.getCentreY(), H = a.getHeight() * 0.44f;
        g.setColour (Soft::track); g.drawHorizontalLine ((int) mid, a.getX(), a.getRight());
        g.setColour (Soft::muted); g.setFont (Soft::font (12.0f, true));
        g.drawText ("G", juce::Rectangle<float> (r.getX(), mid - H * 0.6f - 8.0f, 20.0f, 16.0f), juce::Justification::centredLeft);
        g.drawText ("D", juce::Rectangle<float> (r.getX(), mid + H * 0.6f - 8.0f, 20.0f, 16.0f), juce::Justification::centredLeft);
        const auto col = colour (2), col2 = colour (3), direct = Soft::muted;
        auto bar = [&] (float t, int side, float amp, juce::Colour c, float w)
        {
            if (t > T) return;
            const float s = side == 0 ? 1.0f : -1.0f;
            g.setColour (c);
            g.drawLine (tx (t), mid, tx (t), mid - s * juce::jmax (0.04f, amp) * H, w);
        };
        bar (0, 0, 1, direct, 5); bar (0, 1, 1, direct, 5);
        const float fb = pv (proc, "dl_fb");
        const float hi = std::log (pv (proc, "dl_high") / 1000.0f) / std::log (20.0f);
        auto wet = [&] (int k) { return std::pow (fb, (float) k) * 0.9f * std::pow (0.5f + 0.5f * hi, (float) k * 0.5f); };
        if (m == 0) for (int k = 0; k < 24; ++k) { bar ((float) (k + 1) * tL, 0, wet (k), col, 4); bar ((float) (k + 1) * tR, 1, wet (k), col, 4); }
        if (m == 1) for (int k = 0; k < 30; ++k) bar ((float) (k + 1) * tL, k % 2, wet (k), col, 4);
        if (m == 2)
        {
            float t = 0; for (int k = 0; k < 24; ++k) { t += k % 2 == 0 ? tL : tR; bar (t, k % 2, wet (k), col, 4); }
            t = 0;       for (int k = 0; k < 24; ++k) { t += k % 2 == 0 ? tR : tL; bar (t, 1 - k % 2, wet (k) * 0.8f, col2, 3); }
        }
        if (m == 3) for (int k = 0; k < 24; ++k) { bar ((float) (k + 1) * tL, 0, wet (k), col, 4); bar ((float) (k + 1) * tL, 1, wet (k), col, 4); }
        if (m == 4) bar (pv (proc, "dl_haas"), 1, 1, col, 6);
        g.setColour (Soft::muted); g.setFont (Soft::mono (10.5f));
        g.drawText (haas ? juce::String ("zoom : 40 ms") : juce::String (juce::roundToInt (proc.hostBpm.load())) + " BPM",
                    juce::Rectangle<float> (a.getRight() - 160.0f, a.getY() + 2.0f, 156.0f, 14.0f), juce::Justification::centredRight);
    }
};

//------------------------------------------------------------------------------
class ChoGraph : public Graph
{
public:
    using Graph::Graph;
    bool animated() const override { return true; }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const int n = 2 + (int) pv (proc, "ch_voices");
        const float rate = pv (proc, "ch_rate"), delay = pv (proc, "ch_delay"), spread = pv (proc, "ch_spread");
        const float dep = pv (proc, "ch_depth") * juce::jmin (delay, 8.0f) * 0.9f;
        const auto a = r.withTrimmedLeft (46.0f);
        auto y = [&] (float ms) { return a.getBottom() - ms / 40.0f * a.getHeight(); };
        for (int ms = 0; ms <= 40; ms += 10)
        {
            g.setColour (Soft::track.withAlpha (0.4f)); g.drawHorizontalLine ((int) y ((float) ms), a.getX(), a.getRight());
            gridText (g, juce::String (ms) + " ms", { r.getX(), y ((float) ms) - 7.0f, 44.0f, 14.0f }, juce::Justification::centredLeft);
        }
        g.setColour (colour (1).withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float> (a.getX(), y (delay + dep), a.getWidth(), y (delay - dep) - y (delay + dep)));
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        const auto left = juce::Colour (Soft::dark ? 0xff5aa9f0 : 0xff1c7ed6), right = juce::Colour (Soft::dark ? 0xffff6f96 : 0xffd6456a);
        for (int v = 0; v < n; ++v)
        {
            const double ph = 2.0 * Fx::kPi * (double) v / n;
            const float pan = ((float) v / (float) (n - 1)) * 2.0f - 1.0f;
            juce::Path p;
            const int N = 160;
            for (int s = 0; s <= N; ++s)
            {
                const double t = now - 4.0 + 4.0 * s / N;
                const float ms = delay + dep * (float) std::sin (2.0 * Fx::kPi * rate * t + ph);
                const float x = a.getX() + (float) s / (float) N * (a.getWidth() - 30.0f);
                if (s == 0) p.startNewSubPath (x, y (ms)); else p.lineTo (x, y (ms));
            }
            const auto c = left.interpolatedWith (right, 0.5f + 0.5f * pan * spread);
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto end = p.getCurrentPosition();
            g.fillEllipse (end.x - 5.0f, end.y - 5.0f, 10.0f, 10.0f);
            g.setFont (Soft::font (11.0f, true));
            g.drawText ("V" + juce::String (v + 1), juce::Rectangle<float> (end.x + 8.0f, end.y - 8.0f, 30.0f, 16.0f), juce::Justification::centredLeft);
        }
    }
};

//------------------------------------------------------------------------------
// Distorsion (1.1.47) : la courbe entree -> sortie et une sinusoide avant / apres
class DistGraph : public Graph
{
public:
    using Graph::Graph;
    juce::String sig() override
    {
        juce::String s;
        for (auto* id : { "ds_type", "ds_drive", "ds_level", "ds_mix", "ds_on" }) s << pv (proc, id) << ";";
        return s;
    }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const int type = (int) pv (proc, "ds_type");
        const float gain = juce::Decibels::decibelsToGain (pv (proc, "ds_drive"), -200.0f);
        const float lvl = juce::Decibels::decibelsToGain (pv (proc, "ds_level"), -200.0f), mix = pv (proc, "ds_mix");
        auto out = [&] (float x) { const float w = Fx::Distortion::safe (Fx::Distortion::shape (type, x, gain)) * lvl; return x + (w - x) * mix; };
        const auto col = colour (Fx::DISTORTION);
        // echelle : au moins +-1,25, plus si la sortie monte (Tube, Diode : pas de plafond)
        float range = 1.25f;
        for (int i = 0; i <= 64; ++i) range = juce::jmax (range, std::abs (out (-1.0f + 2.0f * (float) i / 64.0f)) * 1.08f);
        auto mapY = [range] (juce::Rectangle<float> a, float y) { return a.getCentreY() - juce::jlimit (-range, range, y) / range * a.getHeight() * 0.5f; };

        auto sq = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.4f));
        r.removeFromLeft (24.0f);
        g.setColour (Soft::track.withAlpha (0.6f));
        g.drawHorizontalLine ((int) sq.getCentreY(), sq.getX(), sq.getRight());
        g.drawVerticalLine ((int) sq.getCentreX(), sq.getY(), sq.getBottom());
        const float dash[] { 4.0f, 4.0f };
        g.drawDashedLine (juce::Line<float> (sq.getX(), mapY (sq, -1.0f), sq.getRight(), mapY (sq, 1.0f)), dash, 2, 1.0f);
        juce::Path pc;
        for (int i = 0; i <= 160; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 160.0f;
            const float px = sq.getX() + (x + 1.0f) * 0.5f * sq.getWidth(), py = mapY (sq, out (x));
            if (i == 0) pc.startNewSubPath (px, py); else pc.lineTo (px, py);
        }
        g.setColour (col);
        g.strokePath (pc, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        gridText (g, U8 ("entr\xc3\xa9" "e"), { sq.getRight() - 60.0f, sq.getCentreY() + 2.0f, 58.0f, 14.0f }, juce::Justification::centredRight);
        gridText (g, "sortie", { sq.getCentreX() + 5.0f, sq.getY(), 60.0f, 14.0f }, juce::Justification::centredLeft);

        g.setColour (Soft::track.withAlpha (0.6f));
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        juce::Path a, b;
        for (int i = 0; i <= 300; ++i)
        {
            const float t = (float) i / 300.0f, x = 0.9f * std::sin (juce::MathConstants<float>::twoPi * 2.0f * t);
            const float px = r.getX() + t * r.getWidth();
            if (i == 0) { a.startNewSubPath (px, mapY (r, x)); b.startNewSubPath (px, mapY (r, out (x))); }
            else { a.lineTo (px, mapY (r, x)); b.lineTo (px, mapY (r, out (x))); }
        }
        juce::Path ad;
        juce::PathStrokeType (1.3f).createDashedStroke (ad, a, dash, 2);
        g.setColour (Soft::muted.withAlpha (0.8f));
        g.fillPath (ad);
        g.setColour (col);
        g.strokePath (b, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        gridText (g, U8 ("une sinuso\xc3\xaf" "de : avant (pointill\xc3\xa9s) / apr\xc3\xa8s"), { r.getX(), r.getY(), r.getWidth(), 14.0f }, juce::Justification::centredLeft);
    }
};

//==============================================================================
// 1.1.54 : Compresseur. Courbe fixe (sortie selon l'entree) : compression au-dessus du seuil,
// remontee de l'expansion en dessous (en bleu). Elle ne bouge que si un reglage change.
inline juce::Colour expansionColour() { return juce::Colour (Soft::dark ? 0xff5aa9f0 : 0xff1c7ed6); }
inline juce::Colour reductionColour() { return juce::Colour (Soft::dark ? 0xffffb347 : 0xffd9800b); }

class CompGraph : public Graph
{
public:
    using Graph::Graph;
    juce::String sig() override
    {
        juce::String s;
        for (auto* id : { "cp_ratio", "cp_char", "cp_input", "cp_knee", "cp_expand", "cp_output", "cp_mix", "cp_on" }) s << pv (proc, id) << ";";
        return s;
    }
    static float magnitude (float over, float r, float k)   // meme courbe que FeedbackCompressor, en regime etabli
    {
        if (k > 0.0f && over > -k * 0.5f && over < k * 0.5f) { const float t = (over + k * 0.5f) / k; return t * t * k * 0.5f * (r - 1.0f) / r; }
        return over > 0.0f ? over * (r - 1.0f) / r : 0.0f;
    }
    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        r.removeFromRight (150.0f);   // place des diodes (composant pose par-dessus)
        static constexpr float ratios[7] { 2.0f, 3.0f, 4.0f, 6.0f, 10.0f, 20.0f, 100.0f };
        const float ratio = ratios[juce::jlimit (0, 6, (int) pv (proc, "cp_ratio"))];
        const bool overkill = (int) pv (proc, "cp_char") == 2;
        const float knee = pv (proc, "cp_knee"), input = pv (proc, "cp_input"), output = pv (proc, "cp_output");
        const float expand = pv (proc, "cp_expand"), mix = pv (proc, "cp_mix");
        const float rUp = overkill ? juce::jmax (ratio, 20.0f) : ratio, kUp = overkill ? knee * 0.4f : knee;
        constexpr float thr = -24.0f, lo = -60.0f, hi = 6.0f;
        auto out = [&] (float x)
        {
            const float xi = x + input;
            const float wet = xi - magnitude (xi - thr, rUp, kUp) + juce::jmin (magnitude (thr - xi, ratio, knee), expand) + output;
            return juce::Decibels::gainToDecibels (mix * juce::Decibels::decibelsToGain (wet, -200.0f) + (1.0f - mix) * juce::Decibels::decibelsToGain (x, -200.0f), -200.0f);
        };
        auto area = r.withTrimmedLeft (34.0f).withTrimmedBottom (18.0f);
        auto X = [&] (float db) { return area.getX() + (db - lo) / (hi - lo) * area.getWidth(); };
        auto Y = [&] (float db) { return area.getBottom() - (juce::jlimit (lo, hi, db) - lo) / (hi - lo) * area.getHeight(); };
        for (float db : { -48.0f, -36.0f, -24.0f, -12.0f, 0.0f })
        {
            g.setColour (Soft::track.withAlpha (0.35f));
            g.drawVerticalLine (juce::roundToInt (X (db)), area.getY(), area.getBottom());
            g.drawHorizontalLine (juce::roundToInt (Y (db)), area.getX(), area.getRight());
            const juce::String t = db < 0.0f ? U8 ("\xe2\x88\x92") + juce::String ((int) -db) : juce::String ((int) db);
            gridText (g, t, { X (db) - 20.0f, area.getBottom() + 3.0f, 40.0f, 14.0f }, juce::Justification::centred);
            gridText (g, t, { r.getX(), Y (db) - 7.0f, 30.0f, 14.0f }, juce::Justification::centredRight);
        }
        const float dash[] { 5.0f, 5.0f };
        g.setColour (Soft::track);
        g.drawDashedLine (juce::Line<float> (X (lo), Y (lo), X (hi), Y (hi)), dash, 2, 1.3f);
        const float tIn = thr - input;
        if (tIn > lo && tIn < hi)
        {
            g.setColour (colour (Fx::COMP).withAlpha (0.35f));
            g.drawVerticalLine (juce::roundToInt (X (tIn)), area.getY(), area.getBottom());
        }
        juce::Path curve, fill;
        constexpr int N = 160;
        std::vector<juce::Point<float>> below;
        for (int i = 0; i <= N; ++i)
        {
            const float x = lo + (hi - lo) * (float) i / (float) N;
            const juce::Point<float> pt (X (x), Y (out (x)));
            if (i == 0) curve.startNewSubPath (pt); else curve.lineTo (pt);
            if (x <= tIn) below.push_back (pt);
        }
        if (expand > 0.01f && below.size() > 1)
        {
            fill.startNewSubPath (below.front());
            for (auto& q : below) fill.lineTo (q);
            for (int i = (int) below.size() - 1; i >= 0; --i)
            {
                const float x = lo + (hi - lo) * (float) i / (float) N;
                fill.lineTo (below[(size_t) i].x, juce::jmin (area.getBottom(), Y (x + input + output)));
            }
            fill.closeSubPath();
            g.setColour (expansionColour().withAlpha (0.18f));
            g.fillPath (fill);
        }
        g.setColour (colour (Fx::COMP));
        g.strokePath (curve, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

// Deux colonnes de diodes, comme le Tripressor : GR a gauche (haut -> bas, 0-2-4-6-8-10-15-20-25-30 dB),
// EXP a droite (bas -> haut, 0,2 dB par diode, 5 dB). Jamais les deux a la fois. Valeur en dB dessous.
class GrLeds : public juce::Component, private juce::Timer
{
public:
    explicit GrLeds (AxoneProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); startTimerHz (30); }
    void paint (juce::Graphics& g) override
    {
        static constexpr float marks[] { 0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 15.0f, 20.0f, 25.0f, 30.0f };
        constexpr int nG = 27, nE = 25, nSeg = 9;
        const auto b = getLocalBounds().toFloat();
        const float xG = b.getX() + b.getWidth() * 0.36f, xE = b.getX() + b.getWidth() * 0.68f;
        const float top = b.getY() + 26.0f, bot = b.getBottom() - 30.0f;
        const float pG = (bot - top) / (float) (nG - 1), pE = (bot - top) / (float) (nE - 1);
        const float rad = juce::jmin (4.2f, pG * 0.46f);
        auto frac = [=] (float db)
        {
            db = juce::jlimit (0.0f, 30.0f, db);
            for (int i = 0; i < nSeg; ++i)
                if (db <= marks[i + 1]) return ((float) i + (db - marks[i]) / (marks[i + 1] - marks[i])) / (float) nSeg;
            return 1.0f;
        };
        auto grad = [] (const std::initializer_list<std::pair<float, juce::uint32>>& st, float t)
        {
            auto prev = *st.begin();
            for (auto& s2 : st)
            {
                if (t <= s2.first)
                {
                    const float u = s2.first > prev.first ? (t - prev.first) / (s2.first - prev.first) : 0.0f;
                    return juce::Colour (prev.second).interpolatedWith (juce::Colour (s2.second), u);
                }
                prev = s2;
            }
            return juce::Colour (prev.second);
        };
        const juce::Colour off (Soft::dark ? 0xff20232a : 0xffc9ced6), ring (Soft::dark ? 0xff0e1013 : 0xffaeb4be);
        auto led = [&] (float x, float y, bool on, juce::Colour c)
        {
            const juce::Rectangle<float> e (x - rad, y - rad, rad * 2.0f, rad * 2.0f);
            g.setColour (on ? c : off); g.fillEllipse (e);
            g.setColour (ring); g.drawEllipse (e, 0.6f);
            if (on) { g.setColour (juce::Colours::white.withAlpha (0.55f)); g.fillEllipse (x - rad * 0.55f, y - rad * 0.6f, rad * 0.7f, rad * 0.7f); }
        };
        const float litG = red > 0.0f ? frac (red) * (float) nG : 0.0f, litE = up > 0.0f ? juce::jmin ((float) nE, up / 0.2f) : 0.0f;
        for (int i = 0; i < nG; ++i)
            led (xG, top + (float) i * pG, litG > (float) i + 0.5f,
                 grad ({ { 0.0f, 0xff39ff6a }, { 0.35f, 0xff39ff6a }, { 0.6f, 0xfff5e642 }, { 0.8f, 0xffff8c1a }, { 1.0f, 0xffff3b30 } }, (float) i / (float) (nG - 1)));
        for (int i = 0; i < nE; ++i)
            led (xE, bot - (float) i * pE, litE > (float) i + 0.5f,
                 grad ({ { 0.0f, 0xff2fb6ff }, { 0.5f, 0xff00e5ff }, { 1.0f, 0xffb46cff } }, (float) i / (float) (nE - 1)));

        const auto f = Soft::mono (12.5f).boldened();
        g.setFont (f);
        for (int j = 1; j <= nSeg; ++j)   // graduations GR : a la fin de chaque groupe de 3 diodes
        {
            const float y = top + (float) (j * 3 - 1) * pG;
            g.setColour (Soft::muted); g.drawHorizontalLine (juce::roundToInt (y), xG - rad - 7.0f, xG - rad - 2.0f);
            g.setColour (Soft::ink); g.drawText (juce::String ((int) marks[j]), juce::Rectangle<float> (b.getX(), y - 8.0f, xG - rad - 9.0f - b.getX(), 16.0f), juce::Justification::centredRight);
        }
        for (int k = 1; k <= 5; ++k)      // graduations EXP : tous les 1 dB (5 diodes)
        {
            const float y = bot - (float) (k * 5 - 1) * pE;
            g.setColour (Soft::muted); g.drawHorizontalLine (juce::roundToInt (y), xE + rad + 2.0f, xE + rad + 7.0f);
            g.setColour (Soft::ink); g.drawText ("+" + juce::String (k), juce::Rectangle<float> (xE + rad + 9.0f, y - 8.0f, b.getRight() - xE - rad - 9.0f, 16.0f), juce::Justification::centredLeft);
        }
        g.setFont (Soft::font (12.0f, true));
        g.setColour (reductionColour()); g.drawText ("GR", juce::Rectangle<float> (xG - 20.0f, b.getY(), 40.0f, 18.0f), juce::Justification::centred);
        g.setColour (expansionColour()); g.drawText ("EXP", juce::Rectangle<float> (xE - 20.0f, b.getY(), 40.0f, 18.0f), juce::Justification::centred);
        g.setFont (Soft::mono (14.0f).boldened());
        auto val = [] (float v) { return juce::String (v, 1).replaceCharacter ('.', ','); };
        g.setColour (red > 0.05f ? reductionColour() : Soft::muted);
        g.drawText (red > 0.05f ? U8 ("\xe2\x88\x92") + val (red) : juce::String ("0,0"), juce::Rectangle<float> (xG - 30.0f, b.getBottom() - 20.0f, 60.0f, 18.0f), juce::Justification::centred);
        g.setColour (up > 0.05f ? expansionColour() : Soft::muted);
        g.drawText (up > 0.05f ? "+" + val (up) : juce::String ("0,0"), juce::Rectangle<float> (xE - 30.0f, b.getBottom() - 20.0f, 60.0f, 18.0f), juce::Justification::centred);
    }
private:
    void timerCallback() override
    {
        if (! isShowing()) return;
        // attaque immediate, retombee douce (comme le GRMeter du Tripressor)
        static const juce::String forced = juce::SystemStats::getEnvironmentVariable ("AXONE_GRTEST", {});   // verification : valeur imposee
        const float v = forced.isNotEmpty() ? forced.getFloatValue() : proc.fx.cmp[juce::jlimit (0, Fx::kInst - 1, winInst.load())].meterDb.load();
        const float r = juce::jmax (0.0f, v), u = juce::jmax (0.0f, -v);
        const float nr = r >= red ? r : red * 0.82f, nu = u >= up ? u : up * 0.82f;
        const float newRed = nr < 0.02f ? 0.0f : nr, newUp = nu < 0.02f ? 0.0f : nu;
        if (std::abs (newRed - red) > 0.01f || std::abs (newUp - up) > 0.01f || Soft::dark != wasDark)
        {
            red = newRed; up = newUp; wasDark = Soft::dark;
            repaint();
        }
    }
    AxoneProcessor& proc;
    float red = 0.0f, up = 0.0f;
    bool wasDark = Soft::dark;
};

#include "FxMoreUi.h"

//==============================================================================
// Fenetre d'un effet
class Window : public juce::Component, private juce::Timer
{
public:
    // 1.1.62 : molettes de la fenetre ouverte (le panneau les rafraichit comme les siennes :
    // pastilles, valeur modulee, MIDI Learn)
    const std::vector<ModKnob*>& modKnobs() const { return knobs; }
    // verification (AXONE_MODTEST=8) : un clic au hasard sur les boutons du haut de la fenetre
    void clickRandomChoice (juce::Random& r)
    {
        if (segs.empty()) return;
        auto* s = segs[(size_t) r.nextInt ((int) segs.size())];
        if (s->items.size() > 0) s->pick (r.nextInt (s->items.size()));
    }
    explicit Window (AxoneProcessor& p) : proc (p)
    {
        setOpaque (true);   // 1.1.64 : rien a peindre derriere
        onBtn.getProperties().set ("foot", true);   // 1.1.68 : footswitch
        onBtn.onStateChange = [this] { repaint(); };
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeBtn);
        addAndMakeVisible (onBtn);
        onBtn.setClickingTogglesState (true);
    }
    std::function<void()> onClose;
    int fxId = -1;
    int type() const { return fxId < 0 ? -1 : Fx::typeOf (fxId); }   // 1.1.62 : type de l'effet (sans l'exemplaire)
    juce::Component& crossButton() { return closeBtn; }   // verification (AXONE_CLICKS)

    void open (int id)
    {
        fxId = id;
        winInst.store (Fx::instOf (id));   // 1.1.62 : les reglages de cet exemplaire
        build();
        resized();
        repaint();
        startTimerHz (8);
    }
    void close()
    {
        stopTimer();
        batts.clear(); knobs.clear(); segs.clear(); btns.clear(); gl.clear();
        graph = nullptr; tailView = nullptr; meter = nullptr;
        parts.clear();          // les ecrans OpenGL sont detruits avec la fenetre
        onAtt.reset();
        fxId = -1;
    }
    // ecrans OpenGL de la fenetre (fondu clair / sombre)
    const std::vector<FxGl::LineView*>& glViews() const { return gl; }

    // 1.1.64 : le fond (pedale, motifs, creux) est garde en image. Avant, chaque rafraichissement des
    // diodes ou d'un ecran le recalculait : un coeur entier, plantages sur les petites machines.
    void paint (juce::Graphics& g) override
    {
        GlCompositor::excludeHoles (g, *this);   // 1.1.59 : ecrans OpenGL de la fenetre dessous
        const float sc = juce::jmax (0.5f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * sc)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * sc));
        juce::String key;
        key << fxId << ' ' << w << ' ' << h << ' ' << (int) Soft::bg.getARGB() << ' ' << (int) Soft::ink.getARGB() << ' ' << (int) Soft::shadow.getARGB()
            << ' ' << style << ' ' << (int) wells.size() << ' ' << (onBtn.getToggleState() ? 1 : 0) << ' ' << (fxId >= 0 ? title() : juce::String());
        if (key != bgKey || ! bgImg.isValid())
        {
            bgKey = key;
            bgImg = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
            juce::Graphics ig (bgImg);
            ig.addTransform (juce::AffineTransform::scale ((float) w / (float) juce::jmax (1, getWidth()), (float) h / (float) juce::jmax (1, getHeight())));
            paintBackground (ig);
        }
        g.drawImage (bgImg, getLocalBounds().toFloat());
    }

    // le nom en haut a gauche : le MODE choisi en B, et aussi pour le Delay et la Distorsion
    juce::String title()
    {
        const int t = type();
        juce::String s;
        if (t >= Fx::kFirstMore)
        {
            const auto& d = Fx::moreDef (t);
            s = style == 1 ? txt (proc, juce::String (d.prefix) + "_mode") : juce::String (d.name);
        }
        else if (t == Fx::DELAY) s = txt (proc, "dl_mode");
        else if (t == Fx::DISTORTION) s = txt (proc, "ds_type");
        else if (style == 1)
            s = t == Fx::EQ ? juce::String ("3 bandes") : txt (proc, t == Fx::CHORUS ? "ch_voices" : t == Fx::REVERB ? "rv_model" : "cp_char");
        else s = t == Fx::EQ ? "EQ" : t == Fx::CHORUS ? "Chorus" : t == Fx::REVERB ? "Reverb" : "Compressor";
        return s + instSuffix (fxId);
    }

    void paintBackground (juce::Graphics& g)
    {
        g.fillAll (Soft::bg);
        if (fxId < 0) return;
        const int t = type();
        const float k = (float) getWidth() / 960.0f;
        auto R = [k] (float x, float y, float w, float h) { return juce::Rectangle<float> (x * k, y * k, w * k, h * k); };
        const auto body = getLocalBounds().toFloat().reduced (4.0f);
        Pedal::body (g, body, t, style, (style == 0 ? 34.0f : 46.0f) * k, k);
        if (style == 0)
        {
            for (float x : { 24.0f, 936.0f })
                for (float y : { 24.0f, 648.0f })
                    Pedal::screw (g, { x * k, y * k }, 15.0f * k);
            Pedal::plate (g, R (42.0f, 30.0f, 290.0f, 52.0f), title(), t, 0, 25.0f);
            Pedal::tag (g, R (752.0f, 45.0f, 78.0f, 24.0f), Pedal::skin (t).tag);
        }
        else
        {
            Pedal::plate (g, R (40.0f, 28.0f, 270.0f, 62.0f), title(), t, 1, 28.0f);
            static const char* names[] { "EQ", "CHORUS", "DELAY", "REVERB", "DISTORTION", "COMPRESSOR" };
            Pedal::tag (g, R (326.0f, 46.0f, 124.0f, 26.0f), t < Fx::kFirstMore ? juce::String (names[t]) : juce::String (Fx::moreDef (t).shortName));
        }
        for (auto& wl : wells) Pedal::well (g, wl.r.toFloat(), wl.radius);
        for (auto& l : labels)
        {
            g.setColour (l.col.isTransparent() ? Soft::muted : l.col);
            g.setFont (Soft::font (l.size, true).withExtraKerningFactor (0.08f));
            g.drawFittedText (l.text, l.r, juce::Justification::centred, 1, 0.7f);
        }
        Pedal::led (g, ledPos, 14.0f * k, style == 0 ? juce::Colour (Pedal::skin (t).bright) : juce::Colours::white, onBtn.getToggleState());
    }

    void resized() override
    {
        wells.clear(); labels.clear();
        const float k = (float) getWidth() / 960.0f;   // les maquettes font 960 x 672
        auto R = [k] (float x, float y, float w, float h) { return juce::Rectangle<float> (x * k, y * k, w * k, h * k).toNearestInt(); };
        closeBtn.setBounds (style == 0 ? R (868.0f, 36.0f, 36.0f, 36.0f) : R (878.0f, 40.0f, 36.0f, 36.0f));
        if (fxId < 0 || graph == nullptr) return;
        const int t = type();
        auto place = [this, k] (int i, float cx, float y)
        {
            if (i < 0 || i >= (int) knobs.size()) return;
            auto* kn = knobs[(size_t) i];
            const int w = juce::jmax (kn->knobSize() + 14, 84);
            kn->setBounds (juce::roundToInt (cx * k) - w / 2, juce::roundToInt (y * k), w, kn->preferredHeight());
        };
        // knob centre dans un cadre (hauteur utile : le knob, son nom et sa valeur)
        auto centreIn = [this, k] (int i, float cx, float top, float height)
        {
            if (i < 0 || i >= (int) knobs.size()) return;
            auto* kn = knobs[(size_t) i];
            const int w = juce::jmax (kn->knobSize() + 14, 84);
            const int y = juce::roundToInt ((top + height * 0.5f) * k - (float) (kn->knobSize() + 40) * 0.5f) - 1;
            kn->setBounds (juce::roundToInt (cx * k) - w / 2, y, w, kn->preferredHeight());
        };
        auto centreT = [&centreIn, t] (int i, float cx, float top, float height)
        {
            centreIn (i, cx, top, height);
            if (t == Fx::DELAY && i < 2) centreIn (i + 2, cx, top, height);
        };
        auto well = [this, &R] (float x, float y, float w, float h, float radius) { wells.push_back ({ R (x, y, w, h), radius }); };
        auto label = [this, &R] (const juce::String& s, float x, float y, float w, float h, float size = 11.0f, juce::Colour col = {}) { labels.push_back ({ s, R (x, y, w, h), size, col }); };
        auto foot = [this, &R, k] (float x, float y, float d, float lx, float ly) { onBtn.setBounds (R (x, y, d, d)); ledPos = { lx * k, ly * k }; };
        for (auto* s : segs) s->vertical = false;
        if (tailView != nullptr) tailView->setVisible (false);

        if (t == Fx::EQ)
        {
            graph->setBounds (R (36.0f, 102.0f, 888.0f, 214.0f));
            static const char* band[] { "1 \xc2\xb7 GRAVE", "2 \xc2\xb7 M\xc3\x89" "DIUM", "3 \xc2\xb7 AIGU" };
            for (int b = 0; b < 3; ++b)
            {
                const float x = 36.0f + (float) b * 254.0f;
                well (x, 330.0f, 244.0f, 232.0f, 28.0f);
                label (juce::String::fromUTF8 (band[b]), x, 337.0f, 244.0f, 20.0f, 13.0f, EqGraph::bandColour (b));
                if (b != 1) segs[(size_t) (b == 0 ? 0 : 1)]->setBounds (R (x + 5.0f, 359.0f, 234.0f, 40.0f));
                else label ("CLOCHE", x, 369.0f, 244.0f, 20.0f);
                centreIn (3 * b + 1, x + 122.0f, 400.0f, 160.0f);
                place (3 * b, x + 40.0f, 466.0f);
                place (3 * b + 2, x + 204.0f, 466.0f);
            }
            well (798.0f, 330.0f, 126.0f, 232.0f, 28.0f);
            centreIn (9, 861.0f, 330.0f, 232.0f);
            if (style == 0) foot (820.0f, 570.0f, 90.0f, 770.0f, 615.0f);
            else            foot (434.0f, 574.0f, 90.0f, 398.0f, 620.0f);
        }
        else if (t == Fx::GEQ)
        {
            well (36.0f, 102.0f, 888.0f, 56.0f, 22.0f);
            segs[0]->setBounds (R (44.0f, 106.0f, 872.0f, 48.0f));
            graph->setBounds (R (36.0f, 172.0f, 888.0f, 358.0f));
            wells.push_back ({ graph->getBounds().expanded (juce::roundToInt (7.0f * k)), 22.0f });
            well (36.0f, 544.0f, 200.0f, 116.0f, 22.0f);
            centreIn (0, 136.0f, 544.0f, 116.0f);
            foot (430.0f, 552.0f, 100.0f, 398.0f, 602.0f);
        }
        else if (style == 0)   // ---- A
        {
            well (36.0f, 102.0f, 888.0f, 56.0f, 22.0f);
            segs[0]->setBounds (R (44.0f, 106.0f, 872.0f, 48.0f));
            const bool side = t == Fx::DISTORTION || t == Fx::DELAY || t == Fx::COMP;
            const float sw = 888.0f - (side ? 184.0f : 0.0f) - (t == Fx::COMP ? 144.0f : 0.0f);
            if (tailView != nullptr)
            {
                graph->setBounds (R (36.0f, 172.0f, sw, 104.0f));
                tailView->setBounds (R (36.0f, 278.0f, sw, 66.0f));
                tailView->setVisible (true);
            }
            else graph->setBounds (R (36.0f, 172.0f, sw, 172.0f));
            if (t == Fx::COMP && meter != nullptr)
            {
                well (36.0f + sw + 14.0f, 172.0f, 130.0f, 172.0f, 22.0f);
                meter->setBounds (R (36.0f + sw + 18.0f, 175.0f, 122.0f, 166.0f));
            }
            if (side)
            {
                well (754.0f, 172.0f, 170.0f, 172.0f, 22.0f);
                if (t == Fx::DISTORTION)
                {
                    label (U8 ("SUR\xc3\x89" "CHANT."), 754.0f, 177.0f, 170.0f, 18.0f);
                    segs[1]->vertical = true;
                    segs[1]->setBounds (R (764.0f, 200.0f, 150.0f, 134.0f));
                }
                else if (t == Fx::DELAY)
                {
                    label ("TEMPO", 754.0f, 179.0f, 170.0f, 18.0f);
                    btns[0]->setBounds (R (764.0f, 204.0f, 150.0f, 58.0f));
                    btns[1]->setBounds (R (764.0f, 270.0f, 150.0f, 58.0f));
                }
                else
                {
                    label (U8 ("CARACT\xc3\x88RE"), 754.0f, 176.0f, 170.0f, 16.0f);
                    segs[1]->vertical = true;
                    segs[1]->setBounds (R (762.0f, 195.0f, 154.0f, 106.0f));
                    for (int i = 0; i < 3; ++i) btns[(size_t) i]->setBounds (R (760.0f + (float) i * 53.0f, 306.0f, 52.0f, 34.0f));
                }
            }
            const bool small = ! smallKnobs.empty();
            const float span = small ? 888.0f : 755.0f;
            well (36.0f, 354.0f, span, small ? 180.0f : 294.0f, 24.0f);
            for (size_t i = 0; i < mainKnobs.size(); ++i)
                centreT (mainKnobs[i], 36.0f + span * ((float) i + 0.5f) / (float) mainKnobs.size(), 354.0f, small ? 180.0f : 294.0f);
            if (small)
            {
                well (36.0f, 540.0f, 755.0f, 120.0f, 22.0f);
                for (size_t i = 0; i < smallKnobs.size(); ++i)
                    centreIn (smallKnobs[i], 36.0f + 755.0f * ((float) i + 0.5f) / (float) smallKnobs.size(), 540.0f, 120.0f);
            }
            foot (818.0f, 546.0f, 100.0f, 362.0f, 56.0f);
        }
        else   // ---- B
        {
            well (30.0f, 110.0f, 900.0f, 422.0f, 34.0f);
            segs[0]->setBounds (R (46.0f, 124.0f, 868.0f, 48.0f));
            {
                std::vector<int> row;
                for (auto& o : otherKnobs) row.push_back (o.first);
                if (bigKnob >= 0) row.insert (row.begin() + (int) row.size() / 2, bigKnob);
                auto widthOf = [this] (int i) { return (float) (knobSizeFor (i) + 14); };
                float used = 0.0f;
                for (int i : row) used += widthOf (i) / k;
                const float gap = (900.0f - used) / (float) (row.size() + 1);
                float x = 30.0f;
                for (int i : row)
                {
                    const float w = widthOf (i) / k;
                    centreT (i, x + gap + w * 0.5f, 174.0f, 248.0f);
                    x += gap + w;
                }
            }
            const float sw = t == Fx::COMP ? 690.0f : 840.0f;
            graph->setBounds (R (60.0f, 422.0f, sw, 98.0f));
            if (t == Fx::COMP && meter != nullptr) meter->setBounds (R (760.0f, 414.0f, 140.0f, 112.0f));
            const bool small = ! smallKnobs.empty();
            if (small)
            {
                well (30.0f, 540.0f, 760.0f, 122.0f, 26.0f);
                for (size_t i = 0; i < smallKnobs.size(); ++i)
                    centreIn (smallKnobs[i], 30.0f + 760.0f * ((float) i + 0.5f) / (float) smallKnobs.size(), 540.0f, 122.0f);
                foot (816.0f, 556.0f, 100.0f, 866.0f, 543.0f);
            }
            else foot (430.0f, 556.0f, 100.0f, 398.0f, 608.0f);
            if (t == Fx::DISTORTION)
            {
                well (652.0f, 576.0f, 268.0f, 54.0f, 20.0f);
                segs[1]->setBounds (R (660.0f, 580.0f, 252.0f, 46.0f));
                label (U8 ("SUR\xc3\x89" "CHANTILLONNAGE"), 652.0f, 636.0f, 268.0f, 18.0f, 11.0f, juce::Colours::white);
            }
            else if (t == Fx::DELAY)
            {
                btns[0]->setBounds (R (620.0f, 40.0f, 114.0f, 40.0f));
                btns[1]->setBounds (R (740.0f, 40.0f, 114.0f, 40.0f));
            }
            else if (t == Fx::COMP)
            {
                well (460.0f, 38.0f, 270.0f, 46.0f, 18.0f);
                segs[1]->setBounds (R (464.0f, 38.0f, 262.0f, 46.0f));
                for (int i = 0; i < 3; ++i) btns[(size_t) i]->setBounds (R (736.0f + (float) i * 45.0f, 43.0f, 44.0f, 36.0f));
            }
        }
        // cadre arrondi autour des graphes poses directement sur le corps (sinon coins carres)
        if (t != Fx::GEQ && (t == Fx::EQ || style == 0))
        {
            auto frame = graph->getBounds();
            if (tailView != nullptr && tailView->isVisible()) frame = frame.getUnion (tailView->getBounds());
            wells.push_back ({ frame.expanded (juce::roundToInt (7.0f * k)), 22.0f });
        }
        updateStates();
    }

private:
    struct Well { juce::Rectangle<int> r; float radius; };
    struct Label { juce::String text; juce::Rectangle<int> r; float size; juce::Colour col; };
    int style = 0, builtChoice = 0;   // 0 = A neopunk, 1 = B soft
    std::vector<int> mainKnobs, smallKnobs;        // indices des knobs de la rangee principale / du bas
    int bigKnob = -1;                              // B : le gros knob du centre
    std::vector<std::pair<int, float>> otherKnobs; // B : les knobs a cote (indice, position)
    juce::Point<float> ledPos;

    // quels knobs vont ou, selon l'effet et le style
    void makeLayout()
    {
        mainKnobs.clear(); smallKnobs.clear(); otherKnobs.clear(); bigKnob = -1;
        switch (type())
        {
            case Fx::CHORUS:
                if (style == 0) { mainKnobs = { 0, 1, 2, 6 }; smallKnobs = { 3, 4, 5, 7 }; }
                else { bigKnob = 0; otherKnobs = { { 1, 150.0f }, { 2, 300.0f }, { 6, 735.0f } }; smallKnobs = { 3, 4, 5, 7 }; }
                break;
            case Fx::DELAY:
                if (style == 0) { mainKnobs = { 0, 4, 1 }; smallKnobs = { 5, 6, 7, 8, 9, 10 }; }
                else { bigKnob = 4; otherKnobs = { { 0, 225.0f }, { 1, 735.0f } }; smallKnobs = { 5, 6, 7, 8, 9, 10 }; }
                break;
            case Fx::COMP:
                if (style == 0) { mainKnobs = { 0, 1, 2, 5 }; smallKnobs = { 3, 4, 6, 7, 8, 9 }; }
                else { bigKnob = 0; otherKnobs = { { 1, 150.0f }, { 2, 300.0f }, { 5, 735.0f } }; smallKnobs = { 3, 4, 6, 7, 8, 9 }; }
                break;
            case Fx::DISTORTION:
                if (style == 0) mainKnobs = { 0, 1, 2, 3 };
                else { bigKnob = 0; otherKnobs = { { 1, 150.0f }, { 2, 300.0f }, { 3, 735.0f } }; }
                break;
            case Fx::REVERB:
                if (style == 0) { mainKnobs = { 0, 1, 2 }; smallKnobs = { 3, 4, 5, 6, 7, 8 }; }
                else { bigKnob = 2; otherKnobs = { { 3, 150.0f }, { 4, 300.0f }, { 0, 660.0f }, { 1, 810.0f } }; smallKnobs = { 5, 6, 7, 8 }; }
                break;
            default:
                if (type() >= Fx::kFirstMore && type() != Fx::GEQ)
                {
                    const auto& d = Fx::moreDef (type());
                    for (int i = 0; i < d.nKnobs; ++i) (d.knobs[i].main ? mainKnobs : smallKnobs).push_back (i);
                    if (style == 1 && ! mainKnobs.empty())
                    {
                        bigKnob = mainKnobs[0];
                        for (size_t i = 1; i < mainKnobs.size(); ++i) otherKnobs.push_back ({ mainKnobs[i], 0.0f });
                    }
                }
                break;
        }
    }
    int knobSizeFor (int i) const
    {
        const int t = type();
        if (t == Fx::EQ) return (i == 9 || i % 3 == 1) ? 108 : 52;
        if (t == Fx::GEQ) return 62;
        const int j = t == Fx::DELAY && (i == 2 || i == 3) ? i - 2 : i;   // knobs de temps en ms : comme les notes
        if (j == bigKnob) return 220;
        for (auto& o : otherKnobs) if (o.first == j) return 124;
        for (int s : smallKnobs) if (s == i) return 62;
        return smallKnobs.empty() ? 166 : 128;
    }

    ModKnob* knob (const char* id, const juce::String& label, int size)
    {
        juce::ignoreUnused (size);
        auto* k = new ModKnob (proc, mapId (id), label, knobSizeFor ((int) knobs.size()));
        k->slider.getProperties().set ("litColour", (juce::int64) colour (fxId).getARGB());
        parts.add (k);
        addAndMakeVisible (k);
        knobs.push_back (k);
        return k;
    }
    ChoiceSeg* seg (const char* id)
    {
        auto* s = new ChoiceSeg (proc, mapId (id));
        s->accent = colour (fxId);
        parts.add (s);
        addAndMakeVisible (s);
        segs.push_back (s);
        return s;
    }
    juce::TextButton* toggle (const char* id, const juce::String& text)
    {
        auto* b = new juce::TextButton (text);
        b->setClickingTogglesState (true);
        parts.add (b);
        addAndMakeVisible (b);
        batts.push_back (std::make_unique<juce::ButtonParameterAttachment> (*proc.apvts.getParameter (mapId (id)), *b));
        btns.push_back (b);
        return b;
    }

    void build()
    {
        batts.clear();
        knobs.clear(); segs.clear(); btns.clear(); gl.clear();
        graph = nullptr; tailView = nullptr; meter = nullptr;
        parts.clear();
        onAtt.reset();
        onAtt = std::make_unique<juce::ButtonParameterAttachment> (*proc.apvts.getParameter (onId (fxId)), onBtn);
        builtChoice = proc.pedalStyle;
        style = Pedal::style (builtChoice, type());
        makeLayout();
        if (type() == 0)
        {
            graph = new EqGraph (proc);
            knob ("eq_f1", U8 ("FR\xc3\x89Q."), 54); knob ("eq_g1", "GAIN", 54); knob ("eq_q1", "Q", 54);
            knob ("eq_f2", U8 ("FR\xc3\x89Q."), 54); knob ("eq_g2", "GAIN", 54); knob ("eq_q2", "Q", 54);
            knob ("eq_f3", U8 ("FR\xc3\x89Q."), 54); knob ("eq_g3", "GAIN", 54); knob ("eq_q3", "Q", 54);
            knob ("eq_out", "SORTIE", 64);
            seg ("eq_t1"); seg ("eq_t3");
            help = U8 ("Tire les pastilles 1, 2, 3 du graphe : fr\xc3\xa9quence et gain. Molette sur une pastille : largeur (Q).");
        }
        else if (type() == 1)
        {
            auto* cv = new FxGl::ChorusView (proc);   // OpenGL, 60 i/s
            graph = cv;
            gl.push_back (cv);
            seg ("ch_voices");
            knob ("ch_rate", "RATE", 56); knob ("ch_depth", "DEPTH", 56); knob ("ch_delay", "DELAY", 56); knob ("ch_spread", U8 ("\xc3\x89" "CART"), 56);
            knob ("ch_fb", "FEEDBACK", 56); knob ("ch_send", "SEND", 56); knob ("ch_mix", "MIX", 56); knob ("ch_low", "LOW CUT", 56);
            help = U8 ("Chaque voix est une copie retard\xc3\xa9" "e dont le retard ondule. LOW CUT : les graves restent hors du chorus, nets et au centre. FEEDBACK au-del\xc3\xa0 de 30 % : on part vers le flanger.");
        }
        else if (type() == 2)
        {
            graph = new DlyGraph (proc);
            tailView = new FxGl::TailView (proc, fxId);
            auto* s = seg ("dl_mode");
            s->subs = { "G et D " + U8 ("s\xc3\xa9par\xc3\xa9s"), "G, D, G, D...", "G nourrit D", U8 ("m\xc3\xaame \xc3\xa9" "cho"), U8 ("\xc3\xa9largisseur") };
            toggle ("dl_sync", "SYNC tempo"); toggle ("dl_link", "G = D");
            knob ("dl_nl", "TEMPS G", 70); knob ("dl_nr", "TEMPS D", 70);
            knob ("dl_tl", "TEMPS G", 70); knob ("dl_tr", "TEMPS D", 70);
            knob ("dl_fb", "FEEDBACK", 56); knob ("dl_send", "SEND", 56); knob ("dl_mix", "MIX", 56); knob ("dl_width", "LARGEUR", 56);
            knob ("dl_low", "LOW CUT", 56); knob ("dl_high", "HIGH CUT", 56); knob ("dl_haas", "HAAS", 56);
            help = U8 ("SYNC : temps en valeurs de note, cal\xc3\xa9" "es sur le tempo. G = D : les deux c\xc3\xb4t\xc3\xa9s bougent ensemble. LOW / HIGH CUT : les r\xc3\xa9p\xc3\xa9titions s'assombrissent ou s'all\xc3\xa8gent.");
        }
        else if (type() == Fx::COMP)
        {
            graph = new CompGraph (proc);
            seg ("cp_ratio");
            seg ("cp_char");
            toggle ("cp_hp", "HP"); toggle ("cp_bell", "BELL"); toggle ("cp_link", "LINK");
            knob ("cp_input", "INPUT", 64); knob ("cp_attack", "ATTACK", 64); knob ("cp_release", "RELEASE", 64); knob ("cp_knee", "KNEE", 64);
            knob ("cp_expand", "EXPANSION", 64); knob ("cp_output", "OUTPUT", 64); knob ("cp_mix", "MIX", 64);
            knob ("cp_hpf", "HP", 50); knob ("cp_bellf", "BELL", 50); knob ("cp_bellg", "GAIN", 50);
            help = {};
            meter = new GrLeds (proc);
        }
        else if (type() == Fx::DISTORTION)
        {
            graph = new DistGraph (proc);
            auto* s = seg ("ds_type");
            s->subs = { "chaude", "nasale", "musicale", "nette", U8 ("une moiti\xc3\xa9"), U8 ("repli\xc3\xa9") };
            seg ("ds_os");
            knob ("ds_drive", "DRIVE", 70); knob ("ds_tone", "TON", 70); knob ("ds_level", "NIVEAU", 70); knob ("ds_mix", "MIX", 70);
            help = U8 ("\xc3\x97" "2 / \xc3\x97" "4 : la courbe travaille plus vite que l'audio, les aigus ne se replient pas. \xc3\x97" "1 : le son brut, comme l'original.");
        }
        else if (type() >= Fx::kFirstMore)
        {
            const auto& d = Fx::moreDef (type());
            const juce::String pre = juce::String (d.prefix) + "_";
            graph = new MoreGraph (proc, fxId);
            seg ((pre + "mode").toRawUTF8());
            if (type() == Fx::GEQ) knob ("gq_out", "SORTIE", 64);
            else
                for (int i = 0; i < d.nKnobs; ++i)
                    knob ((pre + d.knobs[i].key).toRawUTF8(), juce::String::fromUTF8 (d.knobs[i].label), 64);
        }
        else
        {
            graph = new RevGraph (proc);
            tailView = new FxGl::TailView (proc, fxId);
            auto* s = seg ("rv_model");
            s->subs = { U8 ("petite pi\xc3\xa8" "ce"), "grande salle", "plaque", U8 ("chambre d'\xc3\xa9" "cho"), U8 ("r\xc3\xa9" "flexions seules"), "murs durs", U8 ("sc\xc3\xa8ne") };
            s->onPicked = [this] (int m) { applyReverbModel (m); };
            knob ("rv_send", "SEND", 70); knob ("rv_mix", "MIX", 70); knob ("rv_size", "TAILLE", 70);
            knob ("rv_decay", "DECAY", 56); knob ("rv_pre", "PRE-DELAY", 56); knob ("rv_damp", "AMORTI", 56);
            knob ("rv_width", "LARGEUR", 56); knob ("rv_low", "LOW CUT", 56); knob ("rv_high", "HIGH CUT", 56);
            help = U8 ("SEND : quantit\xc3\xa9 de son envoy\xc3\xa9" "e dans la reverb. MIX : dosage reverb / son direct. TAILLE : dimensions de la pi\xc3\xa8" "ce. Choisir un mod\xc3\xa8le pose ses r\xc3\xa9glages de d\xc3\xa9part.");
        }
        for (auto* s : segs) s->subs.clear();   // 1.1.68 : un seul mot par bouton
        parts.add (graph);
        addAndMakeVisible (graph);
        graph->toBack();
        if (meter != nullptr) { parts.add (meter); addAndMakeVisible (meter); meter->toFront (false); }
        if (tailView != nullptr)
        {
            parts.add (tailView);
            addAndMakeVisible (tailView);
            gl.push_back (tailView);
        }
    }

    void applyReverbModel (int m)
    {
        struct D { float size, decay, pre, damp, width, low, high; };
        static const D d[] { { 0.3f, 0.7f, 8, 0.45f, 0.7f, 80, 9000 }, { 0.8f, 2.4f, 24, 0.35f, 1.0f, 120, 7000 }, { 0.55f, 1.6f, 0, 0.2f, 0.9f, 150, 12000 },
                             { 0.45f, 1.2f, 12, 0.4f, 0.8f, 100, 8000 }, { 0.4f, 0.25f, 5, 0.3f, 0.9f, 100, 10000 }, { 0.6f, 1.8f, 15, 0.1f, 0.85f, 120, 16000 },
                             { 0.7f, 1.4f, 30, 0.3f, 1.0f, 90, 9000 } };
        const auto& v = d[juce::jlimit (0, 6, m)];
        setParam (proc, "rv_size", v.size); setParam (proc, "rv_decay", v.decay); setParam (proc, "rv_pre", v.pre);
        setParam (proc, "rv_damp", v.damp); setParam (proc, "rv_width", v.width); setParam (proc, "rv_low", v.low); setParam (proc, "rv_high", v.high);
    }

    juce::String description()
    {
        if (type() == Fx::DISTORTION)
        {
            static const char* t[] {
                "Tube \xe2\x80\x94 saturation chaude et d\xc3\xa9" "cal\xc3\xa9" "e : le haut de l'onde passe, le bas s'aplatit. Harmoniques paires, son rond.",
                "Diode \xe2\x80\x94 courbe exponentielle : le bas s'\xc3\xa9" "crase, le haut grimpe vite. Son nasal et mordant. Baisse le NIVEAU quand le DRIVE monte.",
                "Douce \xe2\x80\x94 arrondi progressif des cr\xc3\xaa" "tes, sym\xc3\xa9trique. La plus musicale.",
                "Dure \xe2\x80\x94 \xc3\xa9" "cr\xc3\xaa" "tage net \xc3\xa0 0,6 : son agressif, beaucoup d'harmoniques.",
                "Asym. \xe2\x80\x94 le haut sature, le bas reste presque propre : grain particulier, \xc3\xa0 doser avec le MIX." };
            return juce::String::fromUTF8 (t[juce::jlimit (0, 4, (int) pv (proc, "ds_type"))]);
        }
        if (type() == 3)
        {
            static const char* t[] {
                "Room \xe2\x80\x94 pi\xc3\xa8" "ce moyenne : r\xc3\xa9" "flexions serr\xc3\xa9" "es, queue courte. Met le son dans la pi\xc3\xa8" "ce sans le noyer.",
                "Hall \xe2\x80\x94 grande salle : r\xc3\xa9" "flexions espac\xc3\xa9" "es, queue longue et douce. Pour les pads et les nappes.",
                "Plate \xe2\x80\x94 plaque m\xc3\xa9tallique : pas de r\xc3\xa9" "flexions s\xc3\xa9par\xc3\xa9" "es, attaque dense et brillante. Voix, leads.",
                "Chamber \xe2\x80\x94 chambre d'\xc3\xa9" "cho : plus dense qu'une Room, couleur chaude, queue moyenne.",
                "Early Ref. \xe2\x80\x94 seulement les premi\xc3\xa8res r\xc3\xa9" "flexions : de la profondeur sans brouiller.",
                "Reflective \xe2\x80\x94 murs durs : r\xc3\xa9" "flexions fortes en rafale, aigus qui durent. Son brillant, m\xc3\xa9tallique.",
                "Stage \xe2\x80\x94 grande sc\xc3\xa8ne : un premier \xc3\xa9" "cho franc qui revient du fond, puis une queue moyenne." };
            return juce::String::fromUTF8 (t[juce::jlimit (0, 6, (int) pv (proc, "rv_model"))]);
        }
        static const char* t[] {
            "St\xc3\xa9r\xc3\xa9o \xe2\x80\x94 deux delays ind\xc3\xa9pendants. Deux temps diff\xc3\xa9rents (1/8. et 1/4) : les r\xc3\xa9p\xc3\xa9titions se croisent.",
            "Ping-pong \xe2\x80\x94 chaque r\xc3\xa9p\xc3\xa9tition change de c\xc3\xb4t\xc3\xa9 : gauche, droite, gauche... Le temps G r\xc3\xa8gle l'\xc3\xa9" "cart.",
            "Cross \xe2\x80\x94 la sortie gauche repart \xc3\xa0 droite et inversement : les r\xc3\xa9p\xc3\xa9titions alternent avec deux temps.",
            "Mono \xe2\x80\x94 un seul \xc3\xa9" "cho, au centre. Le plus propre pour une basse ou un lead qui reste au milieu.",
            "Haas \xe2\x80\x94 pas d'\xc3\xa9" "cho : la droite est retard\xc3\xa9" "e de quelques ms et le son para\xc3\xaet large. V\xc3\xa9rifie en mono." };
        return juce::String::fromUTF8 (t[juce::jlimit (0, 4, (int) pv (proc, "dl_mode"))]);
    }

    // delay : notes ou ms selon SYNC, TEMPS D grise si inutile, HAAS seulement en mode Haas
    void updateStates()
    {
        if (type() == Fx::WAH && knobs.size() >= 6)   // en Manuel, le son ne pilote rien
        {
            const float a = pv (proc, "wa_mode") > 0.5f ? 1.0f : 0.4f;
            knobs[1]->setAlpha (a); knobs[4]->setAlpha (a); knobs[5]->setAlpha (a);
        }
        if (type() == Fx::SPLIT && knobs.size() >= 6)   // en M / S, pas de panoramique
        {
            const float a = pv (proc, "sp_mode") > 0.5f ? 0.4f : 1.0f;
            knobs[4]->setAlpha (a); knobs[5]->setAlpha (a);
        }
        if (type() == Fx::COMP && knobs.size() >= 10)   // reglages du detecteur grises si leur filtre est coupe
        {
            const float hp = pv (proc, "cp_hp") > 0.5f ? 1.0f : 0.4f, bell = pv (proc, "cp_bell") > 0.5f ? 1.0f : 0.4f;
            knobs[7]->setAlpha (hp); knobs[8]->setAlpha (bell); knobs[9]->setAlpha (bell);
        }
        if (type() == 2 && knobs.size() >= 11)
        {
            const bool sync = pv (proc, "dl_sync") > 0.5f, link = pv (proc, "dl_link") > 0.5f;
            const int m = (int) pv (proc, "dl_mode");
            knobs[0]->setVisible (sync); knobs[1]->setVisible (sync);
            knobs[2]->setVisible (! sync); knobs[3]->setVisible (! sync);
            const bool rightUsed = ! link && (m == 0 || m == 2);
            knobs[1]->setAlpha (rightUsed ? 1.0f : 0.4f); knobs[3]->setAlpha (rightUsed ? 1.0f : 0.4f);
            knobs[0]->setAlpha (m == 4 ? 0.4f : 1.0f); knobs[2]->setAlpha (m == 4 ? 0.4f : 1.0f);
            knobs[10]->setAlpha (m == 4 ? 1.0f : 0.4f);
            knobs[4]->setAlpha (m == 4 ? 0.4f : 1.0f);
        }
    }
    void timerCallback() override
    {
        updateStates();
        juce::String s;
        s << title() << (Soft::dark ? 1 : 0) << proc.fx.orderPacked.load() << (onBtn.getToggleState() ? 1 : 0);
        if (s != sig)
        {
            sig = s;
            for (auto* k : knobs) k->slider.getProperties().set ("litColour", (juce::int64) colour (fxId).getARGB());
            repaint();
        }
    }

    AxoneProcessor& proc;
    CloseCross closeBtn;
    juce::TextButton onBtn { "ON" };
    std::unique_ptr<juce::ButtonParameterAttachment> onAtt;
    juce::OwnedArray<juce::Component> parts;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> batts;
    std::vector<ModKnob*> knobs;
    std::vector<ChoiceSeg*> segs;
    std::vector<juce::TextButton*> btns;
    juce::Component* graph = nullptr;
    juce::Component* meter = nullptr;   // diodes du compresseur
    FxGl::TailView* tailView = nullptr;
    std::vector<FxGl::LineView*> gl;
    std::vector<Well> wells;
    std::vector<Label> labels;
    juce::String help, sig;
    juce::Image bgImg;      // 1.1.64 : fond de la fenetre en cache
    juce::String bgKey;
};
} // namespace FxUi
