#include "SynthEngine.h"
#include "AnalogFilters.h"
#if JUCE_INTEL
 #include <immintrin.h>
#endif

//==============================================================================
void SynthEngine::Env::set (float aMs, float dMs, float s, float rMs, double rate) noexcept
{
    aInc  = aMs < 0.3f ? 1.0f : (float) (1.0 / (aMs * 0.001 * rate));
    dCoef = (float) std::exp (-4.6 / (juce::jmax (1.0f, dMs) * 0.001 * rate));
    rCoef = (float) std::exp (-6.9 / (juce::jmax (1.0f, rMs) * 0.001 * rate));
    sLvl  = s;
}

float SynthEngine::Env::next() noexcept
{
    switch (st)
    {
        case Att: v += aInc; if (v >= 1.0f) { v = 1.0f; st = Dec; } break;
        case Dec: v = sLvl + (v - sLvl) * dCoef; if (std::abs (v - sLvl) < 1.0e-4f) { v = sLvl; st = Sus; } break;
        case Sus: v = sLvl; break;
        case Rel: v *= rCoef; if (v < 1.0e-5f) { v = 0.0f; st = Idle; } break;
        case Idle: default: break;
    }
    return v;
}

//==============================================================================
SynthEngine::SynthEngine (juce::AudioProcessorValueTreeState& s) : apvts (s)
{
    auto raw = [this] (const juce::String& id) { auto* p = apvts.getRawParameterValue (id); jassert (p != nullptr); return p; };
    oscOn[0] = raw ("o1_on");
    oscOn[1] = raw ("o2_on");
    nOn = raw ("n_on");
    uMono = raw ("u_mono");
    gLegato = raw ("g_legato");
    uRetrig = raw ("u_retrig");
    monoP = raw ("mono");
    gOn = raw ("g_on");
    gTime = raw ("g_time");
    sOn = raw ("s_on");
    sShape = raw ("s_shape");
    sOct = raw ("s_oct");
    uOn = raw ("u_on");
    uOsc[0] = raw ("u_o1");
    uOsc[1] = raw ("u_o2");
    fRoute = raw ("f_route");
    bendRange = raw ("bendrange");
    fOnP[0] = raw ("f_on");   fTypeP[0] = raw ("f_type");
    fOnP[1] = raw ("f2_on");  fTypeP[1] = raw ("f2_type");
    for (int l = 0; l < Params::kNumLfos; ++l)
    {
        const juce::String p = "l" + juce::String (l + 1) + "_";
        lfoSync[l] = raw (p + "sync");
        lfoDiv[l] = raw (p + "div");
        lfoShape[l] = raw (p + "shape");
        lfoRetrig[l] = raw (p + "retrig");
        lfoOn[l] = raw (p + "on");
    }
    for (int m = 0; m < Params::kNumMacros; ++m) macro[m] = raw ("m" + juce::String (m + 1));

    for (auto& id : Params::modTargets()) targets.push_back (apvts.getParameter (id));
    numTargets = juce::jmin ((int) targets.size(), kMaxTargets);
    jassert ((int) targets.size() <= kMaxTargets);

    auto T = [] (const juce::String& id) { const int i = Params::modTargetIndex (id); jassert (i >= 0); return i; };
    for (int o = 0; o < 2; ++o)
    {
        const juce::String p = "o" + juce::String (o + 1) + "_";
        tg.pos[o] = T (p + "pos"); tg.pos2[o] = T (p + "pos2"); tg.morph[o] = T (p + "morph"); tg.bend[o] = T (p + "bend"); tg.phase[o] = T (p + "phase"); tg.level[o] = T (p + "level");
        tg.oct[o] = T (p + "oct"); tg.semi[o] = T (p + "semi"); tg.fine[o] = T (p + "fine");
        tg.pan[o] = T (p + "pan"); tg.send1[o] = T (p + "f1"); tg.send2[o] = T (p + "f2"); tg.sendOut[o] = T (p + "out");
        for (int i = 0; i < Params::kTableParams; ++i)
        {
            tg.t1[o][i] = T (p + Params::tableParam (i));
            tg.t2[o][i] = T (p + Params::tableParam (i) + "2");
        }
        linkOn[o] = raw (p + "link");
        lkMask[o] = raw (p + "lkmask");
    }
    tg.nLevel = T ("n_level"); tg.nColor = T ("n_color"); tg.nWidth = T ("n_width");
    tg.uVoices = T ("u_voices"); tg.uDetune = T ("u_detune"); tg.uWidth = T ("u_width"); tg.uCut = T ("u_cut");
    tg.uMix = T ("u_mix"); tg.uPhase = T ("u_phase");
    tg.sLevel = T ("s_level"); tg.sPan = T ("s_pan"); tg.sSend1 = T ("s_f1"); tg.sSend2 = T ("s_f2");
    tg.nSend1 = T ("n_f1"); tg.nSend2 = T ("n_f2");
    tg.sOut = T ("s_out"); tg.nOut = T ("n_out"); tg.f1Out = T ("f1_out"); tg.f2Out = T ("f2_out"); tg.f1f2 = T ("f1_f2"); tg.f2f1 = T ("f2_f1");
    for (int f = 0; f < 2; ++f)
    {
        const juce::String p = f == 0 ? "f_" : "f2_";
        tg.fCut[f] = T (p + "cut"); tg.fRes[f] = T (p + "res"); tg.fDrive[f] = T (p + "drive"); tg.fKey[f] = T (p + "key"); tg.fVowel[f] = T (p + "vowel");
    }
    const char* ek[] { "a", "d", "s", "r" };
    for (int e = 0; e < Params::kNumEnvs; ++e)
        for (int k = 0; k < 4; ++k) tg.env[e][k] = T ("e" + juce::String (e + 1) + "_" + ek[k]);
    for (int l = 0; l < Params::kNumLfos; ++l)
    {
        const juce::String p = "l" + juce::String (l + 1) + "_";
        tg.lfoRate[l] = T (p + "rate"); tg.lfoDepth[l] = T (p + "depth"); tg.lfoPhase[l] = T (p + "phase"); tg.lfoSmooth[l] = T (p + "smooth");
        tg.lfoDivT[l] = T (p + "div");
        tg.lfoDrift[l] = T (p + "drift");
    }
    tg.master = T ("master");
    tg.pitch = T ("pitch");
}

void SynthEngine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax (kChunk, maxBlock), 2 };
    lpMono.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    hpWide.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);   // aigus = signal - ses graves (voir render)
    lpMono.prepare (spec);
    hpWide.prepare (spec);
    monoMix = -1.0f;
    cutSmoothed = 120.0f;
    lpMono.setCutoffFrequency (cutSmoothed);
    hpWide.setCutoffFrequency (cutSmoothed);
    monoBus.allocate (kChunk, true);
    tapL.assign ((size_t) juce::jmax (kChunk, maxBlock) * 2, 0.0f);
    tapR.assign ((size_t) juce::jmax (kChunk, maxBlock) * 2, 0.0f);
    wideL.allocate (kChunk, true);
    wideR.allocate (kChunk, true);
    monoRSize = juce::jmax (8192, maxBlock * 2);
    monoR.allocate ((size_t) monoRSize, true);
    extraBus.allocate ((size_t) kMaxBus * 2 * kChunk, true);
    busCap = monoRSize;
    busStore.assign ((size_t) kMaxBus * 2 * (size_t) busCap, 0.0f);
    for (int b = 0; b < kMaxBus; ++b) { busOutL[b] = busStore.data() + (size_t) b * 2 * (size_t) busCap; busOutR[b] = busOutL[b] + busCap; }
    allNotesOff();
    for (auto& v : voices) { for (auto& e : v.env) e = {}; v.note = -1; v.gate = false; }
}

void SynthEngine::panic() noexcept
{
    lpMono.reset(); hpWide.reset();
    masterPrev = 0.5f; monoMix = -1.0f; wheelSemis = 0.0f;
    sustainPedal = false; monoCount = 0; lastVoice = nullptr;
    for (auto& v : voices) v = Voice();
    for (auto& l : lfos) l = Lfo();
}

void SynthEngine::allNotesOff()
{
    for (auto& v : voices) { v.gate = false; v.sustained = false; for (auto& e : v.env) e.noteOff(); }
    sustainPedal = false;
    monoCount = 0;
}

float SynthEngine::modNorm (int t, const float* mods) const noexcept
{
    const float v = juce::jlimit (0.0f, 1.0f, targets[(size_t) t]->getValue() + mods[t]);
    return targets[(size_t) t]->convertFrom0to1 (v);
}

float SynthEngine::previewTable (int o, int item, int tab) const noexcept
{
    float mods[kMaxTargets];
    sumMods (mods, nullptr);
    return tableValue (o, item, tab, mods);
}

float SynthEngine::sourceValue (int src, const Voice* v) const noexcept
{
    if (src < srcLfo0)
    {
        const Voice* vv = v != nullptr ? v : lastVoice;
        return vv != nullptr ? vv->env[src].v : 0.0f;
    }
    if (src < srcMacro0) return lfos[(size_t) (src - srcLfo0)].out;
    return macro[src - srcMacro0]->load (std::memory_order_relaxed);
}

float SynthEngine::previewValue (int target) const noexcept
{
    float mods[kMaxTargets];
    sumMods (mods, nullptr);
    return modNorm (target, mods);
}

float SynthEngine::previewSlot (int slot) const noexcept
{
    if (slot < 0 || slot >= (int) slots.size()) return 0.0f;
    const auto& s = slots[(size_t) slot];
    const int src = s.src.load (std::memory_order_relaxed), t = s.target.load (std::memory_order_relaxed);
    if (t < 0 || t >= numTargets) return 0.0f;
    float c = 0.0f;
    if (src >= 0 && src < Params::kNumSources)
    {
        // meme calcul que sumMods, pour cette seule assignation
        const bool bip = s.bip.load (std::memory_order_relaxed);
        float x = sourceValue (src, nullptr);
        const bool lfo = src >= srcLfo0 && src < srcMacro0;
        if (lfo && ! bip) x = (x + 1.0f) * 0.5f;
        else if (! lfo && bip) x = x * 2.0f - 1.0f;
        c = s.amt.load (std::memory_order_relaxed) * x;
        const float fade = s.fade.load (std::memory_order_relaxed);
        if (fade < 1.0f) c *= fade;
    }
    return targets[(size_t) t]->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, targets[(size_t) t]->getValue() + c));
}

