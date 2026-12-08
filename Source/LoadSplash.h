#pragma once
#include <JuceHeader.h>
#include "FastShadow.h"
#include "SoftLook.h"
#include "GpuModule.h"

// Ouverture (1.1.32, version A du canevas) : logo AXONE et barre fine pendant que
// tout se prepare, puis le synthe apparait d'un seul fondu.
//
// Les ecrans OpenGL sont des fenetres natives : rien ne se peint par-dessus.
// Chacun recoit donc un voile a la couleur du fond (dessine par la carte
// graphique avec lui, des sa premiere image). Quand tous ont rendu leurs
// premieres images, l'image du synthe et celle du chargement se fondent, et les
// voiles s'effacent au meme rythme : plus rien n'arrive en decale.
class LoadSplash : public juce::Component, private juce::Timer
{
public:
    std::function<std::vector<GpuModuleBase*>()> modules;   // ecrans OpenGL a l'ecran
    std::function<void()> onDone;
    std::function<juce::Image (float)> snapshot;   // image du synthe sans cet ecran, a l'echelle donnee
    std::function<float()> pixelScale;              // pixels reels par unite (fenetre x Windows)

    LoadSplash() { setInterceptsMouseClicks (true, true); setOpaque (true); }
    ~LoadSplash() override { stopTimer(); release(); }

    // a appeler quand les ecrans existent (avant leur premiere image)
    void begin()
    {
        cover();
        startTimerHz (60);
    }

    // changement de taille : le synthe fige en image (sans page blanche), voir quickTick.
    // onFrozen : appele quand l'image est a l'ecran et les ecrans OpenGL rendus (on change alors la taille)
    std::function<void()> onFrozen;
    void beginQuick()
    {
        quick = true;
        cover();   // voiles (fond de chaque ecran) ; les fenetres OpenGL restent la, aplat de ce fond
        const float sc = juce::jmax (0.25f, pixelScale ? pixelScale() : 1.0f);
        ui = buildFrozen (sc);
        lastScale = sc;
        phase = -1; ticks = 0;
        repaint();
        startTimerHz (60);
    }

    // le panneau en image + chaque ecran OpenGL dessine a la main (son fond, son calque 2D, son cadre) :
    // un ecran OpenGL ne se dessine pas dans une image tant qu'il est attache
    juce::Image buildFrozen (float sc)
    {
        if (! snapshot) return {};
        auto img = snapshot (sc);
        auto* parent = getParentComponent();
        if (parent == nullptr || ! img.isValid()) return img;
        juce::Graphics ig (img);
        ig.addTransform (juce::AffineTransform::scale (sc));
        for (auto& it : items)
            if (auto* m = it.m.getComponent())
            {
                if (! m->isVisible()) continue;
                const auto area = parent->getLocalArea (m, m->getLocalBounds());
                juce::Graphics::ScopedSaveState ss (ig);
                ig.setOrigin (area.getPosition());
                ig.reduceClipRegion (m->getLocalBounds());
                ig.fillAll (it.veil != nullptr ? it.veil->colour : m->placeholderColour());
                static_cast<juce::Component*> (m)->paint (ig);
                for (auto* c : m->getChildren())
                {
                    if (! c->isVisible()) continue;
                    juce::Graphics::ScopedSaveState s2 (ig);
                    ig.setOrigin (c->getPosition());
                    ig.reduceClipRegion (c->getLocalBounds());
                    c->paintEntireComponent (ig, true);
                }
            }
        return img;
    }

