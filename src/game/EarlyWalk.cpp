#include "game/EarlyWalk.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_map>

#include "Config.h"

namespace fo4vrmp::early_walk
{
    namespace
    {
        // IAnimationGraphManagerHolder's PreUpdateAnimationGraphManager (CommonLibF4's TESObjectREFRs.h)
        constexpr std::size_t PRE_UPDATE_SLOT = 0x16;
        // a value not given again within this is dropped: its character is no longer driven
        constexpr auto WANT_LIFETIME = std::chrono::seconds(1);

        using PreUpdateFunc = void (*)(const RE::IAnimationGraphManagerHolder*, const RE::BSTSmartPointer<RE::BSAnimationGraphManager>&);

        struct Want
        {
            RE::TESFormID formId = 0;
            float speed = 0.0f;
            float direction = 0.0f;
            std::chrono::steady_clock::time_point at;
        };

        std::mutex g_lock;
        std::unordered_map<const RE::IAnimationGraphManagerHolder*, Want> g_wanted;

        PreUpdateFunc g_original = nullptr;
        bool g_installTried = false;
        std::uintptr_t* g_hookedVtable = nullptr;
        bool g_otherVtableLogged = false;

        std::atomic<std::uint64_t> g_calls{ 0 };
        std::atomic<std::uint64_t> g_given{ 0 };
        std::uint64_t g_nextSummaryMs = 0;

        void preUpdate(const RE::IAnimationGraphManagerHolder* self, const RE::BSTSmartPointer<RE::BSAnimationGraphManager>& manager)
        {
            g_original(self, manager);
            g_calls.fetch_add(1, std::memory_order_relaxed);

            Want wanted;
            {
                std::scoped_lock lock(g_lock);
                if (g_wanted.empty()) {
                    return;
                }
                const auto it = g_wanted.find(self);
                if (it == g_wanted.end()) {
                    return;
                }
                if (std::chrono::steady_clock::now() - it->second.at > WANT_LIFETIME) {
                    g_wanted.erase(it);
                    return;
                }
                wanted = it->second;
            }
            // a character since deleted, its memory now another's: left alone
            if (static_cast<const RE::TESObjectREFR*>(self)->GetFormID() != wanted.formId) {
                return;
            }
            static const RE::BSFixedString SPEED{ "Speed" };
            static const RE::BSFixedString DIRECTION{ "Direction" };
            const auto holder = const_cast<RE::IAnimationGraphManagerHolder*>(self);
            holder->SetGraphVariableFloat(SPEED, wanted.speed);
            holder->SetGraphVariableFloat(DIRECTION, wanted.direction);
            g_given.fetch_add(1, std::memory_order_relaxed);
        }

        bool inGameExe(const std::uintptr_t address)
        {
            const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleA(nullptr));
            const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base); // NOLINT(performance-no-int-to-ptr)
            const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew); // NOLINT(performance-no-int-to-ptr)
            return address >= base && address < base + nt->OptionalHeader.SizeOfImage;
        }

        std::uintptr_t rva(const std::uintptr_t address)
        {
            return address - reinterpret_cast<std::uintptr_t>(GetModuleHandleA(nullptr));
        }

        void install(const RE::IAnimationGraphManagerHolder* holder)
        {
            g_installTried = true;
            const auto vtable = *reinterpret_cast<std::uintptr_t* const*>(holder);
            const auto vtableAddress = reinterpret_cast<std::uintptr_t>(vtable);
            if (!inGameExe(vtableAddress)) {
                logger::warn("EarlyWalk: not hooked: the character's animation vtable ({:X}) isn't in the game's exe", vtableAddress);
                return;
            }
            const auto original = vtable[PRE_UPDATE_SLOT];
            if (!inGameExe(original)) {
                logger::warn("EarlyWalk: not hooked: the vtable's pre-update function ({:X}) isn't in the game's exe (another mod hooked it?)", original);
                return;
            }

            DWORD oldProtect = 0;
            if (!VirtualProtect(&vtable[PRE_UPDATE_SLOT], sizeof(std::uintptr_t), PAGE_READWRITE, &oldProtect)) {
                logger::warn("EarlyWalk: not hooked: the vtable couldn't be made writable ({})", GetLastError());
                return;
            }
            g_original = reinterpret_cast<PreUpdateFunc>(original); // NOLINT(performance-no-int-to-ptr)
            vtable[PRE_UPDATE_SLOT] = reinterpret_cast<std::uintptr_t>(&preUpdate);
            VirtualProtect(&vtable[PRE_UPDATE_SLOT], sizeof(std::uintptr_t), oldProtect, &oldProtect);
            g_hookedVtable = vtable;
            logger::info("EarlyWalk: hooked the characters' animation pre-update (vtable at exe+{:X}, slot 0x{:X}, was exe+{:X})",
                rva(vtableAddress),
                PRE_UPDATE_SLOT,
                rva(original));
        }
    }

    void want(RE::Actor* actor, const float speed, const float direction)
    {
        if (!actor || !g_config.earlyWalkSpeed || actor == RE::PlayerCharacter::GetSingleton()) {
            return;
        }
        const RE::IAnimationGraphManagerHolder* holder = actor;
        if (!g_installTried) {
            install(holder);
        }
        if (!g_hookedVtable) {
            return;
        }
        if (*reinterpret_cast<std::uintptr_t* const*>(holder) != g_hookedVtable) {
            if (!g_otherVtableLogged) {
                g_otherVtableLogged = true;
                logger::info("EarlyWalk: {:08X} is of another kind than the hooked characters: its walk is set only from the frame update", actor->GetFormID());
            }
            return;
        }
        std::scoped_lock lock(g_lock);
        g_wanted[holder] = Want{ .formId = actor->GetFormID(), .speed = speed, .direction = direction, .at = std::chrono::steady_clock::now() };
    }

    void clear()
    {
        std::scoped_lock lock(g_lock);
        g_wanted.clear();
    }

    void update(const std::uint64_t nowMs)
    {
        if (nowMs < g_nextSummaryMs) {
            return;
        }
        g_nextSummaryMs = nowMs + 30000;
        std::size_t driven = 0;
        {
            std::scoped_lock lock(g_lock);
            const auto now = std::chrono::steady_clock::now();
            std::erase_if(g_wanted, [&](const auto& entry) {
                return now - entry.second.at > WANT_LIFETIME;
            });
            driven = g_wanted.size();
        }
        const auto calls = g_calls.exchange(0);
        const auto given = g_given.exchange(0);
        if (g_hookedVtable && (driven || given)) {
            logger::info("EarlyWalk: in the last 30 s, {} character animation updates, {} of them given the walk of {} driven characters first", calls, given, driven);
        }
    }
}
