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

    bool driveWalk(RE::Actor* actor, const float speed, const float direction, bool& moving)
    {
        static const RE::BSFixedString SPEED{ "Speed" };
        static const RE::BSFixedString DIRECTION{ "Direction" };
        static const RE::BSFixedString MOVE_START{ "moveStart" };
        static const RE::BSFixedString MOVE_STOP{ "moveStop" };
        // faster than this, in game units a second, it walks; slower, it stands
        constexpr float MOVE_THRESHOLD = 15.0f;

        actor->SetGraphVariableFloat(SPEED, speed);
        actor->SetGraphVariableFloat(DIRECTION, direction);
        const bool nowMoving = speed > MOVE_THRESHOLD;
        if (nowMoving == moving) {
            return true;
        }
        moving = nowMoving;
        return actor->NotifyAnimationGraphImpl(nowMoving ? MOVE_START : MOVE_STOP);
    }
}
