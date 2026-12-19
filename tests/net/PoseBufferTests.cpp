#include "TestHelpers.h"
#include "net/PoseBuffer.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

// In these tests the sender's clock is 1000 ms behind ours and frames take no time to arrive, so the playback shows
// the sender's time (now - 1000 - delay). The body's x is the sender's time in ms, to read the moment shown.

namespace
{
    constexpr std::uint64_t OFFSET = 1000;

    PoseBuffer::Settings settings()
    {
        return { .delayMs = 100, .staleMs = 2000, .capacity = 64 };
    }

    void pushAt(PoseBuffer& buffer, std::uint32_t seq, std::uint32_t senderMs, std::uint32_t spaceId = 7)
    {
        buffer.push(poseAt(seq, senderMs, static_cast<float>(senderMs), spaceId), senderMs + OFFSET);
    }

    float shownX(const PoseBuffer& buffer, std::uint64_t localMs)
    {
        const auto pose = buffer.sample(localMs);
        REQUIRE(pose);
        return pose->body.pos.x;
    }
}

TEST_CASE("PoseBuffer: empty gives nothing")
{
    const PoseBuffer buffer(settings());
    REQUIRE_FALSE(buffer.sample(5000));
}

TEST_CASE("PoseBuffer: plays back the delay behind, interpolating between frames")
{
    PoseBuffer buffer(settings());
    for (std::uint32_t i = 0; i <= 10; ++i) {
        pushAt(buffer, i, i * 33);
    }
    // now = sender 330 -> shows sender 230, between the frames at 198 and 231
    REQUIRE_THAT(shownX(buffer, 330 + OFFSET), WithinAbs(230.0, 1e-3));
    REQUIRE_THAT(shownX(buffer, 250 + OFFSET), WithinAbs(150.0, 1e-3));
    // the hands move with the body
    REQUIRE_THAT(buffer.sample(250 + OFFSET)->rightHand.pos.x, WithinAbs(170.0, 1e-3));
}

TEST_CASE("PoseBuffer: before the oldest frame holds it, after the newest holds that")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 1000);
    pushAt(buffer, 1, 1033);
    REQUIRE(shownX(buffer, 900 + OFFSET) == 1000.0f);
    REQUIRE(shownX(buffer, 1500 + OFFSET) == 1033.0f);
}

TEST_CASE("PoseBuffer: frames that arrive out of order are put in order")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0);
    pushAt(buffer, 2, 66);
    pushAt(buffer, 1, 33);
    pushAt(buffer, 3, 99);
    REQUIRE(buffer.size() == 4);
    REQUIRE_THAT(shownX(buffer, 150 + OFFSET), WithinAbs(50.0, 1e-3));
}

TEST_CASE("PoseBuffer: a duplicate or a frame older than all kept is dropped")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 5, 500);
    pushAt(buffer, 6, 533);
    pushAt(buffer, 6, 533);
    pushAt(buffer, 4, 467);
    REQUIRE(buffer.size() == 2);
}

TEST_CASE("PoseBuffer: a lost frame is bridged by its neighbours")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0);
    pushAt(buffer, 1, 33);
    // 2 (66) and 3 (99) lost
    pushAt(buffer, 4, 132);
    REQUIRE_THAT(shownX(buffer, 200 + OFFSET), WithinAbs(100.0, 1e-3));
}

TEST_CASE("PoseBuffer: a late frame doesn't drag playback back: the fastest trip sets the clock")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0);
    pushAt(buffer, 1, 33);
    // frame 2 arrives 80 ms late
    buffer.push(poseAt(2, 66, 66.0f), 66 + OFFSET + 80);
    pushAt(buffer, 3, 99);
    REQUIRE_THAT(shownX(buffer, 150 + OFFSET), WithinAbs(50.0, 1e-3));
}

TEST_CASE("PoseBuffer: with no frame for the stale time, the player is gone")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0);
    REQUIRE(buffer.sample(0 + OFFSET + 2000));
    REQUIRE_FALSE(buffer.sample(0 + OFFSET + 2001));
}

TEST_CASE("PoseBuffer: keeps at most its capacity, dropping the oldest")
{
    PoseBuffer buffer({ .delayMs = 100, .staleMs = 2000, .capacity = 8 });
    for (std::uint32_t i = 0; i < 20; ++i) {
        pushAt(buffer, i, i * 33);
    }
    REQUIRE(buffer.size() == 8);
    REQUIRE(shownX(buffer, 0 + OFFSET) == 12.0f * 33.0f);
}

TEST_CASE("PoseBuffer: the sender's 32-bit clock wrapping doesn't break playback")
{
    PoseBuffer buffer(settings());
    const std::uint32_t start = 0xFFFFFFFFu - 40;
    for (std::uint32_t i = 0; i < 6; ++i) {
        const std::uint32_t t = start + i * 33; // wraps past zero after the second frame
        buffer.push(poseAt(i, t, static_cast<float>(i)), 10'000 + i * 33);
    }
    REQUIRE(buffer.size() == 6);
    // now = frame 5 arrives -> shows 100 ms before it, between frames 1 and 2
    REQUIRE_THAT(shownX(buffer, 10'000 + 5 * 33), WithinAbs(5.0 - 100.0 / 33.0, 1e-3));
}

TEST_CASE("PoseBuffer: a change of place snaps instead of sliding between two places")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0, 1);
    pushAt(buffer, 1, 100, 2);
    const auto early = buffer.sample(40 + 100 + OFFSET);
    const auto late = buffer.sample(60 + 100 + OFFSET);
    REQUIRE(early->spaceId == 1);
    REQUIRE(early->body.pos.x == 0.0f);
    REQUIRE(late->spaceId == 2);
    REQUIRE(late->body.pos.x == 100.0f);
}

TEST_CASE("PoseBuffer: clear forgets the frames and the clock")
{
    PoseBuffer buffer(settings());
    pushAt(buffer, 0, 0);
    buffer.clear();
    REQUIRE_FALSE(buffer.sample(OFFSET));
    // a new sender with another clock, starting over at seq 0
    buffer.push(poseAt(0, 50'000, 1.0f), 9000);
    REQUIRE(shownX(buffer, 9000) == 1.0f);
}
