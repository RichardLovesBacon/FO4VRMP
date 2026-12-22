#include "HeisenbergSync.h"

#include <Windows.h>

#include <cmath>
#include <utility>

#include "game/BuildSync.h"
#include "game/CopiedRefs.h"
#include "game/FormRefs.h"
#include "game/WorldSync.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr const char* HEISENBERG_DLL = "Heisenberg_F4VR.dll";
        constexpr unsigned int API_REVISION = 1;

        // still for this long, an object let go is at rest; one never still is sent where it is after the longest wait
        constexpr std::uint64_t SETTLED_MS = 1000;
        constexpr std::uint64_t LONGEST_SETTLE_MS = 8000;
        // game units an object may move between two frames and still count as still
        constexpr float STILL_DISTANCE = 0.5f;
        // what the player holds is sent this often, and with nothing a few times once they let go
        constexpr std::uint64_t HELD_SEND_MS = 50;
        constexpr int EMPTY_SENDS = 3;
        // an object the other player held, not heard of for this long, is let go
        constexpr std::uint64_t REMOTE_HELD_TIMEOUT_MS = 500;
        // how far an object held by the other player moves toward where they hold it each frame
        constexpr float HELD_FOLLOW = 0.5f;

        using GrabbedCallback = void (*)(bool isLeft, RE::TESObjectREFR* grabbedRefr);
        using DroppedCallback = void (*)(bool isLeft, RE::TESObjectREFR* droppedRefr);
        using StashedCallback = void (*)(bool isLeft, RE::TESForm* stashedForm);

        /**
         * Heisenberg's API revision 1 (API/HeisenbergInterface001.h in github.com/1001Bits/Heisenberg), as far as
         * the stashed callback. Only the order of the virtual functions matters: this must match it slot for slot.
         * Only GetBuildNumber and the three Add...Callback functions are called.
         */
        struct IHeisenbergInterface001
        {
            virtual unsigned int GetBuildNumber() = 0;
            virtual bool IsHoldingObject(bool isLeft) = 0;
            virtual bool IsPulling(bool isLeft) = 0;
            virtual bool CanGrabObject(bool isLeft) = 0;
            virtual RE::TESObjectREFR* GetGrabbedObject(bool isLeft) = 0;
            virtual const char* GetGrabbedNodeName(bool isLeft) = 0;
            virtual RE::TESObjectREFR* GetViewCasterTarget(bool isLeft) = 0;
            virtual RE::TESObjectREFR* GetPrimaryWandTarget() = 0;
            virtual RE::TESObjectREFR* GetSecondaryWandTarget() = 0;
            virtual RE::TESObjectREFR* GetSelectedObject(bool isLeft) = 0;
            virtual bool GrabObject(RE::TESObjectREFR* object, bool isLeft) = 0;
            virtual void DropObject(bool isLeft, const RE::NiPoint3* throwVelocity) = 0;
            virtual void ForceEndGrab(bool isLeft) = 0;
            virtual void DisableHand(bool isLeft) = 0;
            virtual void EnableHand(bool isLeft) = 0;
            virtual bool IsHandDisabled(bool isLeft) = 0;
            virtual void GetFingerCurls(bool isLeft, float values[5]) = 0;
            virtual void SetFingerCurls(bool isLeft, const float values[5]) = 0;
            virtual bool IsInStorageZone(bool isLeft) = 0;
            virtual bool IsInEquipZone(bool isLeft) = 0;
            virtual bool IsInMouthZone(bool isLeft) = 0;
            virtual bool IsInVHZone(bool isLeft) = 0;
            virtual const char* GetCurrentZoneName(bool isLeft) = 0;
            virtual int _reserved_GetVHZoneIndex(bool isLeft) = 0;
            virtual bool DropToHand(RE::TESForm* form, bool isLeft) = 0;
            virtual bool IsInActivationZone(bool isLeft) = 0;
            virtual RE::NiTransform GetGrabTransform(bool isLeft) = 0;
            virtual void SetGrabTransform(bool isLeft, const RE::NiTransform& transform) = 0;
            virtual void AddGrabbedCallback(GrabbedCallback callback) = 0;
            virtual void AddDroppedCallback(DroppedCallback callback) = 0;
            virtual void AddStashedCallback(StashedCallback callback) = 0;
        };

        // the one the callbacks, which have no context, report to
        HeisenbergSync* g_instance = nullptr;

        float distance(const net::Vec3& a, const net::Vec3& b)
        {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        // A world object the player may move by hand and the other game also has: not an actor (the host runs those)
        RE::TESObjectREFR* movableRef(const RE::TESFormID formId)
        {
            const auto form = formId ? RE::TESForm::GetFormByID(formId) : nullptr;
            const auto ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
            if (!ref || ref->As<RE::Actor>() || ref->IsDisabled() || ref->IsDeleted()) {
                return nullptr;
            }
            return ref;
        }
    }

    void HeisenbergSync::init()
    {
        if (_available) {
            return;
        }
        const auto module = GetModuleHandleA(HEISENBERG_DLL);
        if (!module) {
            logger::info("HeisenbergSync: Heisenberg isn't installed");
            return;
        }
        using GetApi = void* (*)(unsigned int revision);
        const auto getApi = reinterpret_cast<GetApi>(GetProcAddress(module, "GetHeisenbergAPI"));
        const auto api = getApi ? static_cast<IHeisenbergInterface001*>(getApi(API_REVISION)) : nullptr;
        if (!api) {
            logger::warn("HeisenbergSync: Heisenberg is installed but gave no API (revision {}): objects moved by hand aren't shared", API_REVISION);
            return;
        }
        g_instance = this;
        api->AddGrabbedCallback(&HeisenbergSync::onGrabbed);
        api->AddDroppedCallback(&HeisenbergSync::onDropped);
        api->AddStashedCallback(&HeisenbergSync::onStashed);
        _available = true;
        logger::info("HeisenbergSync: Heisenberg found (build {}): objects stashed or put down by hand are shared", api->GetBuildNumber());
    }

    void HeisenbergSync::onGrabbed(const bool isLeft, RE::TESObjectREFR* ref)
    {
        if (!g_instance || !ref) {
            return;
        }
        std::scoped_lock lock(g_instance->_lock);
        g_instance->_held[isLeft ? 0 : 1] = ref->GetFormID();
    }

    void HeisenbergSync::onDropped(const bool isLeft, RE::TESObjectREFR* ref)
    {
        if (!g_instance) {
            return;
        }
        std::scoped_lock lock(g_instance->_lock);
        auto& held = g_instance->_held[isLeft ? 0 : 1];
        const auto formId = ref ? ref->GetFormID() : held;
        held = 0;
        if (formId) {
            g_instance->_dropped.push_back(formId);
        }
    }

    void HeisenbergSync::onStashed(const bool isLeft, RE::TESForm*)
    {
        if (!g_instance) {
            return;
        }
        // the form stashed is the item's base: the reference is the one that hand held
        std::scoped_lock lock(g_instance->_lock);
        auto& held = g_instance->_held[isLeft ? 0 : 1];
        if (held) {
            g_instance->_stashed.push_back(std::exchange(held, 0));
        }
    }

    void HeisenbergSync::update(net::Session& session, WorldSync& world, const std::uint64_t nowMs)
    {
        if (!_available) {
            return;
        }
        std::vector<RE::TESFormID> dropped;
        std::vector<RE::TESFormID> stashed;
        std::array<RE::TESFormID, 2> held{};
        {
            std::scoped_lock lock(_lock);
            dropped.swap(_dropped);
            stashed.swap(_stashed);
            held = _held;
        }
        sendHeld(session, held, nowMs);

        for (const auto formId : stashed) {
            _settling.erase(formId);
            if (!_firstStashLogged) {
                _firstStashLogged = true;
                logger::info("HeisenbergSync: stashed {:08X} by hand", formId);
            }
            world.sharePickup(session, formId, nowMs);
        }

        for (const auto formId : dropped) {
            if (const auto ref = movableRef(formId)) {
                const auto& location = ref->data.location;
                _settling[formId] = { { location.x, location.y, location.z }, nowMs, nowMs };
            }
        }

        for (auto it = _settling.begin(); it != _settling.end();) {
            const auto formId = it->first;
            auto& settling = it->second;
            const auto ref = movableRef(formId);
            // picked up again, gone, or stashed meanwhile
            if (!ref || formId == held[0] || formId == held[1]) {
                it = _settling.erase(it);
                continue;
            }
            const auto& location = ref->data.location;
            const net::Vec3 pos{ location.x, location.y, location.z };
            if (distance(pos, settling.lastPos) > STILL_DISTANCE) {
                settling.lastPos = pos;
                settling.stillSinceMs = nowMs;
            }
            if (nowMs - settling.stillSinceMs < SETTLED_MS && nowMs - settling.startMs < LONGEST_SETTLE_MS) {
                ++it;
                continue;
            }
            if (const auto name = CopiedRefs::get().nameOf(formId)) {
                const auto& angle = ref->data.angle;
                session.sendRefMoved({ *name, pos, { angle.x, angle.y, angle.z } });
                if (!_firstMoveLogged) {
                    _firstMoveLogged = true;
                    logger::info("HeisenbergSync: put down {} by hand at ({:.0f}, {:.0f}, {:.0f})", forms::describe(*name), pos.x, pos.y, pos.z);
                }
            }
            it = _settling.erase(it);
        }
    }

    void HeisenbergSync::sendHeld(net::Session& session, const std::array<RE::TESFormID, 2>& held, const std::uint64_t nowMs)
    {
        if (nowMs < _nextHeldSendMs) {
            return;
        }
        _nextHeldSendMs = nowMs + HELD_SEND_MS;

        net::HeldObjects message;
        for (int hand = 0; hand < 2; ++hand) {
            const auto ref = movableRef(held[hand]);
            const auto object = ref ? ref->Get3D() : nullptr;
            const auto name = object ? CopiedRefs::get().nameOf(held[hand]) : std::nullopt;
            if (!name) {
                continue;
            }
            net::HeldObject sent{ *name, { object->world.translate.x, object->world.translate.y, object->world.translate.z }, {} };
            object->world.rotate.ToEulerAnglesXYZ(sent.angle.x, sent.angle.y, sent.angle.z);
            (hand == 0 ? message.left : message.right) = sent;
            if (!_firstHeldLogged) {
                _firstHeldLogged = true;
                logger::info("HeisenbergSync: holding {} by hand: the other player sees it", forms::describe(*name));
            }
        }

        if (message.left || message.right) {
            _emptySendsLeft = EMPTY_SENDS;
        } else if (_emptySendsLeft > 0) {
            --_emptySendsLeft;
        } else {
            return;
        }
        session.sendHeldObjects(message);
    }

    void HeisenbergSync::applyRemote(const net::PlayerId from, const net::HeldObjects& held, const std::uint64_t nowMs)
    {
        auto& hands = _remoteHands[from];
        hands.lastMs = nowMs;
        for (int hand = 0; hand < 2; ++hand) {
            const auto& object = hand == 0 ? held.left : held.right;
            auto& remote = hands.held[hand];
            if (!object) {
                remote.reset();
                continue;
            }
            const auto ref = CopiedRefs::get().resolve(object->ref);
            if (!ref || ref->As<RE::Actor>()) {
                if (!_missingHeldLogged) {
                    _missingHeldLogged = true;
                    logger::info("HeisenbergSync: the other player holds {} by hand, which isn't here", forms::describe(object->ref));
                }
                remote.reset();
                continue;
            }
            if (!remote || remote->local != ref->GetFormID()) {
                remote = RemoteHeld{ ref->GetFormID(), object->pos, object->angle };
                if (!_firstRemoteHeldLogged) {
                    _firstRemoteHeldLogged = true;
                    logger::info("HeisenbergSync: the other player holds {} by hand ({:08X} here)", forms::describe(object->ref), ref->GetFormID());
                }
            }
            remote->pos = object->pos;
            remote->angle = object->angle;
        }
    }

    void HeisenbergSync::forget(const net::PlayerId player)
    {
        _remoteHands.erase(player);
    }

    void HeisenbergSync::driveRemote(const std::uint64_t nowMs)
    {
        for (auto& [player, hands] : _remoteHands) {
            if (nowMs - hands.lastMs > REMOTE_HELD_TIMEOUT_MS) {
                hands.held = {};
                continue;
            }
            driveHands(hands);
        }
    }

    void HeisenbergSync::driveHands(RemoteHands& hands)
    {
        for (auto& remote : hands.held) {
            const auto ref = remote ? movableRef(remote->local) : nullptr;
            const auto object = ref ? ref->Get3D() : nullptr;
            if (!object) {
                continue;
            }
            // the 3D is moved, not the object's physics: it is held there each frame until it is let go, and the
            // place it comes to rest then (RefMoved) moves the object itself
            auto& at = object->local.translate;
            at.x += (remote->pos.x - at.x) * HELD_FOLLOW;
            at.y += (remote->pos.y - at.y) * HELD_FOLLOW;
            at.z += (remote->pos.z - at.z) * HELD_FOLLOW;
            object->local.rotate.FromEulerAnglesXYZ(remote->angle.x, remote->angle.y, remote->angle.z);
            ref->data.location.x = at.x;
            ref->data.location.y = at.y;
            ref->data.location.z = at.z;
            RE::NiNodeUtils::UpdateWorldDataDown(object);
        }
    }

    void HeisenbergSync::applyRemote(const net::RefMoved& moved)
    {
        const auto ref = CopiedRefs::get().resolve(moved.ref);
        if (!ref || ref->As<RE::Actor>()) {
            logger::info("HeisenbergSync: the other player moved {} by hand, which isn't here", forms::describe(moved.ref));
            return;
        }
        moveRefByConsole(ref, moved.pos, moved.angle);
        logger::info("HeisenbergSync: the other player put {} down by hand ({:08X} here)", forms::describe(moved.ref), ref->GetFormID());
    }

    void HeisenbergSync::clear()
    {
        std::scoped_lock lock(_lock);
        _dropped.clear();
        _stashed.clear();
        _held = {};
        _settling.clear();
        _remoteHands.clear();
        _emptySendsLeft = 0;
    }
}
