#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxUi.h"

//==============================================================================
// Vue PATCH (piste A, cables libres) : les sources (OSC 1, OSC 2, Sub, Noise)
// se branchent sur les filtres et sur la sortie (multi-effet -> OUT), F1 peut
// aller dans F2 (ou l'inverse), l'oscilloscope se branche sur n'importe quelle
// sortie. Les cables sont les parametres d'envoi du synthe.
//
// Chaque module qui recoit (F1, F2, multi-effet) a UNE PRISE PAR SOURCE,
// nommee : on voit quel cable arrive ou, et on debranche celui qu'on veut
// (tirer le cable hors de sa prise, ou clic droit sur la prise / la pastille).
//==============================================================================
class PatchView : public juce::Component, public juce::SettableTooltipClient
{
public:
    // multi-effet : la chaine EQ / CHO / DLY / REV entre MULTI-EFFET et OUT ;
    // glisser un module = changer l'ordre, rond = marche / arret, clic = sa fenetre
    std::function<void (int)> onOpenFx;
    std::function<void()> onClose;   // 1.1.58 : croix en haut a droite
    juce::Component& crossButton() { return closeX; }   // verification (AXONE_CLICKS)
    explicit PatchView (AxoneProcessor& p) : proc (p)
    {
        setOpaque (true);
        setBufferedToImage (true);   // 1.1.71 : l'ecran cache derriere s'anime ; le patch n'est repeint qu'au besoin
        closeX.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeX);
        const juce::StringArray srcs { "osc1", "osc2", "sub", "noise" };
        nodes = {
            { "osc1",  "OSC 1",        Soft::accent,              { 40, 40 },   {}, "OSC 1" },
            { "osc2",  "OSC 2",        juce::Colour (0xffd6456a), { 40, 200 },  {}, "OSC 2" },
            { "sub",   "SUB",          juce::Colour (0xff0e8c83), { 40, 360 },  {}, "SUB" },
            { "noise", "NOISE",        juce::Colour (0xff8a91a0), { 40, 520 },  {}, "NOISE" },
            { "f1",    "FILTRE 1",     juce::Colour (0xffe0a030), { 420, 30 },  { "osc1", "osc2", "sub", "noise", "f2" }, "F1" },
            { "f2",    "FILTRE 2",     juce::Colour (0xff38a169), { 420, 380 }, { "osc1", "osc2", "sub", "noise", "f1" }, "F2" },
            { "fx",    "MULTI-EFFET",  juce::Colour (0xff6b7385), { 790, 150 }, { "osc1", "osc2", "sub", "noise", "f1", "f2" }, "FX" },
            { "scope", "OSCILLOSCOPE", juce::Colour (0xff5fd3e6), { 790, 560 }, {}, "SCOPE" },
        };
        cables = {
            { "osc1", "f1", "o1_f1" }, { "osc1", "f2", "o1_f2" }, { "osc1", "fx", "o1_out" },
            { "osc2", "f1", "o2_f1" }, { "osc2", "f2", "o2_f2" }, { "osc2", "fx", "o2_out" },
            { "sub", "f1", "s_f1" },   { "sub", "f2", "s_f2" },   { "sub", "fx", "s_out" },
            { "noise", "f1", "n_f1" }, { "noise", "f2", "n_f2" }, { "noise", "fx", "n_out" },
            { "f1", "f2", "f1_f2" },   { "f1", "fx", "f1_out" },
            { "f2", "f1", "f2_f1" },   { "f2", "fx", "f2_out" },
        };
        loadPositions();
        setTooltip (U8 ("Tire une sortie (rond de droite) vers une prise d'entr\xc3\xa9" "e \xc2\xb7 tire un c\xc3\xa2" "ble hors de sa prise pour le d\xc3\xa9" "brancher \xc2\xb7 pastille : tirer haut / bas pour le niveau \xc2\xb7 clic droit : retirer"));
    }

    void resized() override { closeX.setBounds (getWidth() - 14 - 38, 12, 38, 38); }

    void refreshIfChanged()
    {
        juce::String k (proc.engine.scopeTap.load());
        for (auto& c : cables) k << juce::String (value (c.param), 3);
        for (auto* id : { "o1_on", "o2_on", "s_on", "n_on", "f_on", "f2_on", "f_type", "f2_type", "f_cut", "f2_cut", "u_on", "u_mono", "u_cut" })
            k << juce::String (proc.apvts.getRawParameterValue (id)->load(), 2);
        k << proc.tableSource (0) << proc.tableSource (1);
        if (k != key) { key = k; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Soft::bg);
        auto area = getLocalBounds().toFloat().reduced (2.0f);
        Soft::inset (g, area, 22.0f, 5);
        g.setColour (Soft::track.withAlpha (0.55f));
        for (float y = area.getY() + 12.0f; y < area.getBottom() - 6.0f; y += 18.0f)
            for (float x = area.getX() + 12.0f; x < area.getRight() - 6.0f; x += 18.0f)
                g.fillRect (x, y, 1.2f, 1.2f);

        // sortie finale
        const auto outR = outPill();
        g.setColour (Soft::ink);
        g.fillRoundedRectangle (outR, 14.0f);
        g.setColour (Soft::bg);
        g.setFont (Soft::font (16.0f, true));
        g.drawText ("OUT", outR, juce::Justification::centred);
        drawFxChain (g, outR);

        // oscilloscope (pointilles). 1.1.58 : la sortie (apres le multi-effet) part de OUT ;
        // le bout cote oscilloscope s'attrape et se lache sur une autre case
        {
            const juce::Colour sc (0xff5fd3e6);
            if (scopeDrag) drawCable (g, dragPos, scopeIn(), sc, 1.0f, true);
            else if (proc.engine.scopeTap.load() == 0) drawScopeFromOut (g, outR, sc);
            else drawCable (g, outPort (node (tapNode (proc.engine.scopeTap.load()))), scopeIn(), sc, 1.0f, true);
        }
        // cables d'envoi
        for (auto& c : cables)
        {
            const float v = value (c.param);
            if (v <= 0.0005f || &c == unplugged) continue;
            drawCable (g, outPort (node (c.from)), inPort (node (c.to), c.from), node (c.from).colour, v, false);
        }
        // cable en cours
        if (dragFrom.isNotEmpty())
            drawCable (g, outPort (node (dragFrom)), dragPos, node (dragFrom).colour, 1.0f, false);

        for (auto& n : nodes) drawNode (g, n);

        // pastilles par-dessus tout
        for (auto& c : cables)
        {
            const float v = value (c.param);
            if (v <= 0.0005f || &c == unplugged) continue;
            const auto p = pastille (c);
            g.setColour (Soft::bg.brighter (Soft::dark ? 0.1f : 0.3f));
            g.fillEllipse (p.x - 14.0f, p.y - 14.0f, 28.0f, 28.0f);
            g.setColour (node (c.from).colour);
            g.drawEllipse (p.x - 14.0f, p.y - 14.0f, 28.0f, 28.0f, 2.0f);
            g.setFont (Soft::mono (12.0f));
            g.drawText (juce::String (juce::roundToInt (v * 100.0f)), juce::Rectangle<float> (p.x - 14.0f, p.y - 8.0f, 28.0f, 16.0f), juce::Justification::centred);
        }
        if (message.isNotEmpty())
        {
            g.setColour (Soft::coral);
            g.setFont (Soft::font (14.0f, true));
            g.drawText (message, getLocalBounds().reduced (24).removeFromBottom (22), juce::Justification::centredLeft);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto h = hoverAt (e.position);
        if (h != hover) { hover = h; repaint(); }
    }
    void mouseExit (const juce::MouseEvent&) override { if (hover.isNotEmpty()) { hover.clear(); repaint(); } }

    void mouseDown (const juce::MouseEvent& e) override
    {
        chipDown = -1; chipDrag = false;
        if (scopeIn().getDistanceFrom (e.position) < 16.0f && ! e.mods.isPopupMenu())   // 1.1.58 : on attrape le cable de l'oscilloscope
        {
            scopeDrag = true;
            dragPos = e.position;
            repaint();
            return;
        }
        for (int s = 0; s < fxCount(); ++s)
            if (fxChip (s).contains (e.position)) { chipDown = s; return; }
        if (bibandChip().contains (e.position))   // 1.1.62 : voyant = graves mono (Biband)
        {
            if (fxLed (bibandChip()).expanded (4.0f).contains (e.position))
                if (auto* p = proc.apvts.getParameter ("u_mono"))
                { p->beginChangeGesture(); p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); p->endChangeGesture(); repaint(); }
            return;
        }
        message.clear();
        const auto pos = e.position;
        if (auto* c = cableAtPastille (pos))
        {
            if (e.mods.isPopupMenu()) { showCableMenu (*c); return; }
            dragCable = c;
            startVal = value (c->param);
            if (auto* p = proc.apvts.getParameter (c->param)) p->beginChangeGesture();
            return;
        }
        // prise d'entree occupee : clic droit = menu, glisser = debrancher le cable
        if (auto* c = cableAtInput (pos))
        {
            if (e.mods.isPopupMenu()) { showCableMenu (*c); return; }
            unplugged = c;
            unplugVal = value (c->param);
            dragFrom = c->from;
            dragPos = pos;
            repaint();
            return;
        }
        for (auto& n : nodes)
            if (n.id != "scope" && outPort (n).getDistanceFrom (pos) < 14.0f)
            {
                dragFrom = n.id;
                dragPos = pos;
                return;
            }
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
            if (rect (*it).contains (pos))
            {
                if (e.mods.isPopupMenu()) return;
                moving = &*it;
                moveOffset = pos - it->pos;
                return;
            }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (chipDown >= 0)
        {
            if (e.getDistanceFromDragStart() > 5) chipDrag = true;
            chipX = e.position.x;
            repaint();
            return;
        }
        if (dragCable != nullptr)
        {
            const float v = juce::jlimit (0.0f, 1.0f, startVal - (float) e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 600.0f : 150.0f));
            setValue (dragCable->param, juce::jmax (0.01f, v));
            repaint();
        }
        else if (scopeDrag) { dragPos = e.position; repaint(); }
        else if (dragFrom.isNotEmpty()) { dragPos = e.position; hover = hoverAt (e.position); repaint(); }
        else if (moving != nullptr)
        {
            auto p = e.position - moveOffset;
            p.x = juce::jlimit (10.0f, (float) getWidth() - kNodeW - 10.0f, p.x);
            p.y = juce::jlimit (10.0f, (float) getHeight() - height (*moving) - 10.0f, p.y);
            moving->pos = p;
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (scopeDrag)   // 1.1.58 : le cable de l'oscilloscope lache sur une case (OUT, multi-effet : la sortie)
        {
            scopeDrag = false;
            const auto pos = e.position;
            int tap = -1;
            if (outPill().expanded (12.0f).contains (pos)) tap = 0;
            for (int sl = 0; sl < fxCount(); ++sl) if (fxChip (sl).expanded (8.0f).contains (pos)) tap = 0;
            for (auto& n : nodes)
                if (n.id != "scope" && (rect (n).expanded (12.0f).contains (pos) || outPort (n).getDistanceFrom (pos) < 18.0f)) tap = tapOf (n.id);
            if (tap >= 0) proc.engine.scopeTap.store (tap);
            repaint();
            return;
        }
        if (chipDown >= 0)
        {
            const int from = chipDown;
            chipDown = -1;
            const int id = proc.fxAt (from);
            if (chipDrag)
            {
                chipDrag = false;
                int to = juce::jmax (0, fxCount() - 1);
                for (int s = 0; s < fxCount(); ++s) if (e.position.x < fxChip (s).getRight() + 4.0f) { to = s; break; }
                if (to != from)
                {
                    std::vector<int> o;
                    for (int s = 0; s < Fx::kSlots; ++s) o.push_back (proc.fxAt (s));
                    o.erase (o.begin() + from);
                    o.insert (o.begin() + to, id);
                    proc.setFxOrder (o.data());
                }
            }
            else if (fxLed (fxChip (from)).expanded (4.0f).contains (e.position))
                FxUi::setParamRaw (proc, FxUi::onId (id), FxUi::pvRaw (proc, FxUi::onId (id)) > 0.5f ? 0.0f : 1.0f);
            else if (onOpenFx)
                onOpenFx (id);
            repaint();
            return;
        }
        if (dragCable != nullptr)
        {
            if (auto* p = proc.apvts.getParameter (dragCable->param)) p->endChangeGesture();
            dragCable = nullptr;
        }
        else if (dragFrom.isNotEmpty())
        {
            if (unplugged != nullptr)
            {
                // relache sur la meme prise : on ne change rien ; ailleurs : le cable part
                const auto* back = cableAtInputSlot (e.position, true);
                const bool same = back == unplugged;
                auto* old = unplugged;
                unplugged = nullptr;
                if (! same)
                {
                    const float keep = unplugVal;
                    setValue (old->param, 0.0f);
                    if (connect (dragFrom, e.position))
                        if (auto* nc = cableFor (dragFrom, lastTarget)) setValue (nc->param, keep);
                }
            }
            else
                connect (dragFrom, e.position);
            dragFrom.clear();
            repaint();
        }
        else if (moving != nullptr)
        {
            moving = nullptr;
            savePositions();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (auto* c = cableAtPastille (e.position)) setValue (c->param, 1.0f);
        repaint();
    }

private:
    static constexpr float kNodeW = 210.0f, kHead = 52.0f, kRow = 24.0f;
    struct Node { juce::String id, title; juce::Colour colour; juce::Point<float> pos; juce::StringArray ins; juce::String shortName; };
    struct Cable { juce::String from, to, param; };

    float height (const Node& n) const { return n.ins.isEmpty() ? 78.0f : kHead + kRow * (float) n.ins.size() + 8.0f; }
    juce::Rectangle<float> rect (const Node& n) const { return { n.pos.x, n.pos.y, kNodeW, height (n) }; }
    juce::Point<float> outPort (const Node& n) const
    {
        return { n.pos.x + kNodeW, n.ins.isEmpty() ? n.pos.y + 39.0f : n.pos.y + 26.0f };
    }
    juce::Point<float> inPort (const Node& n, const juce::String& from) const
    {
        const int i = juce::jmax (0, n.ins.indexOf (from));
        return { n.pos.x, n.pos.y + kHead + kRow * ((float) i + 0.5f) };
    }
    juce::Point<float> scopeIn() const { const auto& s = node ("scope"); return { s.pos.x, s.pos.y + 39.0f }; }
    juce::Rectangle<float> outPill() const { return { (float) getWidth() - 140.0f, (float) getHeight() * 0.5f - 28.0f, 110.0f, 56.0f }; }
    // chaine d'effets juste avant OUT
    int fxCount() const { return juce::jlimit (0, (int) Fx::kSlots, proc.fxShown.load()); }   // 1.1.47 : effets ajoutes
    // 1.1.62 : le Biband Unisson (graves mono) est juste apres la somme, avant les effets : 1re pastille
    juce::Rectangle<float> chainChip (int k) const   // k = 0 : Biband ; k >= 1 : effet k - 1
    {
        const auto o = outPill();
        const float n = (float) (fxCount() + 1);
        const float w = 58.0f, gap = 10.0f, x0 = o.getX() - 14.0f - n * w - (n - 1.0f) * gap;
        return { x0 + (float) k * (w + gap), o.getCentreY() - 30.0f, w, 60.0f };
    }
    juce::Rectangle<float> bibandChip() const { return chainChip (0); }
    juce::Rectangle<float> fxChip (int slot) const { return chainChip (slot + 1); }
    bool bibandOn() const { return value ("u_on") > 0.5f && value ("u_mono") > 0.5f; }
    void drawBiband (juce::Graphics& g, juce::Rectangle<float> c) const
    {
        const bool on = bibandOn();
        const auto col = juce::Colour (0xff7048e8);
        juce::Path p; p.addRoundedRectangle (c, 12.0f);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 8, { 3, 3 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 8, { -3, -3 }), p);
        g.setColour (Soft::bg); g.fillPath (p);
        g.setColour (on ? col : Soft::track); g.strokePath (p, juce::PathStrokeType (1.6f));
        g.setColour (on ? col : Soft::track); g.fillEllipse (fxLed (c).reduced (2.0f));
        g.setColour (on ? Soft::ink : Soft::muted);
        g.setFont (Soft::font (11.5f, true));
        g.drawText ("BIBAND", c.withTrimmedTop (8.0f).withTrimmedBottom (24.0f), juce::Justification::centredBottom);
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (10.0f));
        const juce::String sub = on ? proc.apvts.getParameter ("u_cut")->getCurrentValueAsText() : juce::String ("off");
        g.drawFittedText (sub, c.withTrimmedTop (c.getHeight() - 22.0f).withTrimmedBottom (4.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
    static juce::Rectangle<float> fxLed (juce::Rectangle<float> c) { return { c.getRight() - 18.0f, c.getY() + 5.0f, 13.0f, 13.0f }; }
    void drawFxChain (juce::Graphics& g, juce::Rectangle<float> outR) const
    {
        static const char* shortName[] { "EQ", "CHO", "DLY", "REV", "DIST", "COMP" };   // 1.1.62 : COMP manquait (lecture hors du tableau)
        const auto lane = [this] (int s) { return fxChip (s).getCentreY(); };
        const int n = fxCount();
        const auto bb = bibandChip();
        drawCable (g, outPort (node ("fx")), { bb.getX(), bb.getCentreY() }, Soft::ink, 1.0f, false, 12.0f);
        drawBiband (g, bb);
        if (n == 0)   // aucun effet : droit a la sortie
        {
            drawCable (g, { bb.getRight(), bb.getCentreY() }, outR.getCentre().withX (outR.getX()), Soft::ink, 1.0f, false, 6.0f);
            return;
        }
        drawCable (g, { bb.getRight(), bb.getCentreY() }, { fxChip (0).getX(), lane (0) }, Soft::ink, 1.0f, false, 6.0f);
        for (int s = 0; s < n; ++s)
        {
            const auto c = fxChip (s);
            const juce::Point<float> to = s < n - 1 ? juce::Point<float> (fxChip (s + 1).getX(), lane (s + 1)) : outR.getCentre().withX (outR.getX());
            const int id = proc.fxAt (s);
            const bool on = FxUi::pvRaw (proc, FxUi::onId (id)) > 0.5f;
            drawCable (g, { c.getRight(), lane (s) }, to, on ? FxUi::colour (id) : Soft::track, 1.0f, ! on, 6.0f);
        }
        for (int s = 0; s < n; ++s)
        {
            if (chipDown == s && chipDrag) continue;
            drawChip (g, s, fxChip (s), shortName);
        }
        if (chipDown >= 0 && chipDrag)
        {
            auto c = fxChip (chipDown);
            c.setX (chipX - c.getWidth() * 0.5f);
            drawChip (g, chipDown, c, shortName);
        }
    }
    void drawChip (juce::Graphics& g, int s, juce::Rectangle<float> c, const char* const* shortName) const
    {
        const int id = proc.fxAt (s);
        const bool on = FxUi::pvRaw (proc, FxUi::onId (id)) > 0.5f;
        const auto col = FxUi::colour (id);
        juce::Path p; p.addRoundedRectangle (c, 12.0f);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 8, { 3, 3 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 8, { -3, -3 }), p);
        g.setColour (Soft::bg); g.fillPath (p);
        g.setColour (on ? col : Soft::track); g.strokePath (p, juce::PathStrokeType (1.6f));
        g.setColour (on ? col : Soft::track); g.fillEllipse (fxLed (c).reduced (2.0f));
        g.setColour (on ? Soft::ink : Soft::muted);
        g.setFont (Soft::font (13.0f, true));
        g.drawText (Fx::typeOf (id) < Fx::kFirstMore ? shortName[Fx::typeOf (id)] + FxUi::instSuffix (id) : FxUi::shortName (id), c.withTrimmedTop (8.0f).withTrimmedBottom (24.0f), juce::Justification::centredBottom);
        g.setColour (Soft::muted);
        g.setFont (Soft::mono (10.0f));
        g.drawText (juce::String (s + 1), c.withTrimmedTop (c.getHeight() - 22.0f).withTrimmedBottom (4.0f), juce::Justification::centred);
    }
    int chipDown = -1;
    bool chipDrag = false;
    float chipX = 0.0f;

    const Node& node (const juce::String& id) const
    {
        for (auto& n : nodes) if (n.id == id) return n;
        return nodes.front();
    }
    static juce::String tapNode (int tap)
    {
        static const char* ids[] { "fx", "osc1", "osc2", "sub", "noise", "f1", "f2" };
        return ids[juce::jlimit (0, 6, tap)];
    }
    static int tapOf (const juce::String& id)
    {
        static const juce::StringArray ids { "fx", "osc1", "osc2", "sub", "noise", "f1", "f2" };
        return juce::jmax (0, ids.indexOf (id));
    }

    float value (const juce::String& id) const
    {
        if (auto* v = proc.apvts.getRawParameterValue (id)) return v->load();
        return 0.0f;
    }
    void setValue (const juce::String& id, float v)
    {
        if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    Cable* cableFor (const juce::String& from, const juce::String& to)
    {
        for (auto& c : cables) if (c.from == from && c.to == to) return &c;
        return nullptr;
    }
    const Cable* cableFor (const juce::String& from, const juce::String& to) const
    {
        for (auto& c : cables) if (c.from == from && c.to == to) return &c;
        return nullptr;
    }

    // milieu de la courbe de Bezier (meme forme que drawCable)
    juce::Point<float> pastille (const Cable& c) const
    {
        const auto a = outPort (node (c.from)), b = inPort (node (c.to), c.from);
        const float dx = juce::jmax (60.0f, std::abs (b.x - a.x) * 0.5f);
        const juce::Point<float> c1 (a.x + dx, a.y), c2 (b.x - dx, b.y);
        return a * 0.125f + c1 * 0.375f + c2 * 0.375f + b * 0.125f;
    }

    Cable* cableAtPastille (juce::Point<float> p)
    {
        for (auto& c : cables)
            if (value (c.param) > 0.0005f && pastille (c).getDistanceFrom (p) < 15.0f) return &c;
        return nullptr;
    }
    // prise d'entree sous la souris (branchee ou non si anyState)
    Cable* cableAtInputSlot (juce::Point<float> p, bool anyState)
    {
        for (auto& c : cables)
            if ((anyState || value (c.param) > 0.0005f) && inPort (node (c.to), c.from).getDistanceFrom (p) < 11.0f) return &c;
        return nullptr;
    }
    Cable* cableAtInput (juce::Point<float> p) { return cableAtInputSlot (p, false); }

    juce::String hoverAt (juce::Point<float> p)
    {
        if (auto* c = cableAtInputSlot (p, true)) return c->to + "<" + c->from;
        for (auto& n : nodes) if (n.id != "scope" && outPort (n).getDistanceFrom (p) < 14.0f) return n.id + ">";
        return {};
    }

    void drawScopeFromOut (juce::Graphics& g, juce::Rectangle<float> outR, juce::Colour col) const
    {
        const juce::Point<float> a (outR.getCentreX(), outR.getBottom()), b = scopeIn();
        juce::Path p;
        p.startNewSubPath (a);
        p.cubicTo (a.x, a.y + juce::jmax (60.0f, (b.y - a.y) * 0.8f), b.x - 80.0f, b.y, b.x, b.y);
        const float dash[] { 6.0f, 5.0f };
        juce::Path d;
        juce::PathStrokeType (2.0f).createDashedStroke (d, p, dash, 2);
        g.setColour (col);
        g.fillPath (d);
    }

    void drawCable (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour col, float v, bool dashed, float minDx = 60.0f) const
    {
        const float dx = juce::jmax (minDx, std::abs (b.x - a.x) * 0.5f);
        juce::Path p;
        p.startNewSubPath (a);
        p.cubicTo (a.x + dx, a.y, b.x - dx, b.y, b.x, b.y);
        const auto c = col.withAlpha (0.35f + 0.65f * v);
        if (dashed)
        {
            const float dash[] { 6.0f, 5.0f };
            juce::Path d;
            juce::PathStrokeType (2.0f).createDashedStroke (d, p, dash, 2);
            g.setColour (c);
            g.fillPath (d);
            return;
        }
        g.setColour (c.withAlpha (0.15f));
        g.strokePath (p, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::String subtitle (const Node& n) const
    {
        auto txt = [this] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
        auto tableName = [this] (int o) { const auto* t = proc.getTable (o); return t != nullptr ? t->name : juce::String(); };
        if (n.id == "osc1") return tableName (0);
        if (n.id == "osc2") return tableName (1);
        if (n.id == "sub") return txt ("s_shape") + U8 (" \xc2\xb7 ") + txt ("s_oct") + " oct";
        if (n.id == "noise") return "couleur " + txt ("n_color");
        if (n.id == "f1") return txt ("f_type") + U8 (" \xc2\xb7 ") + txt ("f_cut");
        if (n.id == "f2") return txt ("f2_type") + U8 (" \xc2\xb7 ") + txt ("f2_cut");
        if (n.id == "fx") return U8 ("vers la cha\xc3\xaene d'effets \xe2\x86\x92 OUT");
        static const char* taps[] { "la sortie (OUT)", "OSC 1", "OSC 2", "le sub", "le bruit", "le filtre 1", "le filtre 2" };
        return U8 ("affiche ") + U8 (taps[juce::jlimit (0, 6, proc.engine.scopeTap.load())]);
    }

    bool isOn (const Node& n) const
    {
        const char* id = n.id == "osc1" ? "o1_on" : n.id == "osc2" ? "o2_on" : n.id == "sub" ? "s_on" : n.id == "noise" ? "n_on"
                       : n.id == "f1" ? "f_on" : n.id == "f2" ? "f2_on" : nullptr;
        return id == nullptr || proc.apvts.getRawParameterValue (id)->load() > 0.5f;
    }

    void port (juce::Graphics& g, juce::Point<float> p, juce::Colour ring, bool filled, bool hot) const
    {
        const float r = hot ? 9.5f : 8.0f;
        g.setColour (Soft::bg.brighter (Soft::dark ? 0.1f : 0.3f));
        g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        g.setColour (ring);
        g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, hot ? 3.0f : 2.2f);
        if (filled) g.fillEllipse (p.x - 3.5f, p.y - 3.5f, 7.0f, 7.0f);
    }

    void drawNode (juce::Graphics& g, const Node& n) const
    {
        const auto r = rect (n);
        const bool on = isOn (n), scope = n.id == "scope";
        g.setColour (Soft::shadow.withAlpha (0.8f));
        g.fillRoundedRectangle (r.translated (4.0f, 5.0f), 16.0f);
        g.setColour (scope ? juce::Colour (0xff0d1220) : Soft::bg);
        g.fillRoundedRectangle (r, 16.0f);
        g.setColour (on ? n.colour : Soft::track);
        g.drawRoundedRectangle (r.reduced (0.75f), 16.0f, n.ins.isEmpty() ? 1.2f : 2.0f);

        auto head = r.reduced (18.0f, 0.0f).withHeight (n.ins.isEmpty() ? 78.0f : kHead);
        g.setColour (scope ? juce::Colour (0xff5fd3e6) : (on ? Soft::ink : Soft::muted));
        g.setFont (Soft::font (15.5f, true));
        g.drawText (n.title + (on ? juce::String() : juce::String ("  (off)")), head.withTrimmedTop (n.ins.isEmpty() ? 14.0f : 8.0f).withHeight (20.0f), juce::Justification::centredLeft);
        g.setColour (scope ? juce::Colour (0xff7b88a8) : Soft::muted);
        g.setFont (Soft::font (13.0f));
        g.drawText (subtitle (n), head.withTrimmedTop (n.ins.isEmpty() ? 40.0f : 28.0f).withHeight (18.0f), juce::Justification::centredLeft);

        // une prise par source, nommee
        if (! n.ins.isEmpty())
        {
            g.setColour (Soft::track.withAlpha (0.6f));
            g.drawHorizontalLine ((int) (r.getY() + kHead - 4.0f), r.getX() + 12.0f, r.getRight() - 12.0f);
        }
        for (int i = 0; i < n.ins.size(); ++i)
        {
            const auto& from = n.ins[i];
            const auto p = inPort (n, from);
            const auto* c = cableFor (from, n.id);
            const float v = c != nullptr ? value (c->param) : 0.0f;
            const bool live = v > 0.0005f && c != unplugged;
            const auto col = node (from).colour;
            const bool hot = hover == n.id + "<" + from || (dragFrom == from && rect (n).expanded (12.0f).contains (dragPos));
            port (g, p, live ? col : Soft::track, live, hot);
            g.setColour (live ? col : Soft::muted.withAlpha (0.7f));
            g.setFont (Soft::font (13.0f, live));
            g.drawText (node (from).shortName, juce::Rectangle<float> (p.x + 16.0f, p.y - 9.0f, 90.0f, 18.0f), juce::Justification::centredLeft);
            if (live)
            {
                g.setFont (Soft::mono (12.0f));
                g.drawText (juce::String (juce::roundToInt (v * 100.0f)) + " %", juce::Rectangle<float> (r.getRight() - 74.0f, p.y - 9.0f, 56.0f, 18.0f), juce::Justification::centredRight);
            }
        }
        if (scope) port (g, scopeIn(), juce::Colour (0xff5fd3e6), true, false);
        else port (g, outPort (n), n.colour, false, hover == n.id + ">");
    }

    // relache d'un cable : la prise de la source dans le module vise
    bool connect (const juce::String& from, juce::Point<float> where)
    {
        const Node* target = nullptr;
        for (auto& n : nodes)
            if (rect (n).expanded (14.0f).contains (where)) target = &n;
        if (outPill().contains (where)) target = &node ("fx");
        if (target == nullptr) return false;
        if (target->id == "scope")
        {
            proc.engine.scopeTap.store (tapOf (from));
            lastTarget = "scope";
            return false;
        }
        if (target->id == from || ! target->ins.contains (from)) return false;
        if ((from == "f2" && target->id == "f1" && value ("f1_f2") > 0.0005f) || (from == "f1" && target->id == "f2" && value ("f2_f1") > 0.0005f))
        {
            message = U8 ("Pas de boucle : retire d'abord le c\xc3\xa2" "ble entre les filtres dans l'autre sens.");
            return false;
        }
        if (auto* c = cableFor (from, target->id))
        {
            lastTarget = target->id;
            if (value (c->param) <= 0.0005f) setValue (c->param, 1.0f);
            return true;
        }
        return false;
    }

    void showCableMenu (const Cable& c)
    {
        juce::PopupMenu m;
        m.addSectionHeader (node (c.from).title + "  >  " + node (c.to).title);
        m.addItem (1, U8 ("D\xc3\xa9" "brancher ce c\xc3\xa2" "ble"));
        m.addItem (2, U8 ("Remettre \xc3\xa0 100 %"));
        m.addItem (3, U8 ("Mettre \xc3\xa0 50 %"));
        juce::Component::SafePointer<PatchView> safe (this);
        const auto param = c.param;
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                             .withTargetScreenArea (juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (1)), [safe, param] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->setValue (param, 0.0f);
            if (r == 2) safe->setValue (param, 1.0f);
            if (r == 3) safe->setValue (param, 0.5f);
            safe->repaint();
        });
    }

    void loadPositions()
    {
        if (! proc.patchPositions.startsWith ("v2")) return;   // anciennes positions : modules plus petits
        for (auto& tok : juce::StringArray::fromTokens (proc.patchPositions, ";", ""))
        {
            const auto id = tok.upToFirstOccurrenceOf (":", false, false);
            const auto xy = juce::StringArray::fromTokens (tok.fromFirstOccurrenceOf (":", false, false), ",", "");
            if (xy.size() == 2)
                for (auto& n : nodes) if (n.id == id) n.pos = { xy[0].getFloatValue(), xy[1].getFloatValue() };
        }
    }
    void savePositions()
    {
        juce::StringArray t;
        t.add ("v2");   // positions pour les modules a prises multiples
        for (auto& n : nodes) t.add (n.id + ":" + juce::String (juce::roundToInt (n.pos.x)) + "," + juce::String (juce::roundToInt (n.pos.y)));
        proc.patchPositions = t.joinIntoString (";");
    }

    AxoneProcessor& proc;
    std::vector<Node> nodes;
    std::vector<Cable> cables;
    FxUi::CloseCross closeX;
    bool scopeDrag = false;   // 1.1.58 : cable de l'oscilloscope tenu a la souris
    juce::String key, message, dragFrom, hover, lastTarget;
    juce::Point<float> dragPos, moveOffset;
    Cable* dragCable = nullptr;
    Cable* unplugged = nullptr;   // cable tire hors de sa prise (pas encore relache)
    float unplugVal = 0.0f;
    Node* moving = nullptr;
    float startVal = 0.0f;
};
