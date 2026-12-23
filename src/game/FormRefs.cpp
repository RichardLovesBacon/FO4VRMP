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
        if (!dataHandler) {
            return std::nullopt;
        }
        // a light plugin's (.esl, loaded with FalloutVRESL): 0xFE, the plugin's light index, then 12 bits of its own
        if (index == 0xFE) {
            const auto light = dataHandler->LookupLoadedLightModByIndex(static_cast<std::uint16_t>((formId >> 12) & 0xFFF));
            if (!light) {
                return std::nullopt;
            }
            return net::FormRef{ std::string(light->GetFilename()), formId & 0x00000FFF };
        }
        const auto file = dataHandler->LookupLoadedModByIndex(index);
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
