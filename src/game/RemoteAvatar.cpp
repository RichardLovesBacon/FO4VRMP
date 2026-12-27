#include "RemoteAvatar.h"

#include <Windows.h>

#include <cmath>
#include <format>
#include <numbers>

#include "core/game/Console.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/Convert.h"
#include "game/GameActors.h"
#include "net/ArmIK.h"

namespace fo4vrmp
{
    namespace
    {
        // Fallout4.esm's PlayerFaction. The character is no longer put in it: a copy of the player's own base in the
        // player's faction crashed Heisenberg as it was placed. One left in a save by an older version is taken out
        // of it before it is removed.
        constexpr RE::TESFormID PLAYER_FACTION_FORM_ID = 0x0001C21C;

        void leavePlayerFaction(const RE::TESFormID id)
        {
            const auto faction = RE::TESForm::GetFormByID(PLAYER_FACTION_FORM_ID);
            if (faction && faction->GetFormType() == RE::ENUM_FORM_ID::kFACT) {
                game::console::executeCommand(std::format("{:08X}.RemoveFromFaction {:X}", id, PLAYER_FACTION_FORM_ID));
            }
        }

        // health the character is given on top of its own, so a burst of fire doesn't kill it before the health it
        // loses is given back (the host sends that loss to the other player, whose health it is)
        constexpr int EXTRA_HEALTH = 10000;

        // a character with no body this long after it was placed or last moved is moved to the player's cell (as
        // after a fast travel, where it stays in the cell it was in: its name tag shows, it doesn't), and placed
        // again after a few of those
        constexpr std::uint64_t NO_BODY_GRACE_MS = 3000;
        constexpr std::uint64_t BRING_RETRY_MS = 3000;
        constexpr int BRINGS_BEFORE_PLACING_AGAIN = 3;
        constexpr float BRING_RANGE = 8192.0f;

        // Turns `node` so its world rotation is `world`, by setting its local rotation under its parent, and updates
        // the world transforms of it and its children
        void setWorldRotation(RE::NiAVObject* node, const net::Quat& world)
        {
            const auto parent = node->parent;
            const net::Quat parentWorld = parent ? convert::toNet(parent->world.rotate) : net::Quat{};
            node->local.rotate = convert::toGame(net::conjugate(parentWorld) * world);
            RE::NiNodeUtils::UpdateWorldDataDown(node);
        }

        // Turns `node` by `delta`, a rotation in world space
        void rotateInWorld(RE::NiAVObject* node, const net::Quat& delta)
        {
            setWorldRotation(node, delta * convert::toNet(node->world.rotate));
        }

        net::Vec3 worldPos(const RE::NiAVObject* node)
        {
            return convert::toNet(node->world.translate);
        }
    }

    RE::Actor* RemoteAvatar::getActor() const
    {
        if (!_handle) {
            return nullptr;
        }
        const auto ref = _handle.get();
        return ref ? ref->As<RE::Actor>() : nullptr;
    }

    bool RemoteAvatar::isSpawned() const
    {
        return getActor() != nullptr;
    }

    void RemoteAvatar::update(const std::optional<net::PoseFrame>& pose, const Settings& settings)
    {
        if (!pose) {
            despawn();
            return;
        }

        auto actor = getActor();
        if (actor && actor->IsDead(false)) {
            // killed anyway: placed again, rather than its body slid about
            logger::info("RemoteAvatar: {:08X} died here, so it is placed again", actor->GetFormID());
            despawn();
            return;
        }
        if (!actor) {
            actor = spawn(*pose, settings);
            if (!actor) {
                return;
            }
        }

        placeBody(actor, *pose);
        bringIfBodiless(actor, *pose);
        if (!getActor()) {
            return; // placed again next frame
        }
        driveWalk(actor, *pose);
        _bonePose = settings.driveBones ? pose : std::nullopt;
    }

