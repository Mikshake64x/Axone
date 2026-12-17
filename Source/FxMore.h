#pragma once
// Inclus par FxDsp.h (apres Smooth, Biquad et DelayLine), dans le namespace Fx.
//==============================================================================
// 1.1.70 : les nouvelles pedales. Une table decrit chacune (identifiants, modes,
// knobs) : les parametres, le moteur et la fenetre sont construits a partir d'elle.
// Meme regle que les anciens effets : tout reglage glisse (aucun crepitement).
// L'ordre des types et des knobs ne doit plus bouger (sons enregistres).
//==============================================================================
enum Unit_ { uPct = 0, uHz, uMs, uDb, uInt, uPan };
struct KnobDef { const char* key; const char* name; const char* label; float lo, hi, def, centre; int unit; bool main; };
constexpr int kMaxKnobs = 20, kFirstMore = 6;
struct Def
{
    const char* prefix;      // 2 lettres : "wa_on", "wa2_pos"
    const char* key;         // dans l'ordre enregistre ("wah", "wah2")
    const char* name;        // titre de la pedale
    const char* shortName;   // case du multi-effet
    juce::uint32 bright, top, bottom;
    const char* modes[6];    // boutons du haut (UTF-8), nullptr = fin
    int defMode, nKnobs;
    KnobDef knobs[kMaxKnobs];
};

//------------------------------------------------------------------------------
// 1.1.85 : niveau percu constant. Suit l'energie (RMS lent, ~120 ms) du signal avant l'effet et celle
// du signal distordu, et ramene la seconde a la premiere par un gain lisse (~30 ms) : monter le DRIVE
// ne monte plus le volume. Silence : le gain reste ou il est. Borne a -30 dB / +12 dB.
struct LoudnessMatch
{
    float eIn = 0.0f, eOut = 0.0f, g = 1.0f, target = 1.0f, aE = 0.0f, aEf = 0.0f, aEw = 0.0f, aGd = 0.0f, aGu = 0.0f, aGw = 0.0f;
    int warm = 0, cnt = 0;
    double rate = 0.0;
    void setRate (double fs) noexcept
    {
        if (fs == rate) return;
        rate = fs;
        auto k = [fs] (double s) { return 1.0f - std::exp (-1.0f / (float) (s * fs)); };
        aE = k (0.10); aEf = k (0.05); aEw = k (0.004); aGd = k (0.025); aGu = k (0.025); aGw = k (0.003);
    }
    void reset() noexcept { eIn = eOut = 0.0f; g = target = 1.0f; warm = 0; }
    void rewarm() noexcept { warm = (int) (0.03 * rate); }   // reglage change d'un coup : suivi rapide pendant 30 ms
    float step (float in, float out) noexcept
    {
        const float i2 = in * in, o2 = out * out;
        // debut d'un son (apres un silence) : on repart de zero, suivi rapide pendant 30 ms, pas de salve a plein niveau
        if (eIn < 1.0e-8f && i2 > 1.0e-7f && o2 > 1.0e-12f)
        {
            eIn = i2; eOut = o2;
            target = g = juce::jlimit (0.03f, 4.0f, std::sqrt (eIn / eOut));
            warm = (int) (0.03 * rate);
        }
        if (warm > 0) { --warm; eIn += aEw * (i2 - eIn); eOut += aEw * (o2 - eOut); }
        else { eIn += aE * (i2 - eIn); eOut += aEf * (o2 - eOut); }   // le son distordu est suivi un peu plus vite que l'entree
        if ((++cnt & 7) == 0 && eIn > 1.0e-6f && eOut > 1.0e-9f) target = juce::jlimit (0.03f, 4.0f, std::sqrt (eIn / eOut));   // la racine tous les 8 echantillons
        g += (warm > 0 ? aGw : target < g ? aGd : aGu) * (target - g);
        return g;
    }
};

