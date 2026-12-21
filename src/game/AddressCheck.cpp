#include "AddressCheck.h"

#include <execution>

#include <REL/Offset2ID.h>

namespace fo4vrmp
{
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
}