    void RemoteAvatar::applyBones()
    {
        const auto actor = getActor();
        const auto root = actor ? actor->Get3D() : nullptr;
        if (actor && root) {
            // the game sets the animation's Speed from how the character moves by itself, which is not at all: given
            // again after the animation update, as the joining game does for the host's characters
            static const RE::BSFixedString SPEED{ "Speed" };
            static const RE::BSFixedString DIRECTION{ "Direction" };
            float speed = 0.0f;
            if (actor->GetGraphVariableImplFloat(SPEED, speed)) {
                ++(std::abs(speed - _speed) < 1.0f ? _speedKept : _speedOverwritten);
            }
            actor->SetGraphVariableFloat(SPEED, _speed);
            actor->SetGraphVariableFloat(DIRECTION, _direction);
        }
        if (!_bonePose || !root) {
            return;
        }

        RE::NiNodeUtils::UpdateWorldDataDown(root);
        driveHead(root, *_bonePose);
        driveArm(root, *_bonePose, true);
        driveArm(root, *_bonePose, false);

        const bool found = refreshBoneTree(root, RE::NiNodeUtils::FindNode(root, "RArm_Hand"));
        if (_boneTreeFound != found) {
            _boneTreeFound = found;
            if (found) {
                logger::info("RemoteAvatar: driving the bones through the skeleton's bone tree");
            } else {
                logger::warn("RemoteAvatar: the NPC's skeleton has no bone tree the mod recognizes, so its skin may not follow the bones");
            }
        }
    }

    /**
     * The skin is drawn from the bone tree's own array of transforms, not from the bones' nodes, so bending a node
     * shows once UpdateBoneArray copies the nodes into it. The tree is the first child of the 3D root, as the player's
     * is (PlayerCharacter::GetBoneTree); it is taken as one only when its array holds `someBone`'s node.
     */
    bool RemoteAvatar::refreshBoneTree(RE::NiAVObject* root, const RE::NiAVObject* someBone)
    {
        const auto rootNode = root->IsNode();
        if (!rootNode || !someBone) {
            return false;
        }
        const auto& children = rootNode->GetRuntimeData().children;
        const auto first = !children.empty() && children[0] ? children[0]->IsNode() : nullptr;
        if (!first) {
            return false;
        }

        const auto tree = static_cast<RE::BSFlattenedBoneTree*>(first);
        const auto& data = tree->GetBoneTreeRuntimeData();
        if (!data.transforms || data.numTransforms <= 0 || data.numTransforms > 2000) {
            return false;
        }
        bool holdsBone = false;
        for (std::int32_t i = 0; i < data.numTransforms && !holdsBone; ++i) {
            holdsBone = data.transforms[i].refNode == someBone;
        }
        if (!holdsBone) {
            return false;
        }

        tree->UpdateBoneArray();
        return true;
    }

    RE::Actor* RemoteAvatar::spawn(const net::PoseFrame& pose, const Settings& settings)
    {
        const auto failedKey = std::make_pair(settings.basePlugin, settings.baseFormId);
        if (_failedBase == failedKey) {
            return nullptr;
        }

        const auto player = game::getPlayer();
        const auto dataHandler = RE::TESDataHandler::GetSingleton();
        const auto base = dataHandler ? dataHandler->LookupForm<RE::TESNPC>(settings.baseFormId, settings.basePlugin) : nullptr;
        if (!player || !base) {
            logger::error("RemoteAvatar: no NPC {:X} in '{}': check sAvatarPlugin and iAvatarFormID", settings.baseFormId, settings.basePlugin);
            _failedBase = failedKey;
            return nullptr;
        }

        auto position = convert::toGame(pose.body.pos);
        auto angle = RE::NiPoint3{ 0.0f, 0.0f, net::headingFromQuat(pose.body.rot) };
        _handle = RE::ScriptUtil::PlaceAtMeFunctionBase(player, base, 1, position, angle, 1.0f, false, false);

        const auto actor = getActor();
        if (!actor) {
            logger::error("RemoteAvatar: placing NPC {:X} of '{}' failed", settings.baseFormId, settings.basePlugin);
            _handle.reset();
            _failedBase = failedKey;
            return nullptr;
        }

        // it is moved by the mod: its own AI would walk it away. (The crash on the first frame after a load once
        // blamed on its AI being off was Heisenberg's, fixed by HeisenbergInputFix, and came without this mod too.)
        if (settings.aiOff) {
            game::callPapyrusMethod(actor, "EnableAI", false, false);
        } else {
            actor->SetRestrained(true);
        }
        const auto id = actor->GetFormID();
        game::console::executeCommand(std::format("{:08X}.ModAV Health {}", id, EXTRA_HEALTH));
        _failedBase.reset();
        _boneTreeFound.reset();
        logger::info("RemoteAvatar: placed {:08X} at ({:.0f}, {:.0f}, {:.0f}), {}",
            actor->GetFormID(),
            position.x,
            position.y,
            position.z,
            settings.aiOff ? "its AI turned off" : "held in place");
        return actor;
    }

