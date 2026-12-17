#pragma once
#include <JuceHeader.h>
#include "Params.h"

//==============================================================================
// 1.1.87 : Arpegiateur. Il lit les notes tenues au clavier et rejoue, a chaque pas, ces memes notes
// transposees du degre de la gamme choisi (les accords tenus sont transposes ensemble) ; les
// enveloppes repartent a chaque pas. Allume, la note jouee tout droit est coupee. Tout se passe sur
// le fil audio : pas d'allocation, pas de verrou.
class Arp
{
public:
    Arp() { out.ensureSize (8192); }   // 1.1.88 : place reservee hors du fil audio

    struct Settings
    {
        bool on = false;
        int scale = 1, root = 0, rate = 3, dir = 0, length = Params::kArpSteps;
        float gate = 0.7f, swing = 0.0f;
        int step[Params::kArpSteps] {};      // ligne de la grille, -1 : silence
        float vel[Params::kArpSteps] {};
    };

    // etat lisible par l'interface (page Arpegiateur)
    std::atomic<int> stepNow { -1 };         // pas qui joue, -1 : rien
    std::atomic<int> offsetNow { 0 };        // transposition du pas qui joue, en demi-tons
    std::atomic<int> noteNow { -1 };         // premiere note jouee (numero MIDI), -1 : rien
    std::atomic<int> baseNote { -1 };        // 1.1.89 : la plus grave des notes tenues (les lignes de la grille s'y comptent), -1 : rien

    // 1.1.89 : les pas sont des DEGRES de la gamme comptes a partir de la note tenue (placee d'abord dans la gamme : si elle
    // n'en fait pas partie, c'est la note de la gamme la plus proche). Avant, un ecart fixe en demi-tons : changer la tonique
    // ne changeait rien. root : 0..11 (do = 0) ; le degre est un nombre entier compte depuis la tonique de MIDI 0.
    static int floorDiv (int a, int b) noexcept { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    static int degreeOf (const Params::ArpScale& sc, int root, int note) noexcept
    {
        const int ns = (int) sc.steps.size();
        const int rel = note - root, oct = floorDiv (rel, 12), r = rel - 12 * oct;
        int best = 0, bestD = 1000;
        for (int i = 0; i < ns; ++i) { const int d = std::abs (sc.steps[(size_t) i] - r); if (d < bestD) { bestD = d; best = i; } }
        if (std::abs (sc.steps[0] + 12 - r) < bestD) return (oct + 1) * ns;   // plus pres de la tonique de l'octave du dessus
        return oct * ns + best;
    }
    static int noteAtDegree (const Params::ArpScale& sc, int root, int degree) noexcept
    {
        const int ns = (int) sc.steps.size(), oct = floorDiv (degree, ns), idx = degree - oct * ns;
        return root + 12 * oct + sc.steps[(size_t) idx];
    }

    void reset()
    {
        for (auto& v : held) v = 0;
        baseNote.store (-1);
        nSounding = 0;
        running = false; wasOn = false; pending = false;
        index = 0; dirSign = 1; stepCount = 0; toNextStep = 0.0; toOff = 0.0;
        stepNow.store (-1); noteNow.store (-1);
    }

    // beats par pas : 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32
    static double beatsOf (int rate) noexcept
    {
        static const double b[] { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
        return b[juce::jlimit (0, 5, rate)];
    }

    void process (juce::MidiBuffer& midi, int numSamples, double sampleRate, double bpm, const Settings& s)
    {
        if (sampleRate <= 0.0 || numSamples <= 0) return;
        if (! s.on && ! wasOn) { trackOnly (midi); updateBase(); return; }   // eteint : le son passe tel quel, on suit seulement les notes tenues
        const auto& scales = Params::arpScales();
        const auto& sc = scales[(size_t) juce::jlimit (0, (int) scales.size() - 1, s.scale)];
        const double stepLen = juce::jmax (1.0, sampleRate * 60.0 / juce::jlimit (30.0, 300.0, bpm) * beatsOf (s.rate));

        // 1.1.88 : tampon de sortie garde d'un bloc a l'autre (avant : cree a chaque bloc, allocation sur le fil audio)
        out.clear();
        auto emit = [this] (const juce::MidiMessage& m, int pos) { out.addEvent (m, juce::jmax (0, pos)); };

        // 1. messages d'entree : les notes mettent a jour les notes tenues ; allume, elles ne passent plus
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int pos = meta.samplePosition;
            if (m.isNoteOn())
            {
                if (s.on && ! anyHeld()) { running = false; }   // premiere note : l'arp repart du premier pas
                held[m.getNoteNumber()] = juce::jmax (1, (int) m.getRawData()[2]);
                if (! s.on) emit (m, pos);
            }
            else if (m.isNoteOff())
            {
                held[m.getNoteNumber()] = 0;
                if (! s.on) emit (m, pos);
            }
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                for (auto& v : held) v = 0;
                emit (m, pos);
            }
            else emit (m, pos);
        }

        // 2. allume / eteint : le relais passe sans note coincee
        if (s.on != wasOn)
        {
            if (s.on)
            {
                for (int n = 0; n < 128; ++n) if (held[n] > 0) emit (juce::MidiMessage::noteOff (1, n), 0);   // les notes jouees tout droit
                running = false;
            }
            else
            {
                releaseAll (emit, 0);
                for (int n = 0; n < 128; ++n) if (held[n] > 0) emit (juce::MidiMessage::noteOn (1, n, (juce::uint8) held[n]), 0);
                pending = false; running = false;
                stepNow.store (-1); noteNow.store (-1);
            }
            wasOn = s.on;
        }

        if (s.on)
        {
            if (! anyHeld())
            {
                releaseAll (emit, 0);   // plus rien de tenu : les dernieres notes s'eteignent
                pending = false; running = false;
                stepNow.store (-1); noteNow.store (-1);
            }
            else
            {
                if (! running) { running = true; toNextStep = 0.0; index = 0; dirSign = 1; stepCount = 0; pending = false; }
                const int len = juce::jlimit (1, Params::kArpSteps, s.length);
                double t = 0.0;
                for (;;)
                {
                    const double tStep = t + toNextStep, tOff = pending ? t + toOff : 1.0e30;
                    const double tNext = juce::jmin (tStep, tOff);
                    if (tNext >= (double) numSamples) break;
                    const double dt = tNext - t;
                    toNextStep -= dt; toOff -= dt; t = tNext;
                    const int pos = juce::jlimit (0, numSamples - 1, (int) t);
                    if (pending && toOff <= 1.0e-9)
                    {
                        releaseAll (emit, pos);
                        pending = false;
                    }
                    if (toNextStep <= 1.0e-9)   // debut d'un pas
                    {
                        releaseAll (emit, pos);
                        const int slot = index % len;
                        const int row = s.step[slot];
                        if (row >= 0)
                        {
                            const int root = juce::jlimit (0, 11, s.root);
                            const float vel = juce::jlimit (0.05f, 1.0f, s.vel[slot]);
                            int first = -1, firstHeld = -1;
                            for (int n = 0; n < 128 && nSounding < kMaxSounding; ++n)
                                if (held[n] > 0)
                                {
                                    // degres de la gamme a partir de la note tenue (1.1.89)
                                    const int note = juce::jlimit (0, 127, noteAtDegree (sc, root, degreeOf (sc, root, n) + row));
                                    emit (juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, juce::roundToInt ((float) held[n] * vel))), pos);
                                    sounding[nSounding++] = note;
                                    if (first < 0) { first = note; firstHeld = n; }
                                }
                            stepNow.store (slot); offsetNow.store (first >= 0 ? first - firstHeld : 0); noteNow.store (first);
                            pending = true;
                            toOff = juce::jlimit (0.05, 0.98, (double) s.gate) * stepLen;
                        }
                        else { stepNow.store (slot); offsetNow.store (0); noteNow.store (-1); pending = false; }
                        // duree jusqu'au pas suivant : le swing retarde un pas sur deux
                        const double sw = (double) s.swing * stepLen;
                        toNextStep = stepLen + ((stepCount & 1) == 0 ? sw : -sw);
                        ++stepCount;
                        advanceIndex (s, len);
                    }
                }
                const double rest = (double) numSamples - t;
                toNextStep -= rest; if (pending) toOff -= rest;
            }
        }
        else stepNow.store (-1);
        midi.swapWith (out);
        updateBase();
    }

