#include "Config.h"

namespace
{
    const char* DEFAULT_SECTION = Version::PROJECT.data();

    fo4vrmp::Mode parseMode(std::string_view text)
    {
        if (text == "host") {
            return fo4vrmp::Mode::Host;
        }
        if (text == "join") {
            return fo4vrmp::Mode::Join;
        }
        if (text == "mirror") {
            return fo4vrmp::Mode::Mirror;
        }
        if (text != "off") {
            logger::warn("Config: sMode '{}' is not off, host, join or mirror; the mod stays off", text);
        }
        return fo4vrmp::Mode::Off;
    }
}

namespace fo4vrmp
{
    void Config::loadConfigInternal(const toml::table& config)
    {
        const auto section = config[DEFAULT_SECTION];
        mode = parseMode(section["sMode"].value_or<std::string>("off"));
        address = section["sAddress"].value_or<std::string>("127.0.0.1");
        port = static_cast<std::uint16_t>(std::clamp<std::int64_t>(section["iPort"].value_or<std::int64_t>(27960), 1, 65535));
        playerName = section["sPlayerName"].value_or<std::string>("Player");
        sendRateHz = static_cast<int>(std::clamp<std::int64_t>(section["iSendRateHz"].value_or<std::int64_t>(30), 1, 90));
        smoothingDelayMs = static_cast<int>(std::clamp<std::int64_t>(section["iSmoothingDelayMs"].value_or<std::int64_t>(100), 0, 1000));
        driveBones = section["bDriveBones"].value_or(true);
        avatarPlugin = section["sAvatarPlugin"].value_or<std::string>("Fallout4.esm");
        avatarFormId = static_cast<std::uint32_t>(section["iAvatarFormID"].value_or<std::int64_t>(0x7));
        mirrorDistance = section["fMirrorDistance"].value_or(140.0f);
        shareEnemies = section["bShareEnemies"].value_or(true);
        shareWorld = section["bShareWorld"].value_or(true);
        shareBuilding = section["bShareBuilding"].value_or(true);
        shareXp = section["bShareXP"].value_or(true);
        shareQuests = section["bShareQuests"].value_or(true);
        returnAfterDeath = section["bReturnAfterDeath"].value_or(true);
        watchSpeech = section["bWatchSpeech"].value_or(true);
        avatarAiOff = section["bAvatarAIOff"].value_or(false);
        fixHeisenbergInput = section["bFixHeisenbergInput"].value_or(true);
        earlyWalkSpeed = section["bEarlyWalkSpeed"].value_or(true);
        stopShotSounds = section["bStopShotSounds"].value_or(true);
        showShots = section["bShowShots"].value_or(true);
        nameTags = section["bNameTags"].value_or(true);
        playerMarkers = section["bPlayerMarkers"].value_or(true);
    }
}
