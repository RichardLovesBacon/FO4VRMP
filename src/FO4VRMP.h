#pragma once

#include <map>
#include <string>

#include "Config.h"
#include "core/ModBase.h"
#include "core/game/CoSave.h"
#include "game/ActorSync.h"
#include "game/BuildSync.h"
#include "game/ClockSync.h"
#include "game/CombatShare.h"
#include "game/DestructSync.h"
#include "game/EnemySync.h"
#include "game/GameActors.h"
#include "game/GearSync.h"
#include "game/HeisenbergSync.h"
#include "game/PlayerOverlay.h"
#include "game/PluginCheck.h"
#include "game/QuestSync.h"
#include "game/RemoteAvatar.h"
#include "game/SpeechWatch.h"
#include "game/TalkSync.h"
#include "game/WorldSync.h"
#include "game/XpSync.h"
#include "net/PoseBuffer.h"
#include "net/Session.h"

namespace fo4vrmp
{
    class FO4VRMP : public ModBase
    {
    public:
        FO4VRMP()
            : ModBase(Version::PROJECT, Version::NAME, &g_config, { .trampolineAllocationSize = 64, .setupMainGameLoop = true, .coSaveId = game::coSaveTag("FVMP") })
        {}

        // Called by the bone tree hook, after the game's animation update of the frame
        void onAfterBoneTreeUpdate();

    protected:
        virtual void onModLoaded(const F4SE::LoadInterface* f4SE) override;
        virtual void onGameLoaded() override;
        virtual void onGameSessionLoaded() override;
        virtual void onGameSessionUnloading() override;
        virtual void onFrameUpdate() override;
        virtual void onCoSaveWrite(const game::CoSaveWriter& writer) override;
        virtual void onCoSaveRead(const game::CoSaveReader& reader) override;
        virtual void onF4SEMessage(const F4SE::MessagingInterface::Message& msg) override;

    private:
        // the settings the running link was started with, to see when the config changes them
        struct LinkSettings
        {
            Mode mode = Mode::Off;
            std::string address;
            std::uint16_t port = 0;
            std::string playerName;
            int smoothingDelayMs = 0;

            bool operator==(const LinkSettings&) const = default;
        };

        // Another player in the game, and their character here
        struct RemotePlayer
        {
            std::string name;
            net::PoseBuffer poses;
            // their last pose, which their character keeps through a pause in the link (a load screen)
            std::optional<net::PoseFrame> lastPose;
            RemoteAvatar avatar;
            GearSync gear; // what their character wears and holds, and their gunshots
            std::uint64_t lastSpaceWarningMs = 0;
        };

        // the mirror test's character, kept as a player of its own
        static constexpr net::PlayerId MIRROR_PLAYER = static_cast<net::PlayerId>(net::MAX_PLAYERS);

        void installLateHook();
        void applyConfig();
        void handleNetworkEvents(std::uint64_t nowMs);
        void applyPlayerEvent(net::PlayerId from, const net::Session::Event& event, std::uint64_t nowMs);
        void applyWorldEvent(net::PlayerId from, const net::Session::Event& event, std::uint64_t nowMs);
        void onPlayerJoined(net::PlayerId player, const std::string& name);
        void onPlayerLeft(net::PlayerId player, const std::string& reason);
        void updateAvatars(const std::optional<net::PoseFrame>& local, std::uint64_t nowMs);
        void dropLinkedWorld();
        RemoteAvatar::Settings avatarSettings() const;
        void sendLocalPose(const std::optional<net::PoseFrame>& local, std::uint64_t nowMs);
        RemotePlayer& remotePlayer(net::PlayerId player);
        RE::Actor* standInOf(net::PlayerId player) const;
        actors::StandIns standIns() const;
        // The player is in the world, and it has settled since the last load or door
        bool worldReady(std::uint64_t now) const;
        void updateOverlay(const std::optional<net::PoseFrame>& local, std::uint64_t nowMs);
        // Moves the player to the next other player in turn; false, with why, when it can't
        std::pair<bool, std::string> goToNextPlayer();
        // Tells the others when this player dies, and after the save loads, takes them back to the others
        void updateLife(std::uint64_t nowMs);

        net::Session _session;
        std::map<net::PlayerId, RemotePlayer> _players;
        EnemySync _enemies;
        ActorSync _actors;
        WorldSync _world;
        BuildSync _building;
        GearSync _gear; // this player's gear and shots, sent
        ClockSync _clock;
        TalkSync _talk;
        SpeechWatch _speech;
        QuestSync _quests;
        PluginCheck _plugins;
        CombatShare _combat; // the host's: enemies fight the other players' characters too
        // this player died while linked: told the others, and once the save loads, goes back to them
        bool _diedSent = false;
        bool _goBackAfterLoad = false;
        std::uint64_t _goBackUntilMs = 0;
        HeisenbergSync _hands;
        DestructSync _destruct;
        XpSync _xp;
        PlayerOverlay _overlay;
        std::size_t _goToNext = 0; // which player "Go to a player" goes to next, in turn

        LinkSettings _link;
        std::uint32_t _sendSeq = 0;
        std::uint64_t _nextSendMs = 0;
        std::uint64_t _nextStraySweepMs = 0;
        std::uint64_t _earlyStraySweepUntilMs = 0; // until then, after a load: saved copies are removed each frame
        // a save just loaded: the first sweep waits for the world to settle (removing a character as the game and other
        // mods still set the cell up crashed Heisenberg)
        bool _straySweepAfterLoad = true;
        // after a load, or a door to another place, the mod leaves the world alone until _settledAtMs
        static constexpr std::uint64_t SETTLE_AFTER_LOAD_MS = 5000;
        static constexpr std::uint64_t SETTLE_AFTER_DOOR_MS = 2000;
        bool _settleAfterLoad = true;
        std::uint64_t _settledAtMs = 0;
        // the player's place (PoseFrame::spaceId) as of the last frame, for what the network brings before this frame's
        std::optional<std::uint32_t> _localSpaceId;
        bool _lateHookInstalled = false;
    };

    // The mod's one instance: constructing it makes it ModBase::get(), which the F4SE exports call
    inline FO4VRMP g_fo4vrmp;
}
