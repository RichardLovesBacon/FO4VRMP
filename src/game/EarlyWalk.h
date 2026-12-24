#pragma once

namespace fo4vrmp
{
    /**
     * Gives a character's walk animation its Speed and Direction at the start of each of its animation updates, from
     * the game's own call (the characters' IAnimationGraphManagerHolder::PreUpdateAnimationGraphManager, vtable slot
     * 0x16). Set from the frame update, the game had set them again from how the character moves by itself (not at
     * all, held in place) before the animation used them, about 40% of the time: the legs stopped and it slid.
     *
     * The hook is put in the characters' vtable, taken from the first character given here, and only when that vtable
     * and the function it replaces are in Fallout4VR.exe; what it did is logged. The update may run off the game
     * thread: the wanted values are kept under a lock, and a value not given again within a second is dropped.
     */
    namespace early_walk
    {
        // Each frame for each driven character (the other players' and the host's actors in a joining game)
        void want(RE::Actor* actor, float speed, float direction);

        // On a save load or a link change: nothing driven any more
        void clear();

        // Logs what the hook did in the last 30 s, from the frame update
        void update(std::uint64_t nowMs);
    }
}
