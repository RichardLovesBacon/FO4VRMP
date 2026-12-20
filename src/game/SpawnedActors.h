#pragma once

#include <optional>
#include <unordered_map>

#include "net/Protocol.h"

namespace fo4vrmp
{
    /**
     * Names for the actors a game makes as it runs (form IDs FFxxxxxx), which the other game doesn't have. The host
     * names its own by their form ID (net::spawnedActorRef); the joining game makes a copy of each and maps the
     * host's name to it. Actors placed by a plugin are named by forms::refOf instead.
     * Game thread only.
     */
    class SpawnedActors
    {
    public:
        static SpawnedActors& get()
        {
            static SpawnedActors instance;
            return instance;
        }

        // The host names its own spawned actors; the joining game knows only its copies
        void setHost(bool host)
        {
            _host = host;
        }

        bool isHost() const
        {
            return _host;
        }

        // The shared name of `actor`: its plugin and form ID when placed by a plugin, else its spawned name, or none
        // for one the joining game spawned itself
        std::optional<net::FormRef> refOf(const RE::Actor* actor) const;

        // The actor `ref` names in this game, loaded or not; null when there is none
        RE::Actor* lookup(const net::FormRef& ref) const;

        // The joining game made `local` as its copy of the host's `hostFormId`
        void addCopy(std::uint32_t hostFormId, RE::TESFormID local);
        void removeCopy(std::uint32_t hostFormId);
        // The copy of the host's actor, or 0
        RE::TESFormID copyOf(std::uint32_t hostFormId) const;
        bool isCopy(RE::TESFormID local) const;

        const std::unordered_map<std::uint32_t, RE::TESFormID>& copies() const
        {
            return _hostToLocal;
        }

        void clear();

    private:
        bool _host = false;
        std::unordered_map<std::uint32_t, RE::TESFormID> _hostToLocal;
        std::unordered_map<RE::TESFormID, std::uint32_t> _localToHost;
    };
}
