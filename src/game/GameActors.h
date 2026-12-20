#pragma once

#include <functional>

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
    // walks rather than slides. `moving` is what it was last told. Returns false when the graph refused an event.
    bool driveWalk(RE::Actor* actor, float speed, float direction, bool& moving);

    // Hides an actor, or shows it again
    void hide(const RE::Actor* actor);
    void show(const RE::Actor* actor);
}
