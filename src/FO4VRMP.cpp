#include "FO4VRMP.h"

#include <chrono>
#include <cstring>
#include <format>
#include <span>

#include "core/common/CallSiteHook.h"
#include "core/devbench/DevBench.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/CopiedRefs.h"
#include "game/LocalPose.h"
#include "game/SpawnedActors.h"
#include "net/FakePeerScript.h"

// F4SE's entry points, which hand its calls to the mod: the framework sets up logging and the config, then calls onModLoaded
F4CF_PLUGIN_EXPORTS()

namespace
{
    std::uint64_t nowMs()
    {
        using namespace std::chrono;
        return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    std::string_view modeName(fo4vrmp::Mode mode)
    {
        switch (mode) {
        case fo4vrmp::Mode::Host:
            return "host";
        case fo4vrmp::Mode::Join:
            return "join";
        case fo4vrmp::Mode::Mirror:
            return "mirror";
        default:
            return "off";
        }
    }

    // The game's bone tree update, late in the main loop's frame after the actors' animation. Its arguments are not
    // known, so the hook takes the four argument registers and hands them on untouched, as it does the result.
    using BoneTreeUpdateFunc = std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
    BoneTreeUpdateFunc g_boneTreeUpdateOriginal = nullptr;

    std::uint64_t onBoneTreeUpdate(const std::uint64_t rcx, const std::uint64_t rdx, const std::uint64_t r8, const std::uint64_t r9)
    {
        const auto result = g_boneTreeUpdateOriginal(rcx, rdx, r8, r9);
        fo4vrmp::g_fo4vrmp.onAfterBoneTreeUpdate();
        return result;
    }

    /**
     * The mod's state in the devbench tool's `state` answer, copied each frame: plain values only.
     */
    struct ModState
    {
        std::string mode;
        bool linked = false;
        std::string peerName;
        bool avatarShown = false;
        std::size_t bufferedPoses = 0;
    };
}

namespace fo4vrmp
{
    void FO4VRMP::onModLoaded(const F4SE::LoadInterface*)
    {
        devbench::setToolDescription("FO4VRMP: multiplayer - the link to another player (host, join, mirror test) and the character that stands in for them");

        devbench::setStateProvider<ModState>(
            "link: the mode, whether the other player is linked and their name; avatar: whether their character is in the world, and the poses buffered",
            [this](ModState& state) {
                state.mode = modeName(_link.mode);
                state.linked = _session.isConnected();
                state.peerName = _peerName;
                state.avatarShown = _avatar.isSpawned();
                state.bufferedPoses = _remotePoses.size();
            },
            [](const ModState& state) -> nlohmann::json {
                return { { "link", { { "mode", state.mode }, { "linked", state.linked }, { "peerName", state.peerName } } },
                    { "avatar", { { "shown", state.avatarShown }, { "bufferedPoses", state.bufferedPoses } } } };
            });

        installLateHook();
        logger::info("FO4VRMP loaded");
    }

    /**
     * Hooks the game's bone tree update, so the other player's bones are bent after the animation has posed them:
     * bent at the frame update, the animation undoes it before the frame is drawn. Without the hook, they are bent
     * at the frame update anyway.
     */
    void FO4VRMP::installLateHook()
    {
        const auto& site = RE::VRHookSites::MainUpdateBoneTreeUpdate;
        const auto original = common::writeCallHook(site.address(), site.callee(), reinterpret_cast<std::uintptr_t>(&onBoneTreeUpdate), "Bone tree update");
        if (!original) {
            logger::warn("Bone tree hook not installed: the other player's arms are bent at the frame update, which the animation may undo");
            return;
        }
        g_boneTreeUpdateOriginal = reinterpret_cast<BoneTreeUpdateFunc>(original); // NOLINT(performance-no-int-to-ptr)
        _lateHookInstalled = true;
    }

    void FO4VRMP::onAfterBoneTreeUpdate()
    {
        if (game::isPlayerLoaded()) {
            _avatar.applyBones();
            if (_link.mode == Mode::Join && g_config.shareEnemies && _session.isConnected()) {
                _actors.afterAnimation();
            }
        }
    }

    void FO4VRMP::onGameLoaded()
    {
        game::showNotification(std::format("FO4VR Multiplayer {} loaded", Version::NAME));
        _world.registerSinks();
        _destruct.registerSink();
        _talk.init();
        _hands.init();
        if (g_config.shareBuilding) {
            _building.registerSinks();
        }
    }

