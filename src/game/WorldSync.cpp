#include "WorldSync.h"

#include <format>

#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"
#include "game/CopiedRefs.h"
#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr RE::TESFormID PLAYER_REF_ID = 0x14;
        // a REFR_LOCK flag
        constexpr std::uint8_t LOCK_FLAG_LOCKED = 1;

        // whether a reference of this base is an item the player takes by using it
        bool isPickupItem(const RE::TESForm* base)
        {
            switch (base->GetFormType()) {
            case RE::ENUM_FORM_ID::kARMO:
            case RE::ENUM_FORM_ID::kBOOK:
            case RE::ENUM_FORM_ID::kINGR:
            case RE::ENUM_FORM_ID::kMISC:
            case RE::ENUM_FORM_ID::kWEAP:
            case RE::ENUM_FORM_ID::kAMMO:
            case RE::ENUM_FORM_ID::kKEYM:
            case RE::ENUM_FORM_ID::kALCH:
            case RE::ENUM_FORM_ID::kNOTE:
                return true;
            default:
                return false;
            }
        }

        using forms::describe;

        void run(const std::string& command)
        {
            logger::debug("WorldSync: running '{}'", command);
            game::console::executeCommand(command);
        }
    }

    void WorldSync::registerSinks()
    {
        if (_sinksRegistered) {
            return;
        }
        const auto containers = RE::TESContainerChangedEvent::GetEventSource();
        const auto activations = RE::TESActivateEvent::GetEventSource();
        if (!containers || !activations) {
            logger::error("WorldSync: the game's container or activate events aren't there, so the world isn't shared");
            return;
        }
        containers->RegisterSink(this);
        activations->RegisterSink(this);
        _sinksRegistered = true;
        logger::info("WorldSync: listening to the game's container and activate events");
    }

    RE::BSEventNotifyControl WorldSync::ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*)
    {
        _containerEventSeen = true;
        // only what the player moves: into their inventory or out of it
        if (event.oldContainerFormID == PLAYER_REF_ID || event.newContainerFormID == PLAYER_REF_ID) {
            std::scoped_lock lock(_queueLock);
            _containerChanges.push_back({ event.oldContainerFormID, event.newContainerFormID, event.baseObjectFormID, event.itemCount, event.referenceFormID });
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl WorldSync::ProcessEvent(const RE::TESActivateEvent& event, RE::BSTEventSource<RE::TESActivateEvent>*)
    {
        _activateEventSeen = true;
        const auto player = game::getPlayer();
        if (event.objectActivated && event.actionRef && event.actionRef.get() == player) {
            std::scoped_lock lock(_queueLock);
            _activated.push_back(event.objectActivated->GetFormID());
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void WorldSync::update(net::Session& session, const std::uint64_t nowMs)
    {
        std::vector<ContainerChange> changes;
        std::vector<RE::TESFormID> activated;
        {
            std::scoped_lock lock(_queueLock);
            changes.swap(_containerChanges);
            activated.swap(_activated);
        }
        if (_containerEventSeen && !_containerEventLogged) {
            _containerEventLogged = true;
            logger::info("WorldSync: the game's container events are coming");
        }
        if (_activateEventSeen && !_activateEventLogged) {
            _activateEventLogged = true;
            logger::info("WorldSync: the game's activate events are coming");
        }
        // activations first: a door unlocked and opened is unlocked before it is opened in the other game
        for (const auto formId : activated) {
            handleActivated(session, formId, nowMs);
        }
        for (const auto& change : changes) {
            handle(session, change, nowMs);
        }
        std::erase_if(_sentPickups, [&](const auto& entry) {
            return nowMs - entry.second > 10000;
        });
    }

    /**
     * An item into the player's inventory from the ground (no old container, the item's own reference) or from a
     * container, or out of it into a container. Dropping an item on the ground makes a new reference the other game
     * doesn't have, so it isn't shared.
     */
    void WorldSync::handle(net::Session& session, const ContainerChange& change, const std::uint64_t nowMs)
    {
        if (change.count == 0) {
            return;
        }
        if (change.newContainer == PLAYER_REF_ID && change.oldContainer == 0) {
            sendPickup(session, change.reference, nowMs);
            return;
        }
        if (change.oldContainer == PLAYER_REF_ID && change.newContainer == 0) {
            sendDrop(session, change);
            return;
        }

        const bool taken = change.newContainer == PLAYER_REF_ID;
        const auto container = forms::refOf(taken ? change.oldContainer : change.newContainer);
        const auto item = forms::refOf(change.item);
        if (!container || !item) {
            return;
        }
        const std::int32_t count = taken ? -change.count : change.count;
        logger::info("WorldSync: {} {} of {} {} {}", taken ? "took" : "put", change.count, describe(*item), taken ? "from" : "in", describe(*container));
        session.sendWorld(net::ContainerItems{ *container, *item, count });
    }

    /**
     * The player used something. A lock that was locked when they last used it and isn't now was picked (or opened
     * with a key): unlocked in the other game too. A door, not a load door, opens or closes, and a plant is harvested:
     * activated in the other game too, unless this was that game's activation coming back.
     */
    void WorldSync::handleActivated(net::Session& session, const RE::TESFormID formId, const std::uint64_t nowMs)
    {
        const auto form = RE::TESForm::GetFormByID(formId);
        const auto object = form ? form->As<RE::TESObjectREFR>() : nullptr;
        const auto ref = forms::refOf(formId);
        if (!object || !ref) {
            return;
        }

        const bool locked = isLocked(object);
        const auto known = _knownLocked.find(formId);
        if (known != _knownLocked.end() && known->second && !locked) {
            logger::info("WorldSync: unlocked {}", describe(*ref));
            session.sendWorld(net::RefUnlocked{ *ref });
        }
        _knownLocked[formId] = locked;

        const auto base = object->GetObjectReference();
        if (base && isPickupItem(base)) {
            sendPickup(session, formId, nowMs);
            return;
        }
        if (base && base->GetFormType() == RE::ENUM_FORM_ID::kFLOR) {
            logger::info("WorldSync: harvested {}", describe(*ref));
            session.sendWorld(net::RefActivated{ *ref });
            return;
        }
        if (!base || base->GetFormType() != RE::ENUM_FORM_ID::kDOOR || locked) {
            return;
        }
        if (object->extraList && object->extraList->HasType(RE::EXTRA_DATA_TYPE::kTeleport)) {
            return;
        }
        if (_activateEchoes.isEcho(formId, nowMs)) {
            return;
        }
        logger::info("WorldSync: used door {}", describe(*ref));
        session.sendWorld(net::RefActivated{ *ref });
    }

    /**
     * The player took an item lying in the world. Seen as their activation of it, and maybe also as a container change
     * from no container: sent once.
     */
    void WorldSync::sendPickup(net::Session& session, const RE::TESFormID formId, const std::uint64_t nowMs)
    {
        // a plugin's item, or one dropped by a player (this game's own, or the copy of the other player's)
        const auto ref = formId ? CopiedRefs::get().nameOf(formId) : std::nullopt;
        if (!ref || _sentPickups.contains(formId)) {
            return;
        }
        _sentPickups[formId] = nowMs;
        logger::info("WorldSync: picked up {}", describe(*ref));
        session.sendWorld(net::RefPickedUp{ *ref });
        CopiedRefs::get().forget(formId);
    }

    /**
     * The player dropped an item on the ground: a new reference, placed as a copy in the other game, named so its
     * pickup in either game takes it from both.
     */
    void WorldSync::sendDrop(net::Session& session, const ContainerChange& change)
    {
        const auto base = forms::refOf(change.item);
        const auto form = change.reference ? RE::TESForm::GetFormByID(change.reference) : nullptr;
        const auto ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
        if (!base || !ref) {
            if (!_dropWithoutRefLogged) {
                _dropWithoutRefLogged = true;
                logger::info("WorldSync: dropped {:08X}, but the game gave no reference for it, so drops aren't shared", change.item);
            }
            return;
        }
        const auto name = CopiedRefs::get().nameOf(ref->GetFormID());
        if (!name) {
            return;
        }
        const auto& location = ref->data.location;
        logger::info("WorldSync: dropped {} of {} as {:08X}", change.count, describe(*base), ref->GetFormID());
        session.sendItemDropped({ *name, *base, change.count, { location.x, location.y, location.z } });
    }

    void WorldSync::applyRemote(const net::ItemDropped& dropped)
    {
        if (!CopiedRefs::get().isOthers(dropped.item) || CopiedRefs::get().hasCopyOf(dropped.item)) {
            return;
        }
        const auto player = game::getPlayer();
        const auto form = forms::lookup(dropped.base);
        if (!player || !form || !form->As<RE::TESBoundObject>()) {
            logger::info("WorldSync: the other player dropped {}, which this game doesn't have", describe(dropped.base));
            return;
        }
        auto position = RE::NiPoint3{ dropped.pos.x, dropped.pos.y, dropped.pos.z };
        auto angle = RE::NiPoint3{ 0.0f, 0.0f, 0.0f };
        const auto handle = RE::ScriptUtil::PlaceAtMeFunctionBase(player, static_cast<RE::TESObject*>(form), dropped.count, position, angle, 1.0f, false, false);
        const auto ref = handle.get();
        if (!ref) {
            logger::info("WorldSync: placing the other player's dropped {} failed", describe(dropped.base));
            return;
        }
        // placed at the player by some kinds of item: put it where it fell
        run(std::format("{:08X}.SetPos X {:.2f}", ref->GetFormID(), dropped.pos.x));
        run(std::format("{:08X}.SetPos Y {:.2f}", ref->GetFormID(), dropped.pos.y));
        run(std::format("{:08X}.SetPos Z {:.2f}", ref->GetFormID(), dropped.pos.z + 10.0f));
        CopiedRefs::get().add(dropped.item, ref->GetFormID());
        logger::info("WorldSync: the other player dropped {} of {}, placed as {:08X}", dropped.count, describe(dropped.base), ref->GetFormID());
    }

    void WorldSync::applyRemote(const net::RefPickedUp& picked)
    {
        const auto object = CopiedRefs::get().resolve(picked.ref);
        if (!object || object->IsDisabled()) {
            return;
        }
        logger::info("WorldSync: {} picked up by the other player", describe(picked.ref));
        const auto id = object->GetFormID();
        run(std::format("{:08X}.Disable", id));
        // a dropped item, made as the game ran, goes for good
        if ((id >> 24) == 0xFF) {
            run(std::format("{:08X}.MarkForDelete", id));
        }
        CopiedRefs::get().forget(id);
    }

    void WorldSync::applyRemote(const net::ContainerItems& items)
    {
        const auto container = forms::lookupLoadedRef(items.container);
        const auto item = forms::lookup(items.item);
        if (!container || !item) {
            return;
        }
        logger::info("WorldSync: the other player {} {} of {} {} {}",
            items.count < 0 ? "took" : "put",
            std::abs(items.count),
            describe(items.item),
            items.count < 0 ? "from" : "in",
            describe(items.container));
        if (items.count < 0) {
            run(std::format("{:08X}.RemoveItem {:08X} {}", container->GetFormID(), item->GetFormID(), -items.count));
        } else {
            run(std::format("{:08X}.AddItem {:08X} {}", container->GetFormID(), item->GetFormID(), items.count));
        }
    }

    /**
     * A plant is harvested by the other player's character, so it is harvested here without the produce going to this
     * player. A door is activated by the player.
     */
    void WorldSync::applyRemote(const net::RefActivated& activated, const std::uint64_t nowMs, RE::Actor* avatar)
    {
        const auto object = forms::lookupLoadedRef(activated.ref);
        if (!object) {
            return;
        }
        const auto base = object->GetObjectReference();
        if (base && base->GetFormType() == RE::ENUM_FORM_ID::kFLOR) {
            if (!avatar) {
                logger::info("WorldSync: {} harvested by the other player, but their character isn't here to harvest it", describe(activated.ref));
                return;
            }
            logger::info("WorldSync: {} harvested by the other player", describe(activated.ref));
            run(std::format("{:08X}.Activate {:08X}", object->GetFormID(), avatar->GetFormID()));
            return;
        }
        logger::info("WorldSync: door {} used by the other player", describe(activated.ref));
        // the console activates it as the player, which the activate event reports as the player's: not sent back
        _activateEchoes.expect(object->GetFormID(), nowMs);
        run(std::format("{:08X}.Activate player", object->GetFormID()));
    }

    void WorldSync::applyRemote(const net::RefUnlocked& unlocked)
    {
        const auto object = forms::lookupLoadedRef(unlocked.ref);
        if (!object) {
            return;
        }
        logger::info("WorldSync: {} unlocked by the other player", describe(unlocked.ref));
        _knownLocked[object->GetFormID()] = false;
        run(std::format("{:08X}.Unlock", object->GetFormID()));
    }

    void WorldSync::clear()
    {
        {
            std::scoped_lock lock(_queueLock);
            _containerChanges.clear();
            _activated.clear();
        }
        _knownLocked.clear();
        _activateEchoes.clear();
        _sentPickups.clear();
    }

    bool WorldSync::isLocked(RE::TESObjectREFR* ref)
    {
        const auto lock = ref->GetLock();
        return lock && (lock->flags & LOCK_FLAG_LOCKED) != 0;
    }
}
