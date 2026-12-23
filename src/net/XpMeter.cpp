#include "XpMeter.h"

#include <algorithm>
#include <cmath>

namespace fo4vrmp::net
{
    void XpMeter::onKill(const std::uint64_t nowMs)
    {
        // the rises just before it are its own
        for (const auto& rise : _recent) {
            if (rise.atMs + _settings.beforeMs >= nowMs) {
                _gained += rise.amount;
            }
        }
        _recent.clear();
        _windowEndMs = nowMs + _settings.afterMs;
    }

    void XpMeter::applyingRemote(const std::uint32_t amount, const std::uint64_t nowMs)
    {
        _pending += static_cast<float>(amount);
        _pendingUntilMs = nowMs + _settings.pendingMs;
    }

    std::optional<std::uint32_t> XpMeter::sample(const std::uint64_t nowMs, const float xp)
    {
        if (_pending > 0.0f && nowMs >= _pendingUntilMs) {
            _pending = 0.0f; // it never showed
        }

        if (_last) {
            float rise = xp - *_last;
            if (rise > 0.0f) {
                const float credit = std::min(_pending, rise);
                _pending -= credit;
                rise -= credit;
            }
            if (rise > 0.0f) {
                if (_windowEndMs != 0) {
                    _gained += rise;
                } else {
                    _recent.push_back({ nowMs, rise });
                }
            }
        }
        _last = xp;
        while (!_recent.empty() && _recent.front().atMs + _settings.beforeMs < nowMs) {
            _recent.pop_front();
        }

        if (_windowEndMs == 0 || nowMs < _windowEndMs) {
            return std::nullopt;
        }
        _windowEndMs = 0;
        const auto points = static_cast<std::uint32_t>(std::lround(std::max(0.0f, _gained)));
        _gained = 0.0f;
        if (points == 0) {
            return std::nullopt;
        }
        return points;
    }

    void XpMeter::clear()
    {
        _last.reset();
        _recent.clear();
        _windowEndMs = 0;
        _gained = 0.0f;
        _pending = 0.0f;
        _pendingUntilMs = 0;
    }
}