inline const Def& moreDef (int type)
{
    static const Def D[] {
        { "sa", "sat", "Saturation", "SATU", 0xffffb38a, 0xfff97316, 0xff9a4208,
          { "Bande", "Lampe", "Transfo" }, 0, 4,
          { { "drive", "Drive", "DRIVE", 0, 36, 12, 0, uDb, true }, { "tone", "Ton", "TON", 1000, 20000, 14000, 5000, uHz, true },
            { "level", "Niveau", "NIVEAU", -24, 12, 0, 0, uDb, true }, { "mix", "Mix", "MIX", 0, 1, 1, 0, uPct, true } } },
        { "fz", "fuzz", "Fuzz", "FUZZ", 0xffff9d9d, 0xffb91c1c, 0xff5c0b0b,
          { "Silicium", "Germanium", "Octave" }, 0, 4,
          { { "fuzz", "Quantite", "FUZZ", 0, 1, 0.6f, 0, uPct, true }, { "tone", "Ton", "TON", 0, 1, 0.5f, 0, uPct, true },
            { "level", "Niveau", "NIVEAU", -30, 6, -9, 0, uDb, true }, { "mix", "Mix", "MIX", 0, 1, 1, 0, uPct, true } } },
        { "wa", "wah", "Wah", "WAH", 0xffd9f99d, 0xff84cc16, 0xff3f6212,
          { "Manuel", "Auto" }, 1, 6,
          { { "pos", "Position", "POSITION", 0, 1, 0.3f, 0, uPct, true }, { "sens", "Sensibilite", "SENSIBILIT\xc3\x89", 0, 1, 0.6f, 0, uPct, true },
            { "res", "Resonance", "R\xc3\x89SONANCE", 0, 1, 0.6f, 0, uPct, true }, { "mix", "Mix", "MIX", 0, 1, 1, 0, uPct, true },
            { "att", "Attack", "ATTACK", 1, 100, 8, 15, uMs, false }, { "rel", "Release", "RELEASE", 20, 800, 180, 180, uMs, false } } },
        { "ph", "phaser", "Phaser", "PHASER", 0xfffde68a, 0xffeab308, 0xff854d0e,
          { "4 \xc3\xa9tages", "8 \xc3\xa9tages", "12 \xc3\xa9tages" }, 0, 6,
          { { "rate", "Rate", "RATE", 0.02f, 8, 0.4f, 0.8f, uHz, true }, { "depth", "Depth", "DEPTH", 0, 1, 0.7f, 0, uPct, true },
            { "fb", "Feedback", "FEEDBACK", 0, 0.9f, 0.4f, 0, uPct, true }, { "mix", "Mix", "MIX", 0, 1, 0.5f, 0, uPct, true },
            { "freq", "Centre", "CENTRE", 100, 4000, 800, 800, uHz, false }, { "spread", "Stereo", "ST\xc3\x89R\xc3\x89O", 0, 1, 0.5f, 0, uPct, false } } },
        { "fl", "flanger", "Flanger", "FLANGER", 0xff99f6e4, 0xff14b8a6, 0xff0f5e56,
          { "Positif", "N\xc3\xa9gatif" }, 0, 6,
          { { "rate", "Rate", "RATE", 0.02f, 5, 0.25f, 0.5f, uHz, true }, { "depth", "Depth", "DEPTH", 0, 1, 0.7f, 0, uPct, true },
            { "fb", "Feedback", "FEEDBACK", 0, 0.92f, 0.5f, 0, uPct, true }, { "mix", "Mix", "MIX", 0, 1, 0.5f, 0, uPct, true },
            { "delay", "Delay", "DELAY", 0.2f, 10, 2.5f, 2.5f, uMs, false }, { "spread", "Stereo", "ST\xc3\x89R\xc3\x89O", 0, 1, 0.5f, 0, uPct, false } } },
        { "rk", "rack", "Rack Delay", "RACK", 0xffcbd5e1, 0xff64748b, 0xff1e293b,
          { "Large", "Ping-pong", "S\xc3\xa9rie" }, 0, 7,
          { { "t1", "Temps 1", "TEMPS 1", 1, 1500, 360, 300, uMs, true }, { "t2", "Temps 2", "TEMPS 2", 1, 1500, 540, 300, uMs, true },
            { "fb", "Feedback", "FEEDBACK", 0, 0.9f, 0.35f, 0, uPct, true }, { "mix", "Mix", "MIX", 0, 1, 0.35f, 0, uPct, true },
            { "rate", "Mod vitesse", "VITESSE", 0.05f, 8, 0.8f, 0.8f, uHz, false }, { "depth", "Mod profondeur", "MODUL.", 0, 1, 0.25f, 0, uPct, false },
            { "tone", "Ton", "TON", 1000, 16000, 7000, 5000, uHz, false } } },
        { "rs", "reverse", "Reverse", "REVERSE", 0xffa5b4fc, 0xff6366f1, 0xff312e81,
          { "Invers\xc3\xa9", "Invers\xc3\xa9 + \xc3\xa9" "cho" }, 0, 4,
          { { "time", "Temps", "TEMPS", 100, 2000, 500, 500, uMs, true }, { "fb", "Feedback", "FEEDBACK", 0, 0.9f, 0.25f, 0, uPct, true },
            { "tone", "Ton", "TON", 1000, 18000, 9000, 5000, uHz, true }, { "mix", "Mix", "MIX", 0, 1, 0.5f, 0, uPct, true } } },
        { "dm", "dim", "Dimension", "DIMENS.", 0xffbae6fd, 0xff0ea5e9, 0xff075985,
          { "1", "2", "3", "4" }, 1, 3,
          { { "mix", "Dosage", "DOSAGE", 0, 1, 0.7f, 0, uPct, true }, { "width", "Largeur", "LARGEUR", 0, 1, 0.8f, 0, uPct, true },
            { "low", "Low cut", "LOW CUT", 20, 600, 150, 150, uHz, true } } },
        { "ft", "filter", "Filtre", "FILTRE", 0xfff5d0fe, 0xffc026d3, 0xff6b1274,
          { "Passe-bas", "Passe-haut", "Passe-bande", "Coupe-bande", "Peigne" }, 0, 6,
          { { "cut", "Coupure", "COUPURE", 30, 16000, 1200, 1000, uHz, true }, { "res", "Resonance", "R\xc3\x89SONANCE", 0, 1, 0.35f, 0, uPct, true },
            { "drive", "Drive", "DRIVE", 0, 24, 0, 0, uDb, true }, { "mix", "Mix", "MIX", 0, 1, 1, 0, uPct, true },
            { "rate", "LFO vitesse", "VITESSE", 0.02f, 12, 1, 1, uHz, false }, { "depth", "LFO profondeur", "MOUVEMENT", 0, 1, 0, 0, uPct, false } } },
        { "gq", "geq", "EQ graphique", "EQ GRAPH", 0xfffef08a, 0xffca8a04, 0xff713f12,
          { "Large", "\xc3\x89troit" }, 0, 11,
          { { "b1", "31 Hz", "31", -12, 12, 0, 0, uDb, true }, { "b2", "62 Hz", "62", -12, 12, 0, 0, uDb, true }, { "b3", "125 Hz", "125", -12, 12, 0, 0, uDb, true },
            { "b4", "250 Hz", "250", -12, 12, 0, 0, uDb, true }, { "b5", "500 Hz", "500", -12, 12, 0, 0, uDb, true }, { "b6", "1 kHz", "1k", -12, 12, 0, 0, uDb, true },
            { "b7", "2 kHz", "2k", -12, 12, 0, 0, uDb, true }, { "b8", "4 kHz", "4k", -12, 12, 0, 0, uDb, true }, { "b9", "8 kHz", "8k", -12, 12, 0, 0, uDb, true },
            { "b10", "16 kHz", "16k", -12, 12, 0, 0, uDb, true }, { "out", "Sortie", "SORTIE", -12, 12, 0, 0, uDb, false } } },
        { "sp", "split", "Splitter", "SPLIT", 0xffe2e8f0, 0xff94a3b8, 0xff334155,
          { "Deux cha\xc3\xaenes", "M / S" }, 0, 6,
          { { "na", "Pedales A", "P\xc3\x89" "DALES A", 0, 5, 1, 0, uInt, true }, { "nb", "Pedales B", "P\xc3\x89" "DALES B", 0, 5, 1, 0, uInt, true },
            { "la", "Niveau A", "NIVEAU A", -36, 12, 0, 0, uDb, true }, { "lb", "Niveau B", "NIVEAU B", -36, 12, 0, 0, uDb, true },
            { "pa", "Pan A", "PAN A", -1, 1, 0, 0, uPan, false }, { "pb", "Pan B", "PAN B", -1, 1, 0, 0, uPan, false } } },
        // 1.1.85 : Cassette (derniere : les identifiants des autres ne bougent pas)
        { "ca", "cassette", "Cassette", "CASSETTE", 0xffffd9a0, 0xffe0a458, 0xff7a4a10,
          { "Ferrite", "Chrome", "M\xc3\xa9tal" }, 0, 8,
          { { "wow", "Wow", "WOW", 0, 1, 0.3f, 0, uPct, true }, { "flutter", "Flutter", "FLUTTER", 0, 1, 0.25f, 0, uPct, true },
            { "buzz", "Buzz", "BUZZ", 0, 1, 0.2f, 0, uPct, true }, { "hiss", "Souffle", "SOUFFLE", 0, 1, 0.35f, 0, uPct, true },
            { "crackle", "Crachotements", "CRACKLE", 0, 1, 0.25f, 0, uPct, true }, { "sat", "Saturation", "SATURA", 0, 1, 0.5f, 0, uPct, true },
            { "wear", "Usure", "USURE", 0, 1, 0.4f, 0, uPct, true }, { "mix", "Mix", "MIX", 0, 1, 1, 0, uPct, true } } },
        // 1.1.85 : Console (n entrees, m sorties, un niveau par prise). Derniere : les identifiants des autres ne bougent pas.
        { "co", "console", "Console", "CONSOLE", 0xffcfe3ee, 0xff5aa9c9, 0xff1d4a63,
          { "Console" }, 0, 18,
          { { "ni", "Entrees", "ENTR\xc3\x89" "ES", 1, 8, 4, 0, uInt, true }, { "no", "Sorties", "SORTIES", 1, 8, 4, 0, uInt, true },
            { "i1", "Entree 1", "E1", -60, 12, 0, 0, uDb, false }, { "i2", "Entree 2", "E2", -60, 12, 0, 0, uDb, false },
            { "i3", "Entree 3", "E3", -60, 12, 0, 0, uDb, false }, { "i4", "Entree 4", "E4", -60, 12, 0, 0, uDb, false },
            { "i5", "Entree 5", "E5", -60, 12, 0, 0, uDb, false }, { "i6", "Entree 6", "E6", -60, 12, 0, 0, uDb, false },
            { "i7", "Entree 7", "E7", -60, 12, 0, 0, uDb, false }, { "i8", "Entree 8", "E8", -60, 12, 0, 0, uDb, false },
            { "o1", "Sortie 1", "S1", -60, 12, 0, 0, uDb, false }, { "o2", "Sortie 2", "S2", -60, 12, 0, 0, uDb, false },
            { "o3", "Sortie 3", "S3", -60, 12, 0, 0, uDb, false }, { "o4", "Sortie 4", "S4", -60, 12, 0, 0, uDb, false },
            { "o5", "Sortie 5", "S5", -60, 12, 0, 0, uDb, false }, { "o6", "Sortie 6", "S6", -60, 12, 0, 0, uDb, false },
            { "o7", "Sortie 7", "S7", -60, 12, 0, 0, uDb, false }, { "o8", "Sortie 8", "S8", -60, 12, 0, 0, uDb, false } } },
    };
    return D[juce::jlimit (0, (int) (sizeof (D) / sizeof (D[0])) - 1, type - kFirstMore)];
}

