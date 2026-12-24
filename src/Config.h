#pragma once

#include "Resources.h"
#include "core/common/CommonUtils.h"
#include "core/config/ConfigBase.h"

namespace fo4vrmp
{
    enum class Mode
    {
        Off,
        Host,
        Join,
        Mirror,
    };

    /**
     * The mod's config: data/config/FO4VRMP.toml, embedded as the default and reloaded live from the user's copy.
     */
    class Config : public ConfigBase
    {
    public:
        Config()
            : ConfigBase(Version::PROJECT, IDR_CONFIG)
        {}

        // the values, read in loadConfigInternal with the same defaults
        Mode mode = Mode::Off;
        std::string address = "127.0.0.1";
        std::uint16_t port = 27960;
        std::string playerName = "Player";
        int sendRateHz = 30;
        int smoothingDelayMs = 100;
        bool driveBones = true;
        // the other player's character has its AI turned off rather than being held in place (restrained)
        std::string avatarPlugin = "Fallout4.esm";
        std::uint32_t avatarFormId = 0x7;
        float mirrorDistance = 140.0f;
        bool shareEnemies = true;
        bool shareWorld = true;
        bool shareBuilding = true;
        bool shareXp = true;
        bool shareQuests = true;
        // after dying, go back to the other player once the save loads
        bool returnAfterDeath = true;
        // log who speaks which line (the game's topic info events), read at game start
        bool watchSpeech = true;
        // the other player's character has its AI off instead of being held in place, read when it is next placed.
        // Off by default: with it on, the host couldn't see the other player's character at all
        bool avatarAiOff = false;
        // skip Heisenberg's input context check, which reads VR's ControlMap at flat offsets and can crash, read at game start
        bool fixHeisenbergInput = true;
        // the walk Speed and Direction of driven characters given at the start of their animation update, live
        bool earlyWalkSpeed = true;
        // the other players' shot sounds stopped soon after they play (a Papyrus callback takes the instance), live
        bool stopShotSounds = true;
        bool showShots = true;
        bool nameTags = true;
        bool playerMarkers = true;

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;
    };

    inline Config g_config;
}