    void FO4VRMP::onGameSessionLoaded()
    {
        // the character of the session before went with its world
        _avatar.forget();
        _lastRemote.reset();
        _remotePoses.clear();
        _enemies.clear();
        _actors.forget();
        _nextStraySweepMs = 0;
        _world.clear();
        _destruct.clear();
        _building.clearQueue();
        _gear.clearRemote();
        _gear.resend();
        _clock.clear();
        _talk.clear();
        _hands.clear();
        _localSpaceId.reset();
    }

    void FO4VRMP::onGameSessionUnloading()
    {
        // while the old world is still there, so the character and copies aren't left in it
        _avatar.despawn();
        _actors.release();
        // the loaded save's co-save gives the copies of the other player's building and drops back
        _building.clearQueue();
        CopiedRefs::get().clear();
    }

    void FO4VRMP::onFrameUpdate()
    {
        const std::uint64_t now = nowMs();

        // the link runs at the main menu and during loads too, so it isn't dropped by a load screen
        applyConfig();
        handleNetworkEvents(now);

        if (!game::isPlayerLoaded()) {
            return;
        }

        const auto local = readLocalPose();
        _localSpaceId = local ? std::optional(local->spaceId) : std::nullopt;
        sendLocalPose(local, now);
        if (_session.isConnected()) {
            _gear.updateLocal(_session, now);
            _talk.updateLocal(_session, now);
            // before the characters' places are sent, so the turn goes with them
            if (_link.mode == Mode::Host) {
                _talk.updateHost(now, _avatar.getActor());
            }
        }
        if (g_config.shareEnemies && _session.isConnected()) {
            _enemies.update(_session, now, _avatar.getActor());
            if (_link.mode == Mode::Host) {
                if (_localSpaceId) {
                    _actors.updateHost(_session, now, *_localSpaceId, _avatar.getActor());
                }
            } else {
                _actors.updateJoin(now, _localSpaceId, _avatar.getActor());
            }
        }
        if (g_config.shareBuilding && _session.isConnected()) {
            _building.update(_session);
        } else {
            _building.clearQueue();
        }
        if (g_config.shareWorld && _session.isConnected() && _link.mode == Mode::Host) {
            _clock.updateHost(_session, now);
        }
        if (g_config.shareWorld && _session.isConnected()) {
            _world.update(_session, now);
            _hands.update(_session, _world, now);
            _hands.driveRemote(now);
            _destruct.update(_session);
        } else {
            // what the player did while unlinked isn't sent later
            _world.clear();
            _hands.clear();
            _destruct.clear();
        }

        if (_link.mode == Mode::Mirror && local) {
            auto mirrored = net::mirrorPose(*local, g_config.mirrorDistance);
            mirrored.seq = _sendSeq++;
            mirrored.senderTimeMs = static_cast<std::uint32_t>(now);
            _remotePoses.push(mirrored, now);
        }

        updateAvatar(local, now);
        if (!_lateHookInstalled) {
            _avatar.applyBones();
        }
    }

    RemoteAvatar::Settings FO4VRMP::avatarSettings() const
    {
        return { .basePlugin = g_config.avatarPlugin, .baseFormId = g_config.avatarFormId, .driveBones = g_config.driveBones };
    }

    /**
     * Shows the other player's character where their last pose puts it. Through a pause in their poses while still
     * linked (their load screen) it stays where it was; it goes when the link drops or they are elsewhere.
     */
    void FO4VRMP::updateAvatar(const std::optional<net::PoseFrame>& local, const std::uint64_t now)
    {
        const auto settings = avatarSettings();

        // copies of the character left by an earlier link or a save made while linked
        if (now >= _nextStraySweepMs) {
            _nextStraySweepMs = now + 5000;
            _avatar.removeStrays(settings);
        }

        auto remote = _remotePoses.sample(now);
        if (remote) {
            _lastRemote = remote;
        } else if (_link.mode != Mode::Mirror && _session.isConnected()) {
            remote = _lastRemote;
        }
        if (remote && local && remote->spaceId != local->spaceId) {
            if (now - _lastSpaceWarningMs > 30'000) {
                _lastSpaceWarningMs = now;
                logger::info("The other player is elsewhere (their place {:08X}, yours {:08X}): their character is hidden", remote->spaceId, local->spaceId);
            }
            remote.reset();
        }

        _avatar.update(local ? remote : std::nullopt, settings);
        _gear.updateAvatar(_avatar.getActor(), now);
    }

