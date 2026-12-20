#include "ClockSync.h"

#include <cmath>
#include <format>

#include "core/game/Console.h"
#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr std::uint64_t SEND_INTERVAL_MS = 5000;
        // Fallout4.esm's GameHour global
        constexpr RE::TESFormID GAME_HOUR_FORM_ID = 0x00000038;
        // off by more than this, in game hours (about six game minutes), the joining game's clock is set
        constexpr float MAX_HOUR_DRIFT = 0.1f;

        RE::TESGlobal* gameHour()
        {
            const auto form = RE::TESForm::GetFormByID(GAME_HOUR_FORM_ID);
            return form ? form->As<RE::TESGlobal>() : nullptr;
        }

        RE::TESWeather* currentWeather()
        {
            const auto sky = RE::Sky::GetSingleton();
            return sky ? sky->currentWeather : nullptr;
        }
    }

    void ClockSync::updateHost(net::Session& session, const std::uint64_t nowMs)
    {
        if (nowMs < _nextSendMs) {
            return;
        }
        _nextSendMs = nowMs + SEND_INTERVAL_MS;
        const auto hour = gameHour();
        if (!hour) {
            return;
        }
        net::WorldClock clock{ std::clamp(hour->GetValue(), 0.0f, 24.0f), std::nullopt };
        if (const auto weather = currentWeather()) {
            clock.weather = forms::refOf(weather->GetFormID());
        }
        session.sendWorldClock(clock);
    }

    void ClockSync::applyRemote(const net::WorldClock& clock)
    {
        if (const auto hour = gameHour()) {
            float drift = std::abs(hour->GetValue() - clock.gameHour);
            drift = std::min(drift, 24.0f - drift); // 23:55 and 00:05 are close
            if (drift > MAX_HOUR_DRIFT) {
                if (!_firstApplied || drift > 1.0f) {
                    logger::info("ClockSync: the host's time is {:.2f}, this game's {:.2f}: set to the host's", clock.gameHour, hour->GetValue());
                }
                game::console::executeCommand(std::format("set GameHour to {:.3f}", clock.gameHour));
            }
            _firstApplied = true;
        }

        if (clock.weather && clock.weather != _appliedWeather) {
            const auto form = forms::lookup(*clock.weather);
            const auto weather = form ? form->As<RE::TESWeather>() : nullptr;
            if (weather && weather != currentWeather()) {
                logger::info("ClockSync: the host's weather is {}: set here", forms::describe(*clock.weather));
                game::console::executeCommand(std::format("sw {:08X}", weather->GetFormID()));
            }
            _appliedWeather = clock.weather;
        }
    }

    void ClockSync::clear()
    {
        _nextSendMs = 0;
        _appliedWeather.reset();
        _firstApplied = false;
    }
}
