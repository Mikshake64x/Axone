#pragma once
// Inclus par FxUi.h, dans le namespace FxUi (apres Graph).
//==============================================================================
// 1.1.70 : le graphe de chaque nouvelle pedale. Courbe de saturation, reponse en
// frequence, echos, ou schema du Splitter. EQ graphique : les curseurs sont ici.
//==============================================================================
class MoreGraph : public Graph
{
public:
    MoreGraph (AxoneProcessor& p, int id) : Graph (p), fxId (id), type (Fx::typeOf (id)) {}

    juce::String sig() override
    {
        const auto& d = Fx::moreDef (type);
        juce::String s;
        s << pv (proc, key ("mode")) << ";";
        for (int i = 0; i < d.nKnobs; ++i) s << pv (proc, key (d.knobs[i].key)) << ";";
        if (type == Fx::SPLIT) s << (juce::int64) proc.fx.orderPacked.load() << proc.fxShown.load();
        s << proc.fxVersion.load();
        return s;
    }
    bool animated() const override { return type == Fx::PHASER || type == Fx::FLANGER || type == Fx::DIMENSION || type == Fx::FILTER || type == Fx::CASSETTE; }

    void content (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        const auto col = colour (fxId);
        if (type == Fx::CONSOLE) consoleView (g, r, col);
        else if (type == Fx::CASSETTE) tape (g, r);
        else if (type == Fx::SAT || type == Fx::FUZZ) shaper (g, r, col);
        else if (type == Fx::GEQ) sliders (g, r, col);
        else if (type == Fx::WAH || type == Fx::FILTER || type == Fx::PHASER || type == Fx::FLANGER) response (g, r, col);
        else if (type == Fx::RACK || type == Fx::REVERSE) echoes (g, r, col);
        else if (type == Fx::DIMENSION) waves (g, r, col);
        else routing (g, r, col);
    }

    void mouseDown (const juce::MouseEvent& e) override { if (type == Fx::CONSOLE) { conDrag = faderAt (e.position); dragFader (e); } else dragBand (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (type == Fx::CONSOLE) dragFader (e); else dragBand (e); }
    void mouseUp (const juce::MouseEvent&) override { conDrag = -1; }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (type == Fx::CONSOLE)
        {
            if (const int f = faderAt (e.position); f >= 0) { setParam (proc, conFaders[(size_t) f].id, 0.0f); repaint(); }
            return;
        }
        if (type != Fx::GEQ) return;
        const int b = bandAt ((float) e.x);
        setParam (proc, key (Fx::moreDef (type).knobs[b].key), 0.0f);
        repaint();
    }

private:
    int fxId, type;
    juce::Rectangle<float> bandsArea;

