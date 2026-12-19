#include "net/PoseBuffer.h"

#include <algorithm>

namespace fo4vrmp::net
{
    std::int64_t PoseBuffer::unwrap(std::uint32_t senderTimeMs)
    {
        if (!_hasTime) {
            _hasTime = true;
            _lastRawTimeMs = senderTimeMs;
            _lastUnwrappedMs = senderTimeMs;
            return _lastUnwrappedMs;
        }
        // the signed distance from the last time, which steps across the 32-bit wrap either way
        const auto delta = static_cast<std::int32_t>(senderTimeMs - _lastRawTimeMs);
        const std::int64_t unwrapped = _lastUnwrappedMs + delta;
        if (delta > 0) {
            _lastRawTimeMs = senderTimeMs;
            _lastUnwrappedMs = unwrapped;
        }
        return unwrapped;
    }

    void PoseBuffer::push(const PoseFrame& frame, std::uint64_t localNowMs)
    {
        const std::int64_t senderTime = unwrap(frame.senderTimeMs);

        if (!_frames.empty() && senderTime < _frames.front().senderTimeMs) {
            return;
        }
        if (std::ranges::any_of(_frames, [&](const Entry& e) {
                return e.frame.seq == frame.seq;
            })) {
            return;
        }

        const auto pos = std::ranges::upper_bound(_frames, senderTime, {}, &Entry::senderTimeMs);
        _frames.insert(pos, { senderTime, frame });
        while (_frames.size() > std::max<std::size_t>(_settings.capacity, 2)) {
            _frames.pop_front();
        }

        const std::int64_t offset = static_cast<std::int64_t>(localNowMs) - senderTime;
        _clockOffsetMs = _clockOffsetMs ? std::min(*_clockOffsetMs, offset) : offset;
        _lastReceiveMs = std::max(_lastReceiveMs, localNowMs);
    }

    std::optional<PoseFrame> PoseBuffer::sample(std::uint64_t localNowMs) const
    {
        if (_frames.empty() || !_clockOffsetMs || localNowMs > _lastReceiveMs + _settings.staleMs) {
            return std::nullopt;
        }

        const std::int64_t target = static_cast<std::int64_t>(localNowMs) - *_clockOffsetMs - _settings.delayMs;

        if (target <= _frames.front().senderTimeMs) {
            return _frames.front().frame;
        }
        if (target >= _frames.back().senderTimeMs) {
            return _frames.back().frame;
        }

        const auto next = std::ranges::upper_bound(_frames, target, {}, &Entry::senderTimeMs);
        const auto prev = std::prev(next);
        const Entry& a = *prev;
        const Entry& b = *next;

        const float t = static_cast<float>(target - a.senderTimeMs) / static_cast<float>(b.senderTimeMs - a.senderTimeMs);
        if (a.frame.spaceId != b.frame.spaceId) {
            return t < 0.5f ? a.frame : b.frame;
        }

        PoseFrame out = b.frame;
        out.body = lerp(a.frame.body, b.frame.body, t);
        out.head = lerp(a.frame.head, b.frame.head, t);
        out.leftHand = lerp(a.frame.leftHand, b.frame.leftHand, t);
        out.rightHand = lerp(a.frame.rightHand, b.frame.rightHand, t);
        return out;
    }

    void PoseBuffer::clear()
    {
        _frames.clear();
        _hasTime = false;
        _clockOffsetMs.reset();
        _lastReceiveMs = 0;
    }
}