    // The link is gone: the other player's character and the actors it drove go
    void FO4VRMP::dropLinkedWorld()
    {
        _avatar.despawn();
        _lastRemote.reset();
        _remotePoses.clear();
        _gear.clearRemote();
        _gear.resend();
        _clock.clear();
        _talk.clear();
        _hands.clear();
        if (game::isPlayerLoaded()) {
            _actors.release();
        } else {
            _actors.forget();
        }
    }

    namespace
    {
        // The co-save record of the copies of the other player's building: pairs of their form ID and this game's
        constexpr std::uint32_t BUILD_COPIES_RECORD = game::coSaveTag("BLDC");
        constexpr std::uint32_t BUILD_COPIES_VERSION = 1;
    }

    void FO4VRMP::onCoSaveWrite(const game::CoSaveWriter& writer)
    {
        std::vector<std::uint32_t> flat;
        for (const auto& [remoteId, localId] : CopiedRefs::get().all()) {
            flat.push_back(remoteId);
            flat.push_back(localId);
        }
        if (!flat.empty()) {
            writer.write(BUILD_COPIES_RECORD, BUILD_COPIES_VERSION, std::as_bytes(std::span(flat)));
        }
    }

    void FO4VRMP::onCoSaveRead(const game::CoSaveReader& reader)
    {
        while (const auto record = reader.next()) {
            if (record->type != BUILD_COPIES_RECORD || record->version != BUILD_COPIES_VERSION || record->data.size() % 8 != 0) {
                continue;
            }
            int kept = 0;
            for (std::size_t at = 0; at + 8 <= record->data.size(); at += 8) {
                std::uint32_t remoteId = 0;
                std::uint32_t localId = 0;
                std::memcpy(&remoteId, record->data.data() + at, 4);
                std::memcpy(&localId, record->data.data() + at + 4, 4);
                if (const auto resolved = reader.resolveFormID(localId)) {
                    CopiedRefs::get().add(remoteId, *resolved);
                    ++kept;
                }
            }
            logger::info("CopiedRefs: {} copies of what the other player built or dropped known from the save", kept);
        }
    }

    /**
     * Starts, stops or restarts the link when the config's mode or link settings change, as on a live edit of the file.
     */
    void FO4VRMP::applyConfig()
    {
        const LinkSettings wanted{ g_config.mode, g_config.address, g_config.port, g_config.playerName, g_config.smoothingDelayMs };
        if (wanted == _link) {
            return;
        }

        _session.stop();
        dropLinkedWorld();
        _remotePoses = net::PoseBuffer({ .delayMs = static_cast<std::uint32_t>(wanted.smoothingDelayMs) });
        SpawnedActors::get().setHost(wanted.mode == Mode::Host);
        _peerName.clear();
        _link = wanted;

        if (wanted.mode != Mode::Host && wanted.mode != Mode::Join) {
            logger::info("Mode: {}", modeName(wanted.mode));
            return;
        }

        net::Session::Config config;
        config.mode = wanted.mode == Mode::Host ? net::Session::Mode::Host : net::Session::Mode::Join;
        config.address = wanted.address;
        config.port = wanted.port;
        config.name = wanted.playerName;

        std::string error;
        if (!_session.start(config, error)) {
            logger::error("Link: {}", error);
            game::showNotification("FO4VR Multiplayer: " + error);
            return;
        }
        if (config.mode == net::Session::Mode::Host) {
            logger::info("Link: hosting on port {}", config.port);
            game::showNotification(std::format("FO4VR Multiplayer: hosting on port {}", config.port));
        } else {
            logger::info("Link: joining {}:{}", config.address, config.port);
            game::showNotification(std::format("FO4VR Multiplayer: joining {}", config.address));
        }
    }