    // 1.1.85 : la Console : un fader par entree (a gauche) et par sortie (a droite), de -inf a +12 dB
    struct ConFader { juce::Rectangle<float> track; juce::Rectangle<float> hit; juce::String id; };
    std::vector<ConFader> conFaders;
    int conDrag = -1;
    float cval (const juce::String& base) const { return pv (proc, Fx::pid (base, Fx::instOf (fxId))); }
    int faderAt (juce::Point<float> p) const { for (int i = 0; i < (int) conFaders.size(); ++i) if (conFaders[(size_t) i].hit.contains (p)) return i; return -1; }
    void dragFader (const juce::MouseEvent& e)
    {
        if (conDrag < 0 || conDrag >= (int) conFaders.size()) return;
        const auto& f = conFaders[(size_t) conDrag];
        float v = -60.0f + 72.0f * (f.track.getBottom() - e.position.y) / juce::jmax (1.0f, f.track.getHeight());
        v = juce::jlimit (-60.0f, 12.0f, v);
        if (std::abs (v) < 1.2f) v = 0.0f;
        if (v < -57.0f) v = -60.0f;
        setParam (proc, f.id, v);
        repaint();
    }
    void consoleView (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        conFaders.clear();
        const int cnt[2] { juce::jlimit (1, 8, juce::roundToInt (cval ("co_ni"))), juce::jlimit (1, 8, juce::roundToInt (cval ("co_no"))) };
        const float half = r.getWidth() * 0.5f;
        for (int side = 0; side < 2; ++side)
        {
            auto a = juce::Rectangle<float> (r.getX() + half * (float) side, r.getY(), half, r.getHeight()).reduced (14.0f, 6.0f);
            g.setColour (Soft::muted);
            g.setFont (Soft::font (11.5f, true));
            g.drawText (side == 0 ? TR (U8 ("ENTR\xc3\x89" "ES")) : TR ("SORTIES"), a.removeFromTop (16.0f).toNearestInt(), juce::Justification::centred);
            const float cw = juce::jmin (64.0f, a.getWidth() / (float) cnt[side]);
            const float x0 = a.getCentreX() - cw * (float) cnt[side] * 0.5f;
            const float top = a.getY() + 10.0f, bottom = a.getBottom() - 34.0f;
            for (int i = 0; i < cnt[side]; ++i)
            {
                const juce::String id = Fx::pid (juce::String (side == 0 ? "co_i" : "co_o") + juce::String (i + 1), Fx::instOf (fxId));
                const float v = pv (proc, id), cx = x0 + cw * ((float) i + 0.5f);
                const float t = juce::jlimit (0.0f, 1.0f, (v + 60.0f) / 72.0f), y = bottom - t * (bottom - top);
                const juce::Rectangle<float> tr (cx - 3.0f, top, 6.0f, bottom - top);
                conFaders.push_back ({ tr, juce::Rectangle<float> (cx - cw * 0.5f, top - 8.0f, cw, bottom - top + 16.0f), id });
                Soft::inset (g, tr, 3.0f, 2);
                g.setColour (col.withAlpha (v <= -59.5f ? 0.0f : 0.9f));
                g.fillRoundedRectangle (cx - 2.0f, y, 4.0f, bottom - y, 2.0f);
                const float zeroY = bottom - (60.0f / 72.0f) * (bottom - top);   // repere du 0 dB
                g.setColour (Soft::muted.withAlpha (0.6f));
                g.drawLine (cx - 9.0f, zeroY, cx + 9.0f, zeroY, 1.0f);
                juce::Path h; h.addRoundedRectangle (cx - 12.0f, y - 6.0f, 24.0f, 12.0f, 4.0f);
                g.setColour (Soft::bg); g.fillPath (h);
                g.setColour (conDrag >= 0 && conFaders.size() - 1 == (size_t) conDrag ? col : Soft::muted); g.strokePath (h, juce::PathStrokeType (1.6f));
                g.setColour (Soft::ink);
                g.setFont (Soft::font (12.0f, true));
                g.drawText ((side == 0 ? "E" : "S") + juce::String (i + 1), (int) (cx - cw * 0.5f), (int) bottom + 6, (int) cw, 14, juce::Justification::centred);
                g.setColour (Soft::muted);
                g.setFont (Soft::mono (11.0f));
                g.drawText (v <= -59.5f ? juce::String (U8 ("\xe2\x88\x92\xe2\x88\x9e")) : juce::String (v, 1), (int) (cx - cw * 0.5f), (int) bottom + 19, (int) cw, 14, juce::Justification::centred);
            }
        }
    }