//------------------------------------------------------------------------------
// filtre a variables d'etat (topologie TPT) : stable meme quand la coupure bouge a chaque echantillon
struct Svf
{
    float g = 0.1f, k = 1.0f, a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, ic1[2] {}, ic2[2] {};
    void reset() noexcept { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
    void set (double fs, float f, float q) noexcept
    {
        g = (float) std::tan (kPi * juce::jlimit (10.0, fs * 0.45, (double) f) / fs);
        k = 1.0f / juce::jmax (0.3f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void run (float x, int c, float& lp, float& bp, float& hp) noexcept
    {
        const float v3 = x - ic2[c], v1 = a1 * ic1[c] + a2 * v3, v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c]; ic2[c] = 2.0f * v2 - ic2[c];
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
};
// tanh sans repliement (primitive : ln cosh) -> saturations propres sans surechantillonnage
struct SoftSat
{
    double x1 = 0.0, f1 = 0.0;
    void reset() noexcept { x1 = f1 = 0.0; }
    float run (float in) noexcept
    {
        const double x = in, a = std::abs (x), f = a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453, d = x - x1;
        const double y = std::abs (d) > 1.0e-4 ? (f - f1) / d : std::tanh (0.5 * (x + x1));
        x1 = x; f1 = f;
        return (float) y;
    }
};
struct DcBlock
{
    float x1 = 0.0f, y1 = 0.0f;
    void reset() noexcept { x1 = y1 = 0.0f; }
    float run (float x) noexcept { y1 = x - x1 + 0.9995f * y1; x1 = x; return y1; }
};
struct OnePole
{
    float z = 0.0f;
    void reset() noexcept { z = 0.0f; }
    float lp (float x, float a) noexcept { z += a * (x - z); return z; }
    static float coef (double fs, float hz) noexcept { return 1.0f - (float) std::exp (-2.0 * kPi * juce::jlimit (5.0, fs * 0.45, (double) hz) / fs); }
};
// tete de lecture : petit ecart -> le temps glisse ; grand ecart -> fondu de 30 ms vers la nouvelle position
struct ReadHead
{
    float cur = 1.0f, old = 1.0f, x = 1.0f;
    void snap (float d) noexcept { cur = old = d; x = 1.0f; }
    void move (float tgt, double fs) noexcept
    {
        if (x < 1.0f) x = juce::jmin (1.0f, x + 1.0f / (0.03f * (float) fs));
        else if (std::abs (tgt - cur) > (float) fs * 0.005f) { old = cur; cur = tgt; x = 0.0f; }
        else cur += (tgt - cur) * 0.0004f;
    }
    float read (const DelayLine& d, float offset) const noexcept
    {
        const float y = d.read (cur + offset);
        if (x >= 1.0f) return y;
        const float o = d.read (old + offset);
        return o + (y - o) * smoothStep (x);
    }
};

//------------------------------------------------------------------------------
struct More
{
    double fs = 48000.0;
    bool fresh = true, fast = false;
    Smooth sm[kMaxKnobs];
    float p[kMaxKnobs] {};
    virtual ~More() = default;
    virtual void prepare (double sr) { fs = sr; reset(); }
    virtual void reset() { fresh = true; }
    virtual void start (int /*mode*/) {}
    // g : ouvre / ferme l'ecriture des lignes a retard quand la pedale s'allume ou change de mode
    virtual void tick (float& l, float& r, int mode, float g) = 0;
    void process (float* L, float* R, int n, const float* v, int nk, int mode, const float* gate)
    {
        if (fresh)
        {
            for (int k = 0; k < nk; ++k) { sm[k].snap (v[k]); p[k] = v[k]; }
            start (mode);
            fresh = false;
        }
        const float a = smoothCoef (fs, fast ? 0.003 : 0.012);
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < nk; ++k) p[k] = sm[k].next (v[k], a);
            tick (L[i], R[i], mode, gate != nullptr ? gate[i] : 1.0f);
        }
    }
    static float db (float d) noexcept { return std::pow (10.0f, d * 0.05f); }
};

//------------------------------------------------------------------------------
struct SaturationFx : More
{
    SoftSat sat[2]; DcBlock dc[2]; OnePole tone[2], body[2]; LoudnessMatch lm[2];
    void reset() override { More::reset(); for (int c = 0; c < 2; ++c) { sat[c].reset(); dc[c].reset(); tone[c].reset(); body[c].reset(); lm[c].reset(); } }
    void tick (float& l, float& r, int mode, float) override
    {
        const float g = db (p[0]), comp = 0.72f / std::sqrt (g), lvl = db (p[2]), mix = p[3];
        const float aT = OnePole::coef (fs, p[1]), aB = OnePole::coef (fs, 220.0f);
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float x = *io[c];
            float y;
            if (mode == 1)      y = sat[c].run (x * g + 0.35f) - 0.3364f;                    // Lampe : asymetrique (harmoniques paires)
            else if (mode == 2) { const float low = body[c].lp (x, aB); y = sat[c].run ((x + low * 0.8f) * g * 0.8f); }   // Transfo : les graves saturent d'abord
            else                y = sat[c].run (x * g);                                      // Bande
            y = tone[c].lp (dc[c].run (y) * comp, aT);
            lm[c].setRate (fs);
            y *= lm[c].step (x, y) * lvl;   // 1.1.85 : niveau percu constant quand le DRIVE monte
            *io[c] = x + (y - x) * mix;
        }
    }
};