private:
    static constexpr int kMaxSounding = 160;
    int held[128] {};
    int sounding[kMaxSounding] {};
    int nSounding = 0;
    double toNextStep = 0.0, toOff = 0.0;
    int index = 0, dirSign = 1, stepCount = 0;
    bool pending = false, running = false, wasOn = false;
    juce::Random rng { 1234 };
    juce::MidiBuffer out;   // apres swapWith, il garde le tampon d'entree : vide au bloc suivant, sa place reste

    bool anyHeld() const { for (int v : held) if (v > 0) return true; return false; }
    void updateBase() { int b = -1; for (int n = 0; n < 128; ++n) if (held[n] > 0) { b = n; break; } baseNote.store (b, std::memory_order_relaxed); }
    // eteint et sans changement : seules les notes tenues sont suivies (le son passe tel quel)
    void trackOnly (juce::MidiBuffer& midi)
    {
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOn()) held[m.getNoteNumber()] = juce::jmax (1, (int) m.getRawData()[2]);
            else if (m.isNoteOff()) held[m.getNoteNumber()] = 0;
            else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : held) v = 0;
        }
    }

    template <typename Emit> void releaseAll (Emit& emit, int pos)
    {
        for (int i = 0; i < nSounding; ++i) emit (juce::MidiMessage::noteOff (1, sounding[i]), pos);
        nSounding = 0;
    }

    void advanceIndex (const Settings& s, int len)
    {
        switch (s.dir)
        {
            case 1:  index = (index + len - 1) % len; break;
            case 2:
                if (len == 1) { index = 0; break; }
                if (index + dirSign >= len || index + dirSign < 0) dirSign = -dirSign;
                index += dirSign; break;
            case 3:  index = rng.nextInt (len); break;
            default: index = (index + 1) % len; break;
        }
    }
};
