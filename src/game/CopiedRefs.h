#pragma once

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "net/Protocol.h"

namespace fo4vrmp
{
    /**
     * Which of this game's references copy another game's: things the other players built or dropped, which each game
     * has only as its own new reference (form IDs FFxxxxxx). Kept in the save (the co-save), so a load still knows them.
     * A reference a player's game made is named, in every game, by that player and its form ID there (net::madeBy):
     * this game names its own by this player's name, and its copies as their originals. Things that came with a
     * plugin are named by plugin.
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

        // This player's name, which names what this game makes; set when the link starts
        void setSelf(std::string name)
        {
            _self = std::move(name);
        }

        const std::string& self() const
        {
            return _self;
        }

        // The shared name of this game's reference `ref`, or none for one the other games can't know
        std::optional<net::FormRef> nameOf(RE::TESFormID ref) const;
        // This game's reference the other games named so, or null
        RE::TESObjectREFR* resolve(const net::FormRef& ref) const;
        // Whether the reference of this name, another player's, already has a copy here
        bool hasCopyOf(const net::FormRef& ref) const;
        // Whether `ref` names something another player's game made
        bool isOthers(const net::FormRef& ref) const;

        // `localId` is this game's copy of `original`, another player's
        void add(const net::FormRef& original, RE::TESFormID localId);
        void forget(RE::TESFormID localId);

        // As pairs of the original's name and this game's form ID
        std::vector<std::pair<net::FormRef, RE::TESFormID>> all() const;
        void clear();

    private:
        // Whether this game's reference `local` is still the copy it was when added: a form ID of one that went may be
        // given to a new reference, of another item, which isn't the copy
        bool stillCopy(RE::TESFormID local) const;

        std::string _self;
        std::map<std::pair<std::string, std::uint32_t>, RE::TESFormID> _originalToLocal; // by maker and their form ID
        std::unordered_map<RE::TESFormID, net::FormRef> _localToOriginal;
        std::unordered_map<RE::TESFormID, RE::TESFormID> _localBase; // the base each copy had when added
    };
}
