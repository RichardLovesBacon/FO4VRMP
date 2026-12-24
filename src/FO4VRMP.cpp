#include "FO4VRMP.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <span>

#include "core/common/CallSiteHook.h"
#include "core/devbench/DevBench.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "core/modsconfig/ModsConfigFO4Api.h"
#include "game/CopiedRefs.h"
#include "game/HeisenbergInputFix.h"
#include "game/LocalPose.h"
#include "game/EarlyWalk.h"
#include "game/ShotSounds.h"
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
        std::vector<std::string> players;
        std::size_t avatarsShown = 0;
        std::size_t bufferedPoses = 0;
    };
}

namespace fo4vrmp
{
    void FO4VRMP::onModLoaded(const F4SE::LoadInterface*)
    {
        devbench::setToolDescription("FO4VRMP: multiplayer - the link to another player (host, join, mirror test) and the character that stands in for them");

        devbench::setStateProvider<ModState>(
            "link: the mode, whether other players are linked and their names; avatars: how many of their characters are in the world, and the "
            "poses buffered",
            [this](ModState& state) {
                state.mode = modeName(_link.mode);
                state.linked = _session.isConnected();
                state.players.clear();
                state.avatarsShown = 0;
                state.bufferedPoses = 0;
                for (const auto& [id, player] : _players) {
                    state.players.push_back(player.name);
                    state.avatarsShown += player.avatar.isSpawned() ? 1 : 0;
                    state.bufferedPoses += player.poses.size();
                }
            },
            [](const ModState& state) -> nlohmann::json {
                return { { "link", { { "mode", state.mode }, { "linked", state.linked }, { "players", state.players } } },
                    { "avatars", { { "shown", state.avatarsShown }, { "bufferedPoses", state.bufferedPoses } } } };
            });

        // Mods Config FO4 VR's quick launch: a button that takes the player to the others, one after another
        mods_config::api::ModsConfigFO4Client::get().addQuickLaunch("goToPlayer",
            { .text = "Go to a player", .help = "Takes you to another player in the game. Again, to the next one.", .buttonText = "Go" },
            [this](const mods_config::api::Params&) {
                auto [done, message] = goToNextPlayer();
                return mods_config::api::FunctionResult{ .done = done, .message = std::move(message) };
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
        if (worldReady(nowMs())) {
            for (auto& [id, player] : _players) {
                player.avatar.applyBones();
            }
            if (_link.mode == Mode::Join && g_config.shareEnemies && _session.isConnected()) {
                _actors.afterAnimation();
            }
        }
    }

    void FO4VRMP::onGameLoaded()
    {
        // before any save loads: Heisenberg's check crashes on the first frame after one in some games
        if (g_config.fixHeisenbergInput) {
            heisenberg_input_fix::apply();
        } else {
            logger::info("HeisenbergInputFix: off (bFixHeisenbergInput)");
        }
        game::showNotification(std::format("FO4VR Multiplayer {} loaded", Version::NAME));
        _world.registerSinks();
        _destruct.registerSink();
        _xp.registerSink();
        _talk.init();
        // the game's sources of these two are found by Address Library IDs taken from flat Fallout 4 forks, not
        // confirmed in VR: each can be left out from game start
        if (g_config.watchSpeech) {
            _speech.registerSink();
        } else {
            logger::info("SpeechWatch: off (bWatchSpeech)");
        }
        if (g_config.shareQuests) {
            _quests.registerSink();
        } else {
            logger::info("QuestSync: off (bShareQuests): not listening for quest stages");
        }
        _plugins.dataLoaded();
        _hands.init();
        if (g_config.shareBuilding) {
            _building.registerSinks();
        }
    }

    void FO4VRMP::onGameSessionLoaded()
    {
        // the characters of the session before went with its world
        early_walk::clear();
        for (auto& [id, player] : _players) {
            player.avatar.forget();
            player.lastPose.reset();
            player.poses.clear();
            player.gear.clearRemote();
        }
        actors::setStandIns({});
        _enemies.clear();
        _actors.forget();
        _straySweepAfterLoad = true;
        _settleAfterLoad = true;
        _world.clear();
        _destruct.clear();
        _building.clearQueue();
        _gear.resend();
        _clock.clear();
        _talk.clear();
        _hands.clear();
        _xp.clear();
        _overlay.clear();
        _quests.clear();
        _combat.clear();
        _localSpaceId.reset();
        // the save loaded after this player's death: back to the others once the world settles
        if (_diedSent) {
            _diedSent = false;
            _goBackAfterLoad = g_config.returnAfterDeath;
            _goBackUntilMs = 0;
        }
    }

    void FO4VRMP::onGameSessionUnloading()
    {
        // while the old world is still there, so the characters and copies aren't left in it
        for (auto& [id, player] : _players) {
            player.avatar.despawn();
        }
        actors::setStandIns({});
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
        // the other players' and the host's shot sounds, stopped once played: an automatic's is a loop
        shot_sounds::update();
        early_walk::update(now);
        handleNetworkEvents(now);
        _plugins.update(_session);

        if (!game::isPlayerLoaded()) {
            return;
        }

        const auto local = readLocalPose();
        // a load, or a door to another place: the world is left alone for a while (below)
        const auto spaceId = local ? std::optional(local->spaceId) : std::nullopt;
        if (_settleAfterLoad || (spaceId && _localSpaceId && *spaceId != *_localSpaceId)) {
            _settledAtMs = now + (_settleAfterLoad ? SETTLE_AFTER_LOAD_MS : SETTLE_AFTER_DOOR_MS);
            _settleAfterLoad = false;
        }
        _localSpaceId = spaceId;
        sendLocalPose(local, now);

        // while the game and other mods still set the place up, no character is placed, moved or removed: placing the
        // other player's character on the first frame after a load crashed Heisenberg. What comes in meanwhile waits in
        // the pose buffers, or is the host's next state.
        _speech.update(now);
        // copies of a player's character that a save kept (one made while linked, by a build that left them in):
        // out of the world from the first frame after the load, before other mods' passes over the loaded place
        // reach them. SJ's game crashed in Heisenberg 2.6 s into such a load, when the sweep below waited 15 s.
        // Only while the world settles, when no character of ours is placed yet.
        if (_straySweepAfterLoad) {
            _straySweepAfterLoad = false;
            _earlyStraySweepUntilMs = now + SETTLE_AFTER_LOAD_MS;
            _nextStraySweepMs = now + 15000;
        }
        if (now < _earlyStraySweepUntilMs && !worldReady(now)) {
            RemoteAvatar::removeStrays(avatarSettings());
        }
        if (!worldReady(now)) {
            _overlay.update(now, std::nullopt, {}, {}); // nothing of the last place stays drawn
            return;
        }
        if (_session.isConnected()) {
            updateLife(now);
            _gear.updateLocal(_session, now);
            _talk.updateLocal(_session, now);
            // before the characters' places are sent, so the turn goes with them
            if (_link.mode == Mode::Host) {
                _talk.updateHost(now, standIns());
            }
        }
        if (g_config.shareEnemies && _session.isConnected()) {
            _enemies.update(_session, now);
            if (_link.mode == Mode::Host) {
                if (_localSpaceId) {
                    _actors.updateHost(_session, now, *_localSpaceId, standIns());
                }
                _combat.update(now, standIns());
            } else {
                _actors.updateJoin(now, _localSpaceId);
            }
        }
        if (g_config.shareQuests && _session.isConnected()) {
            _quests.update(_session, now);
        } else {
            _quests.clear();
        }
        if (g_config.shareXp && _session.isConnected()) {
            _xp.update(_session, now);
        } else {
            _xp.clear();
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
            auto& mirror = remotePlayer(MIRROR_PLAYER);
            mirror.name = "mirror";
            mirror.poses.push(mirrored, now);
        }

        updateAvatars(local, now);
        updateOverlay(local, now);
        if (!_lateHookInstalled) {
            for (auto& [id, player] : _players) {
                player.avatar.applyBones();
            }
        }
    }

    bool FO4VRMP::worldReady(const std::uint64_t now) const
    {
        return game::isPlayerLoaded() && !_settleAfterLoad && now >= _settledAtMs;
    }

    auto FO4VRMP::remotePlayer(const net::PlayerId player) -> RemotePlayer&
    {
        const auto [it, added] = _players.try_emplace(player);
        if (added) {
            it->second.poses = net::PoseBuffer({ .delayMs = static_cast<std::uint32_t>(_link.smoothingDelayMs) });
        }
        return it->second;
    }

    RE::Actor* FO4VRMP::standInOf(const net::PlayerId player) const
    {
        const auto it = _players.find(player);
        return it != _players.end() ? it->second.avatar.getActor() : nullptr;
    }

    actors::StandIns FO4VRMP::standIns() const
    {
        actors::StandIns all;
        for (const auto& [id, player] : _players) {
            if (const auto actor = player.avatar.getActor()) {
                all.emplace_back(id, actor);
            }
        }
        return all;
    }

    RemoteAvatar::Settings FO4VRMP::avatarSettings() const
    {
        return { .basePlugin = g_config.avatarPlugin, .baseFormId = g_config.avatarFormId, .driveBones = g_config.driveBones, .aiOff = g_config.avatarAiOff };
    }

    /**
     * Shows each other player's character where their last pose puts it. Through a pause in their poses while still
     * linked (their load screen) it stays where it was; it goes when they leave or are elsewhere.
     */
    void FO4VRMP::updateAvatars(const std::optional<net::PoseFrame>& local, const std::uint64_t now)
    {
        const auto settings = avatarSettings();

        for (auto& [id, player] : _players) {
            auto remote = player.poses.sample(now);
            if (remote) {
                player.lastPose = remote;
            } else if (id != MIRROR_PLAYER && _session.isConnected()) {
                remote = player.lastPose;
            }
            if (remote && local && remote->spaceId != local->spaceId) {
                if (now - player.lastSpaceWarningMs > 30'000) {
                    player.lastSpaceWarningMs = now;
                    logger::info("{} is elsewhere (their place {:08X}, yours {:08X}): their character is hidden", player.name, remote->spaceId, local->spaceId);
                }
                remote.reset();
            }
            player.avatar.update(local ? remote : std::nullopt, settings);
            player.gear.updateAvatar(player.avatar.getActor(), now);
        }
        actors::setStandIns(standIns());

        // copies of a character left by an earlier link or a save made while linked: any that isn't a player's now
        if (now >= _nextStraySweepMs) {
            _nextStraySweepMs = now + 5000;
            RemoteAvatar::removeStrays(settings);
        }
    }

    // Each other player in the same place: their name over their head, or a marker from afar; and their shots
    void FO4VRMP::updateOverlay(const std::optional<net::PoseFrame>& local, const std::uint64_t now)
    {
        std::vector<PlayerOverlay::Tag> tags;
        if (local) {
            for (const auto& [id, player] : _players) {
                if (player.lastPose && player.lastPose->spaceId == local->spaceId && player.avatar.isSpawned()) {
                    tags.push_back({ player.name, player.lastPose->head.pos });
                }
            }
        }
        _overlay.update(now,
            local ? std::optional(local->head.pos) : std::nullopt,
            tags,
            { .shots = g_config.showShots, .nameTags = g_config.nameTags, .markers = g_config.playerMarkers });
    }

    namespace
    {
        // A reference in the place `spaceId` names (an interior cell, or a worldspace), to move the player to with an
        // offset: none when the game doesn't have it, or has none of its references in memory
        RE::TESObjectREFR* anchorIn(const std::uint32_t spaceId)
        {
            const auto form = RE::TESForm::GetFormByID(spaceId);
            RE::TESObjectCELL* cell = nullptr;
            if (form && form->GetFormType() == RE::ENUM_FORM_ID::kCELL) {
                cell = form->As<RE::TESObjectCELL>();
            } else if (form && form->GetFormType() == RE::ENUM_FORM_ID::kWRLD) {
                const auto world = form->As<RE::TESWorldSpace>();
                cell = world ? world->persistentCell : nullptr;
            }
            if (!cell) {
                return nullptr;
            }
            for (const auto& ref : cell->references) {
                if (ref && !ref->IsDeleted()) {
                    return ref.get();
                }
            }
            return nullptr;
        }
    }

    void FO4VRMP::updateLife(const std::uint64_t nowMs)
    {
        const auto player = game::getPlayer();
        if (player && player->IsDead(false) && !_diedSent) {
            _diedSent = true;
            _goBackAfterLoad = false;
            _session.sendPlayerDied();
            logger::info("Link: you died: the other players are told");
        }
        if (!_goBackAfterLoad) {
            return;
        }
        // after the load, as soon as another player's place is known; not for ever
        if (_goBackUntilMs == 0) {
            _goBackUntilMs = nowMs + 30000;
        }
        const bool known = std::ranges::any_of(_players, [](const auto& entry) {
            return entry.first != MIRROR_PLAYER && entry.second.lastPose.has_value();
        });
        if (known) {
            _goBackAfterLoad = false;
            _goToNext = 0;
            const auto [done, message] = goToNextPlayer();
            logger::info("Link: back after dying: {}", message);
        } else if (nowMs >= _goBackUntilMs) {
            _goBackAfterLoad = false;
            logger::info("Link: back after dying: no other player's place came, so you stay where the save put you");
        }
    }

    /**
     * Before a save, the other players' characters and the host's actors' copies leave the world, and the actors the
     * host drives are let go (no longer held): the save is as the world is without the mod. They come back on the
     * next frames.
     */
    void FO4VRMP::onF4SEMessage(const F4SE::MessagingInterface::Message& msg)
    {
        if (msg.type != F4SE::MessagingInterface::kPreSaveGame) {
            return;
        }
        int removed = 0;
        for (auto& [id, player] : _players) {
            if (player.avatar.isSpawned()) {
                player.avatar.despawn();
                ++removed;
            }
        }
        actors::setStandIns({});
        // the joining game's puppets and copies; the host's game has none
        if (_link.mode == Mode::Join) {
            _actors.release();
        }
        if (removed) {
            logger::info("Save: took {} other players' characters out of the world for the save; they come back after it", removed);
        }
    }

    std::pair<bool, std::string> FO4VRMP::goToNextPlayer()
    {
        if (!game::isPlayerLoaded()) {
            return { false, "Load a game first." };
        }
        std::vector<net::PlayerId> others;
        for (const auto& [id, player] : _players) {
            if (id != MIRROR_PLAYER) {
                others.push_back(id);
            }
        }
        if (others.empty()) {
            return { false, "No other player is linked." };
        }
        const auto& target = _players.at(others[_goToNext++ % others.size()]);
        if (!target.lastPose) {
            return { false, std::format("{} hasn't said where they are yet: try again in a moment.", target.name) };
        }

        const auto player = game::getPlayer();
        const bool here = _localSpaceId && *_localSpaceId == target.lastPose->spaceId;
        RE::TESObjectREFR* anchor = here ? player : anchorIn(target.lastPose->spaceId);
        if (!anchor) {
            logger::info("Go to: no way into {}'s place {:08X} was found in this game", target.name, target.lastPose->spaceId);
            return { false, std::format("This game can't take you to where {} is: walk to the same area and try again.", target.name) };
        }
        // to their feet, a little above the ground: the game moves the two of you apart
        const auto& to = target.lastPose->body.pos;
        const auto from = anchor->data.location;
        game::callPapyrusMethod(static_cast<RE::TESObjectREFR*>(player), "MoveTo", anchor, to.x - from.x, to.y - from.y, to.z - from.z + 10.0f, false);
        logger::info("Go to: moving to {} at ({:.0f}, {:.0f}, {:.0f}) in {:08X}{}",
            target.name,
            to.x,
            to.y,
            to.z,
            target.lastPose->spaceId,
            here ? "" : std::format(", by {:08X}", anchor->GetFormID()));
        game::showNotification(std::format("FO4VR Multiplayer: going to {}", target.name));
        return { true, std::format("Going to {}: close the menu.", target.name) };
    }

    // The link is gone: the other players' characters and the actors the host drove go
    void FO4VRMP::dropLinkedWorld()
    {
        for (auto& [id, player] : _players) {
            player.avatar.despawn();
        }
        _players.clear();
        actors::setStandIns({});
        _overlay.clear();
        _plugins.clear();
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
        // 2: each pair is the original's name (its maker, as "#name") and form ID, then this game's form ID
        constexpr std::uint32_t BUILD_COPIES_VERSION = 2;
    }

    void FO4VRMP::onCoSaveWrite(const game::CoSaveWriter& writer)
    {
        std::vector<std::byte> bytes;
        const auto put32 = [&](const std::uint32_t value) {
            for (int i = 0; i < 4; ++i) {
                bytes.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF));
            }
        };
        for (const auto& [original, localId] : CopiedRefs::get().all()) {
            const auto size = std::min<std::size_t>(original.plugin.size(), net::MAX_PLUGIN_LENGTH);
            bytes.push_back(static_cast<std::byte>(size));
            for (std::size_t i = 0; i < size; ++i) {
                bytes.push_back(static_cast<std::byte>(original.plugin[i]));
            }
            put32(original.localId);
            put32(localId);
        }
        if (!bytes.empty()) {
            writer.write(BUILD_COPIES_RECORD, BUILD_COPIES_VERSION, bytes);
        }
    }