// 1.1.82 : fil audio : un cable neuf monte en 6 ms, un cable retire (fantome) descend en 6 ms
void SynthEngine::tickModFades (int n) noexcept
{
    const float step = (float) ((double) n / (0.006 * sr));
    for (auto& s : slots)
    {
        const float f = s.fade.load (std::memory_order_relaxed);
        if (f < 1.0f && s.src.load (std::memory_order_relaxed) >= 0) s.fade.store (juce::jmin (1.0f, f + step), std::memory_order_relaxed);
    }
    for (int k = ghostFifo.getNumReady(); k > 0; --k)
    {
        int a, b, c, d;
        ghostFifo.prepareToRead (1, a, b, c, d);
        if (b > 0)
        {
            const Ghost g = ghostQ[(size_t) a];
            ghostFifo.finishedRead (1);
            for (auto& gh : ghosts) if (gh.src < 0) { gh = g; break; }
        }
    }
    for (auto& gh : ghosts)
        if (gh.src >= 0) { gh.fade -= step; if (gh.fade <= 0.0f) gh.src = -1; }
}

void SynthEngine::sumMods (float* mods, const Voice* v, bool withGhosts) const noexcept
{
    std::fill (mods, mods + numTargets, 0.0f);
    const int nGhost = withGhosts ? (int) ghosts.size() : 0;
    for (int si = 0; si < (int) slots.size() + nGhost; ++si)
    {
        int src, t; float a, fade; bool bip;
        if (si < (int) slots.size())
        {
            auto& s = slots[(size_t) si];
            src = s.src.load (std::memory_order_relaxed);
            t = s.target.load (std::memory_order_relaxed);
            bip = s.bip.load (std::memory_order_relaxed);
            a = s.amt.load (std::memory_order_relaxed);
            fade = s.fade.load (std::memory_order_relaxed);
        }
        else
        {
            const auto& gh = ghosts[(size_t) (si - (int) slots.size())];
            src = gh.src; t = gh.target; bip = gh.bip; a = gh.amt; fade = gh.fade;
        }
        if (src < 0 || src >= Params::kNumSources || t < 0 || t >= numTargets) continue;
        float x = sourceValue (src, v);
        const bool lfo = src >= srcLfo0 && src < srcMacro0;
        if (lfo && ! bip) x = (x + 1.0f) * 0.5f;        // LFO unipolaire : 0..1
        else if (! lfo && bip) x = x * 2.0f - 1.0f;     // ENV / macro bipolaire : -1..1 autour du bouton
        float c = a * x;
        if (fade < 1.0f) c *= fade;
        // 1.1.84 : la quantite reglee s'applique telle quelle (plus de raccourcissement selon la position de la molette,
        // qui creait une zone morte) ; le resultat est seulement borne a la course de la molette (modNorm)
        // 1.1.62 : une assignation ne depasse jamais la course de la molette : si la molette est
        // haute, l'envoi retrecit pour finir pile au maximum (plus de quart de tour mort sur la
        // macro) ; pareil vers le minimum. Dans la course : exactement comme avant.
        mods[t] += c;
    }
    // 1.1.62 : le PITCH module glisse (plus d'arrondi au demi-ton : les crans entiers sont ceux
    // de la molette, pas ceux du son)
}

//==============================================================================
// Depart des phases d'une voix. Avec Retrig, l'ecart "phase aleatoire" est toujours le meme d'une note a l'autre.
void SynthEngine::restartPhases (Voice& v) noexcept
{
    float noMods[kMaxTargets] {};
    const float spread = modNorm (tg.uPhase, noMods);
    const bool same = uRetrig->load() > 0.5f;
    juce::Random fixed (0x5eed);
    for (int o = 0; o < 2; ++o)
    {
        v.ph[o][kMaxUni] = 0.0;
        for (int j = 0; j < kMaxUni; ++j) v.ph[o][j] = spread * (same ? fixed.nextDouble() : rng.nextDouble());
        std::copy (std::begin (v.ph[o]), std::end (v.ph[o]), std::begin (v.ph2[o]));   // table 2 : meme depart
    }
    v.subPh = 0.0;
}

void SynthEngine::noteOn (int note, float vel)
{
    const bool mono = monoP != nullptr && monoP->load() > 0.5f;
    const bool legato = gLegato->load() > 0.5f;
    bool othersHeld = false;
    Voice* v = nullptr;
    bool retrig = true;
    if (mono)
    {
        // pile des notes tenues (la plus recente en haut)
        int k = 0;
        for (int i = 0; i < monoCount; ++i) if (monoStack[(size_t) i] != note) monoStack[(size_t) k++] = monoStack[(size_t) i];
        monoCount = juce::jmin (k, 127);
        monoStack[(size_t) monoCount++] = note;
        v = &voices[0];
        for (size_t i = 1; i < voices.size(); ++i)
            if (voices[i].gate || voices[i].sustained) { voices[i].gate = voices[i].sustained = false; for (auto& e : voices[i].env) e.noteOff(); }
        othersHeld = v->gate || v->sustained;
        retrig = ! (legato && othersHeld && v->active());   // legato : on change juste la hauteur
        if (lastVoice != &voices[0] && lastVoice != nullptr && lastVoice->active()) v->pitch = lastVoice->pitch;
        lastVoice = v;
    }
    else
    {
        for (auto& c : voices) if (c.gate || c.sustained) othersHeld = true;
        // Note rejouee : une voix NEUVE (phases a zero, attaque identique a chaque fois) ;
        // l'ancienne voix de cette note est relachee et finit son release sans clic.
        // Avant : on reprenait l'ancienne voix encore active, sans remettre ses phases a zero.
        for (auto& c : voices)
            if (c.note == note && (c.gate || c.sustained)) { c.gate = c.sustained = false; for (auto& e : c.env) e.noteOff(); }
        for (auto& c : voices) if (! c.active()) { v = &c; break; }
        if (v == nullptr) for (auto& c : voices) if (c.note == note && c.active()) { v = &c; break; }
        if (v == nullptr)
        {
            for (auto& c : voices) if (! c.gate && (v == nullptr || c.age < v->age)) v = &c;
            if (v == nullptr) for (auto& c : voices) if (v == nullptr || c.age < v->age) v = &c;
        }
    }

    const bool wasActive = v->active();
    float noMods[kMaxTargets] {};
    const float glideMs = gOn->load() > 0.5f ? gTime->load() : 0.0f;
    const bool glide = glideMs > 0.5f && lastVoice != nullptr && (! legato || othersHeld);
    v->pitch  = glide ? lastVoice->pitch : (double) note;
    v->target = (double) note;
    v->note = note;
    v->gate = true;
    v->sustained = false;
    v->vel = vel;
    v->age = ++ageCounter;
    if (retrig) for (auto& e : v->env) e.noteOn();
    if (! wasActive)
    {
        // Unisson : toutes les voix partent en phase avec l'oscillateur
        // central (raccord propre avec les graves mono) ; la phase aleatoire
        // les ecarte si on le demande.
        restartPhases (*v);
        v->fadeOut = v->fadeIn = 0;
        for (auto& f : v->flt) { for (auto& ch : f.s) for (auto& x : ch) x = 0.0f; f.fresh = true; }
        v->noiseLp[0] = v->noiseLp[1] = 0.0f;
        v->noiseSeed = 0x9E3779B9u ^ (juce::uint32) (ageCounter * 2654435761u);
        v->os[0].fresh = v->os[1].fresh = true;
    }
    else if (retrig && uRetrig->load() > 0.5f && v->fadeOut == 0)   // la voix sonne encore : sans clic
    {
        v->fadeOut = v->fadeIn > 0 ? juce::jmax (1, fadeLength() - v->fadeIn) : fadeLength();   // repart du niveau courant
        v->fadeIn = 0;
    }
    // Retrig : le LFO repart du debut a chaque note (pas sur une liaison legato)
    if (retrig)
        for (int l = 0; l < Params::kNumLfos; ++l)
            if (lfoRetrig[l]->load() > 0.5f) lfos[(size_t) l].restart = true;
    lastVoice = v;
}

void SynthEngine::noteOff (int note)
{
    if (monoP != nullptr && monoP->load() > 0.5f)
    {
        int k = 0;
        for (int i = 0; i < monoCount; ++i) if (monoStack[(size_t) i] != note) monoStack[(size_t) k++] = monoStack[(size_t) i];
        monoCount = k;
        auto& v = voices[0];
        if (v.note == note && v.gate && monoCount > 0)
        {
            // on revient a la note tenue precedente, sans relancer les enveloppes
            const int back = monoStack[(size_t) monoCount - 1];
            const bool glide = gOn->load() > 0.5f && gTime->load() > 0.5f;
            if (! glide) v.pitch = (double) back;
            v.target = (double) back;
            v.note = back;
            return;
        }
    }
    else monoCount = 0;
    for (auto& v : voices)
        if (v.note == note && v.gate)
        {
            v.gate = false;
            if (sustainPedal) v.sustained = true;
            else for (auto& e : v.env) e.noteOff();
        }
}

