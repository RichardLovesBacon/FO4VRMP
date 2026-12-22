#include "GameActors.h"

#include <format>

#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"

namespace fo4vrmp::actors
{
    namespace
    {
        // Fallout4.esm's Health actor value
        constexpr RE::TESFormID HEALTH_AV_FORM_ID = 0x000002D4;
        // more actors than this in the high process list means it isn't read right: don't trust it
        constexpr std::uint32_t MAX_HIGH_ACTORS = 1000;
    }

    const RE::ActorValueInfo* healthAV()
    {
        static const RE::ActorValueInfo* health = [] {
            const auto form = RE::TESForm::GetFormByID(HEALTH_AV_FORM_ID);
            const auto av = form ? form->As<RE::ActorValueInfo>() : nullptr;
            if (!av) {
                logger::error("Actors: no Health actor value ({:08X}), so no health is shared", HEALTH_AV_FORM_ID);
            }
            return av;
        }();
        return health;
    }

    void forEachNearby(const RE::Actor* skip, const std::function<void(RE::Actor*)>& visit)
    {
        const auto processLists = RE::ProcessLists::GetSingleton();
        const auto player = game::getPlayer();
        if (!processLists || !player) {
            return;
        }
        const auto& handles = processLists->highActorHandles;
        if (handles.size() > MAX_HIGH_ACTORS) {
            return;
        }
        // copied first: visiting may place or remove actors, which changes the list
        std::vector<RE::NiPointer<RE::Actor>> nearby;
        nearby.reserve(handles.size());
        for (const auto& handle : handles) {
            if (auto actor = handle.get()) {
                nearby.push_back(std::move(actor));
            }
        }
        for (const auto& actor : nearby) {
            if (actor.get() != player && actor.get() != skip && actor->Get3D()) {
                visit(actor.get());
            }
        }
    }

    void remove(const RE::Actor* actor)
    {
        const auto id = actor->GetFormID();
        game::console::executeCommand(std::format("{:08X}.Disable", id));
        game::console::executeCommand(std::format("{:08X}.MarkForDelete", id));
    }

    void hide(const RE::Actor* actor)
    {
        game::console::executeCommand(std::format("{:08X}.Disable", actor->GetFormID()));
    }

    void show(const RE::Actor* actor)
    {
        game::console::executeCommand(std::format("{:08X}.Enable", actor->GetFormID()));
    }

    bool driveWalk(RE::Actor* actor, const float speed, const float direction, net::WalkGate& walk, const std::uint64_t nowMs)
    {
        static const RE::BSFixedString SPEED{ "Speed" };
        static const RE::BSFixedString DIRECTION{ "Direction" };
        static const RE::BSFixedString MOVE_START{ "moveStart" };
        static const RE::BSFixedString MOVE_STOP{ "moveStop" };

        actor->SetGraphVariableFloat(SPEED, speed);
        actor->SetGraphVariableFloat(DIRECTION, direction);
        if (!walk.update(speed, nowMs)) {
            return true;
        }
        return actor->NotifyAnimationGraphImpl(walk.moving() ? MOVE_START : MOVE_STOP);
    }

    RE::BGSSoundDescriptorForm* attackSoundOf(RE::Actor* actor)
    {
        if (!actor) {
            return nullptr;
        }
        // a gun's shot is picked by its keywords (its mods', such as a suppressor's) from a sound keyword mapping, which
        // the weapon in hand keeps in its equipped data: most guns have no attack sound of their own
        const auto process = actor->currentProcess;
        const auto middleHigh = process ? process->middleHigh : nullptr;
        if (middleHigh) {
            for (const auto& item : middleHigh->equippedItems) {
                if (!item.item.object || item.item.object->GetFormType() != RE::ENUM_FORM_ID::kWEAP || !item.data) {
                    continue;
                }
                const auto data = static_cast<const RE::EquippedWeaponData*>(item.data.get());
                if (data->attackSoundData && data->attackSoundData->descriptor) {
                    return data->attackSoundData->descriptor;
                }
            }
        }
        const auto current = actor->GetCurrentWeapon(RE::BGSEquipIndex{ 0 });
        const auto weapon = current.object ? current.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon) {
            return nullptr;
        }
        if (const auto data = static_cast<RE::TESObjectWEAP::InstanceData*>(current.instanceData.get())) {
            if (data->attackSound) {
                return data->attackSound;
            }
        }
        return weapon->weaponData.attackSound;
    }
}
