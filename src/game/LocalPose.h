#pragma once

#include <optional>

#include "net/Protocol.h"

namespace fo4vrmp
{
    // Where a cell is, as a pose's spaceId: the interior cell's form ID, or its worldspace's when outside
    std::uint32_t spaceIdOf(const RE::TESObjectCELL* cell);

    // The player's pose now, from the game: feet and heading, the headset (the camera root), and the controllers.
    // Nothing while the player or the VR nodes aren't there, as at the main menu or during a load.
    std::optional<net::PoseFrame> readLocalPose();
}