//==============================================================================
// lecture d'une table a une position (frames et bande limitee interpolees), avec bend et phase
namespace
{
    struct TabRead
    {
        const float* a0; const float* b0; const float* a1; const float* b1;
        float ff, lf, k, phOff;
        bool bent;
        int ana = -1;                // 1.1.63 : oscillateur analogique (vrai signal)
        float shp = 0.0f, dt = 0.0f, invDt = 0.0f; // POSITION 0..1, increment de phase (largeur des corrections de front)
        float hUp = 0.0f, hDown = 0.0f, xDown = 0.0f;   // sauts (hauteurs saturees, phase de la descente) : une fois pour toutes les voix
        static TabRead make (const Wavetable* tb, int nf, float fp, float lv, float k, float phOff, double dtIn = 0.0) noexcept
        {
            TabRead r;
            const int f0 = juce::jlimit (0, nf - 1, (int) fp);
            const int f1 = juce::jmin (nf - 1, f0 + 1);
            r.ff = fp - (float) f0;
            const int l0 = (int) lv;
            r.lf = lv - (float) l0;
            const int l1 = juce::jmin (Wavetable::LEVELS - 1, l0 + 1);
            r.a0 = tb->get (f0, l0); r.b0 = tb->get (f1, l0);
            r.a1 = tb->get (f0, l1); r.b1 = tb->get (f1, l1);
            r.k = k; r.phOff = phOff;
            r.bent = std::abs (k - 1.0f) > 1.0e-4f;
            r.ana = tb->analog;
            if (r.ana >= 0)
            {
                r.shp = nf > 1 ? juce::jlimit (0.0f, 1.0f, fp / (float) (nf - 1)) : 0.0f;
                r.dt = (float) juce::jlimit (1.0e-6, 0.25, dtIn);
                r.invDt = 1.0f / r.dt;
                if (r.ana == Wavetable::aSaw) r.hUp = sat (-1.0667f) - sat (0.9333f);
                else if (r.ana == Wavetable::aSquare || r.ana == Wavetable::aPulse)
                {
                    const float pw = Wavetable::analogPw (r.ana, r.shp), d = 0.06f, dc = 2.0f * pw - 1.0f, nrm = 1.0f / (2.0f - 2.0f * pw);
                    r.hUp   = sat ((1.0f - dc) * nrm) - sat ((-1.0f + d - dc) * nrm);
                    r.hDown = sat ((-1.0f - dc) * nrm) - sat ((1.0f - d - dc) * nrm);
                    r.xDown = r.bent ? pw * k / (1.0f - pw + pw * k) : pw;   // la descente, en phase d'origine
                }
            }
            return r;
        }
        // 1.1.63 : marche a bande limitee (sinus cardinal fenetre Kaiser, coupure 0,85 de Nyquist,
        // +-16 echantillons, table x64), calculee une fois. Repliement mesure : -89 dB (C4),
        // -77 dB (C6), -97 dB (C8), comme les vraies tables.
        static constexpr int kBlHalf = 16, kBlOs = 64;
        static const float* blStep() noexcept
        {
            static const std::vector<float> tab = []
            {
                const int n = 2 * kBlHalf * kBlOs + 1;
                auto i0 = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
                const double beta = 10.0, cut = 0.85, ib = i0 (beta);
                std::vector<double> c ((size_t) n);
                double acc = 0.0;
                for (int k = 0; k < n; ++k)
                {
                    const double tt = (double) (k - kBlHalf * kBlOs) / kBlOs;
                    const double r = (double) (k - (n - 1) / 2) / ((n - 1) / 2.0);
                    const double w = i0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / ib;
                    const double x = juce::MathConstants<double>::pi * cut * tt;
                    acc += w * (std::abs (x) < 1.0e-12 ? 1.0 : std::sin (x) / x);
                    c[(size_t) k] = acc;
                }
                std::vector<float> f ((size_t) n);
                for (int k = 0; k < n; ++k) f[(size_t) k] = (float) (c[(size_t) k] / acc);
                return f;
            }();
            return tab.data();
        }
        // ecart entre la marche lisse et la marche brute, ds echantillons apres le saut
        static float blRes (float ds) noexcept
        {
            if (ds <= -(float) kBlHalf || ds >= (float) kBlHalf) return 0.0f;
            const float u = (ds + (float) kBlHalf) * (float) kBlOs;
            const int k = (int) u;
            const float fr = u - (float) k;
            const float* t = blStep();
            const float st = t[k] + fr * (t[k + 1] - t[k]);
            return st - (ds >= 0.0f ? 1.0f : 0.0f);
        }
        // saut de hauteur h a la phase xd (phase d'origine) : corrections des sauts proches (cycles voisins compris)
        float jump (float x0, float xd, float h) const noexcept
        {
            const float reach = (float) kBlHalf * dt;
            const float rel = x0 - xd;
            if (reach < 0.5f && std::abs (rel - std::round (rel)) >= reach) return 0.0f;   // aucun saut assez proche (le cas courant)
            float c = 0.0f;
            for (int m = (int) std::floor (rel - reach); m <= (int) std::ceil (rel + reach); ++m)
                c += blRes ((rel - (float) m) * invDt);
            return h * c;
        }
        static float sat (float v) noexcept   // saturation douce (caractere analogique), sans tanh
        {
            const float z = 1.2f * v, z2 = z * z;
            return z * (27.0f + z2) / (27.0f + 9.0f * z2) * 1.1712f;
        }
        // 1.1.63 : vrai signal. BEND plie la phase comme sur les tables ; la forme est saturee
        // puis ses sauts (scie, carre, pulse) sont lisses la ou ils tombent dans le temps.
        float analogAt (float x0) const noexcept
        {
            const float x = bent ? x0 / (x0 + k * (1.0f - x0)) : x0;
            float y = sat (Wavetable::analogNaive (ana, shp, x));
            if (ana == Wavetable::aSaw)
                y += jump (x0, 0.0f, hUp);
            else if (ana == Wavetable::aSquare || ana == Wavetable::aPulse)
            {
                y += jump (x0, 0.0f, hUp);
                y += jump (x0, xDown, hDown);
            }
            return y;
        }
        float at (double p) const noexcept
        {
            float x = (float) p + phOff;
            x -= std::floor (x);
            if (ana >= 0) return analogAt (x);
            if (bent) x = x / (x + k * (1.0f - x));
            const float idx = x * (float) Wavetable::N;
            int i0 = (int) idx;
            if (i0 >= Wavetable::N) i0 = Wavetable::N - 1;
            const float frc = idx - (float) i0;
            const float sa0 = a0[i0] + frc * (a0[i0 + 1] - a0[i0]);
            const float sb0 = b0[i0] + frc * (b0[i0 + 1] - b0[i0]);
            const float s0 = sa0 + ff * (sb0 - sa0);
            if (lf < 0.001f) return s0;
            const float sa1 = a1[i0] + frc * (a1[i0 + 1] - a1[i0]);
            const float sb1 = b1[i0] + frc * (b1[i0 + 1] - b1[i0]);
            return s0 + lf * ((sa1 + ff * (sb1 - sa1)) - s0);
        }
    };

    // 1.1.52 : 8 voix d'unisson lues d'un coup (AVX2). Les voix d'un paquet partagent la
    // meme lecture (frames, bande limitee, bend, phase) : seule leur phase change. Chaque
    // voie fait exactement les operations de TabRead::at, dans le meme ordre, sans FMA :
    // les valeurs sont identiques au bit pres. Lit ph[0..7] (tableaux de kMaxUni + 1 cases :
    // les voies au-dela du nombre de voix lisent des phases inutilisees, jamais ecrites).
   #if JUCE_INTEL
    #if JUCE_CLANG || JUCE_GCC
     #define AXONE_AVX2 __attribute__ ((target ("avx2")))
    #else
     #define AXONE_AVX2
    #endif
    AXONE_AVX2 void tabAt8 (const TabRead& r, const double* ph, float* out) noexcept
    {
        const __m256 one = _mm256_set1_ps (1.0f);
        __m256 x = _mm256_set_m128 (_mm256_cvtpd_ps (_mm256_loadu_pd (ph + 4)), _mm256_cvtpd_ps (_mm256_loadu_pd (ph)));
        x = _mm256_add_ps (x, _mm256_set1_ps (r.phOff));
        x = _mm256_sub_ps (x, _mm256_floor_ps (x));
        if (r.bent) x = _mm256_div_ps (x, _mm256_add_ps (x, _mm256_mul_ps (_mm256_set1_ps (r.k), _mm256_sub_ps (one, x))));
        const __m256 idx = _mm256_mul_ps (x, _mm256_set1_ps ((float) Wavetable::N));
        const __m256i i0 = _mm256_min_epi32 (_mm256_cvttps_epi32 (idx), _mm256_set1_epi32 (Wavetable::N - 1));
        const __m256 frc = _mm256_sub_ps (idx, _mm256_cvtepi32_ps (i0));
        const __m256 ff = _mm256_set1_ps (r.ff);
        __m256 g0 = _mm256_i32gather_ps (r.a0, i0, 4), g1 = _mm256_i32gather_ps (r.a0 + 1, i0, 4);
        const __m256 sa0 = _mm256_add_ps (g0, _mm256_mul_ps (frc, _mm256_sub_ps (g1, g0)));
        g0 = _mm256_i32gather_ps (r.b0, i0, 4); g1 = _mm256_i32gather_ps (r.b0 + 1, i0, 4);
        const __m256 sb0 = _mm256_add_ps (g0, _mm256_mul_ps (frc, _mm256_sub_ps (g1, g0)));
        const __m256 s0 = _mm256_add_ps (sa0, _mm256_mul_ps (ff, _mm256_sub_ps (sb0, sa0)));
        if (r.lf < 0.001f) { _mm256_storeu_ps (out, s0); _mm256_zeroupper(); return; }
        g0 = _mm256_i32gather_ps (r.a1, i0, 4); g1 = _mm256_i32gather_ps (r.a1 + 1, i0, 4);
        const __m256 sa1 = _mm256_add_ps (g0, _mm256_mul_ps (frc, _mm256_sub_ps (g1, g0)));
        g0 = _mm256_i32gather_ps (r.b1, i0, 4); g1 = _mm256_i32gather_ps (r.b1 + 1, i0, 4);
        const __m256 sb1 = _mm256_add_ps (g0, _mm256_mul_ps (frc, _mm256_sub_ps (g1, g0)));
        const __m256 s1 = _mm256_add_ps (sa1, _mm256_mul_ps (ff, _mm256_sub_ps (sb1, sa1)));
        _mm256_storeu_ps (out, _mm256_add_ps (s0, _mm256_mul_ps (_mm256_set1_ps (r.lf), _mm256_sub_ps (s1, s0))));
        _mm256_zeroupper();
    }
    // phases des voix d'unisson : + increment, -1 au tour (meme calcul que la boucle simple)
    AXONE_AVX2 void advanceAvx (double* ph, const double* inc, int n) noexcept
    {
        const __m256d one = _mm256_set1_pd (1.0);
        int j = 0;
        for (; j + 4 <= n; j += 4)
        {
            __m256d p = _mm256_add_pd (_mm256_loadu_pd (ph + j), _mm256_loadu_pd (inc + j));
            p = _mm256_sub_pd (p, _mm256_and_pd (_mm256_cmp_pd (p, one, _CMP_GE_OQ), one));   // p - 0 = p, au bit pres
            _mm256_storeu_pd (ph + j, p);
        }
        _mm256_zeroupper();
        for (; j < n; ++j) { ph[j] += inc[j]; if (ph[j] >= 1.0) ph[j] -= 1.0; }
    }
    // AXONE_NOAVX=1 : force le calcul voix par voix (verification)
    const bool hasAvx2 = juce::SystemStats::hasAVX2() && juce::SystemStats::getEnvironmentVariable ("AXONE_NOAVX", {}).isEmpty();
   #else
    inline void advanceAvx (double*, const double*, int) noexcept {}
    const bool hasAvx2 = false;
    inline void tabAt8 (const TabRead&, const double*, float*) noexcept {}
   #endif

