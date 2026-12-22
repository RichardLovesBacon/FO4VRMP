#pragma once

#include "Config.h"
#include "core/ModBase.h"
#include "core/game/CoSave.h"
#include "game/ActorSync.h"
#include "game/BuildSync.h"
#include "game/ClockSync.h"
#include "game/DestructSync.h"
#include "game/EnemySync.h"
#include "game/GearSync.h"
#include "game/HeisenbergSync.h"
#include "game/RemoteAvatar.h"
#include "game/TalkSync.h"
#include "game/WorldSync.h"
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

        void installLateHook();
        void applyConfig();
        void handleNetworkEvents(std::uint64_t nowMs);
        void applyWorldEvent(const net::Session::Event& event, std::uint64_t nowMs);
        void updateAvatar(const std::optional<net::PoseFrame>& local, std::uint64_t nowMs);
        void dropLinkedWorld();
        RemoteAvatar::Settings avatarSettings() const;
        void sendLocalPose(const std::optional<net::PoseFrame>& local, std::uint64_t nowMs);

        net::Session _session;
        net::PoseBuffer _remotePoses;
        RemoteAvatar _avatar;
        EnemySync _enemies;
        ActorSync _actors;
        WorldSync _world;
        BuildSync _building;
        GearSync _gear;
        ClockSync _clock;
        TalkSync _talk;
        HeisenbergSync _hands;
        DestructSync _destruct;

        LinkSettings _link;
        std::string _peerName;
        std::uint32_t _sendSeq = 0;
        std::uint64_t _nextSendMs = 0;
        std::uint64_t _lastSpaceWarningMs = 0;
        std::uint64_t _nextStraySweepMs = 0;
        // the other player's last pose, which their character keeps through a pause in the link (a load screen)
        std::optional<net::PoseFrame> _lastRemote;
        // the player's place (PoseFrame::spaceId) as of the last frame, for what the network brings before this frame's
        std::optional<std::uint32_t> _localSpaceId;
        bool _lateHookInstalled = false;
    };

    // The mod's one instance: constructing it makes it ModBase::get(), which the F4SE exports call
    inline FO4VRMP g_fo4vrmp;
}