//------------------------------------------------------------------------------
struct FuzzFx : More
{
    SoftSat s1[2], s2[2]; DcBlock dc[2], dcIn[2]; OnePole lo[2], pre[2];
    void reset() override { More::reset(); for (int c = 0; c < 2; ++c) { s1[c].reset(); s2[c].reset(); dc[c].reset(); dcIn[c].reset(); lo[c].reset(); pre[c].reset(); } }
    void tick (float& l, float& r, int mode, float) override
    {
        const float g = db (18.0f + 34.0f * p[0]), tone = p[1], lvl = db (p[2]), mix = p[3];
        const float aL = OnePole::coef (fs, 900.0f), aP = OnePole::coef (fs, 6500.0f);
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float x = *io[c];
            float in = pre[c].lp (x, aP);
            if (mode == 2) in = dcIn[c].run (std::abs (in)) * 1.6f;                      // Octave : redressement -> une octave au-dessus
            float y = mode == 1 ? s1[c].run (in * g * 0.55f + 0.6f) - 0.537f              // Germanium : doux et asymetrique
                                : s1[c].run (in * g);
            y = s2[c].run (y * 3.0f);
            y = dc[c].run (y);
            const float low = lo[c].lp (y, aL), high = y - low;
            y = (low * (1.0f - tone) * 1.6f + high * tone * 1.8f) * 0.6f * lvl;
            *io[c] = x + (y - x) * mix;
        }
    }
};

