#include "BuildSync.h"

#include <execution>
#include <format>
#include <numbers>

#include <REL/Offset2ID.h>

#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"
#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        // The Address Library IDs the workshop's item placed and destroyed registrations have (CommonLibF4's
        // Workshop::RegisterForItemPlaced and RegisterForItemDestroyed). The VR library may lack them; looking one
        // up that isn't there stops the game, so it is checked first.
        constexpr std::uint64_t ITEM_PLACED_REGISTER_ID = 849008;
        constexpr std::uint64_t ITEM_DESTROYED_REGISTER_ID = 1367004;

        // Whether the Address Library has each of `ids`, found without the lookup that stops the game on a miss
        std::vector<bool> haveAddressIds(const std::initializer_list<std::uint64_t> ids)
        {
            std::vector<bool> found(ids.size(), false);
            const REL::Offset2ID table;
            for (const auto& entry : table) {
                std::size_t i = 0;
                for (const auto id : ids) {
                    if (entry.id == id) {
                        found[i] = true;
                    }
                    ++i;
                }
            }
            return found;
        }

        bool isSpawned(const RE::TESFormID formId)
        {
            return (formId >> 24) == 0xFF;
        }

        float degrees(const float radians)
        {
            return radians * 180.0f / std::numbers::pi_v<float>;
        }

        // Puts `ref` at `pos`, turned by `angle`, with console commands, which move its collision too
        void moveRef(const RE::TESObjectREFR* ref, const net::Vec3& pos, const net::Vec3& angle)
        {
            const auto id = ref->GetFormID();
            game::console::executeCommand(std::format("{:08X}.SetAngle X {:.3f}", id, degrees(angle.x)));
            game::console::executeCommand(std::format("{:08X}.SetAngle Y {:.3f}", id, degrees(angle.y)));
            game::console::executeCommand(std::format("{:08X}.SetAngle Z {:.3f}", id, degrees(angle.z)));
            game::console::executeCommand(std::format("{:08X}.SetPos X {:.2f}", id, pos.x));
            game::console::executeCommand(std::format("{:08X}.SetPos Y {:.2f}", id, pos.y));
            game::console::executeCommand(std::format("{:08X}.SetPos Z {:.2f}", id, pos.z));
        }
    }

    void BuildSync::registerSinks()
    {
        if (_sinksRegistered) {
            return;
        }
        _sinksRegistered = true;
        const auto found = haveAddressIds({ ITEM_PLACED_REGISTER_ID, ITEM_DESTROYED_REGISTER_ID });
        if (found[0]) {
            RE::Workshop::RegisterForItemPlaced(this);
            logger::info("BuildSync: listening for things built at workshops");
        } else {
            logger::warn("BuildSync: this game's Address Library has no workshop 'item placed' event, so building isn't shared");
        }
        if (found[1]) {
            RE::Workshop::RegisterForItemDestroyed(this);
            logger::info("BuildSync: listening for things scrapped at workshops");
        } else {
            logger::warn("BuildSync: this game's Address Library has no workshop 'item destroyed' event, so scrapping isn't shared");
        }
        // its VR address is given outright, not looked up by ID
        RE::Workshop::RegisterForItemMoved(this);
        logger::info("BuildSync: listening for things moved at workshops");
    }

    void BuildSync::queue(const Kind kind, const RE::TESObjectREFR* ref)
    {
        if (!ref) {
            return;
        }
        const auto base = ref->GetObjectReference();
        Change change{ kind, ref->GetFormID(), base ? base->GetFormID() : 0, {}, {} };
        change.pos = { ref->data.location.x, ref->data.location.y, ref->data.location.z };
        change.angle = { ref->data.angle.x, ref->data.angle.y, ref->data.angle.z };
        std::scoped_lock lock(_queueLock);
        _changes.push_back(change);
    }

    RE::BSEventNotifyControl BuildSync::ProcessEvent(const RE::Workshop::ItemPlacedEvent& event, RE::BSTEventSource<RE::Workshop::ItemPlacedEvent>*)
    {
        queue(Kind::Placed, event.placedItem.get());
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl BuildSync::ProcessEvent(const RE::Workshop::ItemMovedEvent& event, RE::BSTEventSource<RE::Workshop::ItemMovedEvent>*)
    {
        queue(Kind::Moved, event.movedItem.get());
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl BuildSync::ProcessEvent(const RE::Workshop::ItemDestroyedEvent& event, RE::BSTEventSource<RE::Workshop::ItemDestroyedEvent>*)
    {
        queue(Kind::Removed, event.objectDestroyed.get());
        return RE::BSEventNotifyControl::kContinue;
    }

    std::optional<net::FormRef> BuildSync::nameOf(const RE::TESFormID ref) const
    {
        if (!isSpawned(ref)) {
            return forms::refOf(ref);
        }
        if (const auto it = _localToRemote.find(ref); it != _localToRemote.end()) {
            return net::FormRef{ std::string(net::BUILT_BY_RECEIVER), it->second };
        }
        return net::FormRef{ std::string(net::BUILT_BY_SENDER), ref };
    }

    RE::TESObjectREFR* BuildSync::resolve(const net::FormRef& ref) const
    {
        RE::TESFormID local = 0;
        if (ref.plugin == net::BUILT_BY_SENDER) {
            const auto it = _remoteToLocal.find(ref.localId);
            local = it != _remoteToLocal.end() ? it->second : 0;
        } else if (ref.plugin == net::BUILT_BY_RECEIVER) {
            local = isSpawned(ref.localId) ? ref.localId : 0;
        } else {
            return forms::lookupLoadedRef(ref);
        }
        const auto form = local ? RE::TESForm::GetFormByID(local) : nullptr;
        return form ? form->As<RE::TESObjectREFR>() : nullptr;
    }

    void BuildSync::update(net::Session& session)
    {
        std::vector<Change> changes;
        {
            std::scoped_lock lock(_queueLock);
            changes.swap(_changes);
        }
        for (const auto& change : changes) {
            const auto name = nameOf(change.ref);
            if (!name) {
                continue;
            }
            switch (change.kind) {
            case Kind::Placed: {
                const auto base = change.base && !isSpawned(change.base) ? forms::refOf(change.base) : std::nullopt;
                if (!base) {
                    logger::info("BuildSync: built {:08X}, but its base {:08X} isn't from a plugin, so it isn't shared", change.ref, change.base);
                    continue;
                }
                logger::info("BuildSync: built {:08X} ({})", change.ref, forms::describe(*base));
                session.sendBuild(net::BuildPlaced{ *name, *base, change.pos, change.angle });
                break;
            }
            case Kind::Moved:
                logger::info("BuildSync: moved {}", forms::describe(*name));
                session.sendBuild(net::BuildMoved{ *name, change.pos, change.angle });
                break;
            case Kind::Removed:
                logger::info("BuildSync: scrapped or stored {}", forms::describe(*name));
                session.sendBuild(net::BuildRemoved{ *name });
                forgetCopy(change.ref);
                break;
            }
        }
    }

    void BuildSync::applyRemote(const net::BuildPlaced& placed)
    {
        if (placed.item.plugin != net::BUILT_BY_SENDER || _remoteToLocal.contains(placed.item.localId)) {
            return;
        }
        const auto player = game::getPlayer();
        const auto form = forms::lookup(placed.base);
        const auto base = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!player || !base) {
            logger::info("BuildSync: the other player built {}, which this game doesn't have", forms::describe(placed.base));
            return;
        }
        auto position = RE::NiPoint3{ placed.pos.x, placed.pos.y, placed.pos.z };
        auto angle = RE::NiPoint3{ placed.angle.x, placed.angle.y, placed.angle.z };
        const auto handle = RE::ScriptUtil::PlaceAtMeFunctionBase(player, static_cast<RE::TESObject*>(form), 1, position, angle, 1.0f, false, false);
        const auto ref = handle.get();
        if (!ref) {
            logger::info("BuildSync: placing the other player's {} failed", forms::describe(placed.base));
            return;
        }
        // placed at the player first by some kinds of object: put it where it was built
        moveRef(ref.get(), placed.pos, placed.angle);
        addCopy(placed.item.localId, ref->GetFormID());
        logger::info("BuildSync: the other player built {} ({:08X} there), placed as {:08X}", forms::describe(placed.base), placed.item.localId, ref->GetFormID());
    }

    void BuildSync::applyRemote(const net::BuildMoved& moved)
    {
        const auto ref = resolve(moved.item);
        if (!ref) {
            logger::info("BuildSync: the other player moved {}, which isn't here", forms::describe(moved.item));
            return;
        }
        moveRef(ref, moved.pos, moved.angle);
        logger::info("BuildSync: the other player moved {} ({:08X} here)", forms::describe(moved.item), ref->GetFormID());
    }

    void BuildSync::applyRemote(const net::BuildRemoved& removed)
    {
        const auto ref = resolve(removed.ref);
        if (!ref) {
            logger::info("BuildSync: the other player scrapped {}, which isn't here", forms::describe(removed.ref));
            return;
        }
        const auto id = ref->GetFormID();
        game::console::executeCommand(std::format("{:08X}.Disable", id));
        // only what the game made as it ran is deleted: a plugin's reference is kept, disabled, as scrapping does
        if (isSpawned(id)) {
            game::console::executeCommand(std::format("{:08X}.MarkForDelete", id));
        }
        forgetCopy(id);
        logger::info("BuildSync: the other player scrapped {} ({:08X} here)", forms::describe(removed.ref), id);
    }

    void BuildSync::addCopy(const std::uint32_t remoteId, const RE::TESFormID localId)
    {
        _remoteToLocal[remoteId] = localId;
        _localToRemote[localId] = remoteId;
    }

    void BuildSync::forgetCopy(const RE::TESFormID localId)
    {
        if (const auto it = _localToRemote.find(localId); it != _localToRemote.end()) {
            _remoteToLocal.erase(it->second);
            _localToRemote.erase(it);
        }
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> BuildSync::copies() const
    {
        return { _remoteToLocal.begin(), _remoteToLocal.end() };
    }

    void BuildSync::clearQueue()
    {
        std::scoped_lock lock(_queueLock);
        _changes.clear();
    }

    void BuildSync::clear()
    {
        clearQueue();
        _remoteToLocal.clear();
        _localToRemote.clear();
    }
}