    inline void advanceUni (double* ph, const double* inc, int n) noexcept
    {
        if (hasAvx2 && n >= 4) advanceAvx (ph, inc, n);
        else for (int j = 0; j < n; ++j) { ph[j] += inc[j]; if (ph[j] >= 1.0) ph[j] -= 1.0; }
    }

    // les nUni premieres voix lues dans out (paquets de 8 en AVX2, sinon voix par voix)
    inline void tabAtUni (const TabRead& r, const double* ph, int nUni, float* out) noexcept
    {
        if (hasAvx2 && nUni >= 4 && r.ana < 0)   // 1.1.63 : les oscillateurs analogiques voix par voix
            for (int j = 0; j < nUni; j += 8) tabAt8 (r, ph + j, out + j);
        else
            for (int j = 0; j < nUni; ++j) out[j] = r.at (ph[j]);
    }
}

static inline float lfoShapeValue (int shape, float x, float held) noexcept
{
    switch (shape)
    {
        case 0:  return std::sin (juce::MathConstants<float>::twoPi * x);
        case 1:  return 1.0f - 4.0f * std::abs (x + 0.25f - std::floor (x + 0.25f) - 0.5f);
        case 2:  return x < 0.5f ? 2.0f * x : 2.0f * x - 2.0f;
        case 3:  return x < 0.5f ? 1.0f : -1.0f;
        default: return held;
    }
}

void SynthEngine::render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, const juce::AudioPlayHead::PositionInfo* pos)
{
    out.clear();
    const int total = out.getNumSamples();
    float* L = out.getWritePointer (0);
    float* R = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    double ppq = 0.0, bpm = 120.0;
    bool playing = false;
    if (pos != nullptr)
    {
        if (auto b = pos->getBpm()) bpm = *b;
        if (auto p = pos->getPpqPosition()) ppq = *p;
        playing = pos->getIsPlaying();
    }
    if (! playing) ppq = samplePos / sr * bpm / 60.0;
    const double ppqPerSample = bpm / 60.0 / sr;

    // sortie mono : canal droit de travail (Lot 3 : prepare ; l'allocation ne reste qu'en secours)
    juce::HeapBlock<float> rTmp;
    const bool monoOut = R == nullptr;
    if (monoOut)
    {
        if (total <= monoRSize) { std::fill (monoR.get(), monoR.get() + total, 0.0f); R = monoR.get(); }
        else { rTmp.allocate ((size_t) total, true); R = rTmp.get(); }
    }

    const bool tapOk = scopeTap.load() > 0 && (int) tapL.size() >= total;
    if (tapOk) { std::fill (tapL.begin(), tapL.begin() + total, 0.0f); std::fill (tapR.begin(), tapR.begin() + total, 0.0f); }
    if (busMap.nBus > 1 && total > busCap) busMap.nBus = 1;   // secours : hote qui envoie plus que prevu
    int done = 0;
    auto renderTo = [&] (int end)
    {
        while (done < end)
        {
            const int n = juce::jmin (kChunk, end - done);
            chunkOff = done;
            renderChunk (L + done, R + done, n, ppq + done * ppqPerSample, playing, bpm,
                         tapOk ? tapL.data() + done : nullptr, tapOk ? tapR.data() + done : nullptr);
            done += n;
        }
    };

    for (const auto meta : midi)
    {
        renderTo (juce::jlimit (0, total, meta.samplePosition));
        const auto m = meta.getMessage();
        if (m.isNoteOn())                  noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())            noteOff (m.getNoteNumber());
        else if (m.isPitchWheel())         { wheelSemis = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * bendRange->load(); wheelDisp.store (wheelSemis, std::memory_order_relaxed); }
        else if (m.isSustainPedalOn())     sustainPedal = true;
        else if (m.isSustainPedalOff())
        {
            sustainPedal = false;
            for (auto& v : voices) if (v.sustained) { v.sustained = false; for (auto& e : v.env) e.noteOff(); }
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) allNotesOff();
    }
    renderTo (total);
    samplePos += total;

    if (monoOut)
        for (int i = 0; i < total; ++i) L[i] = 0.5f * (L[i] + R[i]);

    int act = 0;
    for (auto& v : voices) if (v.active()) ++act;
    activeVoices.store (act);
    sumMods (blockMods, nullptr, true);   // 1.1.58 : pour le multi-effet
}

