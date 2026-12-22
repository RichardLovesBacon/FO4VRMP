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

        std::pair<std::string, std::uint32_t> keyOf(const net::FormRef& ref)
        {
            return { std::string(net::makerOf(ref).value_or("")), ref.localId };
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
        if (const auto it = _localToOriginal.find(ref); it != _localToOriginal.end() && stillCopy(ref)) {
            return it->second;
        }
        if (_self.empty()) {
            return std::nullopt;
        }
        return net::madeBy(_self, ref);
    }

    RE::TESObjectREFR* CopiedRefs::resolve(const net::FormRef& ref) const
    {
        const auto maker = net::makerOf(ref);
        if (!maker) {
            return forms::lookupLoadedRef(ref);
        }
        RE::TESFormID local = 0;
        if (*maker == _self) {
            local = isSpawned(ref.localId) ? ref.localId : 0;
        } else {
            const auto it = _originalToLocal.find(keyOf(ref));
            local = it != _originalToLocal.end() && stillCopy(it->second) ? it->second : 0;
        }
        return refById(local);
    }

    bool CopiedRefs::hasCopyOf(const net::FormRef& ref) const
    {
        return isOthers(ref) && _originalToLocal.contains(keyOf(ref));
    }

    bool CopiedRefs::isOthers(const net::FormRef& ref) const
    {
        const auto maker = net::makerOf(ref);
        return maker && *maker != _self;
    }

    void CopiedRefs::add(const net::FormRef& original, const RE::TESFormID localId)
    {
        // either side may have been a pair before: those pairs go
        const auto key = keyOf(original);
        if (const auto it = _originalToLocal.find(key); it != _originalToLocal.end()) {
            _localToOriginal.erase(it->second);
            _localBase.erase(it->second);
        }
        if (const auto it = _localToOriginal.find(localId); it != _localToOriginal.end()) {
            _originalToLocal.erase(keyOf(it->second));
        }
        _originalToLocal[key] = localId;
        _localToOriginal[localId] = original;
        _localBase[localId] = baseOf(localId);
    }

    void CopiedRefs::forget(const RE::TESFormID localId)
    {
        if (const auto it = _localToOriginal.find(localId); it != _localToOriginal.end()) {
            _originalToLocal.erase(keyOf(it->second));
            _localToOriginal.erase(it);
        }
        _localBase.erase(localId);
    }

    std::vector<std::pair<net::FormRef, RE::TESFormID>> CopiedRefs::all() const
    {
        std::vector<std::pair<net::FormRef, RE::TESFormID>> pairs;
        for (const auto& [local, original] : _localToOriginal) {
            pairs.emplace_back(original, local);
        }
        return pairs;
    }

    void CopiedRefs::clear()
    {
        _originalToLocal.clear();
        _localToOriginal.clear();
        _localBase.clear();
    }
}
