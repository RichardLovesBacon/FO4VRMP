#pragma once

// Smooths a remote player's movement: network frames arrive ~30 times a second, late and out of order, and the game
// draws at 90. The buffer plays them back a fixed delay behind the newest, interpolating between the two frames around
// the moment shown. Plain std, unit-tested on any machine.

#include <cstdint>
#include <deque>
#include <optional>

#include "net/Protocol.h"

namespace fo4vrmp::net
{
    class PoseBuffer
    {
    public:
        struct Settings
        {
            // how far behind the sender the playback runs: the room for a late or lost frame
            std::uint32_t delayMs = 100;
            // with no frame for this long, the remote player is gone and sample() gives nothing
            std::uint32_t staleMs = 2000;
            // the most frames kept, oldest dropped first: a few seconds at 30 a second
            std::size_t capacity = 64;
        };

        PoseBuffer() = default;

        explicit PoseBuffer(Settings settings)
            : _settings(settings)
        {}

        // Adds a frame received at `localNowMs` (this machine's clock). A frame older than every kept one, or one
        // with a seq already kept, is dropped.
        void push(const PoseFrame& frame, std::uint64_t localNowMs);

        // The pose to show at `localNowMs`: the frames interpolated at the delay behind the sender, the oldest kept
        // one before them, the newest after them, and nothing while empty or stale. Across a change of spaceId it
        // snaps instead of interpolating, as the two positions are in different places.
        std::optional<PoseFrame> sample(std::uint64_t localNowMs) const;

        void clear();

        std::size_t size() const
        {
            return _frames.size();
        }

    private:
        struct Entry
        {
            std::int64_t senderTimeMs; // unwrapped
            PoseFrame frame;
        };

        std::int64_t unwrap(std::uint32_t senderTimeMs);

        Settings _settings;
        std::deque<Entry> _frames; // sorted by senderTimeMs
        bool _hasTime = false;
        std::uint32_t _lastRawTimeMs = 0;
        std::int64_t _lastUnwrappedMs = 0;
        // the smallest (local receive time - sender time) seen: the clock offset plus the shortest trip, so playback
        // follows the fastest frames and never waits on a slow one
        std::optional<std::int64_t> _clockOffsetMs;
        std::uint64_t _lastReceiveMs = 0;
    };
}
