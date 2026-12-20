#pragma once

#include <optional>
#include <unordered_map>
#include <vector>

#include "net/Protocol.h"

namespace fo4vrmp
{
    /**
     * Which of this game's references copy the other game's: things the other player built or dropped, which each
     * game has only as its own new reference (form IDs FFxxxxxx). Kept in the save (the co-save), so a load still
     * knows them. A reference is named to the other game as net::BUILT_BY_SENDER (one of this game's own) or
     * net::BUILT_BY_RECEIVER (a copy of one of theirs), and by plugin when it came with one.
     * Game thread only.
     */
    class CopiedRefs
    {
    public:
        static CopiedRefs& get()
        {
            static CopiedRefs instance;
            return instance;
        }

        // The shared name of this game's reference `ref`, or none for one the other game can't know
        std::optional<net::FormRef> nameOf(RE::TESFormID ref) const;
        // This game's reference the other game named so, or null
        RE::TESObjectREFR* resolve(const net::FormRef& ref) const;
        // Whether the other game's reference of this name already has a copy here
        bool hasCopyOf(const net::FormRef& ref) const;

        void add(std::uint32_t remoteId, RE::TESFormID localId);
        void forget(RE::TESFormID localId);

        // As pairs of the other game's form ID and this game's
        std::vector<std::pair<std::uint32_t, std::uint32_t>> all() const;
        void clear();

    private:
        std::unordered_map<std::uint32_t, RE::TESFormID> _remoteToLocal;
        std::unordered_map<RE::TESFormID, std::uint32_t> _localToRemote;
    };
}
