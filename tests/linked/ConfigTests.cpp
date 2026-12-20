#include <catch2/catch_test_macros.hpp>

#include "Config.h"
#include "core/common/CommonUtils.h"

// The mod's config as it ships: data/config/FO4VRMP.toml, embedded in this executable as in the mod's DLL.

TEST_CASE("Config: the shipped config loads with its values")
{
    fo4vrmp::Config config;

    // the embedded default alone, with no file in the user's Documents read or written
    config.loadEmbeddedDefaultOnly();

    CHECK(config.mode == fo4vrmp::Mode::Off);
    CHECK(config.address == "127.0.0.1");
    CHECK(config.port == 27960);
    CHECK(config.playerName == "Player");
    CHECK(config.sendRateHz == 30);
    CHECK(config.smoothingDelayMs == 100);
    CHECK(config.driveBones);
    CHECK(config.avatarPlugin == "Fallout4.esm");
    CHECK(config.avatarFormId == 0x7);
    CHECK(f4cf::common::fEqual(config.mirrorDistance, 140.0f));
    CHECK(config.shareEnemies);
    CHECK(config.shareWorld);
    CHECK(config.shareBuilding);
}