//------------------------------------------------------------------------------
struct WahFx : More
{
    Svf f; float env = 0.0f, posS = 0.0f;
    void reset() override { More::reset(); f.reset(); env = 0.0f; }
    void start (int mode) override { posS = mode == 0 ? p[0] : 0.0f; }
    void tick (float& l, float& r, int mode, float) override
    {
        const float in = std::abs (0.5f * (l + r));
        const float ta = in > env ? p[4] : p[5];
        env += (in - env) * (1.0f - (float) std::exp (-1.0 / (0.001 * ta * fs)));
        float m = p[0];
        if (mode == 1) m = juce::jlimit (0.0f, 1.0f, p[0] * 0.5f + env * p[1] * 6.0f);   // Auto : suit le volume du son
        posS += (m - posS) * 0.01f;
        const float freq = 350.0f * std::pow (2800.0f / 350.0f, posS), q = 2.0f + 10.0f * p[2];
        f.set (fs, freq, q);
        const float mix = p[3], gain = (1.9f + 2.1f * p[2]) / q;
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            float lp, bp, hp;
            const float x = *io[c];
            f.run (x, c, lp, bp, hp);
            const float y = bp * gain * 1.6f + lp * 0.12f;
            *io[c] = x + (y - x) * mix;
        }
    }
};

//------------------------------------------------------------------------------
struct PhaserFx : More
{
    float z[2][12] {}, last[2] {};
    double ph = 0.0;
    void reset() override { More::reset(); for (auto& a : z) for (auto& x : a) x = 0.0f; last[0] = last[1] = 0.0f; ph = 0.0; }
    void tick (float& l, float& r, int mode, float) override
    {
        const int stages = 4 * (juce::jlimit (0, 2, mode) + 1);
        ph += p[0] / fs; if (ph >= 1.0) ph -= 1.0;
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float lfo = (float) std::sin (2.0 * kPi * (ph + 0.25 * p[5] * c));
            const double f = juce::jlimit (20.0, fs * 0.45, (double) p[4] * std::pow (2.0, 2.0 * p[1] * lfo));
            const double t = std::tan (kPi * f / fs);
            const float a = (float) ((t - 1.0) / (t + 1.0));
            const float x = *io[c];
            float y = x + last[c] * p[2];
            for (int s = 0; s < stages; ++s) { const float o = a * y + z[c][s]; z[c][s] = y - a * o; y = o; }
            last[c] = y;
            const float wet = y * (1.0f - 0.35f * p[2]);
            *io[c] = x + (wet - x) * p[3];
        }
    }
};

//------------------------------------------------------------------------------
struct FlangerFx : More
{
    DelayLine line[2]; double ph = 0.0;
    void prepare (double sr) override { for (auto& d : line) d.prepare ((int) (sr * 0.03)); More::prepare (sr); }
    void reset() override { More::reset(); for (auto& d : line) d.reset(); ph = 0.0; }
    void tick (float& l, float& r, int mode, float g) override
    {
        ph += p[0] / fs; if (ph >= 1.0) ph -= 1.0;
        const float sign = mode == 1 ? -1.0f : 1.0f;
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float lfo = (float) std::sin (2.0 * kPi * (ph + 0.25 * p[5] * c));
            const float ms = juce::jmax (0.05f, p[4] * (1.0f + 0.92f * p[1] * lfo));
            const float y = line[c].read (ms * 0.001f * (float) fs + 1.0f) * sign;
            const float x = *io[c];
            line[c].push (g * (x + y * p[2]));
            const float wet = (x + y) * (1.0f - 0.3f * p[2]);
            *io[c] = x + (wet * 0.75f - x) * p[3];
        }
    }
};

