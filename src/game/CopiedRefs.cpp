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

        RE::TESObjectREFR* refById(const RE::TESFormID formId)
        {
            const auto form = formId ? RE::TESForm::GetFormByID(formId) : nullptr;
            return form ? form->As<RE::TESObjectREFR>() : nullptr;
        }

        RE::TESFormID baseOf(const RE::TESFormID formId)
        {
            const auto ref = refById(formId);
            const auto base = ref ? ref->GetObjectReference() : nullptr;
            return base ? base->GetFormID() : 0;
        }
    }

    bool CopiedRefs::stillCopy(const RE::TESFormID local) const
    {
        const auto it = _localBase.find(local);
        // a pair from the co-save, whose base wasn't known: taken as it is
        return it == _localBase.end() || it->second == 0 || it->second == baseOf(local);
    }

    std::optional<net::FormRef> CopiedRefs::nameOf(const RE::TESFormID ref) const
    {
        if (!isSpawned(ref)) {
            return forms::refOf(ref);
        }
        if (const auto it = _localToRemote.find(ref); it != _localToRemote.end() && stillCopy(ref)) {
            return net::FormRef{ std::string(net::BUILT_BY_RECEIVER), it->second };
        }
        return net::FormRef{ std::string(net::BUILT_BY_SENDER), ref };
    }

    RE::TESObjectREFR* CopiedRefs::resolve(const net::FormRef& ref) const
    {
        RE::TESFormID local = 0;
        if (ref.plugin == net::BUILT_BY_SENDER) {
            const auto it = _remoteToLocal.find(ref.localId);
            local = it != _remoteToLocal.end() && stillCopy(it->second) ? it->second : 0;
        } else if (ref.plugin == net::BUILT_BY_RECEIVER) {
            local = isSpawned(ref.localId) ? ref.localId : 0;
        } else {
            return forms::lookupLoadedRef(ref);
        }
        return refById(local);
    }

    bool CopiedRefs::hasCopyOf(const net::FormRef& ref) const
    {
        return ref.plugin == net::BUILT_BY_SENDER && _remoteToLocal.contains(ref.localId);
    }

    void CopiedRefs::add(const std::uint32_t remoteId, const RE::TESFormID localId)
    {
        // either side may have been a pair before: those pairs go
        if (const auto it = _remoteToLocal.find(remoteId); it != _remoteToLocal.end()) {
            _localToRemote.erase(it->second);
            _localBase.erase(it->second);
        }
        if (const auto it = _localToRemote.find(localId); it != _localToRemote.end()) {
            _remoteToLocal.erase(it->second);
        }
        _remoteToLocal[remoteId] = localId;
        _localToRemote[localId] = remoteId;
        _localBase[localId] = baseOf(localId);
    }

    void CopiedRefs::forget(const RE::TESFormID localId)
    {
        if (const auto it = _localToRemote.find(localId); it != _localToRemote.end()) {
            _remoteToLocal.erase(it->second);
            _localToRemote.erase(it);
        }
        _localBase.erase(localId);
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> CopiedRefs::all() const
    {
        return { _remoteToLocal.begin(), _remoteToLocal.end() };
    }

    void CopiedRefs::clear()
    {
        _remoteToLocal.clear();
        _localToRemote.clear();
        _localBase.clear();
    }
}
