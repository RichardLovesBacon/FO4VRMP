#pragma once

#include <initializer_list>
#include <vector>

namespace fo4vrmp
{
    // Whether the Address Library has each of `ids`, found without the lookup that stops the game on a miss. It reads
    // the whole library: call it once, at game start. That an ID is there doesn't prove the function is the right one.
    std::vector<bool> haveAddressIds(std::initializer_list<std::uint64_t> ids);
}