    // 1.1.85 : la cassette. Les deux bobines tournent quand l'effet est actif (une vitesse de cassette).
    void tape (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const bool on = pv (proc, Fx::pid ("ca_on", Fx::instOf (fxId))) > 0.5f;
        const float s = juce::jmin (r.getWidth() / 440.0f, r.getHeight() / 250.0f);
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (s).translated (r.getCentreX() - 220.0f * s, r.getCentreY() - 125.0f * s));
        g.setOpacity (on ? 1.0f : 0.55f);
        auto fill = [&] (juce::uint32 c) { g.setColour (juce::Colour (c)); };
        fill (0xff2a2f39); g.fillRoundedRectangle (10.0f, 10.0f, 420.0f, 230.0f, 16.0f);
        fill (0xff3a414e); g.drawRoundedRectangle (10.0f, 10.0f, 420.0f, 230.0f, 16.0f, 2.0f);
        fill (0xff181b21);
        for (auto p : { juce::Point<float> (28, 28), { 412, 28 }, { 28, 222 }, { 412, 222 } }) g.fillEllipse (p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f);
        fill (0xffd8cdb4); g.fillRoundedRectangle (40.0f, 26.0f, 360.0f, 92.0f, 8.0f);
        g.setColour (colour (fxId)); g.fillRoundedRectangle (40.0f, 26.0f, 360.0f, 22.0f, 8.0f);
        fill (0xff412402); g.setFont (Soft::font (12.0f, true));
        g.drawText (TR (U8 ("AXONE \xc2\xb7 ANALOGIQUE")), 54, 28, 240, 18, juce::Justification::centredLeft);
        fill (0xff8a7f66); for (float y : { 68.0f, 86.0f, 104.0f }) g.drawLine (54.0f, y, 386.0f, y, 1.0f);
        fill (0xff181b21); g.fillRoundedRectangle (92.0f, 78.0f, 256.0f, 90.0f, 45.0f);
        fill (0xff3a414e); g.drawRoundedRectangle (92.0f, 78.0f, 256.0f, 90.0f, 45.0f, 2.0f);
        const float angle = on ? (float) (now() * juce::MathConstants<double>::twoPi / 2.6) : 0.0f;
        const juce::Point<float> cl (150.0f, 123.0f), cr (290.0f, 123.0f);
        fill (0xff3b2f2a); g.fillEllipse (cl.x - 38.0f, cl.y - 38.0f, 76.0f, 76.0f); g.fillEllipse (cr.x - 26.0f, cr.y - 26.0f, 52.0f, 52.0f);
        // la bande part du bord de chaque bobine (tangente), descend vers les rouleaux puis passe devant la tete
        g.setColour (juce::Colour (0xff3b2f2a)); const float tw = 2.5f;
        g.drawLine (112.2f, 126.4f, 111.0f, 213.0f, tw); g.drawLine (120.0f, 205.0f, 326.0f, 205.0f, tw); g.drawLine (315.9f, 120.2f, 335.0f, 213.0f, tw);
        for (auto c : { cl, cr })
        {
            juce::Graphics::ScopedSaveState rs (g);
            g.addTransform (juce::AffineTransform::rotation (angle, c.x, c.y));
            fill (0xffd8cdb4); g.fillEllipse (c.x - 19.0f, c.y - 19.0f, 38.0f, 38.0f);
            fill (0xff181b21);
            g.fillRoundedRectangle (c.x - 4.0f, c.y - 17.0f, 8.0f, 10.0f, 2.0f); g.fillRoundedRectangle (c.x - 4.0f, c.y + 7.0f, 8.0f, 10.0f, 2.0f);
            g.fillRoundedRectangle (c.x - 17.0f, c.y - 4.0f, 10.0f, 8.0f, 2.0f); g.fillRoundedRectangle (c.x + 7.0f, c.y - 4.0f, 10.0f, 8.0f, 2.0f);
            fill (0xff2a2f39); g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
        }
        juce::Path head; head.addQuadrilateral (60.0f, 240.0f, 84.0f, 196.0f, 356.0f, 196.0f, 380.0f, 240.0f);
        fill (0xff232831); g.fillPath (head); fill (0xff3a414e); g.strokePath (head, juce::PathStrokeType (2.0f));
        fill (0xff181b21); g.fillRoundedRectangle (196.0f, 198.0f, 48.0f, 14.0f, 3.0f);
        for (float x : { 120.0f, 326.0f }) { fill (0xff181b21); g.fillEllipse (x - 9.0f, 205.0f, 18.0f, 18.0f); fill (0xff3a414e); g.drawEllipse (x - 9.0f, 205.0f, 18.0f, 18.0f, 2.0f); }
    }

    juce::String key (const char* k) const { return juce::String (Fx::moreDef (type).prefix) + "_" + k; }
    float val (const char* k) const { return pv (proc, key (k)); }
    int mode() const { return juce::roundToInt (val ("mode")); }
    static double now() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    int bandAt (float x) const { return juce::jlimit (0, 9, (int) ((x - bandsArea.getX()) / juce::jmax (1.0f, bandsArea.getWidth() / 10.0f))); }
    void dragBand (const juce::MouseEvent& e)
    {
        if (type != Fx::GEQ || bandsArea.isEmpty()) return;
        const float v = juce::jlimit (-12.0f, 12.0f, 12.0f - 24.0f * ((float) e.y - bandsArea.getY()) / bandsArea.getHeight());
        setParam (proc, key (Fx::moreDef (type).knobs[bandAt ((float) e.x)].key), std::abs (v) < 0.35f ? 0.0f : v);
        repaint();
    }

    void sliders (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        r.removeFromLeft (30.0f);
        auto names = r.removeFromBottom (22.0f);
        auto values = r.removeFromTop (22.0f);
        bandsArea = r;
        const float w = r.getWidth() / 10.0f;
        for (int db : { 12, 6, 0, -6, -12 })
        {
            const float y = r.getCentreY() - (float) db / 24.0f * r.getHeight();
            g.setColour (Soft::track.withAlpha (db == 0 ? 0.9f : 0.35f));
            g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
            gridText (g, (db > 0 ? "+" : "") + juce::String (db), { r.getX() - 34.0f, y - 7.0f, 30.0f, 14.0f }, juce::Justification::centredRight);
        }
        const auto& d = Fx::moreDef (type);
        juce::Path curve;
        for (int b = 0; b < 10; ++b)
        {
            const float v = val (d.knobs[b].key), x = r.getX() + w * ((float) b + 0.5f);
            const float y = r.getCentreY() - v / 24.0f * r.getHeight();
            g.setColour (Soft::track);
            g.fillRoundedRectangle (x - 3.0f, r.getY(), 6.0f, r.getHeight(), 3.0f);
            g.setColour (col);
            g.fillRoundedRectangle (x - 3.0f, juce::jmin (y, r.getCentreY()), 6.0f, std::abs (y - r.getCentreY()) + 1.0f, 3.0f);
            g.fillRoundedRectangle (x - 17.0f, y - 7.0f, 34.0f, 14.0f, 5.0f);
            g.setColour (Soft::bg);
            g.fillRect (x - 11.0f, y - 1.0f, 22.0f, 2.0f);
            gridText (g, juce::String (v, 1).replaceCharacter ('.', ','), { x - w * 0.5f, values.getY(), w, 16.0f }, juce::Justification::centred);
            gridText (g, TR (juce::String::fromUTF8 (d.knobs[b].label)), { x - w * 0.5f, names.getY() + 4.0f, w, 16.0f }, juce::Justification::centred);
            if (b == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
        }
        g.setColour (col.withAlpha (0.45f));
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
    }

    void shaper (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        const int m = mode();
        const bool fuzz = type == Fx::FUZZ;
        const float gain = fuzz ? Fx::More::db (18.0f + 34.0f * val ("fuzz")) * 0.12f : Fx::More::db (val ("drive"));
        auto shape = [&] (float x)
        {
            if (fuzz)
            {
                const float in = m == 2 ? std::abs (x) * 1.6f - 0.5f : x;
                const float y = m == 1 ? std::tanh (in * gain * 0.55f + 0.6f) - 0.537f : std::tanh (in * gain);
                return std::tanh (y * 3.0f);
            }
            return m == 1 ? (std::tanh (x * gain + 0.35f) - 0.3364f) * 0.9f : std::tanh (x * gain * (m == 2 ? 0.8f : 1.0f));
        };
        auto sq = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() * 0.4f));
        r.removeFromLeft (24.0f);
        g.setColour (Soft::track.withAlpha (0.6f));
        g.drawHorizontalLine ((int) sq.getCentreY(), sq.getX(), sq.getRight());
        g.drawVerticalLine ((int) sq.getCentreX(), sq.getY(), sq.getBottom());
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        juce::Path curve, dry, wet;
        for (int i = 0; i <= 160; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 160.0f;
            const float px = sq.getX() + (x + 1.0f) * 0.5f * sq.getWidth(), py = sq.getCentreY() - shape (x) / 1.25f * sq.getHeight() * 0.5f;
            if (i == 0) curve.startNewSubPath (px, py); else curve.lineTo (px, py);
        }
        for (int i = 0; i <= 300; ++i)
        {
            const float t = (float) i / 300.0f, x = 0.7f * std::sin (t * juce::MathConstants<float>::twoPi * 2.0f);
            const float px = r.getX() + t * r.getWidth(), h = r.getHeight() * 0.42f;
            if (i == 0) { dry.startNewSubPath (px, r.getCentreY() - x * h); wet.startNewSubPath (px, r.getCentreY() - shape (x) * h); }
            else { dry.lineTo (px, r.getCentreY() - x * h); wet.lineTo (px, r.getCentreY() - shape (x) * h); }
        }
        g.setColour (Soft::muted.withAlpha (0.6f));
        g.strokePath (dry, juce::PathStrokeType (1.2f));
        g.setColour (col);
        g.strokePath (curve, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
        g.strokePath (wet, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }

    void response (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        using C = std::complex<double>;
        const int m = mode();
        const double rate = type == Fx::WAH ? 0.0 : (double) val ("rate");
        const double lfo = std::sin (now() * juce::MathConstants<double>::twoPi * juce::jmin (rate, 6.0));
        auto toX = [&] (double f) { return r.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * r.getWidth(); };
        auto toY = [&] (double db) { return r.getY() + (float) ((18.0 - juce::jlimit (-36.0, 18.0, db)) / 54.0) * r.getHeight(); };
        for (double f : { 100.0, 1000.0, 10000.0 })
        {
            g.setColour (Soft::track.withAlpha (0.5f));
            g.drawVerticalLine ((int) toX (f), r.getY(), r.getBottom());
            gridText (g, f < 1000 ? "100" : f < 10000 ? "1k" : "10k", { toX (f) + 4.0f, r.getBottom() - 14.0f, 34.0f, 14.0f }, juce::Justification::centredLeft);
        }
        g.setColour (Soft::track);
        g.drawHorizontalLine ((int) toY (0.0), r.getX(), r.getRight());
        auto second = [] (double f, double f0, double q, int kind)   // passe-bas, haut, bande, coupe-bande
        {
            const C s (0.0, f / f0), den = s * s + s / q + 1.0;
            return kind == 0 ? C (1.0) / den : kind == 1 ? s * s / den : kind == 2 ? (s / q) / den : (s * s + 1.0) / den;
        };
        juce::Path p;
        for (int i = 0; i <= 480; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, (double) i / 480.0), w = juce::MathConstants<double>::twoPi * f;
            C h (1.0);
            if (type == Fx::WAH)
            {
                const double res = val ("res"), f0 = 350.0 * std::pow (8.0, (double) val ("pos")), q = 2.0 + 10.0 * res;
                h = second (f, f0, q, 2) * (1.9 + 2.1 * res) * 1.6 + second (f, f0, q, 0) * 0.12;
                h = 1.0 + (h - 1.0) * (double) val ("mix");
            }
            else if (type == Fx::FILTER)
            {
                const double res = val ("res"), f0 = juce::jlimit (20.0, 20000.0, (double) val ("cut") * std::pow (2.0, 3.0 * val ("depth") * lfo)), q = 0.6 + 14.0 * res * res;
                if (m == 4)
                {
                    const C z = std::exp (C (0.0, -w / juce::jmax (25.0, f0)));
                    h = (1.0 + z / (1.0 - 0.92 * res * z)) * 0.6 * (1.0 - 0.35 * res);
                }
                else h = second (f, f0, q, m) * (m < 2 ? 1.0 / (1.0 + res * res * 1.6) : 1.0);
                h = 1.0 + (h - 1.0) * (double) val ("mix");
            }
            else if (type == Fx::PHASER)
            {
                const double f0 = juce::jlimit (20.0, 20000.0, (double) val ("freq") * std::pow (2.0, 2.0 * val ("depth") * lfo)), fb = val ("fb");
                C ap = (C (1.0) - C (0.0, f / f0)) / (C (1.0) + C (0.0, f / f0));
                C a (1.0);
                for (int s = 0; s < 4 * (m + 1); ++s) a *= ap;
                const C wet = a / (1.0 - fb * a * std::exp (C (0.0, -w / 48000.0))) * (1.0 - 0.35 * fb);
                h = 1.0 + (wet - 1.0) * (double) val ("mix");
            }
            else
            {
                const double ms = juce::jmax (0.05, (double) val ("delay") * (1.0 + 0.92 * val ("depth") * lfo)), fb = val ("fb");
                const double sign = m == 1 ? -1.0 : 1.0;
                const C z = std::exp (C (0.0, -w * ms * 0.001));
                const C y = sign * z / (1.0 - sign * fb * z);
                const C wet = (1.0 + y) * (1.0 - 0.3 * fb) * 0.75;
                h = 1.0 + (wet - 1.0) * (double) val ("mix");
            }
            const float y = toY (20.0 * std::log10 (std::abs (h) + 1.0e-6));
            if (i == 0) p.startNewSubPath (toX (f), y); else p.lineTo (toX (f), y);
        }
        juce::Path fill (p);
        fill.lineTo (r.getRight(), r.getBottom()); fill.lineTo (r.getX(), r.getBottom()); fill.closeSubPath();
        g.setColour (col.withAlpha (0.12f)); g.fillPath (fill);
        g.setColour (col); g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));
    }

    void echoes (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        const bool rack = type == Fx::RACK;
        const float span = rack ? 3000.0f : 6000.0f, mid = r.getCentreY(), h = r.getHeight() * 0.42f;
        g.setColour (Soft::track);
        g.drawHorizontalLine ((int) mid, r.getX(), r.getRight());
        for (int s = 0; s <= 6; ++s)
        {
            const float t = span * (float) s / 6.0f;
            gridText (g, juce::String (t / 1000.0f, 1).replaceCharacter ('.', ',') + " s", { r.getX() + t / span * (r.getWidth() - 40.0f), r.getBottom() - 12.0f, 40.0f, 12.0f }, juce::Justification::centredLeft);
        }
        const float fb = val ("fb"), mix = val ("mix");
        if (rack)
        {
            const int m = mode();
            for (int c = 0; c < 2; ++c)
            {
                const float time = c == 0 ? val ("t1") : (m == 2 ? val ("t1") + val ("t2") : val ("t2"));
                float level = juce::jmax (0.08f, mix);
                for (float t = time; t < span && level > 0.01f; t += time, level *= juce::jmax (0.02f, fb))
                {
                    const float x = r.getX() + t / span * r.getWidth(), len = h * juce::jmin (1.0f, level * 2.0f);
                    g.setColour (c == 0 ? col : col.withAlpha (0.55f));
                    g.fillRoundedRectangle (x - 2.5f, c == 0 ? mid - len : mid, 5.0f, len, 2.0f);
                }
            }
            return;
        }
        const float time = juce::jmax (50.0f, val ("time"));
        float level = juce::jmax (0.15f, mix);
        for (float t = 0.0f; t + time <= span && level > 0.02f; t += time, level *= juce::jmax (0.02f, fb))
        {
            const float x0 = r.getX() + t / span * r.getWidth(), x1 = r.getX() + (t + time) / span * r.getWidth();
            const float len = h * juce::jmin (1.0f, level * 1.6f);
            juce::Path tri;   // un son a l'envers : il enfle puis coupe
            tri.addTriangle (x0 + 2.0f, mid, x1 - 3.0f, mid - len, x1 - 3.0f, mid + len);
            g.setColour (col.withAlpha (0.85f)); g.fillPath (tri);
        }
    }

    void waves (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        const int m = juce::jlimit (0, 3, mode());
        const double rate = Fx::DimensionFx::rateOf (m), depth = Fx::DimensionFx::depthOf (m) / 2.8;
        g.setColour (Soft::track);
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        for (int c = 0; c < 2; ++c)
        {
            juce::Path p;
            for (int i = 0; i <= 240; ++i)
            {
                const double t = (double) i / 240.0 * 6.0 + now(), ph = t * rate - std::floor (t * rate);
                const double tri = (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph) * (c == 0 ? 1.0 : -1.0);
                const float x = r.getX() + (float) i / 240.0f * r.getWidth(), y = r.getCentreY() - (float) (tri * depth) * r.getHeight() * 0.4f;
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (c == 0 ? col : col.withAlpha (0.5f));
            g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));
        }
        gridText (g, TR (U8 ("les deux c\xc3\xb4t\xc3\xa9s bougent en sens contraire")), r.removeFromTop (14.0f), juce::Justification::centredLeft);
    }

    // qui est dans la voie A, qui dans la voie B
    void routing (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        const bool ms = mode() == 1;
        const int shown = juce::jlimit (0, (int) Fx::kSlots, proc.fxShown.load());
        int slot = 0;
        for (int s = 0; s < shown; ++s) if (proc.fxAt (s) == fxId) slot = s;
        const int na = juce::roundToInt (val ("na")), nb = juce::roundToInt (val ("nb"));
        juce::StringArray lane[2], after;
        int j = slot + 1;
        for (int c = 0; c < na && j < shown; ++c, ++j) lane[0].add (shortName (proc.fxAt (j)));
        for (int c = 0; c < nb && j < shown; ++c, ++j) lane[1].add (shortName (proc.fxAt (j)));
        for (; j < shown; ++j) after.add (shortName (proc.fxAt (j)));
        auto hint = r.removeFromBottom (18.0f);
        const float yA = r.getY() + r.getHeight() * 0.28f, yB = r.getY() + r.getHeight() * 0.72f, yM = r.getCentreY();
        const float x0 = r.getX(), x1 = r.getX() + 70.0f, x2 = r.getRight() - 150.0f, x3 = r.getRight() - 80.0f;
        g.setColour (col);
        for (float y : { yA, yB })
        {
            juce::Path p;
            p.startNewSubPath (x0 + 50.0f, yM); p.cubicTo (x1 - 5.0f, yM, x1 - 5.0f, y, x1 + 20.0f, y);
            p.lineTo (x2, y); p.cubicTo (x2 + 35.0f, y, x2 + 35.0f, yM, x3, yM);
            g.strokePath (p, juce::PathStrokeType (2.0f));
        }
        auto chip = [&] (juce::Rectangle<float> c, const juce::String& t, bool strong)
        {
            g.setColour (Soft::bg); g.fillRoundedRectangle (c, 8.0f);
            g.setColour (strong ? col : Soft::track); g.drawRoundedRectangle (c, 8.0f, 1.6f);
            g.setColour (Soft::ink); g.setFont (Soft::font (11.5f, true));
            g.drawFittedText (t, c.toNearestInt().reduced (3, 0), juce::Justification::centred, 1, 0.65f);
        };
        chip ({ x0, yM - 13.0f, 56.0f, 26.0f }, TR (U8 ("ENTR\xc3\x89" "E")), true);
        for (int v = 0; v < 2; ++v)
        {
            const float y = v == 0 ? yA : yB;
            chip ({ x1 + 24.0f, y - 12.0f, 66.0f, 24.0f }, ms ? (v == 0 ? "CENTRE" : TR (U8 ("C\xc3\x94T\xc3\x89S"))) : (v == 0 ? juce::String (TR ("VOIE A")) : juce::String (TR ("VOIE B"))), true);
            const float room = x2 - (x1 + 104.0f), w = juce::jmin (84.0f, room / (float) juce::jmax (1, lane[v].size()) - 6.0f);
            for (int i = 0; i < lane[v].size(); ++i)
                chip ({ x1 + 104.0f + (float) i * (w + 6.0f), y - 12.0f, w, 24.0f }, lane[v][i], false);
            if (lane[v].isEmpty()) chip ({ x1 + 104.0f, y - 12.0f, 90.0f, 24.0f }, TR ("son direct"), false);
        }
        chip ({ x3, yM - 13.0f, 80.0f, 26.0f }, after.isEmpty() ? juce::String (TR ("SORTIE")) : TR ("puis ") + after[0], true);
        gridText (g, TR (U8 ("Apr\xc3\xa8s le Splitter : la voie A, puis la voie B.")), hint, juce::Justification::centred);
    }
};
