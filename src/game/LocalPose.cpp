#include "LocalPose.h"

#include "core/game/PlayerNodes.h"
#include "game/Convert.h"
#include "vr/game/VRPlayerNodes.h"

namespace fo4vrmp
{
    std::uint32_t spaceIdOf(const RE::TESObjectCELL* cell)
    {
        if (!cell) {
            return 0;
        }
        if (cell->IsExterior() && cell->worldSpace) {
            return cell->worldSpace->GetFormID();
        }
        return cell->GetFormID();
    }

    std::optional<net::PoseFrame> readLocalPose()
    {
        const auto player = game::getPlayer();
        if (!player || !player->parentCell || !player->loadedData) {
            return std::nullopt;
        }
        const auto nodes = game::getVRPlayerNodes();
        const auto camera = game::getPlayerCamera();
        if (!nodes || !nodes->primaryWandNode || !nodes->secondaryWandNode || !camera || !camera->cameraRoot) {
            return std::nullopt;
        }

        net::PoseFrame f;
        f.spaceId = spaceIdOf(player->parentCell);
        f.body = { convert::toNet(player->data.location), net::quatFromHeading(player->data.angle.z) };
        // the camera root follows the headset; hmdNode is rebuilt each frame from the VR UI's lagging yaw
        f.head = convert::toNet(camera->cameraRoot->world);

        // the primary wand is the weapon hand: the right one, unless the game is in left-handed mode
        const auto primary = convert::toNet(nodes->primaryWandNode->world);
        const auto secondary = convert::toNet(nodes->secondaryWandNode->world);
        const bool leftHanded = RE::VRSettings::IsLeftHandedMode();
        f.rightHand = leftHanded ? secondary : primary;
        f.leftHand = leftHanded ? primary : secondary;
        return f;
    }
}