    void FO4VRMP::handleNetworkEvents(std::uint64_t now)
    {
        for (const auto& event : _session.poll()) {
            if (const auto* connected = std::get_if<net::Session::Connected>(&event)) {
                _peerName = connected->name;
                dropLinkedWorld();
                _enemies.clear();
                _world.clear();
                logger::info("Link: '{}' linked", _peerName);
                game::showNotification(std::format("FO4VR Multiplayer: {} linked", _peerName));
            } else if (const auto* disconnected = std::get_if<net::Session::Disconnected>(&event)) {
                logger::info("Link: {}", disconnected->reason);
                game::showNotification(std::format("FO4VR Multiplayer: {}", disconnected->reason));
                _peerName.clear();
                dropLinkedWorld();
            } else if (const auto* mismatch = std::get_if<net::Session::VersionMismatch>(&event)) {
                logger::error("Link: the other player's mod speaks protocol {} and this one {}", mismatch->theirVersion, net::PROTOCOL_VERSION);
                game::showNotification("FO4VR Multiplayer: the other player has another version of the mod");
            } else if (const auto* pose = std::get_if<net::Session::PoseReceived>(&event)) {
                _remotePoses.push(pose->frame, now);
            } else if (const auto* damage = std::get_if<net::ActorDamage>(&event)) {
                if (g_config.shareEnemies && game::isPlayerLoaded()) {
                    _enemies.applyRemote(*damage, now);
                }
            } else if (const auto* killed = std::get_if<net::ActorKilled>(&event)) {
                if (g_config.shareEnemies && game::isPlayerLoaded()) {
                    _enemies.applyRemote(*killed);
                }
            } else if (const auto* states = std::get_if<net::ActorStates>(&event)) {
                if (g_config.shareEnemies && game::isPlayerLoaded() && _link.mode == Mode::Join) {
                    _actors.applyRemote(*states, now);
                }
            } else if (const auto* spawned = std::get_if<net::ActorSpawned>(&event)) {
                if (g_config.shareEnemies && game::isPlayerLoaded() && _link.mode == Mode::Join) {
                    _actors.applyRemote(*spawned, _localSpaceId);
                }
            } else if (const auto* hurt = std::get_if<net::PlayerDamage>(&event)) {
                if (g_config.shareEnemies && game::isPlayerLoaded() && _link.mode == Mode::Join) {
                    ActorSync::applyRemote(*hurt);
                }
            } else if (const auto* gear = std::get_if<net::PlayerGear>(&event)) {
                _gear.applyRemote(*gear);
            } else if (const auto* fired = std::get_if<net::PlayerFired>(&event)) {
                if (game::isPlayerLoaded()) {
                    _gear.applyRemote(*fired, _avatar.getActor());
                }
            } else if (const auto* talking = std::get_if<net::PlayerTalking>(&event)) {
                if (game::isPlayerLoaded()) {
                    _talk.applyRemote(*talking, _peerName);
                }
            } else if (const auto* built = std::get_if<net::BuildPlaced>(&event)) {
                if (g_config.shareBuilding && game::isPlayerLoaded()) {
                    _building.applyRemote(*built);
                }
            } else if (const auto* moved = std::get_if<net::BuildMoved>(&event)) {
                if (g_config.shareBuilding && game::isPlayerLoaded()) {
                    _building.applyRemote(*moved);
                }
            } else if (const auto* scrapped = std::get_if<net::BuildRemoved>(&event)) {
                if (g_config.shareBuilding && game::isPlayerLoaded()) {
                    _building.applyRemote(*scrapped);
                }
            } else if (g_config.shareWorld && game::isPlayerLoaded()) {
                applyWorldEvent(event, now);
            }
        }
    }

    void FO4VRMP::applyWorldEvent(const net::Session::Event& event, const std::uint64_t now)
    {
        if (const auto* picked = std::get_if<net::RefPickedUp>(&event)) {
            _world.applyRemote(*picked);
        } else if (const auto* items = std::get_if<net::ContainerItems>(&event)) {
            _world.applyRemote(*items);
        } else if (const auto* activated = std::get_if<net::RefActivated>(&event)) {
            _world.applyRemote(*activated, now, _avatar.getActor());
        } else if (const auto* unlocked = std::get_if<net::RefUnlocked>(&event)) {
            _world.applyRemote(*unlocked);
        } else if (const auto* dropped = std::get_if<net::ItemDropped>(&event)) {
            _world.applyRemote(*dropped);
        } else if (const auto* moved = std::get_if<net::RefMoved>(&event)) {
            _hands.applyRemote(*moved);
        } else if (const auto* held = std::get_if<net::HeldObjects>(&event)) {
            _hands.applyRemote(*held, now);
        } else if (const auto* hit = std::get_if<net::ObjectHit>(&event)) {
            _destruct.applyRemote(*hit);
        } else if (const auto* clock = std::get_if<net::WorldClock>(&event)) {
            if (_link.mode == Mode::Join) {
                _clock.applyRemote(*clock);
            }
        }
    }

    void FO4VRMP::sendLocalPose(const std::optional<net::PoseFrame>& local, std::uint64_t now)
    {
        if (!local || !_session.isConnected() || now < _nextSendMs) {
            return;
        }
        _nextSendMs = now + 1000 / static_cast<std::uint64_t>((std::max)(1, g_config.sendRateHz));

        net::PoseFrame frame = *local;
        frame.seq = _sendSeq++;
        frame.senderTimeMs = static_cast<std::uint32_t>(now);
        _session.sendPose(frame);
    }
}