//------------------------------------------------------------------------------
// delay facon rack des annees 80 : deux temps, modulation, repetitions filtrees et un peu chaudes
struct RackFx : More
{
    DelayLine line[2]; ReadHead head[2]; OnePole lp[2]; double ph = 0.0;
    void prepare (double sr) override { for (auto& d : line) d.prepare ((int) (sr * 1.7)); More::prepare (sr); }
    void reset() override { More::reset(); for (auto& d : line) d.reset(); for (auto& f : lp) f.reset(); ph = 0.0; }
    void start (int) override { head[0].snap (p[0] * 0.001f * (float) fs); head[1].snap (p[1] * 0.001f * (float) fs); }
    void tick (float& l, float& r, int mode, float g) override
    {
        ph += p[4] / fs; if (ph >= 1.0) ph -= 1.0;
        float y[2];
        const float a = OnePole::coef (fs, p[6]);
        for (int c = 0; c < 2; ++c)
        {
            head[c].move (p[c] * 0.001f * (float) fs, fs);
            const float mod = p[5] * 0.0025f * (float) fs * (1.0f + (float) std::sin (2.0 * kPi * (ph + 0.5 * c)));
            y[c] = lp[c].lp (head[c].read (line[c], mod), a);
        }
        const float m = 0.5f * (l + r), fb = p[2];
        auto warm = [] (float x) noexcept { return std::tanh (x * 0.8f) * 1.25f; };
        if (mode == 1)      { line[0].push (g * warm (m + fb * y[1])); line[1].push (g * warm (fb * y[0])); }
        else if (mode == 2) { line[0].push (g * warm (m + fb * y[1])); line[1].push (g * warm (y[0])); }
        else                { line[0].push (g * warm (m + fb * y[0])); line[1].push (g * warm (m + fb * y[1])); }
        l = l * (1.0f - p[3] * 0.5f) + y[0] * p[3];
        r = r * (1.0f - p[3] * 0.5f) + y[1] * p[3];
    }
};

//------------------------------------------------------------------------------
// reverse : deux lectures a l'envers qui se relaient en fondu (la longueur ne change qu'a volume nul)
struct ReverseFx : More
{
    DelayLine line[2]; OnePole lp[2]; float phase[2] {}, len[2] {};
    void prepare (double sr) override { for (auto& d : line) d.prepare ((int) (sr * 4.3)); More::prepare (sr); }
    void reset() override { More::reset(); for (auto& d : line) d.reset(); for (auto& f : lp) f.reset(); }
    void start (int) override { phase[0] = 0.0f; phase[1] = 0.5f; len[0] = len[1] = p[0] * 0.001f * (float) fs; }
    void tick (float& l, float& r, int mode, float g) override
    {
        float wl = 0.0f, wr = 0.0f;
        for (int k = 0; k < 2; ++k)
        {
            phase[k] += 1.0f / juce::jmax (64.0f, len[k]);
            if (phase[k] >= 1.0f) { phase[k] -= 1.0f; len[k] = p[0] * 0.001f * (float) fs; }
            const float s = (float) std::sin (kPi * phase[k]), w = s * s;
            const float d = 2.0f * phase[k] * len[k] + 2.0f;   // la tete recule : le son passe a l'envers
            wl += w * line[0].read (d); wr += w * line[1].read (d);
        }
        const float a = OnePole::coef (fs, p[2]);
        wl = lp[0].lp (wl, a); wr = lp[1].lp (wr, a);
        float fl = wl, fr = wr;
        if (mode == 1) { const float d = juce::jmax (1.0f, 0.75f * len[0]); fl += 0.5f * line[0].read (d); fr += 0.5f * line[1].read (d); }
        const float fb = p[1] * (mode == 1 ? 0.66f : 1.0f);
        line[0].push (g * (l + fb * fl)); line[1].push (g * (r + fb * fr));
        l += (wl - l) * p[3];
        r += (wr - r) * p[3];
    }
};

//------------------------------------------------------------------------------
// "Dimension" : deux retards courts qui bougent en sens contraire, croises en opposition (large sans tanguer)
struct DimensionFx : More
{
    DelayLine line; OnePole low; double ph = 0.0; Smooth rate, depth;
    void prepare (double sr) override { line.prepare ((int) (sr * 0.03)); More::prepare (sr); }
    void reset() override { More::reset(); line.reset(); low.reset(); ph = 0.0; }
    static float rateOf (int m) noexcept  { static const float v[] { 0.25f, 0.42f, 0.58f, 0.85f }; return v[juce::jlimit (0, 3, m)]; }
    static float depthOf (int m) noexcept { static const float v[] { 0.9f, 1.5f, 2.1f, 2.8f }; return v[juce::jlimit (0, 3, m)]; }
    void start (int mode) override { rate.snap (rateOf (mode)); depth.snap (depthOf (mode)); }
    void tick (float& l, float& r, int mode, float g) override
    {
        const float rt = rate.next (rateOf (mode), 0.0008f), dp = depth.next (depthOf (mode), 0.0004f);
        ph += rt / fs; if (ph >= 1.0) ph -= 1.0;
        const float tri = (float) (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph);
        const float m = 0.5f * (l + r), hi = m - low.lp (m, OnePole::coef (fs, p[2]));
        const float msToS = (float) fs * 0.001f;
        const float a = line.read ((7.0f + dp * tri) * msToS), b = line.read ((7.0f - dp * tri) * msToS);
        line.push (g * hi);
        const float wl = a - 0.6f * b, wr = b - 0.6f * a;
        const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * (0.4f + 1.6f * p[1]);
        l = l * (1.0f - 0.2f * p[0]) + (mid + side) * p[0] * 0.58f;
        r = r * (1.0f - 0.2f * p[0]) + (mid - side) * p[0] * 0.58f;
    }
};

