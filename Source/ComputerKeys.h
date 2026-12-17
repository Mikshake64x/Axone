#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

#if JUCE_WINDOWS
extern "C" __declspec (dllimport) short __stdcall GetAsyncKeyState (int);
extern "C" __declspec (dllimport) unsigned int __stdcall MapVirtualKeyW (unsigned int, unsigned int);
#endif

// 1.1.84 : clavier d'ordinateur = clavier MIDI, comme Ableton (appli autonome seulement).
//  Notes : rangee du milieu A S D F G H J K L ; '  (touches blanches), rangee du dessus W E T Y U O P (noires).
//  Z / X : octave - / +      C / V : velocite - / +  (par pas de 20).
// Les touches suivent leur POSITION sur le clavier (AZERTY compris), pas la lettre imprimee.
class ComputerKeys : private juce::Timer
{
public:
    explicit ComputerKeys (AxoneProcessor& p) : proc (p)
    {
        for (int i = 0; i < kNotes; ++i) held[i] = -1;
        startTimer (8);
    }
    ~ComputerKeys() override { releaseAll(); }

private:
    static constexpr int kNotes = 18;
    // position (scan code QWERTY) et lettre QWERTY de chaque touche de note
    struct Key { int scan; char letter; };
    static const Key* noteKeys()
    {
        static const Key k[kNotes] { { 0x1E, 'A' }, { 0x11, 'W' }, { 0x1F, 'S' }, { 0x12, 'E' }, { 0x20, 'D' }, { 0x21, 'F' },
                                     { 0x14, 'T' }, { 0x22, 'G' }, { 0x15, 'Y' }, { 0x23, 'H' }, { 0x16, 'U' }, { 0x24, 'J' },
                                     { 0x25, 'K' }, { 0x18, 'O' }, { 0x26, 'L' }, { 0x19, 'P' }, { 0x27, ';' }, { 0x28, '\'' } };
        return k;
    }
    static bool physicalDown (int scan, char letter)
    {
#if JUCE_WINDOWS
        juce::ignoreUnused (letter);
        const unsigned int vk = MapVirtualKeyW ((unsigned int) scan, 3 /* MAPVK_VSC_TO_VK_EX */);
        return vk != 0 && (GetAsyncKeyState ((int) vk) & 0x8000) != 0;
#else
        juce::ignoreUnused (scan);
        return juce::KeyPress::isKeyCurrentlyDown ((int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) letter));
#endif
    }

    void timerCallback() override
    {
        const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
        const bool typing = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        const bool active = juce::Process::isForegroundProcess() && ! typing
                            && ! mods.isCtrlDown() && ! mods.isCommandDown() && ! mods.isAltDown();
        if (! active) { releaseAll(); prevZ = prevX = prevC = prevV = true; return; }

        auto edge = [] (bool now, bool& prev) { const bool e = now && ! prev; prev = now; return e; };
        if (edge (physicalDown (0x2C, 'Z'), prevZ)) octave = juce::jmax (-5, octave - 1);
        if (edge (physicalDown (0x2D, 'X'), prevX)) octave = juce::jmin (4, octave + 1);
        if (edge (physicalDown (0x2E, 'C'), prevC)) velocity = juce::jmax (1, velocity - 20);
        if (edge (physicalDown (0x2F, 'V'), prevV)) velocity = juce::jmin (127, velocity + 20);

        const auto* keys = noteKeys();
        for (int i = 0; i < kNotes; ++i)
        {
            const bool down = physicalDown (keys[i].scan, keys[i].letter);
            if (down && held[i] < 0)
            {
                const int note = 60 + 12 * octave + i;
                if (note >= 0 && note <= 127) { held[i] = note; proc.kbState.noteOn (1, note, (float) velocity / 127.0f); }
            }
            else if (! down && held[i] >= 0)
            {
                proc.kbState.noteOff (1, held[i], 0.0f);
                held[i] = -1;
            }
        }
    }

    void releaseAll()
    {
        for (int i = 0; i < kNotes; ++i)
            if (held[i] >= 0) { proc.kbState.noteOff (1, held[i], 0.0f); held[i] = -1; }
    }

    AxoneProcessor& proc;
    int held[kNotes];
    int octave = 0, velocity = 100;   // octave 0 : la touche A joue Do3 (note 60), comme Ableton
    bool prevZ = true, prevX = true, prevC = true, prevV = true;
};
