#include "game/ShotSounds.h"

#include <chrono>
#include <mutex>
#include <vector>

#include "Config.h"
#include "core/game/GameUtils.h"

namespace fo4vrmp::shot_sounds
{
    namespace
    {
        struct Playing
        {
            std::int32_t instance = 0;
            std::uint64_t stopAtMs = 0;
        };

        std::mutex g_lock;
        std::vector<Playing> g_playing; // under g_lock: the Papyrus thread adds, the game thread stops
        int g_noInstance = 0;

        std::uint64_t nowMs()
        {
            using namespace std::chrono;
            return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        // Takes Sound.Play's return, the playback instance, and keeps it with when to stop it
        class PlayCallback : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit PlayCallback(const std::uint64_t stopAtMs)
                : _stopAtMs(stopAtMs)
            {}

            void CallQueued() override
            {}

            void CallCanceled() override
            {}

            void StartMultiDispatch() override
            {}

            void EndMultiDispatch() override
            {}

            void operator()(RE::BSScript::Variable result) override
            {
                std::scoped_lock guard{ g_lock };
                if (!result.is<std::int32_t>()) {
                    ++g_noInstance;
                    return;
                }
                const auto instance = RE::BSScript::get<std::int32_t>(result);
                if (instance > 0 && g_playing.size() < 256) {
                    g_playing.push_back({ instance, _stopAtMs });
                }
            }

        private:
            std::uint64_t _stopAtMs;
        };
    }

    void play(RE::BGSSoundDescriptorForm* sound, RE::TESObjectREFR* source, const std::uint64_t stopAfterMs)
    {
        const auto gameVM = RE::GameVM::GetSingleton();
        const auto vm = gameVM ? gameVM->GetVM() : nullptr;
        if (!vm || !sound || !source) {
            return;
        }
        if (!g_config.stopShotSounds) {
            // played as before, not stopped: an automatic's loop then keeps going
            game::callPapyrusMethod(sound, "Play", source);
            return;
        }
        RE::BSScript::Variable self;
        RE::BSScript::PackVariable(self, sound);
        if (!self.is<RE::BSScript::Object>()) {
            return;
        }
        RE::BSScrapArray<RE::BSScript::Variable> args;
        RE::BSScript::PackVariable(args.emplace_back(), source);
        const RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new PlayCallback(nowMs() + stopAfterMs) };
        vm->DispatchMethodCallPacked(RE::BSScript::get<RE::BSScript::Object>(self), "Play", callback, std::move(args));
    }

    void update()
    {
        const auto now = nowMs();
        std::vector<std::int32_t> due;
        {
            std::scoped_lock guard{ g_lock };
            std::erase_if(g_playing, [&](const Playing& playing) {
                if (now < playing.stopAtMs) {
                    return false;
                }
                due.push_back(playing.instance);
                return true;
            });
            if (g_noInstance) {
                logger::warn("ShotSounds: {} shot sounds gave no playback instance back, so they can't be stopped", g_noInstance);
                g_noInstance = 0;
            }
        }
        for (const auto instance : due) {
            game::callPapyrusGlobalFunction("Sound", "StopInstance", instance);
        }
    }
}