    /**
     * Walks the character's legs as the other player moves: its speed over the ground, smoothed, and the way it moves
     * against where it faces, in degrees (-180 to 180), given to its animation.
     */
    void RemoteAvatar::driveWalk(RE::Actor* actor, const net::PoseFrame& pose)
    {
        float direction = 0.0f;
        if (_lastPose && pose.senderTimeMs > _lastPose->senderTimeMs) {
            const float dt = static_cast<float>(pose.senderTimeMs - _lastPose->senderTimeMs) / 1000.0f;
            const float dx = pose.body.pos.x - _lastPose->body.pos.x;
            const float dy = pose.body.pos.y - _lastPose->body.pos.y;
            const float speed = std::sqrt(dx * dx + dy * dy) / dt;
            _speed += (speed - _speed) * 0.3f;
            if (speed > 1.0f) {
                // the game's heading is clockwise from north (+y); so is the way it moves
                const float moveHeading = std::atan2(dx, dy);
                float delta = moveHeading - net::headingFromQuat(pose.body.rot);
                while (delta > std::numbers::pi_v<float>) {
                    delta -= 2.0f * std::numbers::pi_v<float>;
                }
                while (delta < -std::numbers::pi_v<float>) {
                    delta += 2.0f * std::numbers::pi_v<float>;
                }
                direction = delta * 180.0f / std::numbers::pi_v<float>;
            }
        }
        if (!_lastPose || pose.senderTimeMs != _lastPose->senderTimeMs) {
            _lastPose = pose;
        }
        _direction = direction;
        _topSpeed = (std::max)(_topSpeed, _speed);
        const bool wasMoving = _walk.moving();
        actors::driveWalk(actor, _speed, direction, _walk, pose.senderTimeMs);
        if (_walk.moving() != wasMoving) {
            ++_walkEvents;
        }

        const auto nowMs = GetTickCount64();
        if (nowMs >= _nextWalkLogMs) {
            if (_nextWalkLogMs != 0 && (_walkEvents || _topSpeed > 1.0f)) {
                logger::info(
                    "RemoteAvatar: walk in the last 30 s: top speed {:.0f}, {} starts and stops; after the animation update its Speed was kept {} "
                    "times, overwritten by the game {} times",
                    _topSpeed,
                    _walkEvents,
                    _speedKept,
                    _speedOverwritten);
            }
            _nextWalkLogMs = nowMs + 30000;
            _walkEvents = 0;
            _speedKept = 0;
            _speedOverwritten = 0;
            _topSpeed = 0.0f;
        }
    }

    void RemoteAvatar::despawn()
    {
        if (const auto actor = getActor()) {
            logger::info("RemoteAvatar: removing {:08X}", actor->GetFormID());
            actor->SetRestrained(false);
            leavePlayerFaction(actor->GetFormID());
            actors::remove(actor);
        }
        _handle.reset();
        _bonePose.reset();
        _lastPose.reset();
        _walk.reset();
        _speed = 0.0f;
        _noBodySinceMs = 0;
        _bringTries = 0;
    }

    void RemoteAvatar::removeStrays(const Settings& settings)
    {
        const auto dataHandler = RE::TESDataHandler::GetSingleton();
        const auto base = dataHandler ? dataHandler->LookupForm<RE::TESNPC>(settings.baseFormId, settings.basePlugin) : nullptr;
        if (!base) {
            return;
        }
        int removed = 0;
        // the players' characters now are left out by forEachNearby
        actors::forEachNearby([&](RE::Actor* actor) {
            // only one whose body is loaded: one still loading is left to a later sweep
            if ((actor->GetFormID() >> 24) != 0xFF || actor->GetObjectReference() != base || actor->IsDisabled() || !actor->Get3D()) {
                return;
            }
            leavePlayerFaction(actor->GetFormID());
            actors::remove(actor);
            ++removed;
        });
        if (removed) {
            logger::info("RemoteAvatar: removed {} stray copies of the other player's character (left by an earlier link, or kept in the save)", removed);
        }
    }

    void RemoteAvatar::forget()
    {
        _handle.reset();
        _bonePose.reset();
        _lastPose.reset();
        _walk.reset();
        _speed = 0.0f;
        _noBodySinceMs = 0;
        _bringTries = 0;
    }

