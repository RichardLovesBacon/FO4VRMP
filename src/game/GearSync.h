#pragma once

#include <optional>
#include <unordered_set>

#include "game/PlayerOverlay.h"
#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Makes each player's stand-in in the other game wear and hold what that player does, draw its weapon when
     * they do, and sound their gunshots.
     *
     * The local side sends the player's equipped armor, clothes and weapon on each change, and a shot each time the
     * ammo of the drawn weapon goes down. The other side equips the stand-in with the same base items (a weapon's
     * mods and a legendary's effect aren't carried) through the game's own scripts, and plays the weapon's fire sound
     * at it for each shot.
     * Game thread only.
     */
    class GearSync
    {
    public:
        // Sends what changed in the player's gear, and their shots
        void updateLocal(net::Session& session, std::uint64_t nowMs);

        // Dresses `avatar`, the other player's stand-in (null when it isn't in the world), as they are
        void updateAvatar(RE::Actor* avatar, std::uint64_t nowMs);

        void applyRemote(const net::PlayerGear& gear);
        void applyRemote(const net::PlayerFired& fired, RE::Actor* avatar);

        // How the other player's shot looks, from the projectile they fired (else the one `avatar`'s weapon fires)
        static PlayerOverlay::ShotLook shotLook(const net::PlayerFired& fired, RE::Actor* avatar);

        // Send everything again, as to a new link
        void resend();
        // Forget the other player's gear, as when the link drops
        void clearRemote();

    private:
        // local
        std::optional<net::PlayerGear> _sentGear;
        std::uint64_t _nextGearCheckMs = 0;
        RE::TESObjectWEAP* _ammoWeapon = nullptr;
        std::optional<std::uint32_t> _ammoCount;
        int _shotsSent = 0;
        std::uint64_t _nextSentSummaryMs = 0; // this player's shots are counted on the local GearSync, logged here
        bool _muzzleLogged = false;

        // remote
        std::optional<net::PlayerGear> _remoteGear;
        bool _remoteGearChanged = false;
        RE::TESFormID _dressedAvatar = 0;
        std::unordered_set<RE::TESFormID> _equipped; // what the stand-in was given
        RE::TESObjectWEAP* _remoteWeapon = nullptr;
        std::uint64_t _nextWeaponCheckMs = 0;
        // tries at drawing or putting away the stand-in's weapon since the other player's gear last changed: each
        // restarts its animation, so they stop after a few
        int _drawTries = 0;
        // how the stand-in's weapon was last asked out or away, and how often each way worked, in the last 30 s
        enum class DrawMethod
        {
            None,
            Native,
            Papyrus
        };
        DrawMethod _lastDrawMethod = DrawMethod::None;
        int _drawnByNative = 0;
        int _drawnByPapyrus = 0;
        // times the stand-in's weapon was found out when it should be away, or away when it should be out, in the
        // last 30 s
        int _drawMismatches = 0;
        int _shotsHeard = 0;
        int _tailsPlayed = 0;
        bool _shotKindLogged = false;
        bool _noLocalSoundLogged = false;
        bool _noRemoteSoundLogged = false;
        std::uint64_t _nextSummaryMs = 0;
    };
}
