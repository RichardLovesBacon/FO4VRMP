// fakepeer: a stand-in second player, to test FO4VRMP with one headset.
// It links to the game like another copy of the mod would, and walks in a circle around the real player, waving.
//
//   fakepeer --join 127.0.0.1          the game hosts (mode = "host" in FO4VRMP.toml), fakepeer joins it
//   fakepeer --host                    fakepeer hosts, the game joins (mode = "join", address = this machine)
//   options: --port N (default 27960), --name NAME, --radius UNITS (default 150, about 2 m)

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "net/FakePeerScript.h"
#include "net/Session.h"

using namespace fo4vrmp::net;

namespace
{
    void usage()
    {
        std::puts("usage: fakepeer (--host | --join ADDRESS) [--port N] [--name NAME] [--radius UNITS]");
    }
}

int main(int argc, char** argv)
{
    // each line out at once, also when piped to a file or another program
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    Session::Config config;
    config.name = "FakePeer";
    FakePeerSettings script;
    bool modeGiven = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--host") {
            config.mode = Session::Mode::Host;
            modeGiven = true;
        } else if (arg == "--join" && hasValue) {
            config.mode = Session::Mode::Join;
            config.address = argv[++i];
            modeGiven = true;
        } else if (arg == "--port" && hasValue) {
            config.port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
        } else if (arg == "--name" && hasValue) {
            config.name = argv[++i];
        } else if (arg == "--radius" && hasValue) {
            script.radius = static_cast<float>(std::atof(argv[++i]));
        } else {
            usage();
            return 2;
        }
    }
    if (!modeGiven) {
        usage();
        return 2;
    }

    Session session;
    std::string error;
    if (!session.start(config, error)) {
        std::fprintf(stderr, "fakepeer: %s\n", error.c_str());
        return 1;
    }
    if (config.mode == Session::Mode::Host) {
        std::printf("fakepeer: hosting on port %u, waiting for the game...\n", config.port);
    } else {
        std::printf("fakepeer: joining %s:%u...\n", config.address.c_str(), config.port);
    }

    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    constexpr auto tick = std::chrono::milliseconds(33);  // ~30 poses a second, as the mod sends
    std::optional<PoseFrame> anchor;
    std::optional<PlayerId> anchorPlayer;
    std::uint32_t seq = 0;
    auto nextTick = clock::now();
    auto lastStatus = clock::now();

    for (;;) {
        for (const auto& [from, event] : session.poll()) {
            if (const auto* c = std::get_if<Session::Connected>(&event)) {
                std::printf("fakepeer: '%s' (player %u) is in the game\n", c->name.c_str(), from);
            } else if (const auto* d = std::get_if<Session::Disconnected>(&event)) {
                std::printf("fakepeer: player %u: %s\n", from, d->reason.c_str());
                if (anchorPlayer == from || !session.isConnected()) {
                    anchor.reset();
                    anchorPlayer.reset();
                }
            } else if (const auto* refused = std::get_if<Session::Refused>(&event)) {
                std::fprintf(stderr, "fakepeer: the host turned us away: %s\n", refused->reason.c_str());
            } else if (const auto* v = std::get_if<Session::VersionMismatch>(&event)) {
                std::fprintf(stderr, "fakepeer: the game runs protocol version %u and fakepeer %u: rebuild one of them\n", v->theirVersion, PROTOCOL_VERSION);
            } else if (const auto* p = std::get_if<Session::PoseReceived>(&event)) {
                // the first player whose pose comes is the one it plays beside
                if (!anchorPlayer || *anchorPlayer == from) {
                    anchorPlayer = from;
                    anchor = p->frame;
                }
            } else if (const auto* damage = std::get_if<ActorDamage>(&event)) {
                std::printf("fakepeer: the game says %s:%06X lost %.1f health\n", damage->actor.plugin.c_str(), damage->actor.localId, damage->amount);
            } else if (const auto* killed = std::get_if<ActorKilled>(&event)) {
                std::printf("fakepeer: the game says %s:%06X died\n", killed->actor.plugin.c_str(), killed->actor.localId);
            } else if (const auto* picked = std::get_if<RefPickedUp>(&event)) {
                std::printf("fakepeer: the game says the player picked up %s:%06X\n", picked->ref.plugin.c_str(), picked->ref.localId);
            } else if (const auto* items = std::get_if<ContainerItems>(&event)) {
                std::printf("fakepeer: the game says the player %s %d of %s:%06X %s %s:%06X\n", items->count < 0 ? "took" : "put", std::abs(items->count),
                    items->item.plugin.c_str(), items->item.localId, items->count < 0 ? "from" : "in", items->container.plugin.c_str(), items->container.localId);
            } else if (const auto* door = std::get_if<RefActivated>(&event)) {
                std::printf("fakepeer: the game says the player used door %s:%06X\n", door->ref.plugin.c_str(), door->ref.localId);
            } else if (const auto* unlocked = std::get_if<RefUnlocked>(&event)) {
                std::printf("fakepeer: the game says the player unlocked %s:%06X\n", unlocked->ref.plugin.c_str(), unlocked->ref.localId);
            }
        }

        const auto now = clock::now();
        const double seconds = std::chrono::duration<double>(now - start).count();
        if (anchor) {
            const auto timeMs = static_cast<std::uint32_t>(seconds * 1000.0);
            session.sendPose(fakePeerPose(*anchor, seconds, seq++, timeMs, script));
        }

        if (now - lastStatus >= std::chrono::seconds(5)) {
            lastStatus = now;
            if (anchor) {
                std::printf("fakepeer: player at (%.0f, %.0f, %.0f) in space %08X, %u poses sent\n", anchor->body.pos.x, anchor->body.pos.y, anchor->body.pos.z,
                    anchor->spaceId, seq);
            } else {
                std::printf("fakepeer: %s\n", session.isConnected() ? "linked, waiting for the player's pose" : "waiting for the link");
            }
            std::fflush(stdout);
        }

        nextTick += tick;
        std::this_thread::sleep_until(nextTick);
    }
}