    void RemoteAvatar::bringIfBodiless(RE::Actor* actor, const net::PoseFrame& pose)
    {
        const auto nowMs = GetTickCount64();
        if (actor->Get3D() || actor->IsDisabled()) {
            if (_bringTries) {
                logger::info("RemoteAvatar: {:08X} has its body again, after being moved {} times", actor->GetFormID(), _bringTries);
            }
            _noBodySinceMs = 0;
            _bringTries = 0;
            return;
        }
        if (!_noBodySinceMs) {
            _noBodySinceMs = nowMs;
            _nextBringMs = nowMs + NO_BODY_GRACE_MS;
        }
        if (nowMs < _nextBringMs) {
            return;
        }
        const auto player = game::getPlayer();
        if (!player) {
            return;
        }
        const float dx = pose.body.pos.x - player->data.location.x;
        const float dy = pose.body.pos.y - player->data.location.y;
        const float dz = pose.body.pos.z - player->data.location.z;
        if (dx * dx + dy * dy + dz * dz > BRING_RANGE * BRING_RANGE) {
            return; // too far to be loaded anyway
        }
        _nextBringMs = nowMs + BRING_RETRY_MS;
        if (_bringTries >= BRINGS_BEFORE_PLACING_AGAIN) {
            logger::info("RemoteAvatar: {:08X} still has no body after being moved {} times: placed again", actor->GetFormID(), _bringTries);
            despawn();
            return;
        }
        ++_bringTries;
        logger::info("RemoteAvatar: {:08X} has had no body for {} ms, {:.0f} from you: moved to you",
            actor->GetFormID(),
            nowMs - _noBodySinceMs,
            std::sqrt(dx * dx + dy * dy + dz * dz));
        game::callPapyrusMethod(actor, "MoveTo", static_cast<RE::TESObjectREFR*>(player), dx, dy, dz, false);
    }

    void RemoteAvatar::placeBody(RE::Actor* actor, const net::PoseFrame& pose)
    {
        // set field by field: OBJ_REFR's are the 16-byte NiPoint3A
        actor->data.location.x = pose.body.pos.x;
        actor->data.location.y = pose.body.pos.y;
        actor->data.location.z = pose.body.pos.z;
        actor->data.angle.x = 0.0f;
        actor->data.angle.y = 0.0f;
        actor->data.angle.z = net::headingFromQuat(pose.body.rot);
        actor->Update3DPosition(true);
    }

    /**
     * Turns the head bone by the headset's rotation away from the body's facing: when the other player looks straight
     * ahead, the head keeps its animated pose.
     */
    void RemoteAvatar::driveHead(RE::NiAVObject* root, const net::PoseFrame& pose)
    {
        const auto head = RE::NiNodeUtils::FindNode(root, "Head");
        if (!head) {
            return;
        }
        rotateInWorld(head, pose.head.rot * net::conjugate(pose.body.rot));
    }

    /**
     * Bends the arm so its hand reaches the controller: the upper arm turned so the elbow lands where two-bone IK puts
     * it, then the forearm so the hand lands on the controller. Bone lengths come from the skeleton as it stands.
     */
    void RemoteAvatar::driveArm(RE::NiAVObject* root, const net::PoseFrame& pose, bool right)
    {
        const auto upper = RE::NiNodeUtils::FindNode(root, right ? "RArm_UpperArm" : "LArm_UpperArm");
        const auto fore = RE::NiNodeUtils::FindNode(root, right ? "RArm_ForeArm1" : "LArm_ForeArm1");
        const auto hand = RE::NiNodeUtils::FindNode(root, right ? "RArm_Hand" : "LArm_Hand");
        if (!upper || !fore || !hand) {
            return;
        }

        const net::Vec3 target = (right ? pose.rightHand : pose.leftHand).pos;
        const net::Vec3 shoulder = worldPos(upper);
        const float upperLength = net::length(worldPos(fore) - shoulder);
        const float lowerLength = net::length(worldPos(hand) - worldPos(fore));
        if (upperLength < 1.0f || lowerLength < 1.0f) {
            return;
        }

        // elbows bend down, back and out
        const float side = right ? 1.0f : -1.0f;
        const net::Vec3 pole = shoulder + net::rotate(pose.body.rot, { side * 25.0f, -30.0f, -60.0f });
        const net::Vec3 elbow = net::solveElbow(shoulder, upperLength, lowerLength, target, pole);

        rotateInWorld(upper, net::rotationBetween(worldPos(fore) - shoulder, elbow - shoulder));
        const net::Vec3 elbowNow = worldPos(fore);
        rotateInWorld(fore, net::rotationBetween(worldPos(hand) - elbowNow, target - elbowNow));
    }
}