//------------------------------------------------------------------------------
struct FilterFx : More
{
    Svf f; SoftSat sat[2]; DelayLine comb[2]; double ph = 0.0;
    void prepare (double sr) override { for (auto& d : comb) d.prepare ((int) (sr * 0.05)); More::prepare (sr); }
    void reset() override { More::reset(); f.reset(); for (auto& s : sat) s.reset(); for (auto& d : comb) d.reset(); ph = 0.0; }
    void tick (float& l, float& r, int mode, float g) override
    {
        ph += p[4] / fs; if (ph >= 1.0) ph -= 1.0;
        const float lfo = (float) std::sin (2.0 * kPi * ph);
        const float freq = juce::jlimit (20.0f, (float) fs * 0.45f, p[0] * std::pow (2.0f, 3.0f * p[5] * lfo));
        const float res = p[1], q = 0.6f + 14.0f * res * res;
        f.set (fs, freq, q);
        const float drive = db (p[2]), comp = 1.0f / std::sqrt (drive), amount = juce::jmin (1.0f, p[2] / 6.0f);
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float x = *io[c];
            const float driven = x + (sat[c].run (x * drive) * comp - x) * amount;
            float y;
            if (mode == 4)
            {
                const float d = juce::jlimit (1.0f, (float) fs * 0.045f, (float) fs / juce::jmax (25.0f, freq));
                const float echo = comb[c].read (d);
                comb[c].push (g * (driven + echo * res * 0.92f));
                y = (driven + echo) * 0.6f * (1.0f - 0.35f * res);
            }
            else
            {
                float lp, bp, hp;
                f.run (driven, c, lp, bp, hp);
                y = mode == 0 ? lp : mode == 1 ? hp : mode == 2 ? bp * f.k : driven - f.k * bp;
                if (mode < 2) y *= 1.0f / (1.0f + res * res * 1.6f);   // la resonance ne fait pas exploser le niveau
            }
            *io[c] = x + (y - x) * p[3];
        }
    }
};

//------------------------------------------------------------------------------
struct GraphicEqFx : More
{
    Biquad band[10]; float setGain[10] {}; int lastMode = -1;
    static float freqOf (int b) noexcept { static const float f[] { 31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 }; return f[juce::jlimit (0, 9, b)]; }
    static float qOf (int mode) noexcept { return mode == 1 ? 2.6f : 1.35f; }
    void reset() override { More::reset(); for (auto& b : band) b.reset(); }
    void start (int mode) override { for (int b = 0; b < 10; ++b) { setGain[b] = p[b]; band[b].set (Biquad::Peak, fs, freqOf (b), p[b], qOf (mode)); } lastMode = mode; }
    void tick (float& l, float& r, int mode, float) override
    {
        for (int b = 0; b < 10; ++b)
            if (p[b] != setGain[b] || mode != lastMode) { setGain[b] = p[b]; band[b].set (Biquad::Peak, fs, freqOf (b), p[b], qOf (mode)); }
        lastMode = mode;
        for (auto& b : band) { l = b.process (l, 0); r = b.process (r, 1); }
        const float o = db (p[10]);
        l *= o; r *= o;
    }
};

