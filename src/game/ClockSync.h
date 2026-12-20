#pragma once

#include <optional>

#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Keeps the joining game's time of day and weather with the host's: the host sends its game hour and weather
     * every few seconds, and the joining game sets its hour when it is more than a few game minutes off, and its
     * weather when the host's changes.
     * Game thread only.
     */
    class ClockSync
    {
    public:
        void updateHost(net::Session& session, std::uint64_t nowMs);
        void applyRemote(const net::WorldClock& clock);
        // Forget what was set, as on a new link or a load
        void clear();

    private:
        std::uint64_t _nextSendMs = 0;
        std::optional<net::FormRef> _appliedWeather;
        bool _firstApplied = false;
    };
}
