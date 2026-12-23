#pragma once

#include <functional>
#include <utility>
#include <vector>

#include "net/MathTypes.h"
#include "net/Protocol.h"

// Reading the actors around the player, shared by EnemySync and ActorSync.
namespace fo4vrmp::actors
{
    // Fallout4.esm's Health actor value, or null (logged once)
    const RE::ActorValueInfo* healthAV();

    // The other players' characters in this game (their stand-ins), each with its player: kept by the mod each frame
    // (the actors are valid for that frame)
    using StandIns = std::vector<std::pair<net::PlayerId, RE::Actor*>>;
    void setStandIns(const StandIns& standIns);
    // Whether `formId` is one of the other players' characters, which the actor syncs leave alone
    bool isStandIn(RE::TESFormID formId);
    // Player `player`'s character here, or null
    RE::Actor* standInOf(net::PlayerId player);

    // Calls `visit` for each actor in the game's high process list (the ones near the player) that has 3D, but the
    // player and the other players' characters
    void forEachNearby(const std::function<void(RE::Actor*)>& visit);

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
    // The far echo `actor`'s weapon in hand makes outdoors (its sound keyword mapping's exterior tail), or null
    RE::BGSSoundDescriptorForm* attackTailOf(RE::Actor* actor);
    // What `actor`'s weapon in hand fires (its instance's override, else its ammo's projectile), or null, and how
    // many at once in `pellets`
    RE::BGSProjectile* projectileOf(RE::Actor* actor, int& pellets);

    // Hides an actor, or shows it again
    void hide(const RE::Actor* actor);
    void show(const RE::Actor* actor);
}
