#include "FormRefs.h"

#include <format>

namespace fo4vrmp::forms
{
    std::optional<net::FormRef> refOf(const RE::TESFormID formId)
    {
        const auto index = static_cast<std::uint8_t>(formId >> 24);
        if (formId == 0 || index == 0xFF) {
            return std::nullopt;
        }
        const auto dataHandler = RE::TESDataHandler::GetSingleton();
        const auto file = dataHandler ? dataHandler->LookupLoadedModByIndex(index) : nullptr;
        if (!file) {
            return std::nullopt;
        }
        return net::FormRef{ std::string(file->GetFilename()), formId & 0x00FFFFFF };
    }

    RE::TESForm* lookup(const net::FormRef& ref)
    {
        const auto dataHandler = RE::TESDataHandler::GetSingleton();
        return dataHandler ? dataHandler->LookupForm(ref.localId, ref.plugin) : nullptr;
    }

    RE::TESObjectREFR* lookupLoadedRef(const net::FormRef& ref)
    {
        const auto form = lookup(ref);
        const auto object = form ? form->As<RE::TESObjectREFR>() : nullptr;
        return object && object->Get3D() ? object : nullptr;
    }

    std::string describe(const net::FormRef& ref)
    {
        return std::format("{}:{:06X}", ref.plugin, ref.localId);
    }
}
