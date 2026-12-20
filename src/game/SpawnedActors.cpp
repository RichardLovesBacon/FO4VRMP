#include "SpawnedActors.h"

#include "game/FormRefs.h"

namespace fo4vrmp
{
    std::optional<net::FormRef> SpawnedActors::refOf(const RE::Actor* actor) const
    {
        const RE::TESFormID formId = actor->GetFormID();
        if ((formId >> 24) != 0xFF) {
            return forms::refOf(formId);
        }
        if (_host) {
            return net::spawnedActorRef(formId);
        }
        const auto it = _localToHost.find(formId);
        return it != _localToHost.end() ? std::optional(net::spawnedActorRef(it->second)) : std::nullopt;
    }

    RE::Actor* SpawnedActors::lookup(const net::FormRef& ref) const
    {
        RE::TESForm* form = nullptr;
        if (!net::isSpawnedActorRef(ref)) {
            form = forms::lookup(ref);
        } else if (_host) {
            form = RE::TESForm::GetFormByID(ref.localId);
        } else if (const auto local = copyOf(ref.localId)) {
            form = RE::TESForm::GetFormByID(local);
        }
        return form ? form->As<RE::Actor>() : nullptr;
    }

    void SpawnedActors::addCopy(const std::uint32_t hostFormId, const RE::TESFormID local)
    {
        removeCopy(hostFormId);
        _hostToLocal[hostFormId] = local;
        _localToHost[local] = hostFormId;
    }

    void SpawnedActors::removeCopy(const std::uint32_t hostFormId)
    {
        const auto it = _hostToLocal.find(hostFormId);
        if (it != _hostToLocal.end()) {
            _localToHost.erase(it->second);
            _hostToLocal.erase(it);
        }
    }

    RE::TESFormID SpawnedActors::copyOf(const std::uint32_t hostFormId) const
    {
        const auto it = _hostToLocal.find(hostFormId);
        return it != _hostToLocal.end() ? it->second : 0;
    }

    bool SpawnedActors::isCopy(const RE::TESFormID local) const
    {
        return _localToHost.contains(local);
    }

    void SpawnedActors::clear()
    {
        _hostToLocal.clear();
        _localToHost.clear();
    }
}
