#pragma once

namespace fo4vrmp
{
    /**
     * Heisenberg (Heisenberg_F4VR.dll, 0.8.6) checks the game's input contexts each frame by reading the ControlMap at
     * flat Fallout 4's offsets: the context stack's data at 0x128 and its size at 0x138. VR's ControlMap has one context
     * less, so every member after the context maps sits 8 lower (CommonLibF4's ControlMap.h): 0x128 is the stack's
     * capacity and 0x138 holds byTextEntryCount, ignoreKeyboardMouse and ignoreActivateDisabledEvents. While those are
     * all 0 the read loop is skipped. When one is set, it reads from the capacity as an address (0x10) and the game
     * crashes on the first frame after a load (Heisenberg_F4VR.dll+232E03, mov edx,[rcx]).
     *
     * The fix makes each of those loops always skipped, as in a game where the bytes are 0: the check then finds
     * none of its contexts, as it does there. Only an exact match of the instructions is changed, so another build
     * of Heisenberg is left alone, and the result is logged.
     */
    namespace heisenberg_input_fix
    {
        // Once, with the game's data loaded (Heisenberg's DLL is loaded by then)
        void apply();
    }
}
