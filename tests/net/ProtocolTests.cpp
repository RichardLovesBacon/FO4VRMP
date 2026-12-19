#include <limits>

#include "TestHelpers.h"
#include "net/Protocol.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

namespace
{
    PoseFrame fullPose()
    {
        PoseFrame f;
        f.seq = 12345;
        f.senderTimeMs = 0xFFFFFF00;
        f.spaceId = 0x0001F3A2;
        f.body = { { 1.5f, -2.5f, 3.25f }, { 0.1f, 0.2f, 0.3f, 0.9f } };
        f.head = { { 4.0f, 5.0f, 6.0f }, { -0.5f, 0.6f, 0.7f, 0.8f } };
        f.leftHand = { { -7.0f, 8.0f, 9.0f }, { 0.9f, -1.0f, 1.1f, 1.2f } };
        f.rightHand = { { 10.0f, 11.0f, -12.0f }, { 1.3f, 1.4f, -1.5f, 1.6f } };
        return f;
    }

    std::optional<Packet> decodeBytes(const std::vector<std::uint8_t>& bytes)
    {
        return decode(std::span<const std::uint8_t>(bytes));
    }
}

TEST_CASE("Protocol: a pose survives encode and decode exactly")
{
    const auto decoded = decodeBytes(encode(fullPose()));
    REQUIRE(decoded);
    REQUIRE(std::get<PoseFrame>(*decoded) == fullPose());
}

TEST_CASE("Protocol: a pose packet is 130 bytes")
{
    REQUIRE(encode(fullPose()).size() == 6 + 12 + 4 * 28);
}

TEST_CASE("Protocol: hello carries the name, cut to the longest allowed")
{
    const auto decoded = decodeBytes(encode(Hello{ PROTOCOL_VERSION, "Alice" }));
    REQUIRE(decoded);
    REQUIRE(std::get<Hello>(*decoded) == Hello{ PROTOCOL_VERSION, "Alice" });

    const auto longName = decodeBytes(encode(Hello{ PROTOCOL_VERSION, std::string(40, 'x') }));
    REQUIRE(longName);
    REQUIRE(std::get<Hello>(*longName).name == std::string(MAX_NAME_LENGTH, 'x'));
}

TEST_CASE("Protocol: bye survives encode and decode")
{
    const auto decoded = decodeBytes(encode(Bye{}));
    REQUIRE(decoded);
    REQUIRE(std::holds_alternative<Bye>(*decoded));
}

TEST_CASE("Protocol: damaged packets are dropped")
{
    const auto good = encode(fullPose());

    REQUIRE_FALSE(decodeBytes({}));

    auto shortPacket = good;
    shortPacket.pop_back();
    REQUIRE_FALSE(decodeBytes(shortPacket));

    auto longPacket = good;
    longPacket.push_back(0);
    REQUIRE_FALSE(decodeBytes(longPacket));

    auto badMagic = good;
    badMagic[0] ^= 0xFF;
    REQUIRE_FALSE(decodeBytes(badMagic));

    auto badType = good;
    badType[5] = 99;
    REQUIRE_FALSE(decodeBytes(badType));

    auto badNameLength = encode(Hello{ PROTOCOL_VERSION, "Bob" });
    badNameLength[6] = MAX_NAME_LENGTH + 1;
    REQUIRE_FALSE(decodeBytes(badNameLength));
}

TEST_CASE("Protocol: another version's pose is dropped, but its hello is read so the mismatch can be reported")
{
    auto pose = encode(fullPose());
    pose[4] = PROTOCOL_VERSION + 1;
    REQUIRE_FALSE(decodeBytes(pose));

    auto hello = encode(Hello{ PROTOCOL_VERSION, "Bob" });
    hello[4] = PROTOCOL_VERSION + 1;
    const auto decoded = decodeBytes(hello);
    REQUIRE(decoded);
    REQUIRE(std::get<Hello>(*decoded).protocolVersion == PROTOCOL_VERSION + 1);
}

TEST_CASE("Protocol: a pose with a NaN or infinity is dropped")
{
    auto nan = fullPose();
    nan.head.pos.x = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(decodeBytes(encode(nan)));

    auto inf = fullPose();
    inf.rightHand.rot.w = std::numeric_limits<float>::infinity();
    REQUIRE_FALSE(decodeBytes(encode(inf)));
}

TEST_CASE("Protocol: version 2 adds the actor packets")
{
    REQUIRE(PROTOCOL_VERSION == 2);
}

TEST_CASE("Protocol: actor damage survives encode and decode exactly")
{
    const ActorDamage damage{ { "Fallout4.esm", 0x0001A4F2 }, 37.5f };
    const auto decoded = decodeBytes(encode(damage));
    REQUIRE(decoded);
    REQUIRE(std::get<ActorDamage>(*decoded) == damage);
}

TEST_CASE("Protocol: actor damage is header, plugin length, plugin, local ID, amount")
{
    const auto bytes = encode(ActorDamage{ { "Fallout4.esm", 0x0001A4F2 }, 1.0f });
    REQUIRE(bytes.size() == 6 + 1 + 12 + 4 + 4);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::ActorDamage));
    REQUIRE(bytes[6] == 12);
    REQUIRE(bytes[19] == 0xF2);
    REQUIRE(bytes[20] == 0xA4);
    REQUIRE(bytes[21] == 0x01);
    REQUIRE(bytes[22] == 0x00);
}

TEST_CASE("Protocol: actor killed survives encode and decode exactly")
{
    const ActorKilled killed{ { "DLCCoast.esm", 0x00000ABC } };
    const auto bytes = encode(killed);
    REQUIRE(bytes.size() == 6 + 1 + 12 + 4);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::ActorKilled));
    const auto decoded = decodeBytes(bytes);
    REQUIRE(decoded);
    REQUIRE(std::get<ActorKilled>(*decoded) == killed);
}

TEST_CASE("Protocol: a plugin name is cut to the longest allowed")
{
    const auto decoded = decodeBytes(encode(ActorKilled{ { std::string(300, 'p'), 5 } }));
    REQUIRE(decoded);
    REQUIRE(std::get<ActorKilled>(*decoded).actor.plugin == std::string(MAX_PLUGIN_LENGTH, 'p'));
}

TEST_CASE("Protocol: damaged actor packets are dropped")
{
    const auto good = encode(ActorDamage{ { "Fallout4.esm", 7 }, 10.0f });

    auto shortPacket = good;
    shortPacket.pop_back();
    REQUIRE_FALSE(decodeBytes(shortPacket));

    auto longPacket = good;
    longPacket.push_back(0);
    REQUIRE_FALSE(decodeBytes(longPacket));

    auto emptyPlugin = encode(ActorKilled{ { "", 7 } });
    REQUIRE_FALSE(decodeBytes(emptyPlugin));

    auto oldVersion = good;
    oldVersion[4] = 1;
    REQUIRE_FALSE(decodeBytes(oldVersion));
}

TEST_CASE("Protocol: actor damage that is not a positive finite number is dropped")
{
    REQUIRE_FALSE(decodeBytes(encode(ActorDamage{ { "Fallout4.esm", 7 }, std::numeric_limits<float>::quiet_NaN() })));
    REQUIRE_FALSE(decodeBytes(encode(ActorDamage{ { "Fallout4.esm", 7 }, std::numeric_limits<float>::infinity() })));
    REQUIRE_FALSE(decodeBytes(encode(ActorDamage{ { "Fallout4.esm", 7 }, 0.0f })));
    REQUIRE_FALSE(decodeBytes(encode(ActorDamage{ { "Fallout4.esm", 7 }, -5.0f })));
}
