#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "PluginProcessor.h"
#include "SoftLook.h"
#include "FxUi.h"

//==============================================================================
// Vue PATCH (piste A, cables libres) : les sources (OSC 1, OSC 2, Sub, Noise)
// se branchent sur les filtres et sur la sortie, F1 peut aller dans F2 (ou
// l'inverse), l'oscilloscope se branche sur n'importe quelle sortie. Les cables
// des sources et des filtres sont les parametres d'envoi du synthe.
//
// 1.1.75 : routage libre du multi-effet. Le Biband, chaque pedale et OUT sont
// des modules : on les deplace, on les cable comme on veut (Splitter : envois
// et retours A / B). Le cable "sortie" de chaque source va vers un module.
// Tant qu'on ne recable rien, c'est la chaine d'avant (meme son, au bit pres).
//==============================================================================
class PatchView : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onOpenFx;
    std::function<void()> onClose;   // 1.1.58 : croix en haut a droite
    juce::Component& crossButton() { return closeX; }   // verification (AXONE_CLICKS)
    explicit PatchView (AxoneProcessor& p) : proc (p)
    {
        setOpaque (true);
        setBufferedToImage (true);   // 1.1.71 : l'ecran cache derriere s'anime ; le patch n'est repeint qu'au besoin
        closeX.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeX);
        nodes = {
            { "osc1",  "OSC 1",        Soft::accent,              { 40, 40 },   {}, "OSC 1" },
            { "osc2",  "OSC 2",        juce::Colour (0xffd6456a), { 40, 200 },  {}, "OSC 2" },
            { "sub",   "SUB",          juce::Colour (0xff0e8c83), { 40, 360 },  {}, "SUB" },
            { "noise", "NOISE",        juce::Colour (0xff8a91a0), { 40, 520 },  {}, "NOISE" },
            { "f1",    TR ("FILTRE 1"),     juce::Colour (0xffe0a030), { 360, 30 },  { "osc1", "osc2", "sub", "noise", "f2" }, "F1" },
            { "f2",    TR ("FILTRE 2"),     juce::Colour (0xff38a169), { 360, 380 }, { "osc1", "osc2", "sub", "noise", "f1" }, "F2" },
            { "scope", "OSCILLOSCOPE", juce::Colour (0xff5fd3e6), { 880, 600 }, {}, "SCOPE" },
        };
        // "fx" : le cable "sortie" de la source, vers le module du multi-effet qu'elle nourrit
        cables = {
            { "osc1", "f1", "o1_f1" }, { "osc1", "f2", "o1_f2" }, { "osc1", "fx", "o1_out" },
            { "osc2", "f1", "o2_f1" }, { "osc2", "f2", "o2_f2" }, { "osc2", "fx", "o2_out" },
            { "sub", "f1", "s_f1" },   { "sub", "f2", "s_f2" },   { "sub", "fx", "s_out" },
            { "noise", "f1", "n_f1" }, { "noise", "f2", "n_f2" }, { "noise", "fx", "n_out" },
            { "f1", "f2", "f1_f2" },   { "f1", "fx", "f1_out" },
            { "f2", "f1", "f2_f1" },   { "f2", "fx", "f2_out" },
        };
        loadPositions();
        syncModules();
        setTooltip (TR (U8 ("Tire une sortie (rond de droite) vers une prise d'entr\xc3\xa9" "e \xc2\xb7 tire un c\xc3\xa2" "ble hors de sa prise pour le d\xc3\xa9" "brancher \xc2\xb7 pastille : tirer haut / bas pour le niveau \xc2\xb7 clic droit : retirer")));
    }

    void resized() override { closeX.setBounds (getWidth() - 14 - 38, 12, 38, 38); syncModules(); }

    // verification (AXONE_PATCHDRAG) : glisser-deposer simules par la fenetre, "x,y>x,y|..." (coordonnees du patch)
    void testDrags (const juce::String& spec)
    {
        auto* peer = getPeer();
        if (peer == nullptr) return;
        auto t = juce::Time::currentTimeMillis();
        const auto none = juce::ModifierKeys(), left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        auto send = [&] (juce::Point<float> q, juce::ModifierKeys m)
        {
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, peer->getComponent().getLocalPoint (this, q), m,
                                    juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, t);
            t += 40;
        };
        auto pt = [] (const juce::String& s) { return juce::Point<float> (s.upToFirstOccurrenceOf (",", false, false).getFloatValue(), s.fromFirstOccurrenceOf (",", false, false).getFloatValue()); };
        for (auto& d : juce::StringArray::fromTokens (spec, "|", ""))
        {
            const auto a = pt (d.upToFirstOccurrenceOf (">", false, false)), b = pt (d.fromFirstOccurrenceOf (">", false, false));
            send (a, none); send (a, left);
            for (int s = 1; s <= 8; ++s) send (a + (b - a) * ((float) s / 8.0f), left);
            send (b, none);
        }
    }
    juce::String lastMessage() const { return message; }

    void refreshIfChanged()
    {
        juce::String k (proc.engine.scopeTap.load());
        for (auto& c : cables) k << juce::String (value (c.param), 3);
        for (auto* id : { "o1_on", "o2_on", "s_on", "n_on", "f_on", "f2_on", "f_type", "f2_type", "f_cut", "f2_cut", "u_on", "u_mono", "u_cut" })
            k << juce::String (proc.apvts.getRawParameterValue (id)->load(), 2);
        k << proc.tableSource (0) << proc.tableSource (1) << "|" << proc.fxVersion.load();
        for (int id : proc.shownFx()) k << FxUi::summary (proc, id);
        if (k != key) { key = k; syncModules(); repaint(); }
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

        // oscilloscope (pointilles). 1.1.58 : la sortie (apres le multi-effet) part de OUT ;
        // le bout cote oscilloscope s'attrape et se lache sur une autre case
        {
            const juce::Colour sc (0xff5fd3e6);
            if (scopeDrag) drawCable (g, dragPos, scopeIn(), sc, 1.0f, true);
            else if (proc.engine.scopeTap.load() == 0) drawScopeFromOut (g, modRect (Route::kOUT), sc);
            else drawCable (g, outPort (node (tapNode (proc.engine.scopeTap.load()))), scopeIn(), sc, 1.0f, true);
        }
        // cables entre modules du multi-effet
        for (auto& e : rv.edges)
        {
            if (grabbed.from >= 0 && e == grabbed) continue;
            const bool on = modOn (e.from);
            drawCable (g, modOut (e.from, e.fromPort), modIn (e.to, e.toPort), on ? modColour (e.from) : Soft::track, 1.0f, ! on, 40.0f);
        }
        // cables d'envoi
        for (auto& c : cables)
        {
            const float v = value (c.param);
            if (v <= 0.0005f || &c == unplugged) continue;
            drawCable (g, outPort (node (c.from)), cableEnd (c), node (c.from).colour, v, false);
        }
        // cable en cours
        if (dragFrom.isNotEmpty())
            drawCable (g, outPort (node (dragFrom)), dragPos, node (dragFrom).colour, 1.0f, false);
        if (modDrag.code >= 0)
            drawCable (g, modOut (modDrag.code, modDrag.port), dragPos, modColour (modDrag.code), 1.0f, false, 40.0f);

        for (auto& n : nodes) drawNode (g, n);
        for (auto& m : mods) drawModule (g, m.code);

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
        // 1.1.75 : routage libre : le dire, et comment revenir
        g.setFont (Soft::font (12.5f, true));
        g.setColour (rv.custom ? Soft::accent : Soft::muted.withAlpha (0.8f));
        g.drawText (rv.custom ? TR (U8 ("C\xc3\xa2" "blage libre des effets \xc2\xb7 clic droit sur le fond : revenir \xc3\xa0 la cha\xc3\xaene"))
                              : TR (U8 ("Effets en cha\xc3\xaene \xc2\xb7 tire un c\xc3\xa2" "ble d'un module pour les c\xc3\xa2" "bler librement")),
                    getLocalBounds().reduced (26, 16).removeFromBottom (18), juce::Justification::centredLeft);
        if (message.isNotEmpty())
        {
            g.setColour (Soft::coral);
            g.setFont (Soft::font (14.0f, true));
            g.drawText (message, getLocalBounds().reduced (24, 36).removeFromBottom (22), juce::Justification::centredLeft);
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
        const auto pos = e.position;
        movingMod = -1; modMoved = false;
        if (scopeIn().getDistanceFrom (pos) < 16.0f && ! e.mods.isPopupMenu())   // 1.1.58 : on attrape le cable de l'oscilloscope
        {
            scopeDrag = true;
            dragPos = pos;
            repaint();
            return;
        }
        message.clear();
        // voyant d'un module : marche / arret
        for (auto& m : mods)
            if (m.code != Route::kOUT && led (modRect (m.code)).expanded (4.0f).contains (pos) && ! e.mods.isPopupMenu())
            {
                toggleModule (m.code);
                return;
            }
        if (auto* c = cableAtPastille (pos))
        {
            if (e.mods.isPopupMenu()) { showCableMenu (*c); return; }
            dragCable = c;
            startVal = value (c->param);
            if (auto* p = proc.apvts.getParameter (c->param)) p->beginChangeGesture();
            return;
        }
        // prise d'entree d'un module : on debranche le cable le plus recent (un module relie, sinon une source)
        for (auto& m : mods)
            for (int port = 0; port < Route::inPorts (m.code); ++port)
                if (modIn (m.code, port).getDistanceFrom (pos) < 12.0f)
                {
                    if (e.mods.isPopupMenu()) { showPortMenu (m.code, port); return; }
                    for (auto it = rv.edges.rbegin(); it != rv.edges.rend(); ++it)
                        if (it->to == m.code && it->toPort == port)
                        {
                            grabbed = *it;
                            modDrag = { it->from, it->fromPort };
                            dragPos = pos;
                            repaint();
                            return;
                        }
                    if (port == 0)
                        for (auto it = cables.rbegin(); it != cables.rend(); ++it)
                            if (it->to == "fx" && value (it->param) > 0.0005f && rv.srcDest[srcIndex (it->from)] == m.code)
                            {
                                unplugged = &*it;
                                unplugVal = value (it->param);
                                dragFrom = it->from;
                                dragPos = pos;
                                repaint();
                                return;
                            }
                }
        // prise d'entree occupee d'un filtre : clic droit = menu, glisser = debrancher le cable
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
        // sortie d'un module : nouveau cable
        for (auto& m : mods)
            for (int port = 0; port < Route::outPorts (m.code); ++port)
                if (modOut (m.code, port).getDistanceFrom (pos) < 12.0f && ! e.mods.isPopupMenu())
                {
                    modDrag = { m.code, port };
                    dragPos = pos;
                    return;
                }
        for (auto& n : nodes)
            if (n.id != "scope" && outPort (n).getDistanceFrom (pos) < 14.0f)
            {
                dragFrom = n.id;
                dragPos = pos;
                return;
            }
        for (auto it = mods.rbegin(); it != mods.rend(); ++it)
            if (modRect (it->code).contains (pos))
            {
                if (e.mods.isPopupMenu()) { showModuleMenu (it->code); return; }
                movingMod = it->code;
                modOffset = pos - it->pos;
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
        if (e.mods.isPopupMenu()) showBackgroundMenu();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragCable != nullptr)
        {
            const float v = juce::jlimit (0.0f, 1.0f, startVal - (float) e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 600.0f : 150.0f));
            setValue (dragCable->param, juce::jmax (0.01f, v));
            repaint();
        }
        else if (scopeDrag || modDrag.code >= 0) { dragPos = e.position; hover = hoverAt (e.position); repaint(); }
        else if (dragFrom.isNotEmpty()) { dragPos = e.position; hover = hoverAt (e.position); repaint(); }
        else if (movingMod >= 0)
        {
            if (e.getDistanceFromDragStart() > 4) modMoved = true;
            if (auto* m = module (movingMod))
            {
                auto p = e.position - modOffset;
                p.x = juce::jlimit (10.0f, (float) getWidth() - modW (m->code) - 10.0f, p.x);
                p.y = juce::jlimit (10.0f, (float) getHeight() - modH (m->code) - 10.0f, p.y);
                m->pos = p;
                modPos[m->code] = p;
            }
            repaint();
        }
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
        const auto pos = e.position;
        if (scopeDrag)   // 1.1.58 : le cable de l'oscilloscope lache sur une case (OUT : la sortie)
        {
            scopeDrag = false;
            int tap = -1;
            if (modRect (Route::kOUT).expanded (12.0f).contains (pos)) tap = 0;
            for (auto& n : nodes)
                if (n.id != "scope" && (rect (n).expanded (12.0f).contains (pos) || outPort (n).getDistanceFrom (pos) < 18.0f)) tap = tapOf (n.id);
            if (tap >= 0) proc.engine.scopeTap.store (tap);
            repaint();
            return;
        }
        if (modDrag.code >= 0)   // 1.1.75 : cable de module relache sur une prise d'entree
        {
            const auto from = modDrag;
            const auto old = grabbed;
            modDrag = {};
            grabbed = {};
            grabbed.from = -1;
            int toCode = -1, toPort = 0;
            float best = 30.0f;
            for (auto& m : mods)
                for (int port = 0; port < Route::inPorts (m.code); ++port)
                    if (const float d = modIn (m.code, port).getDistanceFrom (pos); d < best) { best = d; toCode = m.code; toPort = port; }
            if (toCode < 0)
                for (auto& m : mods)
                    if (modRect (m.code).expanded (6.0f).contains (pos)) { toCode = m.code; toPort = 0; }
            const Route::Edge ne { from.code, from.port, toCode, toPort };
            const bool same = old.from >= 0 && toCode >= 0 && ne == old;
            if (! same && (old.from >= 0 || (toCode >= 0 && toCode != from.code)))
            {
                const bool ok = proc.editRoute ([&] (Route::Model& m)
                {
                    if (old.from >= 0) m.remove (old);
                    if (toCode >= 0 && toCode != from.code) m.add (ne);
                });
                if (! ok) message = TR (U8 ("Pas de boucle : ce c\xc3\xa2" "ble reviendrait sur lui-m\xc3\xaame."));
            }
            syncModules();
            repaint();
            return;
        }
        if (movingMod >= 0)
        {
            const int code = movingMod;
            movingMod = -1;
            if (modMoved) savePositions();
            else if (Route::isPedal (code) && onOpenFx) onOpenFx (code);   // clic : sa fenetre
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
                auto* old = unplugged;
                unplugged = nullptr;
                const bool same = old->to == "fx" ? module (rv.srcDest[srcIndex (old->from)]) != nullptr
                                                     && modIn (rv.srcDest[srcIndex (old->from)], 0).getDistanceFrom (pos) < 14.0f
                                                  : cableAtInputSlot (pos, true) == old;
                if (! same)
                {
                    const float keep = unplugVal;
                    setValue (old->param, 0.0f);
                    if (connect (dragFrom, pos))
                        if (auto* nc = cableFor (dragFrom, lastTarget)) setValue (nc->param, keep);
                }
            }
            else
                connect (dragFrom, pos);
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
    static constexpr float kNodeW = 210.0f, kHead = 52.0f, kRow = 24.0f, kModW = 168.0f;
    struct Node { juce::String id, title; juce::Colour colour; juce::Point<float> pos; juce::StringArray ins; juce::String shortName; };
    struct Cable { juce::String from, to, param; };
    struct Mod { int code; juce::Point<float> pos; };
    struct PortRef { int code = -1, port = 0; };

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

    //==========================================================================
    // 1.1.75 : modules du multi-effet
    static int srcIndex (const juce::String& id)
    {
        static const juce::StringArray ids { "osc1", "osc2", "sub", "noise", "f1", "f2" };
        return juce::jmax (0, ids.indexOf (id));
    }
    float modW (int code) const { return code == Route::kOUT ? 110.0f : kModW; }
    float modH (int code) const
    {
        if (Route::isConsole (code)) return 64.0f + 22.0f * (float) juce::jmax (Route::inPorts (code), Route::outPorts (code)) + 8.0f;   // 1.1.85
        return code == Route::kOUT ? 56.0f : Route::isSplit (code) ? 132.0f : 70.0f;
    }
    Mod* module (int code) { for (auto& m : mods) if (m.code == code) return &m; return nullptr; }
    const Mod* module (int code) const { for (auto& m : mods) if (m.code == code) return &m; return nullptr; }
    juce::Rectangle<float> modRect (int code) const
    {
        const auto* m = module (code);
        const auto p = m != nullptr ? m->pos : juce::Point<float> ((float) getWidth() - 140.0f, (float) getHeight() * 0.5f - 28.0f);
        return { p.x, p.y, modW (code), modH (code) };
    }
    float portY (int code, int port) const
    {
        const auto r = modRect (code);
        if (Route::isConsole (code)) return r.getY() + 68.0f + 22.0f * (float) port;
        if (Route::isSplit (code)) return r.getY() + 58.0f + 28.0f * (float) port;
        return r.getCentreY() + (code == Route::kOUT ? 0.0f : 6.0f);
    }
    juce::Point<float> modIn (int code, int port) const { return { modRect (code).getX(), portY (code, port) }; }
    juce::Point<float> modOut (int code, int port) const { return { modRect (code).getRight(), portY (code, port) }; }
    static juce::Rectangle<float> led (juce::Rectangle<float> c) { return { c.getRight() - 22.0f, c.getY() + 9.0f, 13.0f, 13.0f }; }
    bool bibandOn() const { return value ("u_on") > 0.5f && value ("u_mono") > 0.5f; }
    bool modOn (int code) const
    {
        if (code == Route::kBB) return bibandOn();
        if (Route::isPedal (code)) return FxUi::pvRaw (proc, FxUi::onId (code)) > 0.5f;
        return true;
    }
    juce::Colour modColour (int code) const
    {
        if (code == Route::kBB) return juce::Colour (0xff7048e8);
        if (Route::isPedal (code)) return FxUi::colour (code);
        return Soft::ink;
    }
    juce::String modTitle (int code) const
    {
        if (code == Route::kBB) return "BIBAND";
        if (code == Route::kOUT) return "OUT";
        return Soft::upper (FxUi::name (code));
    }
    juce::String modSub (int code) const
    {
        if (code == Route::kBB) return bibandOn() ? TR (U8 ("graves mono \xc2\xb7 ")) + proc.apvts.getParameter ("u_cut")->getCurrentValueAsText() : TR (U8 ("\xc3\xa9teint \xc2\xb7 son direct"));
        return FxUi::summary (proc, code);
    }
    void toggleModule (int code)
    {
        if (code == Route::kBB)
        {
            if (auto* p = proc.apvts.getParameter ("u_mono"))
            { p->beginChangeGesture(); p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); p->endChangeGesture(); }
        }
        else if (Route::isPedal (code))
            FxUi::setParamRaw (proc, FxUi::onId (code), FxUi::pvRaw (proc, FxUi::onId (code)) > 0.5f ? 0.0f : 1.0f);
        repaint();
    }

    // les modules affiches (Biband, pedales du panneau, OUT) ; places par defaut dans l'ordre de la chaine
    void syncModules()
    {
        rv = proc.routeView();
        std::vector<int> codes { Route::kBB };
        for (int id : proc.shownFx()) codes.push_back (id);
        std::vector<Mod> next;
        int slot = 0, consoles = 0;
        const float x0 = 640.0f, colW = 196.0f, rowH = 146.0f;
        for (int c : codes)
        {
            juce::Point<float> p;
            if (auto it = modPos.find (c); it != modPos.end()) p = it->second;
            else if (Route::isConsole (c))   // 1.1.85 : la Console arrive libre, en bas
                p = { 40.0f + 240.0f * (float) consoles++, juce::jmax (10.0f, (float) getHeight() - modH (c) - 24.0f) };
            else
            {
                // une place libre de la grille (deux colonnes)
                for (;; ++slot)
                {
                    p = { x0 + colW * (float) (slot / 4), 40.0f + rowH * (float) (slot % 4) };
                    bool taken = false;
                    for (auto& m : next) if (m.pos.getDistanceFrom (p) < 40.0f) taken = true;
                    if (! taken) break;
                }
                ++slot;
            }
            next.push_back ({ c, p });
        }
        juce::Point<float> outP ((float) getWidth() - 140.0f, (float) getHeight() * 0.5f - 28.0f);
        if (auto it = modPos.find (Route::kOUT); it != modPos.end()) outP = it->second;
        next.push_back ({ Route::kOUT, outP });
        for (auto& m : next)   // dans la vue, meme si elle a change de taille
        {
            if (getWidth() > 0) m.pos.x = juce::jlimit (10.0f, juce::jmax (10.0f, (float) getWidth() - modW (m.code) - 10.0f), m.pos.x);
            if (getHeight() > 0) m.pos.y = juce::jlimit (10.0f, juce::jmax (10.0f, (float) getHeight() - modH (m.code) - 10.0f), m.pos.y);
        }
        mods = next;
    }

    void drawModule (juce::Graphics& g, int code) const
    {
        const auto r = modRect (code);
        const auto col = modColour (code);
        const bool on = modOn (code);
        auto inUse = [this] (int c, int port, bool input)
        {
            for (auto& e : rv.edges) if (input ? (e.to == c && e.toPort == port) : (e.from == c && e.fromPort == port)) return true;
            if (input && port == 0)
                for (int s = 0; s < Route::kSrc; ++s)
                    if (rv.srcDest[s] == c && value (cables[(size_t) outCable (s)].param) > 0.0005f) return true;
            return false;
        };
        if (code == Route::kOUT)
        {
            g.setColour (Soft::ink);
            g.fillRoundedRectangle (r, 14.0f);
            g.setColour (Soft::bg);
            g.setFont (Soft::font (16.0f, true));
            g.drawText ("OUT", r, juce::Justification::centred);
            const bool hot = hover == "m" + juce::String (code) + "<0" || (modDrag.code >= 0 && r.expanded (12.0f).contains (dragPos));
            port (g, modIn (code, 0), Soft::ink, inUse (code, 0, true), hot);
            return;
        }
        juce::Path p; p.addRoundedRectangle (r, 14.0f);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 8, { 3, 3 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 8, { -3, -3 }), p);
        g.setColour (Soft::bg); g.fillPath (p);
        g.setColour (col.withAlpha (on ? (Soft::dark ? 0.16f : 0.10f) : 0.0f)); g.fillPath (p);
        g.setColour (on ? col : Soft::track); g.strokePath (p, juce::PathStrokeType (1.8f));
        // petite pedale de couleur, voyant
        auto sw = juce::Rectangle<float> (r.getX() + 12.0f, r.getY() + 11.0f, 13.0f, 16.0f);
        g.setColour (on ? col : Soft::track); g.fillRoundedRectangle (sw, 3.5f);
        g.setColour (juce::Colours::white.withAlpha (0.9f)); g.fillEllipse (sw.getCentreX() - 2.5f, sw.getBottom() - 7.0f, 5.0f, 5.0f);
        g.setColour (on ? col : Soft::track); g.fillEllipse (led (r).reduced (2.0f));
        g.setColour (on ? Soft::ink : Soft::muted);
        g.setFont (Soft::font (13.5f, true));
        g.drawFittedText (modTitle (code), juce::Rectangle<float> (r.getX() + 32.0f, r.getY() + 9.0f, r.getWidth() - 60.0f, 20.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (Soft::muted);
        g.setFont (Soft::font (11.5f));
        g.drawFittedText (modSub (code), juce::Rectangle<float> (r.getX() + 14.0f, r.getY() + 30.0f, r.getWidth() - 28.0f, 16.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        for (int port = 0; port < Route::inPorts (code); ++port)
        {
            const auto pt = modIn (code, port);
            const bool hot = hover == "m" + juce::String (code) + "<" + juce::String (port)
                          || (modDrag.code >= 0 && pt.getDistanceFrom (dragPos) < 30.0f)
                          || (dragFrom.isNotEmpty() && port == 0 && r.expanded (12.0f).contains (dragPos));
            port_ (g, pt, col, inUse (code, port, true), hot, Route::isConsole (code) ? "E" + juce::String (port + 1) : Route::isSplit (code) ? (port == 0 ? "IN" : port == 1 ? U8 ("\xe2\x86\x90 A") : U8 ("\xe2\x86\x90 B")) : juce::String(), true);
        }
        for (int port = 0; port < Route::outPorts (code); ++port)
        {
            const auto pt = modOut (code, port);
            port_ (g, pt, col, inUse (code, port, false), hover == "m" + juce::String (code) + ">" + juce::String (port),
                   Route::isConsole (code) ? "S" + juce::String (port + 1) : Route::isSplit (code) ? (port == 0 ? "OUT" : port == 1 ? U8 ("A \xe2\x86\x92") : U8 ("B \xe2\x86\x92")) : juce::String(), false);
        }
    }
    void port_ (juce::Graphics& g, juce::Point<float> p, juce::Colour ring, bool filled, bool hot, const juce::String& label, bool input) const
    {
        port (g, p, ring, filled, hot);
        if (label.isEmpty()) return;
        g.setColour (Soft::muted);
        g.setFont (Soft::font (11.0f, true));
        const juce::Rectangle<float> t (input ? p.x + 13.0f : p.x - 13.0f - 44.0f, p.y - 8.0f, 44.0f, 16.0f);
        g.drawText (label, t, input ? juce::Justification::centredLeft : juce::Justification::centredRight);
    }

    int outCable (int src) const
    {
        static const char* ids[] { "osc1", "osc2", "sub", "noise", "f1", "f2" };
        for (int i = 0; i < (int) cables.size(); ++i) if (cables[(size_t) i].to == "fx" && cables[(size_t) i].from == ids[src]) return i;
        return 0;
    }
    // bout d'arrivee d'un cable d'envoi
    juce::Point<float> cableEnd (const Cable& c) const
    {
        if (c.to == "fx") return modIn (rv.srcDest[srcIndex (c.from)], 0);
        return inPort (node (c.to), c.from);
    }

    void showModuleMenu (int code)
    {
        juce::PopupMenu m;
        m.addSectionHeader (modTitle (code));
        if (Route::isPedal (code)) m.addItem (1, TR ("Ouvrir"));
        if (code != Route::kOUT) m.addItem (2, modOn (code) ? TR (U8 ("\xc3\x89teindre")) : juce::String (TR ("Allumer")));
        m.addSeparator();
        m.addItem (3, TR (U8 ("D\xc3\xa9" "brancher ses entr\xc3\xa9" "es")));
        if (code != Route::kOUT) m.addItem (4, TR (U8 ("D\xc3\xa9" "brancher ses sorties")));
        juce::Component::SafePointer<PatchView> safe (this);
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, code] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r == 1 && safe->onOpenFx) safe->onOpenFx (code);
            if (r == 2) safe->toggleModule (code);
            if (r == 3 || r == 4)
                safe->proc.editRoute ([code, r] (Route::Model& md)
                {
                    md.edges.erase (std::remove_if (md.edges.begin(), md.edges.end(), [code, r] (const Route::Edge& e) { return r == 3 ? e.to == code : e.from == code; }), md.edges.end());
                });
            safe->syncModules();
            safe->repaint();
        });
    }
    void showPortMenu (int code, int portIndex)
    {
        juce::PopupMenu m;
        m.addSectionHeader (modTitle (code));
        std::vector<Route::Edge> list;
        for (auto& e : rv.edges) if (e.to == code && e.toPort == portIndex) { list.push_back (e); m.addItem ((int) list.size(), TR (U8 ("D\xc3\xa9" "brancher ")) + modTitle (e.from)); }
        std::vector<int> srcs;
        if (portIndex == 0)
            for (int s = 0; s < Route::kSrc; ++s)
                if (rv.srcDest[s] == code && value (cables[(size_t) outCable (s)].param) > 0.0005f)
                { srcs.push_back (s); m.addItem (100 + s, TR (U8 ("D\xc3\xa9" "brancher ")) + node (cables[(size_t) outCable (s)].from).title); }
        if (list.empty() && srcs.empty()) return;
        juce::Component::SafePointer<PatchView> safe (this);
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, list] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 100) safe->setValue (safe->cables[(size_t) safe->outCable (r - 100)].param, 0.0f);
            else if (r - 1 < (int) list.size()) { const auto e = list[(size_t) (r - 1)]; safe->proc.editRoute ([e] (Route::Model& md) { md.remove (e); }); }
            safe->syncModules();
            safe->repaint();
        });
    }
    void showBackgroundMenu()
    {
        if (! rv.custom) return;
        juce::PopupMenu m;
        m.addSectionHeader (TR ("Multi-effet"));
        m.addItem (1, TR (U8 ("Revenir \xc3\xa0 la cha\xc3\xaene (ordre des p\xc3\xa9" "dales)")));
        juce::Component::SafePointer<PatchView> safe (this);
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
        {
            if (safe == nullptr || r != 1) return;
            safe->proc.resetRoute();
            safe->syncModules();
            safe->repaint();
        });
    }

    const Node& node (const juce::String& id) const
    {
        for (auto& n : nodes) if (n.id == id) return n;
        return nodes.front();
    }
    static juce::String tapNode (int tap)
    {
        static const char* ids[] { "out", "osc1", "osc2", "sub", "noise", "f1", "f2" };
        return ids[juce::jlimit (0, 6, tap)];
    }
    static int tapOf (const juce::String& id)
    {
        static const juce::StringArray ids { "out", "osc1", "osc2", "sub", "noise", "f1", "f2" };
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
        const auto a = outPort (node (c.from)), b = cableEnd (c);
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
    // prise d'entree d'un filtre sous la souris (branchee ou non si anyState)
    Cable* cableAtInputSlot (juce::Point<float> p, bool anyState)
    {
        for (auto& c : cables)
            if (c.to != "fx" && (anyState || value (c.param) > 0.0005f) && inPort (node (c.to), c.from).getDistanceFrom (p) < 11.0f) return &c;
        return nullptr;
    }
    Cable* cableAtInput (juce::Point<float> p) { return cableAtInputSlot (p, false); }

    juce::String hoverAt (juce::Point<float> p)
    {
        if (auto* c = cableAtInputSlot (p, true)) return c->to + "<" + c->from;
        for (auto& m : mods)
        {
            for (int port = 0; port < Route::inPorts (m.code); ++port)
                if (modIn (m.code, port).getDistanceFrom (p) < 12.0f) return "m" + juce::String (m.code) + "<" + juce::String (port);
            for (int port = 0; port < Route::outPorts (m.code); ++port)
                if (modOut (m.code, port).getDistanceFrom (p) < 12.0f) return "m" + juce::String (m.code) + ">" + juce::String (port);
        }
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
        if (n.id == "noise") return TR ("couleur ") + txt ("n_color");
        if (n.id == "f1") return txt ("f_type") + U8 (" \xc2\xb7 ") + txt ("f_cut");
        if (n.id == "f2") return txt ("f2_type") + U8 (" \xc2\xb7 ") + txt ("f2_cut");
        static const char* taps[] { "la sortie (OUT)", "OSC 1", "OSC 2", "le sub", "le bruit", "le filtre 1", "le filtre 2" };
        return TR (U8 ("affiche ")) + TR (U8 (taps[juce::jlimit (0, 6, proc.engine.scopeTap.load())]));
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

    // relache d'un cable de source : la prise du filtre vise, ou le module du multi-effet
    bool connect (const juce::String& from, juce::Point<float> where)
    {
        const Node* target = nullptr;
        for (auto& n : nodes)
            if (rect (n).expanded (14.0f).contains (where)) target = &n;
        if (target == nullptr)
        {
            for (auto& m : mods)
                if (modRect (m.code).expanded (14.0f).contains (where))
                {
                    const int src = srcIndex (from), code = m.code;
                    if (rv.srcDest[src] != code && ! proc.editRoute ([src, code] (Route::Model& md) { md.srcDest[src] = code; })) return false;
                    syncModules();
                    lastTarget = "fx";
                    if (auto* c = cableFor (from, "fx"); c != nullptr && value (c->param) <= 0.0005f) setValue (c->param, 1.0f);
                    return true;
                }
            return false;
        }
        if (target->id == "scope")
        {
            proc.engine.scopeTap.store (tapOf (from));
            lastTarget = "scope";
            return false;
        }
        if (target->id == from || ! target->ins.contains (from)) return false;
        if ((from == "f2" && target->id == "f1" && value ("f1_f2") > 0.0005f) || (from == "f1" && target->id == "f2" && value ("f2_f1") > 0.0005f))
        {
            message = TR (U8 ("Pas de boucle : retire d'abord le c\xc3\xa2" "ble entre les filtres dans l'autre sens."));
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
        m.addSectionHeader (node (c.from).title + "  >  " + (c.to == "fx" ? modTitle (rv.srcDest[srcIndex (c.from)]) : node (c.to).title));
        m.addItem (1, TR (U8 ("D\xc3\xa9" "brancher ce c\xc3\xa2" "ble")));
        m.addItem (2, TR (U8 ("Remettre \xc3\xa0 100 %")));
        m.addItem (3, TR (U8 ("Mettre \xc3\xa0 50 %")));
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

    // positions : "v3" (1.1.75 : modules du multi-effet "m<code>")
    void loadPositions()
    {
        if (! proc.patchPositions.startsWith ("v2") && ! proc.patchPositions.startsWith ("v3")) return;   // anciennes positions : modules plus petits
        const bool v3 = proc.patchPositions.startsWith ("v3");
        for (auto& tok : juce::StringArray::fromTokens (proc.patchPositions, ";", ""))
        {
            const auto id = tok.upToFirstOccurrenceOf (":", false, false);
            const auto xy = juce::StringArray::fromTokens (tok.fromFirstOccurrenceOf (":", false, false), ",", "");
            if (xy.size() != 2) continue;
            const juce::Point<float> p { xy[0].getFloatValue(), xy[1].getFloatValue() };
            if (id.startsWith ("m")) modPos[id.substring (1).getIntValue()] = p;
            else if (v3 || (id != "f1" && id != "f2" && id != "scope"))   // v2 : filtres et oscilloscope places pour l'ancien multi-effet
                for (auto& n : nodes) if (n.id == id) n.pos = p;
        }
    }
    void savePositions()
    {
        juce::StringArray t;
        t.add ("v3");
        for (auto& n : nodes) t.add (n.id + ":" + juce::String (juce::roundToInt (n.pos.x)) + "," + juce::String (juce::roundToInt (n.pos.y)));
        for (auto& [code, p] : modPos) t.add ("m" + juce::String (code) + ":" + juce::String (juce::roundToInt (p.x)) + "," + juce::String (juce::roundToInt (p.y)));
        proc.patchPositions = t.joinIntoString (";");
    }

    AxoneProcessor& proc;
    std::vector<Node> nodes;
    std::vector<Cable> cables;
    std::vector<Mod> mods;
    std::map<int, juce::Point<float>> modPos;
    Route::Model rv;
    FxUi::CloseCross closeX;
    bool scopeDrag = false;   // 1.1.58 : cable de l'oscilloscope tenu a la souris
    juce::String key, message, dragFrom, hover, lastTarget;
    juce::Point<float> dragPos, moveOffset, modOffset;
    Cable* dragCable = nullptr;
    Cable* unplugged = nullptr;   // cable tire hors de sa prise (pas encore relache)
    float unplugVal = 0.0f;
    Node* moving = nullptr;
    int movingMod = -1;
    bool modMoved = false;
    PortRef modDrag;                     // cable tire depuis une sortie de module
    Route::Edge grabbed { -1, 0, 0, 0 };  // cable de module tire hors de sa prise
    float startVal = 0.0f;
};