    void paint (juce::Graphics& g) override
    {
        if (quick)
        {
            if (! ui.isValid()) { g.fillAll (Soft::bg); return; }
            const float p = g.getInternalContext().getPhysicalPixelScaleFactor();
            const auto b = getLocalBounds().toFloat();
            if (std::abs ((float) ui.getWidth() - b.getWidth() * p) < 2.0f)
            {
                g.addTransform (juce::AffineTransform::scale (1.0f / p));
                g.drawImageAt (ui, 0, 0);
            }
            else
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (ui, b);
            }
            return;
        }
        if (ui.isValid() && splashImg.isValid())
        {
            // fondu : l'image du synthe, puis celle de l'ecran de chargement par-dessus (pixel pour pixel)
            const float p = g.getInternalContext().getPhysicalPixelScaleFactor();
            const auto b = getLocalBounds().toFloat();
            if (std::abs ((float) ui.getWidth() - b.getWidth() * p) < 2.0f)
            {
                g.addTransform (juce::AffineTransform::scale (1.0f / p));
                g.drawImageAt (ui, 0, 0);
                if (mix < 1.0f) { g.setOpacity (1.0f - mix); g.drawImageAt (splashImg, 0, 0); }
            }
            else
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (ui, b);
                if (mix < 1.0f) { g.setOpacity (1.0f - mix); g.drawImage (splashImg, b); }
            }
            // les voiles des ecrans OpenGL suivent ce qui est vraiment affiche
            if (mix != shownMix)
            {
                shownMix = mix;
                for (auto& it : items) if (it.veil != nullptr) { it.veil->alpha = 1.0f - mix; it.veil->repaint(); }
            }
            return;
        }
        paintSplash (g);
    }

    void paintSplash (juce::Graphics& g)
    {
        g.fillAll (Soft::bg);
        const auto c = getLocalBounds().toFloat().getCentre();
        // logo en relief (celui de l'en-tete, en plus grand)
        auto logo = juce::Rectangle<float> (84.0f, 84.0f).withCentre ({ c.x, c.y - 52.0f });
        juce::Path p; p.addEllipse (logo);
        FastShadow::draw (g, juce::DropShadow (Soft::shadow, 18, { 7, 7 }), p);
        FastShadow::draw (g, juce::DropShadow (Soft::light, 18, { -7, -7 }), p);
        g.setColour (Soft::bg); g.fillPath (p);
        const auto lc = logo.getCentre();
        g.setColour (Soft::accent);
        g.fillEllipse (lc.x - 6.5f, lc.y - 6.5f, 13.0f, 13.0f);
        for (int i = 0; i < 4; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::halfPi;
            g.drawLine (lc.x + std::cos (a) * 13.0f, lc.y + std::sin (a) * 13.0f, lc.x + std::cos (a) * 24.0f, lc.y + std::sin (a) * 24.0f, 3.0f);
        }
        g.setColour (Soft::ink);
        g.setFont (Soft::font (30.0f, true).withExtraKerningFactor (0.3f));
        g.drawText ("AXONE", juce::Rectangle<float> (400.0f, 44.0f).withCentre ({ c.x + 4.0f, c.y + 24.0f }), juce::Justification::centred, false);
        // barre : creux + remplissage
        auto bar = juce::Rectangle<float> (300.0f, 10.0f).withCentre ({ c.x, c.y + 74.0f });
        Soft::inset (g, bar, 5.0f, 2);
        if (shownProgress > 0.01f)
        {
            g.setColour (Soft::accent);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (10.0f, bar.getWidth() * shownProgress)), 5.0f);
        }
    }

