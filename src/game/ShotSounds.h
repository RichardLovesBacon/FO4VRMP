#pragma once

#include <cstdint>

namespace RE
{
    class BGSSoundDescriptorForm;
    class TESObjectREFR;
}

namespace fo4vrmp::shot_sounds
{
    /**
     * Plays a gunshot sound at `source` (Papyrus Sound.Play) and stops it `stopAfterMs` later (Sound.StopInstance). An
     * automatic weapon's shot sound is a loop, which the game stops itself when its own shooter lets go: played for
     * the other player's or the host's shooter, it would never stop. A one-shot sound is over before then anyway.
     * Game thread; the playback instance comes back on the Papyrus thread.
     */
    void play(RE::BGSSoundDescriptorForm* sound, RE::TESObjectREFR* source, std::uint64_t stopAfterMs = 700);

    // Stops the sounds whose time is up: each frame, at the main menu and in loads too
    void update();
}
