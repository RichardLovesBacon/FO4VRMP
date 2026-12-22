#include "DestructSync.h"

#include <cmath>

#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/CopiedRefs.h"
#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        // a hit that says nothing of its damage counts as this much, a weapon's being unknown too
        constexpr float DEFAULT_DAMAGE = 10.0f;

        // Whether `ref` is an object, not an actor, whose base can be destroyed in stages
        bool isDestructible(const RE::TESObjectREFR* ref)
        {
            if (!ref || ref->As<RE::Actor>()) {
                return false;
            }
            const auto base = ref->GetObjectReference();
            const auto destructible = base ? base->As<RE::BGSDestructibleObjectForm>() : nullptr;
            return destructible && destructible->data && destructible->data->numStages > 0;
        }

        float damageOf(const RE::TESHitEvent& event)
        {
            if (event.usesHitData && event.hitData.totalDamage > 0.0f && std::isfinite(event.hitData.totalDamage)) {
                return event.hitData.totalDamage;
            }
            const auto source = event.sourceFormID ? RE::TESForm::GetFormByID(event.sourceFormID) : nullptr;
            const auto weapon = source ? source->As<RE::TESObjectWEAP>() : nullptr;
            if (weapon && weapon->weaponData.attackDamage > 0) {
                return static_cast<float>(weapon->weaponData.attackDamage);
            }
            return DEFAULT_DAMAGE;
        }
    }

    void DestructSync::registerSink()
    {
        if (_sinkRegistered) {
            return;
        }
        const auto hits = RE::TESHitEvent::GetEventSource();
        if (!hits) {
            logger::warn("DestructSync: the game's hit events aren't there, so objects blown up aren't shared");
            return;
        }
        hits->RegisterSink(this);
        _sinkRegistered = true;
        logger::info("DestructSync: listening for hits on objects that can be blown up");
    }

    RE::BSEventNotifyControl DestructSync::ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*)
    {
        // only the player's hits: the other game's own blasts and fires do the rest there
        const auto player = game::getPlayer();
        if (!player || event.cause.get() != player || !isDestructible(event.target.get())) {
            return RE::BSEventNotifyControl::kContinue;
        }
        std::scoped_lock lock(_lock);
        _hits[event.target->GetFormID()] += damageOf(event);
        return RE::BSEventNotifyControl::kContinue;
    }

    void DestructSync::update(net::Session& session)
    {
        std::unordered_map<RE::TESFormID, float> hits;
        {
            std::scoped_lock lock(_lock);
            hits.swap(_hits);
        }
        for (const auto& [formId, damage] : hits) {
            const auto name = CopiedRefs::get().nameOf(formId);
            if (!name) {
                continue;
            }
            session.sendObjectHit({ *name, damage });
            ++_sent;
            if (!_firstSentLogged) {
                _firstSentLogged = true;
                logger::info("DestructSync: hit {} for {:.1f}: the other game's copy takes it too", forms::describe(*name), damage);
            }
        }
    }

    void DestructSync::applyRemote(const net::ObjectHit& hit)
    {
        const auto ref = CopiedRefs::get().resolve(hit.ref);
        if (!isDestructible(ref)) {
            if (!_missingLogged) {
                _missingLogged = true;
                logger::info("DestructSync: the other player hit {}, which isn't here or can't be destroyed here", forms::describe(hit.ref));
            }
            return;
        }
        game::callPapyrusMethod(ref, "DamageObject", hit.damage);
        ++_applied;
        if (!_firstAppliedLogged) {
            _firstAppliedLogged = true;
            logger::info("DestructSync: the other player hit {} for {:.1f} ({:08X} here)", forms::describe(hit.ref), hit.damage, ref->GetFormID());
        }
    }

    void DestructSync::clear()
    {
        std::scoped_lock lock(_lock);
        _hits.clear();
    }
}