void SynthEngine::renderChunk (float* L, float* R, int n, double ppq, bool playing, double bpm, float* tL, float* tR)
{
    // ---- modulations globales (LFO, macros, enveloppes de la derniere voix)
    float gm[kMaxTargets];
    tickModFades (n);
    sumMods (gm, nullptr, true);

    // ---- LFO
    const double dt = (double) n / sr;
    for (int k = 0; k < Params::kNumLfos; ++k)
    {
        auto& lf = lfos[(size_t) k];
        const float rate  = modNorm (tg.lfoRate[k], gm);
        const float depth = modNorm (tg.lfoDepth[k], gm);
        const float phOff = modNorm (tg.lfoPhase[k], gm);
        const float sm    = modNorm (tg.lfoSmooth[k], gm);
        const int div     = juce::jlimit (0, 12, juce::roundToInt (modNorm (tg.lfoDivT[k], gm)));   // macros, LFO
        const bool sync = lfoSync[k]->load() > 0.5f;
        const bool retrig = lfoRetrig[k]->load() > 0.5f;
        const double prev = lf.ph;
        bool wrapped = false;
        if (lf.restart) { lf.restart = false; lf.ph = 0.0; lf.total = 0.0; wrapped = true; }
        else if (sync && playing && ! retrig)
        {
            const double beats = Params::lfoDivBeats (div);
            lf.ph = ppq / beats - std::floor (ppq / beats);
            lf.total = std::fmod (ppq / beats, 2.0);
            wrapped = lf.ph < prev;
        }
        else
        {
            double hz = sync ? bpm / 60.0 / Params::lfoDivBeats (div) : (double) rate;
            // 1.1.62 : DERIVE (LFO libre seulement) : la vitesse fluctue doucement au hasard, jusqu'a
            // +-0,6 octave a 100 % ; une nouvelle cible toutes les 0,3 a 1,2 s, rejointe en douceur
            const float drift = tg.lfoDrift[k] >= 0 && tg.lfoDrift[k] < numTargets ? modNorm (tg.lfoDrift[k], gm) : 0.0f;
            if (! sync && drift > 0.0005f)
            {
                lf.dLeft -= dt;
                if (lf.dLeft <= 0.0) { lf.dTarget = driftRng.nextFloat() * 2.0f - 1.0f; lf.dLeft = 0.3 + driftRng.nextDouble() * 0.9; }
                lf.dn += (lf.dTarget - lf.dn) * (float) (1.0 - std::exp (-dt / 0.35));
                hz *= std::exp2 (0.6 * (double) drift * (double) lf.dn);
            }
            lf.ph += dt * hz;
            lf.total = std::fmod (lf.total + dt * hz, 2.0);
            wrapped = lf.ph >= 1.0;
            lf.ph -= std::floor (lf.ph);
        }
        if (wrapped) lf.held = (k < Params::kLegacyLfos ? rng : rngNew).nextFloat() * 2.0f - 1.0f;
        float x = (float) lf.ph + phOff;
        x -= std::floor (x);
        const float raw = lfoOn[k]->load() > 0.5f ? lfoShapeValue ((int) lfoShape[k]->load(), x, lf.held) * depth : 0.0f;
        if (sm <= 0.001f) lf.out = raw;
        else lf.out += (raw - lf.out) * (float) (1.0 - std::exp (-dt / (sm * 0.08)));
        lfoOut[k].store (lf.out, std::memory_order_relaxed);
        lfoDisp[k].store ((float) lf.total, std::memory_order_relaxed);
    }

    // ---- bus (graves mono / unisson)
    const float cutTarget = modNorm (tg.uCut, gm);
    cutSmoothed += (cutTarget - cutSmoothed) * 0.2f;
    lpMono.setCutoffFrequency (cutSmoothed);
    hpWide.setCutoffFrequency (cutSmoothed);
    const float master = modNorm (tg.master, gm);
    std::fill (monoBus.get(), monoBus.get() + n, 0.0f);
    std::fill (wideL.get(), wideL.get() + n, 0.0f);
    std::fill (wideR.get(), wideR.get() + n, 0.0f);
    // 1.1.75 : routage libre : les sources partent sur plusieurs bus
    const int nBus = juce::jlimit (1, (int) kMaxBus, busMap.nBus);
    const bool multi = nBus > 1;
    if (multi) std::fill (extraBus.get(), extraBus.get() + (size_t) kMaxBus * 2 * kChunk, 0.0f);
    // 1.1.75 : le canal mono (0) des voix ne sert qu'aux graves mono du Biband. Eteint : les filtres
    // ne le calculent plus (un tiers de leur cout). Rallume : il repart de la moyenne gauche / droite.
    const bool wantMono = uMono->load() > 0.5f && busMap.bib0;
    if (monoMix < 0.0f) monoMix = wantMono ? 1.0f : 0.0f;                  // premier bloc : pas de fondu
    if (wantMono && monoMix <= 0.0f) { lpMono.reset(); hpWide.reset(); }   // pas de reste d'un ancien passage
    const bool needMono = wantMono || monoMix > 0.0f;                      // pendant le fondu de sortie aussi
    if (needMono && ! monoWasOn)
        for (auto& v : voices)
            for (auto& f : v.flt)
                for (int k = 0; k < 8; ++k) f.s[0][k] = 0.5f * (f.s[1][k] + f.s[2][k]);
    monoWasOn = needMono;

    const bool noiseOn = nOn->load() > 0.5f;
    const bool subOn = sOn->load() > 0.5f;
    const int subShape = (int) sShape->load();
    const float subOct = sOct->load();
    const bool uniOn = uOn->load() > 0.5f;
    const int tap = tL != nullptr ? scopeTap.load() : 0;
    // vue UNISSON : on suit la voix la plus recente
    const bool capUni = uniScope.load (std::memory_order_relaxed);
    const Voice* capVoice = nullptr;
    const juce::uint32 uw = uniW.load (std::memory_order_relaxed);
    if (capUni)
    {
        for (auto& cv : voices) if (cv.active() && (capVoice == nullptr || cv.age > capVoice->age)) capVoice = &cv;
        if (capVoice == nullptr) uniCount.store (0, std::memory_order_relaxed);
        uniW.store (uw + (juce::uint32) n, std::memory_order_release);
    }
    const bool fon[2] { fOnP[0]->load() > 0.5f, fOnP[1]->load() > 0.5f };
    const int ftype[2] { (int) fTypeP[0]->load(), (int) fTypeP[1]->load() };
    const float tune = juce::jlimit (400.0f, 480.0f, tuneA4.load());
    const bool glideOn = gOn->load() > 0.5f;
    const double glideMs = glideOn ? (double) gTime->load() : 0.0;
    const float smoothA = 1.0f - std::exp (-(float) n / (float) (sr * 0.004));
    auto glideTo = [smoothA] (float& prev, float target, bool fresh) { const float a = fresh ? target : prev; prev = fresh ? target : prev + (target - prev) * smoothA; return a; };
    auto panGains = [] (float p, float& gl, float& gr) noexcept
    {
        const float ang = (juce::jlimit (-1.0f, 1.0f, p) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        gl = std::cos (ang) * juce::MathConstants<float>::sqrt2;
        gr = std::sin (ang) * juce::MathConstants<float>::sqrt2;
    };

    // ---- filtres (SVF, modeles analogiques, formants) : reglages d'une voix
    struct FiltRun
    {
        bool on = false; int type = 0;
        float cA = 0, cB = 0, rA = 0, rB = 0, dg = 1.0f; bool drv = false;
        float formF[3] {}, formK[3] {};
    };
    static const float formG[3] { 1.0f, 0.55f, 0.3f };
    auto svfStep = [] (float x, float* s, float g, float k, float& bp, float& lp) noexcept
    {
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - s[1];
        const float v1 = a1 * s[0] + a2 * v3;
        const float v2 = s[1] + a2 * s[0] + a3 * v3;
        s[0] = 2.0f * v1 - s[0];
        s[1] = 2.0f * v2 - s[1];
        bp = v1; lp = v2;
    };
    // coefficients d'un filtre a un echantillon : calcules une fois pour les 3 canaux
    // (1.1.52 : avant, tan / exp etaient refaits pour chaque canal, memes valeurs)
    struct FiltCoef { float g = 0.0f, kf = 0.0f, k1 = 0.0f, k2 = 0.0f; AFilt::Coef ac; };
    auto filterCoef = [&] (const FiltRun& fr, float cut, float res) noexcept
    {
        FiltCoef c;
        if (AFilt::isModel (fr.type))   // 1.1.55 : modeles analogiques
            c.ac = AFilt::make (fr.type, cut, res, sr);
        else if (fr.type == 5)          // MOG (ancien filtre, garde tel quel en 1.1.56)
        {
            c.g = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (cut, (float) sr * 0.3f) / (float) sr);
            c.kf = res * 3.9f;
        }
        else if (fr.type != 6)
        {
            c.g = std::tan (juce::MathConstants<float>::pi * cut / (float) sr);
            c.k2 = 2.0f - 1.96f * res;
            c.k1 = fr.type == 0 ? 1.41f : c.k2;
        }
        return c;
    };
    auto filterSample = [&] (const FiltRun& fr, float x, float* s, const FiltCoef& fc) noexcept
    {
        if (fr.drv) x = std::tanh (x * fr.dg) / std::sqrt (fr.dg);
        if (AFilt::isModel (fr.type)) return AFilt::process (fc.ac, x, s);   // 1.1.55 : modeles analogiques
        if (fr.type == 5)   // MOG : echelle 4 poles, saturee
        {
            const float g = fc.g;
            const float kf = fc.kf;
            const float in = std::tanh (x * 1.2f - kf * s[3]);
            s[0] += g * (in - s[0]);
            s[1] += g * (s[0] - s[1]);
            s[2] += g * (s[1] - s[2]);
            s[3] += g * (s[2] - s[3]);
            return s[3] * (1.0f + kf * 0.35f) / 1.2f;
        }
        if (fr.type == 6)   // formants
        {
            float y = 0.0f, bp, lp;
            for (int b = 0; b < 3; ++b)
            {
                svfStep (x, s + b * 2, fr.formF[b], fr.formK[b], bp, lp);
                y += bp * fr.formK[b] * formG[b] * 2.0f;
            }
            return y;
        }
        const float g = fc.g;
        const float k2 = fc.k2, k1 = fc.k1;
        float bp, lp;
        svfStep (x, s, g, k2, bp, lp);
        float y;
        switch (fr.type)
        {
            case 0: case 1: y = lp; break;
            case 2:  y = x - k2 * bp - lp; break;
            case 3:  y = bp * k2; break;
            default: y = x - k2 * bp; break;
        }
        if (fr.type == 0) { svfStep (y, s + 2, g, k1, bp, lp); y = lp; }
        return y;
    };

    // 1.1.62 : les molettes de hauteur (PITCH, OCTAVE, DEMI-TON, FIN) glissent a 60 demi-tons/s au
    // lieu de sauter d'un cran a l'autre ; les modulations (LFO, ENV, macros) ne sont pas freinees.
    // Molette immobile : decalage exactement nul, son identique.
    static const float zeroMods[kMaxTargets] {};
    const double slewSt = kPitchSlew * dt;
    double pitchLag = 0.0;
    if (tg.pitch >= 0 && tg.pitch < numTargets)
    {
        const double pb = targets[(size_t) tg.pitch]->convertFrom0to1 (targets[(size_t) tg.pitch]->getValue());
        if (! pitchSmInit) { pitchSm = pb; pitchSmInit = true; }
        else pitchSm += juce::jlimit (-slewSt, slewSt, pb - pitchSm);
        pitchLag = pitchSm - pb;
    }

    for (auto& v : voices)
    {
        if (! v.active()) continue;
        float vm[kMaxTargets];
        sumMods (vm, &v, true);
        for (int e = 0; e < Params::kNumEnvs; ++e)
            v.env[e].set (modNorm (tg.env[e][0], vm), modNorm (tg.env[e][1], vm), modNorm (tg.env[e][2], vm), modNorm (tg.env[e][3], vm), sr);

        if (glideMs > 0.5 && v.pitch != v.target)
        {
            const double tau = glideMs * 0.001 / 4.0;
            v.pitch = v.target + (v.pitch - v.target) * std::exp (-dt / tau);
            if (std::abs (v.pitch - v.target) < 0.001) v.pitch = v.target;
        }
        else v.pitch = v.target;

        const int nUniSet = juce::jlimit (1, kMaxUni, juce::roundToInt (modNorm (tg.uVoices, vm)));
        const float detune = modNorm (tg.uDetune, vm);
        const float width  = modNorm (tg.uWidth, vm);
        const float mix    = modNorm (tg.uMix, vm);

        struct OscRun
        {
            const Wavetable* tbl = nullptr;
            const Wavetable* tbl2 = nullptr;   // table 2 (morphing), nullptr si MORPH = 0
            int oi = 0, nf = 1, nf2 = 1, nUni = 1;
            bool same = true;   // table 2 a la meme hauteur que la table 1 : memes phases
            float fpA, fpB, kA, kB, phA, phB, lvA, lvB, levA, levB, fp2A, fp2B, moA, moB;
            float k2A, k2B, o2A, o2B, lv2A, lv2B, lev2A, lev2B;   // table 2 : bend, phase, niveau, bande limitee
            float s1, s2, so, pl, pr, pl2, pr2;
            double inc[kMaxUni + 1], inc2[kMaxUni + 1];
            float gl[kMaxUni], gr[kMaxUni];
            bool trans = false;   // 1.1.82 : fondu des gains d'unisson (debut S -> fin E du bloc)
            float glS[kMaxUni], grS[kMaxUni], glE[kMaxUni], grE[kMaxUni], mxS = 0.0f, mxE = 0.0f;
        } run[2];
        int nRun = 0;

        for (int o = 0; o < 2; ++o)
        {
            if (oscOn[o]->load() < 0.5f) { v.os[o].fresh = true; continue; }
            const Wavetable* tbl = table[o].load (std::memory_order_acquire);
            if (tbl == nullptr) continue;
            const float pos   = tableValue (o, 0, 0, vm);
            const float bend  = tableValue (o, 1, 0, vm);
            const float phase = tableValue (o, 2, 0, vm);
            const float lvl   = tableValue (o, 7, 0, vm);
            const float oct   = tableValue (o, 3, 0, vm);
            const float semi  = tableValue (o, 4, 0, vm);
            const float fine  = tableValue (o, 5, 0, vm);
            auto& os = v.os[o];
            const bool fresh = os.fresh || os.tbl != tbl;
            const double base = 12.0 * tableValue (o, 3, 0, zeroMods) + tableValue (o, 4, 0, zeroMods) + tableValue (o, 5, 0, zeroMods) * 0.01;
            if (fresh) os.offSm = base;
            else os.offSm += juce::jlimit (-slewSt, slewSt, base - os.offSm);
            const double lag = (os.offSm - base) + pitchLag;
            const double st = v.pitch + 12.0 * oct + semi + fine * 0.01 + wheelSemis + (double) modNorm (tg.pitch, vm) + lag;
            double f = tune * std::pow (2.0, (st - 69.0) / 12.0);
            if (tbl->analog >= 0)   // 1.1.63 : petite derive de hauteur propre a chaque voix (+-3 cents, lente)
            {
                if (fresh) { os.dr = anaRng.nextFloat() * 2.0f - 1.0f; os.dT = os.dr; os.dLeft = 0.0; }
                os.dLeft -= dt;
                if (os.dLeft <= 0.0) { os.dT = anaRng.nextFloat() * 2.0f - 1.0f; os.dLeft = 0.2 + anaRng.nextDouble() * 0.6; }
                os.dr += (os.dT - os.dr) * (float) (1.0 - std::exp (-dt / 0.25));
                f *= std::exp2 ((double) os.dr * 3.0 / 1200.0);
            }
            os.fresh = false;
            os.tbl = tbl;

            auto& r = run[nRun++];
            r.tbl = tbl;
            r.oi = o;
            r.nf = tbl->numFrames;
            const int nT = (uniOn && uOsc[o]->load() > 0.5f) ? nUniSet : 1;
            // 1.1.82 : le nombre de voix change (automation 1 -> 2...) : les gains fondent d'un bloc a
            // l'autre (4 ms) au lieu de sauter ; les voix qui partent finissent leur fondu avant de s'arreter
            const bool uTrans = ! fresh && (os.uN != nT || os.uFade);
            int nProc = nT;
            if (uTrans)
                for (int j = kMaxUni - 1; j >= nProc; --j)
                    if (os.ugl[j] != 0.0f || os.ugr[j] != 0.0f) { nProc = j + 1; break; }
            r.nUni = nProc;
            r.trans = uTrans;
            r.s1 = modNorm (tg.send1[o], vm);
            r.s2 = modNorm (tg.send2[o], vm);
            r.so = modNorm (tg.sendOut[o], vm);
            panGains (tableValue (o, 6, 0, vm), r.pl, r.pr);
            r.inc[kMaxUni] = juce::jmin (0.999, f / sr);   // 1.1.71 : jamais plus d'un tour par echantillon
            double maxInc = r.inc[kMaxUni];
            for (int j = 0; j < r.nUni; ++j)
            {
                float sp = nT == 1 ? (j == 0 ? 0.0f : (j & 1 ? 1.0f : -1.0f))
                                   : juce::jmin (1.0f, (float) j / (float) (nT - 1) * 2.0f - 1.0f);
                r.inc[j] = juce::jmin (0.999, f * std::pow (2.0, sp * detune / 1200.0) / sr);
                maxInc = juce::jmax (maxInc, r.inc[j]);
                if (j >= nT) { r.gl[j] = r.gr[j] = 0.0f; continue; }   // voix qui finit son fondu : cible 0
                const float ang = (sp * width + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                const float g = juce::MathConstants<float>::sqrt2 / std::sqrt ((float) nT);
                r.gl[j] = std::cos (ang) * g;
                r.gr[j] = std::sin (ang) * g;
            }
            if (uTrans)
            {
                const float tmx = nT > 1 ? mix : 0.0f;
                bool settled = true;
                for (int j = 0; j < r.nUni; ++j)
                {
                    r.glS[j] = os.ugl[j]; r.grS[j] = os.ugr[j];
                    float el = r.glS[j] + (r.gl[j] - r.glS[j]) * smoothA, er = r.grS[j] + (r.gr[j] - r.grS[j]) * smoothA;
                    if (std::abs (r.gl[j] - el) < 0.0005f && std::abs (r.gr[j] - er) < 0.0005f) { el = r.gl[j]; er = r.gr[j]; }
                    else settled = false;
                    r.glE[j] = os.ugl[j] = el; r.grE[j] = os.ugr[j] = er;
                }
                r.mxS = os.umx;
                float em = r.mxS + (tmx - r.mxS) * smoothA;
                if (std::abs (tmx - em) < 0.0005f) em = tmx; else settled = false;
                r.mxE = os.umx = em;
                os.uN = nT; os.uFade = ! settled;
            }
            else
            {
                if (fresh) { std::fill (std::begin (os.ugl), std::end (os.ugl), 0.0f); std::fill (std::begin (os.ugr), std::end (os.ugr), 0.0f); }
                if (nT > 1) for (int j = 0; j < nT; ++j) { os.ugl[j] = r.gl[j]; os.ugr[j] = r.gr[j]; }
                os.umx = nT > 1 ? mix : 0.0f; os.uN = nT; os.uFade = false;
            }
            const float k = std::exp (-bend * 3.0f);
            const float squeeze = juce::jmax (k, 1.0f / k);
            const float levT = juce::jlimit (0.0f, (float) (Wavetable::LEVELS - 1) - 0.001f,
                                             std::log2 ((float) (2048.0 * maxInc) * squeeze) + 0.5f);
            r.fpA  = glideTo (os.fp,  pos * (float) (r.nf - 1), fresh); r.fpB  = os.fp;
            r.kA   = glideTo (os.k,   k, fresh);                         r.kB   = os.k;
            r.phA  = glideTo (os.ph,  phase, fresh);                     r.phB  = os.ph;
            r.lvA  = glideTo (os.lvl, lvl * lvl, fresh);                 r.lvB  = os.lvl;
            r.levA = glideTo (os.lev, levT, fresh);                      r.levB = os.lev;

            // morphing vers la table 2 : ses propres reglages (LINK : l'ecart avec la table 1 est garde)
            auto val2 = [&] (int item) { return tableValue (o, item, 1, vm); };
            const float morph = modNorm (tg.morph[o], vm);
            const float pos2  = val2 (0);
            const float bend2 = val2 (1);
            const Wavetable* tbl2 = table[2 + o].load (std::memory_order_acquire);
            const bool fresh2 = fresh || os.tbl2 != tbl2;
            os.tbl2 = tbl2;
            r.nf2 = tbl2 != nullptr ? tbl2->numFrames : 1;
            r.fp2A = glideTo (os.fp2, pos2 * (float) (r.nf2 - 1), fresh2); r.fp2B = os.fp2;
            r.moA  = glideTo (os.mo, tbl2 != nullptr ? morph : 0.0f, fresh); r.moB = os.mo;
            r.tbl2 = (tbl2 != nullptr && (r.moA > 0.0005f || r.moB > 0.0005f)) ? tbl2 : nullptr;
            {
                const float oct2 = val2 (3), semi2 = val2 (4), fine2 = val2 (5), lvl2 = val2 (7);
                r.same = oct2 == oct && semi2 == semi && fine2 == fine;
                double maxInc2 = maxInc;
                if (r.same) std::copy (std::begin (r.inc), std::end (r.inc), std::begin (r.inc2));
                else
                {
                    const double st2 = v.pitch + 12.0 * oct2 + semi2 + fine2 * 0.01 + wheelSemis + (double) modNorm (tg.pitch, vm) + lag;
                    const double f2 = tune * std::pow (2.0, (st2 - 69.0) / 12.0);
                    r.inc2[kMaxUni] = juce::jmin (0.999, f2 / sr);
                    maxInc2 = r.inc2[kMaxUni];
                    for (int j = 0; j < r.nUni; ++j)
                    {
                        r.inc2[j] = juce::jmin (0.999, r.inc[j] * (f2 / f));
                        maxInc2 = juce::jmax (maxInc2, r.inc2[j]);
                    }
                }
                panGains (val2 (6), r.pl2, r.pr2);
                const float k2 = std::exp (-bend2 * 3.0f);
                const float lev2 = juce::jlimit (0.0f, (float) (Wavetable::LEVELS - 1) - 0.001f,
                                                 std::log2 ((float) (2048.0 * maxInc2) * juce::jmax (k2, 1.0f / k2)) + 0.5f);
                r.k2A   = glideTo (os.k2,   k2, fresh);          r.k2B   = os.k2;
                r.o2A   = glideTo (os.phB,  val2 (2), fresh);    r.o2B   = os.phB;
                r.lv2A  = glideTo (os.lvl2, lvl2 * lvl2, fresh); r.lv2B  = os.lvl2;
                r.lev2A = glideTo (os.lev2, lev2, fresh);        r.lev2B = os.lev2;
            }

            if (&v == lastVoice)
            {
                dispPos[o].store (pos, std::memory_order_relaxed);
                dispBend[o].store (bend, std::memory_order_relaxed);
                dispPos2[o].store (pos2, std::memory_order_relaxed);
                dispBend2[o].store (bend2, std::memory_order_relaxed);
                dispMorph[o].store (morph, std::memory_order_relaxed);
            }
        }

        // ---- sub (sinus, scie, carre a bande limitee)
        float subInc = 0.0f, subLvl = 0.0f, subS1 = 0.0f, subS2 = 0.0f, subSo = 0.0f, subL = 1.0f, subR = 1.0f;
        if (subOn)
        {
            const double st = v.pitch + 12.0 * subOct + wheelSemis + (double) modNorm (tg.pitch, vm) + pitchLag;
            // 1.1.71 : plafond a la moitie de l'echantillonnage. Avant : tres aigu (note + octaves + PITCH
            // + molette), la phase avancait de plus d'un tour par echantillon et le niveau partait a l'infini
            subInc = juce::jmin (0.49f, (float) (tune * std::pow (2.0, (st - 69.0) / 12.0) / sr));
            const float l = modNorm (tg.sLevel, vm);
            subLvl = l * l;
            subS1 = modNorm (tg.sSend1, vm);
            subS2 = modNorm (tg.sSend2, vm);
            subSo = modNorm (tg.sOut, vm);
            panGains (modNorm (tg.sPan, vm), subL, subR);
        }

        // ---- bruit
        float nLvl = 0.0f, nWid = 1.0f, nA = 1.0f, nS1 = 0.0f, nS2 = 0.0f, nSo = 0.0f;
        bool nHigh = false;
        if (noiseOn)
        {
            nLvl = modNorm (tg.nLevel, vm);
            nLvl = nLvl * nLvl * 0.6f;
            nWid = modNorm (tg.nWidth, vm);
            nS1 = modNorm (tg.nSend1, vm);
            nS2 = modNorm (tg.nSend2, vm);
            nSo = modNorm (tg.nOut, vm);
            const float col = modNorm (tg.nColor, vm);
            nHigh = col > 0.0f;
            const float fc = col <= 0.0f ? 20000.0f * std::pow (0.02f, -col) : 40.0f * std::pow (100.0f, col);
            nA = col == 0.0f ? 1.0f : 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (fc, (float) sr * 0.45f) / (float) sr);
        }

        // ---- filtres de la voix
        FiltRun fr[2];
        for (int fi = 0; fi < 2; ++fi)
        {
            auto& F = fr[fi];
            auto& st = v.flt[fi];
            F.on = fon[fi];
            F.type = ftype[fi];
            if (! F.on) { st.fresh = true; continue; }
            const float cut = juce::jlimit (20.0f, (float) (sr * 0.45),
                                            modNorm (tg.fCut[fi], vm) * std::pow (2.0f, modNorm (tg.fKey[fi], vm) * (float) (v.pitch - 60.0) / 12.0f));
            const float drive = modNorm (tg.fDrive[fi], vm);
            F.drv = drive > 0.001f;
            F.dg = 1.0f + drive * 8.0f;
            const bool fresh = st.fresh;
            st.fresh = false;
            F.cA = glideTo (st.cut, cut, fresh);                     F.cB = st.cut;
            F.rA = glideTo (st.res, modNorm (tg.fRes[fi], vm), fresh); F.rB = st.res;
            if (F.type == 6)
            {
                static const float V[5][3] { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
                const float vx = juce::jlimit (0.0f, 3.999f, modNorm (tg.fVowel[fi], vm) * 4.0f);
                const int vi = (int) vx;
                const float vf = vx - (float) vi;
                const float shift = Params::formantShift (F.cB);
                const float q = 4.0f + F.rB * 20.0f;
                for (int b = 0; b < 3; ++b)
                {
                    const float fHz = juce::jlimit (20.0f, (float) sr * 0.45f, (V[vi][b] + (V[vi + 1][b] - V[vi][b]) * vf) * shift);
                    F.formF[b] = std::tan (juce::MathConstants<float>::pi * fHz / (float) sr);
                    F.formK[b] = 1.0f / q;
                }
            }
        }

        const float f1Out = modNorm (tg.f1Out, vm), f2Out = modNorm (tg.f2Out, vm);
        float f1f2 = modNorm (tg.f1f2, vm), f2f1 = modNorm (tg.f2f1, vm);
        if (f1f2 > 0.0005f) f2f1 = 0.0f;           // pas de boucle : F1 -> F2 l'emporte
        const bool f2First = f2f1 > 0.0005f;

        // vue UNISSON : premier oscillateur avec unisson (sinon le premier allume)
        int capRun = -1;
        if (capUni && &v == capVoice && nRun > 0)
        {
            capRun = 0;
            for (int ri = 0; ri < nRun; ++ri) if (run[ri].nUni > 1) { capRun = ri; break; }
            uniCount.store (run[capRun].nUni, std::memory_order_relaxed);
            uniOsc.store (run[capRun].oi, std::memory_order_relaxed);
        }
        float* ring = uniRing.data();
        const float velGain = 0.35f + 0.65f * v.vel;
        const float invN = 1.0f / (float) n;
        // 1.1.75 : coupure et resonance immobiles pendant le morceau : coefficients calcules une fois
        // (cA + (cB - cA) * t vaut alors exactement cA : meme resultat, sans tan / pow a chaque echantillon)
        FiltCoef fixC[2];
        bool fixedC[2] { false, false };
        for (int fi = 0; fi < 2; ++fi)
            if (fr[fi].on && fr[fi].cA == fr[fi].cB && fr[fi].rA == fr[fi].rB)
            {
                fixedC[fi] = true;
                fixC[fi] = filterCoef (fr[fi], fr[fi].cA + (fr[fi].cB - fr[fi].cA) * 1.0f, fr[fi].rA + (fr[fi].rB - fr[fi].rA) * 1.0f);
            }
        // 1.1.75 : envoi direct de chaque source vers son bus (un seul bus : tout dans dX[0], comme avant)
        float dX[kMaxBus][3];
        float* dS[4];
        for (int s = 0; s < 4; ++s) dS[s] = dX[multi ? busMap.srcBus[s] : 0];
        const int f1Bus = busMap.srcBus[4], f2Bus = busMap.srcBus[5];
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) (i + 1) * invN;
            float amp = v.env[0].next() * velGain;
            if (v.fadeOut > 0)
            {
                amp *= (float) v.fadeOut / (float) fadeLength();
                if (--v.fadeOut == 0) { restartPhases (v); v.fadeIn = fadeLength(); }
            }
            else if (v.fadeIn > 0)
                amp *= 1.0f - (float) v.fadeIn-- / (float) fadeLength();
            for (int e = 1; e < Params::kNumEnvs; ++e) v.env[e].next();
            // entrees des filtres 1 (a) et 2 (b), envoi direct a la sortie (d) : mono (graves), gauche, droite
            float a[3] {}, b[3] {};
            for (int k = 0; k < (multi ? nBus : 1); ++k) dX[k][0] = dX[k][1] = dX[k][2] = 0.0f;
            float* d = dX[0];
            float tapS[2] {};
            for (int ri = 0; ri < nRun; ++ri)
            {
                auto& r = run[ri];
                double* ph = v.ph[r.oi];
                const TabRead A = TabRead::make (r.tbl, r.nf, r.fpA + (r.fpB - r.fpA) * t, r.levA + (r.levB - r.levA) * t,
                                                 r.kA + (r.kB - r.kA) * t, r.phA + (r.phB - r.phA) * t, r.inc[kMaxUni]);
                const float g = r.lvA + (r.lvB - r.lvA) * t;
                const bool capThis = ri == capRun;
                // 1.1.82 : fondu des gains d'unisson quand le nombre de voix change (sinon : gains du bloc)
                const float* gLp = r.gl; const float* gRp = r.gr; float mixU = mix;
                float gtl[kMaxUni], gtr[kMaxUni];
                if (r.trans)
                {
                    for (int j = 0; j < r.nUni; ++j) { gtl[j] = r.glS[j] + (r.glE[j] - r.glS[j]) * t; gtr[j] = r.grS[j] + (r.grE[j] - r.grS[j]) * t; }
                    gLp = gtl; gRp = gtr; mixU = r.mxS + (r.mxE - r.mxS) * t;
                }
                const size_t ui = (size_t) ((uw + (juce::uint32) i) & (juce::uint32) (kUniRing - 1));
                float m, wl, wr;
                if (r.tbl2 == nullptr)
                {
                    const float c = A.at (ph[kMaxUni]);
                    if (capThis) ring[(size_t) kMaxUni * kUniRing + ui] = c;
                    ph[kMaxUni] += r.inc[kMaxUni];
                    if (ph[kMaxUni] >= 1.0) ph[kMaxUni] -= 1.0;
                    if (r.nUni == 1) { wl = c; wr = c; }
                    else
                    {
                        float uL = 0.0f, uR = 0.0f;
                        float sv[kMaxUni + 8];
                        tabAtUni (A, ph, r.nUni, sv);
                        for (int j = 0; j < r.nUni; ++j)   // sommes dans l'ordre des voix (son identique)
                        {
                            uL += sv[j] * gLp[j];
                            uR += sv[j] * gRp[j];
                        }
                        advanceUni (ph, r.inc, r.nUni);
                        if (capThis) for (int j = 0; j < r.nUni; ++j) ring[(size_t) j * kUniRing + ui] = sv[j];
                        wl = mixU * uL + (1.0f - mixU) * c;
                        wr = mixU * uR + (1.0f - mixU) * c;
                    }
                    m = c * g;
                    wl *= g * r.pl;
                    wr *= g * r.pr;
                }
                else
                {
                    // table 2 : ses reglages (niveau, pan, bend, phase, hauteur), fondue par le morph
                    const TabRead B = TabRead::make (r.tbl2, r.nf2, r.fp2A + (r.fp2B - r.fp2A) * t, r.lev2A + (r.lev2B - r.lev2A) * t,
                                                     r.k2A + (r.k2B - r.k2A) * t, r.o2A + (r.o2B - r.o2A) * t, r.inc2[kMaxUni]);
                    const float mo = r.moA + (r.moB - r.moA) * t;
                    const float gA = g * (1.0f - mo), gB = (r.lv2A + (r.lv2B - r.lv2A) * t) * mo;
                    double* q = r.same ? ph : v.ph2[r.oi];
                    const float cA = A.at (ph[kMaxUni]), cB = B.at (q[kMaxUni]);
                    if (capThis) ring[(size_t) kMaxUni * kUniRing + ui] = cA + mo * (cB - cA);
                    ph[kMaxUni] += r.inc[kMaxUni];
                    if (ph[kMaxUni] >= 1.0) ph[kMaxUni] -= 1.0;
                    if (! r.same) { q[kMaxUni] += r.inc2[kMaxUni]; if (q[kMaxUni] >= 1.0) q[kMaxUni] -= 1.0; }
                    float aL = cA, aR = cA, bL = cB, bR = cB;
                    if (r.nUni > 1)
                    {
                        float uLA = 0.0f, uRA = 0.0f, uLB = 0.0f, uRB = 0.0f;
                        float svA[kMaxUni + 8], svB[kMaxUni + 8];
                        tabAtUni (A, ph, r.nUni, svA);
                        tabAtUni (B, q, r.nUni, svB);
                        for (int j = 0; j < r.nUni; ++j)   // sommes dans l'ordre des voix (son identique)
                        {
                            const float sA = svA[j], sB = svB[j];
                            uLA += sA * gLp[j]; uRA += sA * gRp[j];
                            uLB += sB * gLp[j]; uRB += sB * gRp[j];
                        }
                        advanceUni (ph, r.inc, r.nUni);
                        if (! r.same) advanceUni (q, r.inc2, r.nUni);
                        if (capThis) for (int j = 0; j < r.nUni; ++j) ring[(size_t) j * kUniRing + ui] = svA[j] + mo * (svB[j] - svA[j]);
                        aL = mixU * uLA + (1.0f - mixU) * cA; aR = mixU * uRA + (1.0f - mixU) * cA;
                        bL = mixU * uLB + (1.0f - mixU) * cB; bR = mixU * uRB + (1.0f - mixU) * cB;
                    }
                    m  = cA * gA + cB * gB;
                    wl = aL * gA * r.pl + bL * gB * r.pl2;
                    wr = aR * gA * r.pr + bR * gB * r.pr2;
                }
                a[0] += m * r.s1; a[1] += wl * r.s1; a[2] += wr * r.s1;
                b[0] += m * r.s2; b[1] += wl * r.s2; b[2] += wr * r.s2;
                float* dd = dS[r.oi];
                dd[0] += m * r.so; dd[1] += wl * r.so; dd[2] += wr * r.so;
                if (tap == 1 + r.oi) { tapS[0] += wl; tapS[1] += wr; }
            }
            if (subOn)
            {
                float s;
                const float x = (float) v.subPh;
                if (subShape == 0) s = std::sin (juce::MathConstants<float>::twoPi * x);
                else if (subShape == 3) s = 0.9f * (1.0f - 4.0f * std::abs (x + 0.25f - std::floor (x + 0.25f) - 0.5f));   // triangle (harmoniques en 1/n2 : pas de repliement genant)
                else
                {
                    auto blep = [subInc] (float tt) noexcept
                    {
                        if (tt < subInc) { tt /= subInc; return tt + tt - tt * tt - 1.0f; }
                        if (tt > 1.0f - subInc) { tt = (tt - 1.0f) / subInc; return tt * tt + tt + tt + 1.0f; }
                        return 0.0f;
                    };
                    if (subShape == 1) s = 2.0f * x - 1.0f - blep (x);
                    else
                    {
                        float x2 = x + 0.5f; if (x2 >= 1.0f) x2 -= 1.0f;
                        s = (x < 0.5f ? 1.0f : -1.0f) + blep (x) - blep (x2);
                    }
                    s *= 0.8f;
                }
                v.subPh += subInc;
                if (v.subPh >= 1.0) v.subPh -= 1.0;
                const float m = s * subLvl;
                a[0] += m * subS1; a[1] += m * subL * subS1; a[2] += m * subR * subS1;
                b[0] += m * subS2; b[1] += m * subL * subS2; b[2] += m * subR * subS2;
                dS[2][0] += m * subSo; dS[2][1] += m * subL * subSo; dS[2][2] += m * subR * subSo;
                if (tap == 3) { tapS[0] += m * subL; tapS[1] += m * subR; }
            }
            if (noiseOn)
            {
                auto rnd = [&v] () noexcept
                {
                    v.noiseSeed ^= v.noiseSeed << 13; v.noiseSeed ^= v.noiseSeed >> 17; v.noiseSeed ^= v.noiseSeed << 5;
                    return (float) (v.noiseSeed & 0xffffff) / 8388608.0f - 1.0f;
                };
                const float n0 = rnd(), n1 = rnd();
                float nl = n0, nr = n0 + (n1 - n0) * nWid;
                v.noiseLp[0] += nA * (nl - v.noiseLp[0]);
                v.noiseLp[1] += nA * (nr - v.noiseLp[1]);
                if (nHigh) { nl -= v.noiseLp[0]; nr -= v.noiseLp[1]; }
                else { nl = v.noiseLp[0]; nr = v.noiseLp[1]; }
                nl *= nLvl; nr *= nLvl;
                const float m = 0.5f * (nl + nr);
                a[0] += m * nS1; a[1] += nl * nS1; a[2] += nr * nS1;
                b[0] += m * nS2; b[1] += nl * nS2; b[2] += nr * nS2;
                dS[3][0] += m * nSo; dS[3][1] += nl * nSo; dS[3][2] += nr * nSo;
                if (tap == 4) { tapS[0] += nl; tapS[1] += nr; }
            }

            // patch : sources -> F1 / F2 / sortie, F1 -> F2 (ou F2 -> F1) ; un filtre coupe laisse passer
            float out[3] { 0.0f, 0.0f, 0.0f };
            FiltCoef fcf[2];
            for (int fi = 0; fi < 2; ++fi)
                if (fr[fi].on) fcf[fi] = fixedC[fi] ? fixC[fi] : filterCoef (fr[fi], fr[fi].cA + (fr[fi].cB - fr[fi].cA) * t, fr[fi].rA + (fr[fi].rB - fr[fi].rA) * t);
            for (int ch = needMono ? 0 : 1; ch < 3; ++ch)
            {
                auto runF = [&] (int fi, float x) noexcept
                {
                    return fr[fi].on ? filterSample (fr[fi], x, v.flt[fi].s[ch], fcf[fi]) : x;
                };
                float x1, x2;
                if (f2First) { x2 = runF (1, b[ch]); x1 = runF (0, a[ch] + x2 * f2f1); }
                else         { x1 = runF (0, a[ch]); x2 = runF (1, b[ch] + x1 * f1f2); }
                if (! multi) out[ch] = d[ch] + x1 * f1Out + x2 * f2Out;
                else
                {
                    // chaque bus : ses sources directes + les filtres qui y vont
                    for (int k = 0; k < nBus; ++k)
                    {
                        float o = dX[k][ch];
                        if (f1Bus == k) o += x1 * f1Out;
                        if (f2Bus == k) o += x2 * f2Out;
                        if (k == 0) out[ch] = o;
                        else if (ch > 0) extraBus[((size_t) k * 2 + (size_t) (ch - 1)) * kChunk + (size_t) i] += o * amp;
                    }
                }
                if (ch > 0)
                {
                    if (tap == 5) tapS[ch - 1] = x1;
                    if (tap == 6) tapS[ch - 1] = x2;
                }
            }
            if (tap > 0) { tL[i] += tapS[0] * amp * 0.5f; tR[i] += tapS[1] * amp * 0.5f; }
            monoBus[i] += out[0] * amp;
            wideL[i] += out[1] * amp;
            wideR[i] += out[2] * amp;
        }
        for (int ri = 0; ri < nRun; ++ri)
            if (run[ri].tbl2 == nullptr || run[ri].same)
                std::copy (std::begin (v.ph[run[ri].oi]), std::end (v.ph[run[ri].oi]), std::begin (v.ph2[run[ri].oi]));
    }

    const float gA = masterPrev * 0.5f, gB = master * 0.5f;
    masterPrev = master;
    const bool monoLows = needMono;
    const float monoStep = (float) (1.0 / (0.02 * sr)) * (wantMono ? 1.0f : -1.0f);   // 20 ms
    for (int k = 1; k < nBus; ++k)
    {
        const float* bl = extraBus.get() + (size_t) k * 2 * kChunk;
        const float* br = bl + kChunk;
        float* ol = busOutL[k] + chunkOff;
        float* orr = busOutR[k] + chunkOff;
        for (int i = 0; i < n; ++i)
        {
            const float og = gA + (gB - gA) * (float) (i + 1) / (float) n;
            ol[i] = bl[i] * og; orr[i] = br[i] * og;
        }
    }
    for (int i = 0; i < n; ++i)
    {
        const float og = gA + (gB - gA) * (float) (i + 1) / (float) n;
        if (monoLows)
        {
            // graves mono : graves du bus mono + (stereo - ses propres graves). Separation
            // complementaire : un son mono ressort tel quel (un carre reste un carre).
            // Avant : passe-haut LR4 + passe-bas LR4 = passe-tout, la phase des graves tournait.
            const float m = lpMono.processSample (0, monoBus[i]);
            const float a = wideL[i] - hpWide.processSample (0, wideL[i]);
            const float b = wideR[i] - hpWide.processSample (1, wideR[i]);
            if (wantMono && monoMix >= 1.0f)
            {
                L[i] += (m + a) * og;
                R[i] += (m + b) * og;
            }
            else
            {
                monoMix = juce::jlimit (0.0f, 1.0f, monoMix + monoStep);
                L[i] += (wideL[i] + monoMix * (m + a - wideL[i])) * og;
                R[i] += (wideR[i] + monoMix * (m + b - wideR[i])) * og;
            }
        }
        else { L[i] += wideL[i] * og; R[i] += wideR[i] * og; }
    }
}