private:
    struct Veil : public juce::Component
    {
        Veil() { setInterceptsMouseClicks (false, false); }
        float alpha = 1.0f;
        juce::Colour colour { Soft::bg };
        void paint (juce::Graphics& g) override { g.fillAll (colour.withAlpha (alpha)); }
    };
    struct Item { juce::Component::SafePointer<GpuModuleBase> m; std::unique_ptr<Veil> veil; bool heldBack = false; int baseFrames = 0; };
    std::vector<Item> items;

    static constexpr float kAway = 30000.0f;   // hors de la fenetre : la fenetre native GL ne se voit pas
    // page blanche seule, puis (0,25 s) les ecrans OpenGL se creent derriere, puis le fondu
    static constexpr double kAttachDelay = 250.0, kMinShow = 380.0, kSettle = 140.0, kFade = 320.0, kTimeout = 3000.0;

    // voile + decalage pour chaque ecran OpenGL pas encore pris en charge
    void cover()
    {
        if (! modules) return;
        for (auto* m : modules())
        {
            if (m == nullptr) continue;
            bool known = false;
            for (auto& it : items) if (it.m.getComponent() == m) known = true;
            if (known) continue;
            Item it;
            it.m = m;
            it.veil = std::make_unique<Veil>();
            // changement de taille : l'ecran garde son fond sombre et son cadre (voile SOUS le cadre)
            it.veil->colour = quick ? m->placeholderColour() : Soft::bg;
            m->addAndMakeVisible (*it.veil);
            it.veil->setBounds (m->getLocalBounds());
            if (quick) it.veil->toBack(); else it.veil->toFront (false);
            m->setLoadingHold (true, it.veil->colour);   // des la premiere image : cette couleur, rien d'autre
            // 1.1.34 : pas de fenetre OpenGL pendant l'ouverture de la fenetre (Windows les montre
            // sombres pendant son animation) : on ne les cree qu'une fois la page blanche affichee
            if (! attachReleased && ! quick) { m->setLoadDeferred (true); it.heldBack = true; }
            // et elles naissent HORS de la fenetre (a la creation, Windows peut y montrer ce qu'il y a
            // derriere) ; elles reviennent a leur place deja peintes de la couleur du fond
            if (! quick) m->setTransform (juce::AffineTransform::translation (kAway, 0.0f));   // taille : plus tard (apres les images)
            // pas de decalage : JUCE n'affiche la fenetre OpenGL qu'apres sa premiere image,
            // et cette image porte deja le voile (couleur du fond) -> rien ne se voit avant le fondu
            items.push_back (std::move (it));
        }
    }

    // 1.1.37 : changement de taille sans page blanche. Le synthe reste a l'ecran, fige en image
    // (ecrans OpenGL : fond et cadre, sans les traces) ; la fenetre change de taille dessous, les
    // ecrans se recreent a la bonne taille, l'image s'efface d'un coup (identique) et les traces
    // reviennent en douceur.
    void quickTick (double now)
    {
        if (phase == -1)
        {
            if (++ticks < 4) return;   // l'image figee est affichee (sous les ecrans OpenGL, identiques)
            for (auto& it : items)
                if (auto* m = it.m.getComponent()) { m->setLoadDeferred (true); it.heldBack = true; }
            phase = 0; stable = 0;
            lastScale = pixelScale ? pixelScale() : 1.0f;
            tPhase = now;
            if (auto f = onFrozen) f();   // la fenetre change de taille maintenant
            return;
        }
        if (phase == 0)
        {
            if (now - tPhase > 1500.0) lastScale = -1.0f;   // taille inchangee : on continue quand meme
            const float sc = pixelScale ? pixelScale() : 1.0f;
            if (std::abs (sc - lastScale) > 1.0e-4f) { lastScale = sc; stable = 0; return; }
            if (++stable < 3) return;   // la nouvelle taille est posee
            ui = buildFrozen (juce::jmax (0.25f, sc));
            repaint();
            attachReleased = true;
            for (auto& it : items)
                if (auto* m = it.m.getComponent())
                {
                    it.baseFrames = m->framesDrawn.load();
                    // recreees hors de la fenetre (rien ne se voit a leur creation), ramenees quand pretes
                    m->setTransform (juce::AffineTransform::translation (kAway, 0.0f));
                    if (it.heldBack) { m->setLoadDeferred (false); it.heldBack = false; }
                }
            phase = 10; tPhase = now;
        }
        else if (phase == 10)
        {
            int ready = 0, total = 0;
            for (auto& it : items)
                if (auto* m = it.m.getComponent())
                {
                    if (! m->isVisible() || m->isSuspendedNow()) continue;
                    ++total;
                    if (m->framesDrawn.load() >= it.baseFrames + 2) ++ready;
                }
            if (ready == total || now - tPhase > 1500.0)
            {
                for (auto& it : items) if (auto* m = it.m.getComponent()) bringBack (*m);   // fond + cadre seulement
                phase = 11; ticks = 0;
            }
        }
        else if (phase == 11)
        {
            if (++ticks < 4) return;   // les ecrans sont a leur place, identiques a l'image
            setVisible (false);
            for (auto& it : items) if (auto* m = it.m.getComponent()) m->setLoadingHold (false, it.veil != nullptr ? it.veil->colour : Soft::bg);
            phase = 12; tPhase = now;
        }
        else
        {
            const float p = (float) juce::jlimit (0.0, 1.0, (now - tPhase - 40.0) / 220.0);
            const float a = 1.0f - p * p * (3.0f - 2.0f * p);
            for (auto& it : items) if (it.veil != nullptr) { it.veil->alpha = a; it.veil->repaint(); }
            if (p >= 1.0f)
            {
                stopTimer();
                release();
                if (auto d = onDone) d();
            }
        }
    }

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (quick) { quickTick (now); return; }
        if (! isShowing()) return;   // l'hote n'a pas encore affiche la fenetre : on attend
        if (t0 <= 0.0) t0 = now;
        const double el = now - t0;
        if (phase == 0)
        {
            cover();   // un ecran apparu en route (module de Merlin)
            if (! attachReleased)
            {
                shownProgress += (0.3f * (float) (el / kAttachDelay) - shownProgress) * 0.25f;
                repaint();
                if (el < kAttachDelay) return;
                attachReleased = true;   // la fenetre est ouverte, la page blanche est la : on cree les ecrans
                for (auto& it : items) if (it.heldBack) if (auto* m = it.m.getComponent()) { m->setLoadDeferred (false); it.heldBack = false; }
            }
            int ready = 0, total = 0;
            for (auto& it : items)
                if (auto* m = it.m.getComponent())
                {
                    if (it.veil != nullptr) { it.veil->setBounds (m->getLocalBounds()); it.veil->toFront (false); }
                    if (! m->isVisible() || m->isSuspendedNow()) continue;   // cache par le navigateur, le PATCH... : on ne l'attend pas
                    ++total;
                    if (m->framesDrawn.load() >= 2) ++ready;
                }
            const float target = 0.3f + 0.25f * (float) juce::jmin (1.0, el / kMinShow) + 0.45f * (total > 0 ? (float) ready / (float) total : 1.0f);
            shownProgress += (target - shownProgress) * 0.25f;
            repaint();
            if ((ready == total && el >= kMinShow) || el >= kTimeout)
            {
                // tout est pret : les ecrans dessinent leur contenu, encore sous leur voile (couleur du fond)
                for (auto& it : items) if (auto* m = it.m.getComponent()) { bringBack (*m); m->setLoadingHold (false, Soft::bg); }
                shownProgress = 1.0f;
                repaint();
                phase = 1; tPhase = now;
            }
        }
        else if (phase == 1)
        {
            if (now - tPhase >= kSettle)
            {
                // deux images a la resolution reelle : le synthe (sans cet ecran) et l'ecran de chargement
                const float sc = pixelScale ? juce::jmax (0.25f, pixelScale()) : 1.0f;
                if (snapshot) ui = snapshot (sc);
                splashImg = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * sc)), juce::jmax (1, juce::roundToInt ((float) getHeight() * sc)), true);
                {
                    juce::Graphics ig (splashImg);
                    ig.addTransform (juce::AffineTransform::scale (sc));
                    paintSplash (ig);
                }
                mix = 0.0f; shownMix = -1.0f;
                phase = 2; tPhase = 0.0; ticks = 0;
                repaint();
            }
        }
        else
        {
            if (++ticks < 2) return;                 // laisse passer l'affichage de la premiere image
            if (tPhase <= 0.0) tPhase = now;
            const float p = (float) juce::jlimit (0.0, 1.0, (now - tPhase) / kFade);
            mix = p * p * (3.0f - 2.0f * p);
            repaint();
            if (p >= 1.0f && shownMix >= 1.0f)
            {
                stopTimer();
                release();
                setVisible (false);
                if (auto d = onDone) d();
            }
        }
    }

    // JUCE ne deplace la fenetre OpenGL que sur un vrai deplacement : on retire le
    // decalage puis on bouge le composant d'un pixel et retour
    static void bringBack (juce::Component& m)
    {
        if (m.getTransform().isIdentity()) return;
        m.setTransform ({});
        const auto b = m.getBounds();
        m.setBounds (b.translated (0, 1));
        m.setBounds (b);
    }

    void release()
    {
        for (auto& it : items)
            if (auto* m = it.m.getComponent())
            {
                bringBack (*m);
                m->setLoadingHold (false, Soft::bg);
                if (it.heldBack) m->setLoadDeferred (false);
                if (it.veil != nullptr) m->removeChildComponent (it.veil.get());
            }
        items.clear();
    }

    double t0 = 0.0, tPhase = 0.0;
    int phase = 0, ticks = 0, stable = 0;
    bool quick = false;
    float lastScale = -1.0f;
    bool attachReleased = false;
    float shownProgress = 0.0f, mix = 0.0f, shownMix = -1.0f;
    juce::Image ui, splashImg;
};
