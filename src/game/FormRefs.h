#pragma once

#include <optional>
#include <string>

#include "net/Protocol.h"

// Naming forms so both games agree: the plugin that made the form and its form ID within that plugin
// (net::FormRef). The top byte of a form ID is its plugin's load-order index, or 0xFE for a light plugin (.esl), which
// Fallout 4 VR loads with FalloutVRESL: then the next 12 bits are the plugin's light index.
namespace fo4vrmp::forms
{
    // The form's shared name; none for one the game made as it ran (form IDs FFxxxxxx), which the other game doesn't have
    std::optional<net::FormRef> refOf(RE::TESFormID formId);

    // The form named so in this game, or null
    RE::TESForm* lookup(const net::FormRef& ref);

    // The reference named so in this game while it is loaded (has 3D), or null
    RE::TESObjectREFR* lookupLoadedRef(const net::FormRef& ref);

    // "Fallout4.esm:01A4F2", for the log
    std::string describe(const net::FormRef& ref);
}
