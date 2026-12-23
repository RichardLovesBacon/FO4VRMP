#include "XpSync.h"

#include <format>

#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/AddressCheck.h"
#include "game/GameActors.h"

namespace fo4vrmp
{
    namespace
    {
        // the Address Library ID CommonLibF4 has for the death events' source, not known to be tested in VR
        constexpr std::uint64_t DEATH_EVENT_SOURCE_ID = 1465690;

        std::optional<float> playerXp()
        {
            const auto player = game::getPlayer();
            const auto values = RE::ActorValue::GetSingleton();
            if (!player || !values || !values->experience) {
                return std::nullopt;
            }
            return player->GetActorValue(*values->experience);
        }
    }

    void XpSync::registerSink()
    {
        if (_sinkRegistered) {
            return;
        }
        if (!haveAddressIds({ DEATH_EVENT_SOURCE_ID })[0]) {
            logger::warn("XpSync: the game's death events aren't in the Address Library, so your kills' XP isn't shared (theirs still is)");
            return;
        }
        const auto deaths = RE::TESDeathEvent::GetEventSource();
        if (!deaths) {
            logger::warn("XpSync: the game's death events aren't there, so your kills' XP isn't shared (theirs still is)");
            return;
        }
        deaths->RegisterSink(this);
        _sinkRegistered = true;
        logger::info("XpSync: listening for your kills");
    }

    RE::BSEventNotifyControl XpSync::ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*)
    {
        const auto player = game::getPlayer();
        const auto dying = event.actorDying.get();
        if (player && event.actorKiller.get() == player && dying && dying != player && !actors::isStandIn(dying->GetFormID())) {
            ++_kills;
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void XpSync::update(net::Session& session, const std::uint64_t nowMs)
    {
        for (int kills = _kills.exchange(0); kills > 0; --kills) {
            _meter.onKill(nowMs);
            ++_killsSeen;
        }
        const auto xp = playerXp();
        if (!xp) {
            if (!_noXpLogged) {
                _noXpLogged = true;
                logger::warn("XpSync: your XP can't be read, so your kills' XP isn't shared");
            }
            return;
        }
        if (const auto gained = _meter.sample(nowMs, *xp)) {
            session.sendPlayerXP({ *gained });
            ++_sent;
            _sentXp += *gained;
        }

        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_killsSeen || _sentXp || _gotXp) {
                logger::info("XpSync: in the last 30 s: {} kills of yours, {} XP sent for them in {} reports, {} XP from other players' kills (your XP now {:.0f})",
                    _killsSeen,
                    _sentXp,
                    _sent,
                    _gotXp,
                    *xp);
            }
            _killsSeen = 0;
            _sent = 0;
            _sentXp = 0;
            _gotXp = 0;
        }
    }

    void XpSync::applyRemote(const net::PlayerXP& xp, const std::string& from, const std::uint64_t nowMs)
    {
        // up to a big kill's worth: a bad report doesn't level anyone up
        const auto amount = std::min<std::uint32_t>(xp.amount, 1000);
        _meter.applyingRemote(amount, nowMs);
        // direct: the killer's game already counted their bonuses
        game::callPapyrusGlobalFunction("Game", "RewardPlayerXP", static_cast<std::int32_t>(amount), true);
        _gotXp += amount;
        logger::info("XpSync: {} XP from {}'s kill", amount, from);
    }

    void XpSync::clear()
    {
        _meter.clear();
        _kills = 0;
    }
}
