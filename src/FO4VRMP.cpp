#include "FO4VRMP.h"

#include <chrono>
#include <format>

#include "core/devbench/DevBench.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/LocalPose.h"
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

        logger::info("FO4VRMP loaded");
    }

    void FO4VRMP::onGameLoaded()
    {
        game::showNotification(std::format("FO4VR Multiplayer {} loaded", Version::NAME));
    }

    void FO4VRMP::onGameSessionLoaded()
    {
        // the character of the session before went with its world
        _avatar.forget();
        _remotePoses.clear();
    }

    void FO4VRMP::onGameSessionUnloading()
    {
        // while the old world is still there, so the character isn't left in it
        _avatar.despawn();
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
        sendLocalPose(local, now);

        if (_link.mode == Mode::Mirror && local) {
            auto mirrored = net::mirrorPose(*local, g_config.mirrorDistance);
            mirrored.seq = _sendSeq++;
            mirrored.senderTimeMs = static_cast<std::uint32_t>(now);
            _remotePoses.push(mirrored, now);
        }

        auto remote = _remotePoses.sample(now);
        if (remote && local && remote->spaceId != local->spaceId) {
            if (now - _lastSpaceWarningMs > 30'000) {
                _lastSpaceWarningMs = now;
                logger::info("The other player is elsewhere (their place {:08X}, yours {:08X}): their character is hidden", remote->spaceId, local->spaceId);
            }
            remote.reset();
        }

        _avatar.update(local ? remote : std::nullopt,
            { .basePlugin = g_config.avatarPlugin, .baseFormId = g_config.avatarFormId, .driveBones = g_config.driveBones });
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
        _remotePoses = net::PoseBuffer({ .delayMs = static_cast<std::uint32_t>(wanted.smoothingDelayMs) });
        _avatar.despawn();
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
                _remotePoses.clear();
                logger::info("Link: '{}' linked", _peerName);
                game::showNotification(std::format("FO4VR Multiplayer: {} linked", _peerName));
            } else if (const auto* disconnected = std::get_if<net::Session::Disconnected>(&event)) {
                logger::info("Link: {}", disconnected->reason);
                game::showNotification(std::format("FO4VR Multiplayer: {}", disconnected->reason));
                _peerName.clear();
                _remotePoses.clear();
            } else if (const auto* mismatch = std::get_if<net::Session::VersionMismatch>(&event)) {
                logger::error("Link: the other player's mod speaks protocol {} and this one {}", mismatch->theirVersion, net::PROTOCOL_VERSION);
                game::showNotification("FO4VR Multiplayer: the other player has another version of the mod");
            } else if (const auto* pose = std::get_if<net::Session::PoseReceived>(&event)) {
                _remotePoses.push(pose->frame, now);
            }
        }
    }

    void FO4VRMP::sendLocalPose(const std::optional<net::PoseFrame>& local, std::uint64_t now)
    {
        if (!local || !_session.isConnected() || now < _nextSendMs) {
            return;
        }
        _nextSendMs = now + 1000 / static_cast<std::uint64_t>(std::max(1, g_config.sendRateHz));

        net::PoseFrame frame = *local;
        frame.seq = _sendSeq++;
        frame.senderTimeMs = static_cast<std::uint32_t>(now);
        _session.sendPose(frame);
    }
}
