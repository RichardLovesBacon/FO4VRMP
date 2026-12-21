#include "TalkSync.h"

#include <cmath>
#include <format>
#include <utility>

#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/AddressCheck.h"
#include "game/SpawnedActors.h"

namespace fo4vrmp
{
    namespace
    {
        // the Address Library IDs CommonLibF4 has for these, none of them known to be tested in VR
        constexpr std::uint64_t MENU_TOPIC_MANAGER_ID = 1391114;
        constexpr std::uint64_t GET_DISPLAY_FULL_NAME_ID = 1212056;
        constexpr std::uint64_t SET_HEADING_ID = 353571;

        // the menu can close between two lines: the conversation is over once it stays closed this long
        constexpr std::uint64_t END_AFTER_MS = 3000;
        constexpr float TURN_RADIANS_PER_SECOND = 3.0f;
        // moved further than this in a frame, the character is walking, and is left to it
        constexpr float STILL_DISTANCE = 0.3f;
        // farther than this the stand-in isn't who it talks to face to face
        constexpr float MAX_TALK_DISTANCE = 1000.0f;
    }

    void TalkSync::init()
    {
        const auto found = haveAddressIds({ MENU_TOPIC_MANAGER_ID, GET_DISPLAY_FULL_NAME_ID, SET_HEADING_ID });
        _available = found[0];
        _haveNames = found[1];
        _haveSetHeading = found[2];
        logger::info("TalkSync: in the Address Library: dialogue manager {}, character names {}, turning {}", _available, _haveNames, _haveSetHeading);
        if (!_available) {
            logger::warn("TalkSync: without the dialogue manager, your conversations aren't shown to the other player");
        }
    }

    std::string TalkSync::nameOf(RE::Actor* actor) const
    {
        const char* name = actor && _haveNames ? actor->GetDisplayFullName() : nullptr;
        return name && *name ? name : "someone";
    }

    void TalkSync::updateLocal(net::Session& session, const std::uint64_t nowMs)
    {
        if (!_available) {
            return;
        }

        const auto ui = RE::UI::GetSingleton();
        if (ui && ui->GetMenuOpen<RE::DialogueMenu>()) {
            _lastOpenMs = nowMs;
            const auto manager = RE::MenuTopicManager::GetSingleton();
            const auto player = game::getPlayer();
            // the speaker is the player while their own line is said: then it is the one before
            const auto npcOf = [&](const auto& handle) -> RE::Actor* {
                const auto ref = handle.get();
                const auto actor = ref ? ref->template As<RE::Actor>() : nullptr;
                return actor != player ? actor : nullptr;
            };
            auto npc = manager ? npcOf(manager->speaker) : nullptr;
            if (!npc && manager && !_partner) {
                npc = npcOf(manager->lastSpeaker);
            }
            if (npc) {
                if (const auto ref = SpawnedActors::get().refOf(npc)) {
                    _partner = ref;
                }
            }
        } else if (_partner && nowMs - _lastOpenMs > END_AFTER_MS) {
            _partner.reset();
        }

        const net::PlayerTalking talking{ _partner };
        if (talking != _sent) {
            if (_partner) {
                logger::info("TalkSync: you are talking to {} ({}:{:06X})", nameOf(SpawnedActors::get().lookup(*_partner)), _partner->plugin, _partner->localId);
            } else if (_sent) {
                logger::info("TalkSync: your conversation ended");
            }
            session.sendPlayerTalking(talking);
            _sent = talking;
        }
    }

    void TalkSync::applyRemote(const net::PlayerTalking& talking, const std::string& peerName)
    {
        if (talking.npc == _remotePartner) {
            return;
        }
        _remotePartner = talking.npc;
        _lastPos.reset();
        if (!talking.npc) {
            logger::info("TalkSync: the other player's conversation ended");
            return;
        }
        const auto npc = SpawnedActors::get().lookup(*talking.npc);
        const auto name = nameOf(npc);
        logger::info("TalkSync: the other player is talking to {} ({}:{:06X}{})", name, talking.npc->plugin, talking.npc->localId, npc ? "" : ", not in this game");
        game::showNotification(std::format("{} is talking to {}", peerName, name));
    }

    void TalkSync::updateHost(const std::uint64_t nowMs, const RE::Actor* avatar)
    {
        const auto elapsed = nowMs - _lastTurnMs;
        _lastTurnMs = nowMs;
        if (!_remotePartner || !avatar) {
            return;
        }
        const auto npc = SpawnedActors::get().lookup(*_remotePartner);
        if (!npc || npc == avatar || !npc->Get3D() || npc->IsDead(false) || npc->IsInActiveCombat()) {
            _lastPos.reset();
            return;
        }

        const auto& at = npc->data.location;
        const net::Vec3 pos{ at.x, at.y, at.z };
        const auto last = std::exchange(_lastPos, pos);
        const float toX = avatar->data.location.x - pos.x;
        const float toY = avatar->data.location.y - pos.y;
        const float distance = std::hypot(toX, toY);
        if (!last || std::hypot(pos.x - last->x, pos.y - last->y) > STILL_DISTANCE || distance < 1.0f || distance > MAX_TALK_DISTANCE) {
            return;
        }

        // a long frame, as after a load, doesn't make it spin round at once
        const float seconds = static_cast<float>(std::min<std::uint64_t>(elapsed, 100)) / 1000.0f;
        const float heading = net::turnToward(npc->data.angle.z, std::atan2(toX, toY), TURN_RADIANS_PER_SECOND * seconds);
        if (_haveSetHeading) {
            npc->SetHeading(heading);
        } else {
            npc->data.angle.z = heading;
        }
    }

    void TalkSync::clear()
    {
        _sent.reset();
        _partner.reset();
        _remotePartner.reset();
        _lastPos.reset();
    }
}
