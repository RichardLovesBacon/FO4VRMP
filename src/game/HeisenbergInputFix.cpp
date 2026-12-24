#include "game/HeisenbergInputFix.h"

#include <Windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace fo4vrmp::heisenberg_input_fix
{
    namespace
    {
        constexpr const char* HEISENBERG_DLL = "Heisenberg_F4VR.dll";

        // mov r64,[r64+128h] ; mov eax,[r64+138h] ; lea r8,[r64+rax*4] ; cmp r64,r8 ; je short
        // (std::nullopt: any byte, the registers the compiler picked)
        constexpr std::array<std::optional<std::uint8_t>, 21> PATTERN = {
            0x48,
            0x8B,
            std::nullopt,
            0x28,
            0x01,
            0x00,
            0x00, // mov rdx/rcx, [rcx/rdx+128h]
            0x8B,
            std::nullopt,
            0x38,
            0x01,
            0x00,
            0x00, // mov eax, [rcx/rdx+138h]
            0x4C,
            0x8D,
            0x04,
            std::nullopt, // lea r8, [rdx/rcx+rax*4]
            0x49,
            0x3B,
            std::nullopt, // cmp rdx/rcx, r8
            0x74, // je (the loop is skipped)
        };
        constexpr std::uint8_t JMP_SHORT = 0xEB;

        bool matches(const std::uint8_t* at)
        {
            for (std::size_t i = 0; i < PATTERN.size(); ++i) {
                if (PATTERN[i] && at[i] != *PATTERN[i]) {
                    return false;
                }
            }
            return true;
        }

        // The DLL's code section, from its PE headers
        std::optional<std::pair<std::uint8_t*, std::size_t>> codeOf(HMODULE module)
        {
            const auto base = reinterpret_cast<std::uint8_t*>(module);
            const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
                return std::nullopt;
            }
            const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) {
                return std::nullopt;
            }
            const auto* section = IMAGE_FIRST_SECTION(nt);
            for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
                if (std::memcmp(section->Name, ".text", 5) == 0) {
                    return std::pair{ base + section->VirtualAddress, static_cast<std::size_t>(section->Misc.VirtualSize) };
                }
            }
            return std::nullopt;
        }
    }

    void apply()
    {
        const auto module = GetModuleHandleA(HEISENBERG_DLL);
        if (!module) {
            return;
        }
        const auto code = codeOf(module);
        if (!code) {
            logger::warn("HeisenbergInputFix: Heisenberg's code section wasn't found: left alone");
            return;
        }
        const auto [start, size] = *code;
        std::vector<std::uint8_t*> sites;
        for (std::size_t i = 0; i + PATTERN.size() <= size; ++i) {
            if (matches(start + i)) {
                sites.push_back(start + i + PATTERN.size() - 1);
            }
        }
        // 0.8.6 has three (the check inlined in three places); another count is another build, left alone
        if (sites.empty() || sites.size() > 8) {
            logger::info("HeisenbergInputFix: Heisenberg's input context check wasn't found ({} matches): left alone", sites.size());
            return;
        }
        int patched = 0;
        for (const auto site : sites) {
            DWORD old = 0;
            if (!VirtualProtect(site, 1, PAGE_EXECUTE_READWRITE, &old)) {
                continue;
            }
            *site = JMP_SHORT;
            VirtualProtect(site, 1, old, &old);
            ++patched;
        }
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        logger::info(
            "HeisenbergInputFix: Heisenberg's input context check, which reads the ControlMap at flat Fallout 4's offsets, is skipped at {} of {} places "
            "(it crashed a game where VR's text-entry or ignore-keyboard flag was set)",
            patched,
            sites.size());
    }
}
