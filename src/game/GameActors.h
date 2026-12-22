#pragma once

#include <functional>

#include "net/MathTypes.h"

// Reading the actors around the player, shared by EnemySync and ActorSync.
namespace fo4vrmp::actors
{
    // Fallout4.esm's Health actor value, or null (logged once)
    const RE::ActorValueInfo* healthAV();

    // Calls `visit` for each actor in the game's high process list (the ones near the player) that has 3D, but the
    // player and `skip` (the other player's character)
    void forEachNearby(const RE::Actor* skip, const std::function<void(RE::Actor*)>& visit);

    // Takes a placed actor out of the world for good (disabled and marked for delete, so the save drops it). Done
    // with console commands, which are known to work in VR.
    void remove(const RE::Actor* actor);
    // Gives the animation of `actor`, whose AI is off and which the mod moves, the motion it has: its graph's "Speed"
    // (game units a second) and "Direction", and a "moveStart" or "moveStop" when it starts or stops moving, so it
    // walks rather than slides. `walk` decides when it starts and stops, with a margin so a wavering speed doesn't
    // restart the walk. Returns false when the graph refused an event.
    bool driveWalk(RE::Actor* actor, float speed, float direction, net::WalkGate& walk, std::uint64_t nowMs);

    // The sound `actor`'s weapon in hand makes when it fires: the one its sound keyword mapping gives (set up when the
    // weapon is drawn or first fires), else its instance's, else its base record's; null for none or no weapon
    RE::BGSSoundDescriptorForm* attackSoundOf(RE::Actor* actor);

    // Hides an actor, or shows it again
    void hide(const RE::Actor* actor);
    void show(const RE::Actor* actor);
}