//------------------------------------------------------------------------------
// 1.1.85 : Cassette. Wow / flutter (la bande vacille : delai module), saturation de bande, usure
// (le haut part), puis buzz (ronflette du secteur), souffle et crachotements. Le niveau percu du
// son traite reste celui du son d'entree (LoudnessMatch). MIX a 0 : son direct, sans rien ajouter.
struct CassetteFx : More
{
    DelayLine line[2]; SoftSat sat[2]; OnePole w1[2], w2[2], hp[2], hs[2]; LoudnessMatch lm[2];
    double ph[4] {}; float hum = 0.0f, click = 0.0f, drift = 0.0f; juce::uint32 rng = 22222u;
    void prepare (double sr) override { for (auto& d : line) d.prepare ((int) (sr * 0.02)); More::prepare (sr); }
    void reset() override
    {
        More::reset();
        for (auto& d : line) d.reset();
        for (int c = 0; c < 2; ++c) { sat[c].reset(); w1[c].reset(); w2[c].reset(); hp[c].reset(); hs[c].reset(); lm[c].reset(); }
        for (auto& x : ph) x = 0.0; hum = click = drift = 0.0f;
    }
    float noise() noexcept { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float) (int) rng * (1.0f / 2147483648.0f); }
    // reglages recalcules tous les 4 echantillons (les pow / sin ne tournent plus a chaque echantillon)
    int cnt = 0; float wob = 0.0f, drive = 1.0f, aW = 0.5f, aS = 0.5f, hissA = 0.0f, buzzA = 0.0f, crA = 0.0f, crP = 0.0f, sq = 1.0f;
    void control (int mode)
    {
        // p : 0 wow, 1 flutter, 2 buzz, 3 souffle, 4 crachotements, 5 saturation, 6 usure, 7 mix
        ph[0] += 4 * 0.55 / fs; ph[1] += 4 * 6.3 / fs; ph[2] += 4 * 11.7 / fs; ph[3] += 4 * 50.0 / fs;
        for (auto& x : ph) if (x >= 1.0) x -= 1.0;
        drift += (noise() * 0.5f - drift) * (float) (4 * 0.4 / fs);   // derive lente et irreguliere de la vitesse
        const float msS = (float) fs * 0.001f;
        wob = p[0] * 1.1f * msS * ((float) std::sin (2.0 * kPi * ph[0]) + 6.0f * drift)
            + p[1] * 0.11f * msS * ((float) std::sin (2.0 * kPi * ph[1]) + 0.6f * (float) std::sin (2.0 * kPi * ph[2]));
        const float amt = mode == 2 ? 1.55f : mode == 1 ? 0.8f : 1.0f;              // Metal dense, Chrome plus doux
        drive = db (3.0f + 15.0f * p[5] * amt);
        sq = 1.0f / std::sqrt (drive);
        const float cut = (mode == 1 ? 17000.0f : mode == 2 ? 14000.0f : 12000.0f) * std::pow (0.2f, p[6]);   // usure : le haut part
        aW = OnePole::coef (fs, cut); aS = OnePole::coef (fs, 3500.0f);
        hissA = p[3] > 0.0f ? db (-72.0f + 40.0f * p[3]) : 0.0f;
        buzzA = p[2] > 0.0f ? db (-76.0f + 38.0f * p[2]) : 0.0f;
        crP = p[4] * 9.0f / (float) fs;   // evenements par seconde
        crA = db (-36.0f + 16.0f * p[4]);
        hum = (float) (std::sin (2.0 * kPi * ph[3]) + 0.5 * std::sin (4.0 * kPi * ph[3] + 0.6) + 0.25 * std::sin (6.0 * kPi * ph[3] + 1.1));
    }
    void tick (float& l, float& r, int mode, float g) override
    {
        if ((cnt++ & 3) == 0) control (mode);
        const float base = (float) (fs * 0.006) + 1.0f, msS = (float) fs * 0.001f;
        if (crP > 0.0f && (noise() * 0.5f + 0.5f) < crP) click = 0.2f + 0.8f * (noise() * 0.5f + 0.5f);
        click *= 0.9965f;
        const float crAmp = click * crA;
        float* io[2] { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            const float x = *io[c];
            line[c].push (g * x);
            const float dry = line[c].read (base);
            const float y0 = line[c].read (juce::jmax (1.0f, base + wob + (c == 1 ? 0.35f * msS * p[0] : 0.0f)));   // la bande qui vacille
            float y = sat[c].run (y0 * drive) * sq;
            y = w2[c].lp (w1[c].lp (y, aW), aW);
            lm[c].setRate (fs);
            y *= lm[c].step (y0, y);   // meme niveau que la bande propre (saturation et usure ne changent pas le volume)
            const float nz = noise(), hi = nz - hs[c].lp (nz, aS);   // souffle : le grave en moins (bruit de bande)
            y += hi * hissA + (hum + 0.35f * nz) * buzzA + (noise() * click) * crAmp * 3.0f;
            *io[c] = dry + (y - dry) * p[7];
        }
    }
};

//------------------------------------------------------------------------------
// 1.1.85 : Console. En chaine (sans patch libre) : un simple niveau (entree 1 x sortie 1). Dans le patch,
// les operations ConIn / ConMix / ConOut de la Chaine font le travail (voir processGraph).
struct ConsoleFx : More
{
    static float lin (float d) noexcept { return d <= -59.5f ? 0.0f : db (d); }
    void tick (float& l, float& r, int, float) override { const float g = lin (p[2]) * lin (p[10]); l *= g; r *= g; }
};

//------------------------------------------------------------------------------
inline std::unique_ptr<More> makeMore (int type)
{
    switch (type - kFirstMore)
    {
        case 0:  return std::make_unique<SaturationFx>();
        case 1:  return std::make_unique<FuzzFx>();
        case 2:  return std::make_unique<WahFx>();
        case 3:  return std::make_unique<PhaserFx>();
        case 4:  return std::make_unique<FlangerFx>();
        case 5:  return std::make_unique<RackFx>();
        case 6:  return std::make_unique<ReverseFx>();
        case 7:  return std::make_unique<DimensionFx>();
        case 8:  return std::make_unique<FilterFx>();
        case 9:  return std::make_unique<GraphicEqFx>();
        case 11: return std::make_unique<CassetteFx>();   // 10 : le Splitter (traite par la chaine)
        case 12: return std::make_unique<ConsoleFx>();
        default: return {};   // le Splitter est traite par la chaine
    }
}