    void FO4VRMP::onCoSaveRead(const game::CoSaveReader& reader)
    {
        while (const auto record = reader.next()) {
            if (record->type != BUILD_COPIES_RECORD) {
                continue;
            }
            if (record->version != BUILD_COPIES_VERSION) {
                // version 1, of two players, didn't say whose each copy was
                logger::info(
                    "CopiedRefs: the save's copies of what other players built or dropped are of an older version of the mod: they are kept "
                    "in the world but no longer shared");
                continue;
            }
            const auto& data = record->data;
            const auto get32 = [&](const std::size_t at) {
                std::uint32_t value = 0;
                std::memcpy(&value, data.data() + at, 4);
                return value;
            };
            int kept = 0;
            std::size_t at = 0;
            while (at < data.size()) {
                const auto size = static_cast<std::size_t>(data[at]);
                if (at + 1 + size + 8 > data.size()) {
                    break;
                }
                net::FormRef original{ std::string(reinterpret_cast<const char*>(data.data()) + at + 1, size), get32(at + 1 + size) };
                const auto localId = get32(at + 1 + size + 4);
                at += 1 + size + 8;
                if (const auto resolved = reader.resolveFormID(localId); resolved && net::makerOf(original)) {
                    CopiedRefs::get().add(original, *resolved);
                    ++kept;
                }
            }
            logger::info("CopiedRefs: {} copies of what other players built or dropped known from the save", kept);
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
        SpawnedActors::get().setHost(wanted.mode == Mode::Host);
        CopiedRefs::get().setSelf(wanted.playerName);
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
        for (const auto& [from, event] : _session.poll()) {
            if (const auto* connected = std::get_if<net::Session::Connected>(&event)) {
                onPlayerJoined(from, connected->name);
            } else if (const auto* disconnected = std::get_if<net::Session::Disconnected>(&event)) {
                onPlayerLeft(from, disconnected->reason);
            } else if (const auto* mismatch = std::get_if<net::Session::VersionMismatch>(&event)) {
                logger::error("Link: the other player's mod speaks protocol {} and this one {}", mismatch->theirVersion, net::PROTOCOL_VERSION);
                game::showNotification("FO4VR Multiplayer: the other player has another version of the mod");
            } else if (const auto* refused = std::get_if<net::Session::Refused>(&event)) {
                logger::error("Link: the host turned this game away: {}", refused->reason);
                game::showNotification("FO4VR Multiplayer: " + refused->reason);
            } else if (_players.contains(from)) {
                applyPlayerEvent(from, event, now);
            }
        }
    }

    void FO4VRMP::onPlayerJoined(const net::PlayerId player, const std::string& name)
    {
        // the first: what was left of an earlier link goes
        if (_players.empty()) {
            dropLinkedWorld();
            _enemies.clear();
            _world.clear();
        }
        remotePlayer(player).name = name;
        // what this player wears and holds, and the plugins this game has, for the new one
        _gear.resend();
        _plugins.resend();
        logger::info("Link: '{}' linked (player {}), {} other players in the game", name, player, _session.otherPlayers());
        game::showNotification(std::format("FO4VR Multiplayer: {} linked", name));
    }

    void FO4VRMP::onPlayerLeft(const net::PlayerId player, const std::string& reason)
    {
        std::string name = std::format("player {}", player);
        if (const auto it = _players.find(player); it != _players.end()) {
            name = it->second.name;
            it->second.avatar.despawn();
            _players.erase(it);
        }
        _talk.forget(player);
        _hands.forget(player);
        _plugins.forget(player);
        actors::setStandIns(standIns());
        logger::info("Link: {}: {}", name, reason);
        game::showNotification(std::format("FO4VR Multiplayer: {}: {}", name, reason));
        if (!_session.isConnected()) {
            dropLinkedWorld();
        }
    }

    void FO4VRMP::applyPlayerEvent(const net::PlayerId from, const net::Session::Event& event, const std::uint64_t now)
    {
        auto& player = _players.at(from);
        const bool fromHost = from == net::HOST_PLAYER;
        if (const auto* pose = std::get_if<net::Session::PoseReceived>(&event)) {
            player.poses.push(pose->frame, now);
        } else if (const auto* damage = std::get_if<net::ActorDamage>(&event)) {
            if (g_config.shareEnemies && worldReady(now)) {
                _enemies.applyRemote(*damage, now);
            }
        } else if (const auto* killed = std::get_if<net::ActorKilled>(&event)) {
            if (g_config.shareEnemies && worldReady(now)) {
                _enemies.applyRemote(*killed);
            }
        } else if (const auto* states = std::get_if<net::ActorStates>(&event)) {
            if (g_config.shareEnemies && worldReady(now) && _link.mode == Mode::Join && fromHost) {
                _actors.applyRemote(*states, now);
            }
        } else if (const auto* spawned = std::get_if<net::ActorSpawned>(&event)) {
            if (g_config.shareEnemies && worldReady(now) && _link.mode == Mode::Join && fromHost) {
                _actors.applyRemote(*spawned, _localSpaceId);
            }
        } else if (const auto* hurt = std::get_if<net::PlayerDamage>(&event)) {
            if (g_config.shareEnemies && worldReady(now) && _link.mode == Mode::Join && fromHost) {
                ActorSync::applyRemote(*hurt);
            }
        } else if (const auto* gear = std::get_if<net::PlayerGear>(&event)) {
            player.gear.applyRemote(*gear);
        } else if (const auto* fired = std::get_if<net::PlayerFired>(&event)) {
            if (worldReady(now)) {
                player.gear.applyRemote(*fired, player.avatar.getActor());
                // the shot is drawn as late as their character moves, and only where they are in the same place
                if (fired->muzzle && g_config.showShots && player.lastPose && _localSpaceId && player.lastPose->spaceId == *_localSpaceId) {
                    _overlay.addShot(*fired->muzzle, now + static_cast<std::uint64_t>((std::max)(0, _link.smoothingDelayMs)), GearSync::shotLook(*fired, player.avatar.getActor()));
                }
            }
        } else if (const auto* xp = std::get_if<net::PlayerXP>(&event)) {
            if (g_config.shareXp && worldReady(now)) {
                _xp.applyRemote(*xp, player.name, now);
            }
        } else if (const auto* stage = std::get_if<net::QuestStage>(&event)) {
            // a quest stage isn't about characters, so it doesn't wait for the world to settle
            if (g_config.shareQuests && game::isPlayerLoaded()) {
                _quests.applyRemote(*stage, player.name);
            }
        } else if (const auto* plugins = std::get_if<net::PluginList>(&event)) {
            _plugins.applyRemote(from, *plugins, player.name);
        } else if (std::holds_alternative<net::PlayerDied>(event)) {
            logger::info("Link: {} died", player.name);
            game::showNotification(std::format("FO4VR Multiplayer: {} died", player.name));
        } else if (const auto* talking = std::get_if<net::PlayerTalking>(&event)) {
            if (worldReady(now)) {
                _talk.applyRemote(from, *talking, player.name);
            }
        } else if (const auto* built = std::get_if<net::BuildPlaced>(&event)) {
            if (g_config.shareBuilding && worldReady(now)) {
                _building.applyRemote(*built);
            }
        } else if (const auto* moved = std::get_if<net::BuildMoved>(&event)) {
            if (g_config.shareBuilding && worldReady(now)) {
                _building.applyRemote(*moved);
            }
        } else if (const auto* scrapped = std::get_if<net::BuildRemoved>(&event)) {
            if (g_config.shareBuilding && worldReady(now)) {
                _building.applyRemote(*scrapped);
            }
        } else if (g_config.shareWorld && worldReady(now)) {
            applyWorldEvent(from, event, now);
        }
    }

    void FO4VRMP::applyWorldEvent(const net::PlayerId from, const net::Session::Event& event, const std::uint64_t now)
    {
        if (const auto* picked = std::get_if<net::RefPickedUp>(&event)) {
            _world.applyRemote(*picked);
        } else if (const auto* items = std::get_if<net::ContainerItems>(&event)) {
            _world.applyRemote(*items);
        } else if (const auto* activated = std::get_if<net::RefActivated>(&event)) {
            _world.applyRemote(*activated, now, standInOf(from));
        } else if (const auto* unlocked = std::get_if<net::RefUnlocked>(&event)) {
            _world.applyRemote(*unlocked);
        } else if (const auto* dropped = std::get_if<net::ItemDropped>(&event)) {
            _world.applyRemote(*dropped);
        } else if (const auto* moved = std::get_if<net::RefMoved>(&event)) {
            _hands.applyRemote(*moved);
        } else if (const auto* held = std::get_if<net::HeldObjects>(&event)) {
            _hands.applyRemote(from, *held, now);
        } else if (const auto* hit = std::get_if<net::ObjectHit>(&event)) {
            _destruct.applyRemote(*hit);
        } else if (const auto* clock = std::get_if<net::WorldClock>(&event)) {
            if (_link.mode == Mode::Join && from == net::HOST_PLAYER) {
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
