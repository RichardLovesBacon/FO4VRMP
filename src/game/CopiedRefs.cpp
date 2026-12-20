#include "CopiedRefs.h"

#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        bool isSpawned(const RE::TESFormID formId)
        {
            return (formId >> 24) == 0xFF;
        }
    }

    std::optional<net::FormRef> CopiedRefs::nameOf(const RE::TESFormID ref) const
    {
        if (!isSpawned(ref)) {
            return forms::refOf(ref);
        }
        if (const auto it = _localToRemote.find(ref); it != _localToRemote.end()) {
            return net::FormRef{ std::string(net::BUILT_BY_RECEIVER), it->second };
        }
        return net::FormRef{ std::string(net::BUILT_BY_SENDER), ref };
    }

    RE::TESObjectREFR* CopiedRefs::resolve(const net::FormRef& ref) const
    {
        RE::TESFormID local = 0;
        if (ref.plugin == net::BUILT_BY_SENDER) {
            const auto it = _remoteToLocal.find(ref.localId);
            local = it != _remoteToLocal.end() ? it->second : 0;
        } else if (ref.plugin == net::BUILT_BY_RECEIVER) {
            local = isSpawned(ref.localId) ? ref.localId : 0;
        } else {
            return forms::lookupLoadedRef(ref);
        }
        const auto form = local ? RE::TESForm::GetFormByID(local) : nullptr;
        return form ? form->As<RE::TESObjectREFR>() : nullptr;
    }

    bool CopiedRefs::hasCopyOf(const net::FormRef& ref) const
    {
        return ref.plugin == net::BUILT_BY_SENDER && _remoteToLocal.contains(ref.localId);
    }

    void CopiedRefs::add(const std::uint32_t remoteId, const RE::TESFormID localId)
    {
        _remoteToLocal[remoteId] = localId;
        _localToRemote[localId] = remoteId;
    }

    void CopiedRefs::forget(const RE::TESFormID localId)
    {
        if (const auto it = _localToRemote.find(localId); it != _localToRemote.end()) {
            _remoteToLocal.erase(it->second);
            _localToRemote.erase(it);
        }
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> CopiedRefs::all() const
    {
        return { _remoteToLocal.begin(), _remoteToLocal.end() };
    }

    void CopiedRefs::clear()
    {
        _remoteToLocal.clear();
        _localToRemote.clear();
    }
}
