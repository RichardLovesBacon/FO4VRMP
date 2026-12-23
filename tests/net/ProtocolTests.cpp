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
    REQUIRE(encode(fullPose()).size() == 7 + 12 + 4 * 28);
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

TEST_CASE("Protocol: version 2 added the actor packets")
{
    REQUIRE(PROTOCOL_VERSION >= 2);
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
    REQUIRE(bytes.size() == 7 + 1 + 12 + 4 + 4);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::ActorDamage));
    REQUIRE(bytes[7] == 12);
    REQUIRE(bytes[20] == 0xF2);
    REQUIRE(bytes[21] == 0xA4);
    REQUIRE(bytes[22] == 0x01);
    REQUIRE(bytes[23] == 0x00);
}

TEST_CASE("Protocol: actor killed survives encode and decode exactly")
{
    const ActorKilled killed{ { "DLCCoast.esm", 0x00000ABC } };
    const auto bytes = encode(killed);
    REQUIRE(bytes.size() == 7 + 1 + 12 + 4);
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

TEST_CASE("Protocol: version 3 added the world packets")
{
    REQUIRE(PROTOCOL_VERSION >= 3);
}

TEST_CASE("Protocol: the world packets survive encode and decode exactly")
{
    const RefPickedUp picked{ { "Fallout4.esm", 0x0002F1A0 } };
    const ContainerItems taken{ { "Fallout4.esm", 0x000A1B2C }, { "Fallout4.esm", 0x0000000F }, -25 };
    const ContainerItems stored{ { "DLCRobot.esm", 0x00000801 }, { "Fallout4.esm", 0x0004D00C }, 1 };
    const RefActivated opened{ { "Fallout4.esm", 0x00012345 } };
    const RefUnlocked unlocked{ { "Fallout4.esm", 0x00054321 } };

    REQUIRE(std::get<RefPickedUp>(*decodeBytes(encode(picked))) == picked);
    REQUIRE(std::get<ContainerItems>(*decodeBytes(encode(taken))) == taken);
    REQUIRE(std::get<ContainerItems>(*decodeBytes(encode(stored))) == stored);
    REQUIRE(std::get<RefActivated>(*decodeBytes(encode(opened))) == opened);
    REQUIRE(std::get<RefUnlocked>(*decodeBytes(encode(unlocked))) == unlocked);
}

TEST_CASE("Protocol: the world packets' sizes and types")
{
    const FormRef ref{ "Fallout4.esm", 1 }; // 1 + 12 + 4 bytes
    REQUIRE(encode(RefPickedUp{ ref }).size() == 7 + 17);
    REQUIRE(encode(ContainerItems{ ref, ref, -3 }).size() == 7 + 17 + 17 + 4);
    REQUIRE(encode(RefActivated{ ref }).size() == 7 + 17);
    REQUIRE(encode(RefUnlocked{ ref }).size() == 7 + 17);
    REQUIRE(encode(RefPickedUp{ ref })[5] == static_cast<std::uint8_t>(PacketType::RefPickedUp));
    REQUIRE(encode(ContainerItems{ ref, ref, 1 })[5] == static_cast<std::uint8_t>(PacketType::ContainerItems));
    REQUIRE(encode(RefActivated{ ref })[5] == static_cast<std::uint8_t>(PacketType::RefActivated));
    REQUIRE(encode(RefUnlocked{ ref })[5] == static_cast<std::uint8_t>(PacketType::RefUnlocked));
}

TEST_CASE("Protocol: the item count is a signed little-endian 32-bit number")
{
    const FormRef ref{ "A", 1 }; // 1 + 1 + 4 = 6 bytes
    const auto bytes = encode(ContainerItems{ ref, ref, -2 });
    REQUIRE(bytes.size() == 7 + 6 + 6 + 4);
    REQUIRE(bytes[19] == 0xFE);
    REQUIRE(bytes[20] == 0xFF);
    REQUIRE(bytes[21] == 0xFF);
    REQUIRE(bytes[22] == 0xFF);
}

TEST_CASE("Protocol: damaged world packets are dropped")
{
    const FormRef ref{ "Fallout4.esm", 1 };
    for (const auto& good : { encode(RefPickedUp{ ref }), encode(ContainerItems{ ref, ref, 4 }), encode(RefActivated{ ref }), encode(RefUnlocked{ ref }) }) {
        auto shortPacket = good;
        shortPacket.pop_back();
        REQUIRE_FALSE(decodeBytes(shortPacket));
        auto longPacket = good;
        longPacket.push_back(0);
        REQUIRE_FALSE(decodeBytes(longPacket));
    }
    REQUIRE_FALSE(decodeBytes(encode(ContainerItems{ ref, ref, 0 }))); // nothing moved
    REQUIRE_FALSE(decodeBytes(encode(ContainerItems{ ref, { "", 1 }, 2 })));
}

TEST_CASE("Protocol: version 13 adds more players, the objects held by hand and hits on objects to version 10")
{
    REQUIRE(PROTOCOL_VERSION == 17);
}

TEST_CASE("Protocol: a hit on an object survives encode and decode exactly")
{
    const ObjectHit hit{ { "Fallout4.esm", 0x0001F2A3 }, 18.5f };
    REQUIRE(std::get<ObjectHit>(*decodeBytes(encode(hit))) == hit);
    REQUIRE_FALSE(decodeBytes(encode(ObjectHit{ { "Fallout4.esm", 0x1 }, 0.0f })));
    REQUIRE_FALSE(decodeBytes(encode(ObjectHit{ { "Fallout4.esm", 0x1 }, -3.0f })));
    REQUIRE_FALSE(decodeBytes(encode(ObjectHit{ { "Fallout4.esm", 0x1 }, std::numeric_limits<float>::infinity() })));
}

TEST_CASE("Protocol: the objects held by hand survive encode and decode exactly")
{
    const HeldObject apple{ { "Fallout4.esm", 0x0001F2A3 }, { 10.0f, -20.0f, 30.5f }, { 0.0f, 0.5f, 1.5f } };
    const HeldObject pipe{ { "#sender", 0xFF0010A8 }, { 1.0f, 2.0f, 3.0f }, { -1.0f, 0.0f, 3.0f } };
    for (const auto& held : { HeldObjects{}, HeldObjects{ apple, std::nullopt }, HeldObjects{ std::nullopt, pipe }, HeldObjects{ apple, pipe } }) {
        REQUIRE(std::get<HeldObjects>(*decodeBytes(encode(held))) == held);
    }
    REQUIRE_FALSE(decodeBytes(encode(HeldObjects{ std::nullopt, HeldObject{ { "Fallout4.esm", 0x1 }, { std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f }, {} } })));
}

TEST_CASE("Protocol: an object moved by hand survives encode and decode exactly")
{
    const RefMoved moved{ { "Fallout4.esm", 0x0001F2A3 }, { 10.0f, -20.0f, 30.5f }, { 0.0f, 0.5f, 1.5f } };
    REQUIRE(std::get<RefMoved>(*decodeBytes(encode(moved))) == moved);
    REQUIRE_FALSE(decodeBytes(encode(RefMoved{ { "Fallout4.esm", 0x1 }, { std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f }, {} })));
}

namespace
{
    ActorStates someStates()
    {
        ActorStates states;
        states.senderTimeMs = 0xFFFFFF00;
        states.spaceId = 0x0000003C;
        states.actors.push_back({ { "Fallout4.esm", 0x0006D3A4 }, { -79474.5f, 90589.25f, 7839.0f }, 1.5f, 210.0f, ActorState::WEAPON_DRAWN });
        states.actors.push_back({ spawnedActorRef(0xFF0012AB), { 1.0f, 2.0f, 3.0f }, -3.0f, 0.0f, 0 });
        return states;
    }
}

TEST_CASE("Protocol: actor states survive encode and decode exactly")
{
    const auto decoded = decodeBytes(encode(someStates()));
    REQUIRE(decoded);
    REQUIRE(std::get<ActorStates>(*decoded) == someStates());
}

TEST_CASE("Protocol: actor states are header, time, space, count, then per actor its ref, position, heading, speed, flags, direction")
{
    ActorStates states{ 1, 7, { { { "A", 1 }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0 } } }; // ref 6 + 12 + 4 + 4 + 1 + 4 bytes
    REQUIRE(encode(states).size() == 7 + 4 + 4 + 1 + 27 + 4);
    REQUIRE(encode(states)[5] == static_cast<std::uint8_t>(PacketType::ActorStates));
    REQUIRE(encode(ActorStates{ 1, 7, {} }).size() == 7 + 4 + 4 + 1);
}

TEST_CASE("Protocol: actor states hold at most MAX_ACTOR_STATES, the rest are left out")
{
    ActorStates states;
    for (std::uint32_t i = 0; i < MAX_ACTOR_STATES + 5; ++i) {
        states.actors.push_back({ { "Fallout4.esm", i }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0 });
    }
    const auto decoded = decodeBytes(encode(states));
    REQUIRE(decoded);
    REQUIRE(std::get<ActorStates>(*decoded).actors.size() == MAX_ACTOR_STATES);
}

TEST_CASE("Protocol: damaged actor states are dropped")
{
    const auto good = encode(someStates());

    auto shortPacket = good;
    shortPacket.pop_back();
    REQUIRE_FALSE(decodeBytes(shortPacket));

    auto longPacket = good;
    longPacket.push_back(0);
    REQUIRE_FALSE(decodeBytes(longPacket));

    auto tooMany = encode(ActorStates{ 1, 1, {} });
    tooMany[15] = static_cast<std::uint8_t>(MAX_ACTOR_STATES + 1);
    REQUIRE_FALSE(decodeBytes(tooMany));

    auto nan = someStates();
    nan.actors[0].pos.y = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(decodeBytes(encode(nan)));

    auto infSpeed = someStates();
    infSpeed.actors[1].speed = std::numeric_limits<float>::infinity();
    REQUIRE_FALSE(decodeBytes(encode(infSpeed)));
}

TEST_CASE("Protocol: a spawned actor's ref names the host's form ID")
{
    const FormRef ref = spawnedActorRef(0xFF0012AB);
    REQUIRE(isSpawnedActorRef(ref));
    REQUIRE(ref.localId == 0xFF0012AB);
    REQUIRE_FALSE(isSpawnedActorRef({ "Fallout4.esm", 0xFF0012AB }));
}

TEST_CASE("Protocol: actor spawned survives encode and decode exactly")
{
    const ActorSpawned spawned{ 0xFF0012AB, { "Fallout4.esm", 0x0001D9A1 }, { 10.0f, -20.0f, 30.5f }, 2.0f };
    const auto bytes = encode(spawned);
    REQUIRE(bytes.size() == 7 + 4 + 17 + 12 + 4);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::ActorSpawned));
    const auto decoded = decodeBytes(bytes);
    REQUIRE(decoded);
    REQUIRE(std::get<ActorSpawned>(*decoded) == spawned);

    auto nan = spawned;
    nan.heading = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(decodeBytes(encode(nan)));
}

TEST_CASE("Protocol: player damage survives encode and decode, and must be a positive finite number")
{
    const auto bytes = encode(PlayerDamage{ 12.5f });
    REQUIRE(bytes.size() == 7 + 4);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::PlayerDamage));
    REQUIRE(std::get<PlayerDamage>(*decodeBytes(bytes)) == PlayerDamage{ 12.5f });
    REQUIRE_FALSE(decodeBytes(encode(PlayerDamage{ 0.0f })));
    REQUIRE_FALSE(decodeBytes(encode(PlayerDamage{ -1.0f })));
    REQUIRE_FALSE(decodeBytes(encode(PlayerDamage{ std::numeric_limits<float>::quiet_NaN() })));
}

TEST_CASE("Protocol: build packets survive encode and decode, and need finite places")
{
    const BuildPlaced placed{ { "#Hosty", 0xFF001234 }, { "Fallout4.esm", 0x1F2A3 }, { 10.0f, -20.0f, 30.5f }, { 0.0f, 0.0f, 1.5f } };
    const auto bytes = encode(placed);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::BuildPlaced));
    REQUIRE(std::get<BuildPlaced>(*decodeBytes(bytes)) == placed);

    const BuildMoved moved{ { "#Joiny", 0xFF000042 }, { 1.0f, 2.0f, 3.0f }, { 0.1f, 0.2f, 0.3f } };
    REQUIRE(std::get<BuildMoved>(*decodeBytes(encode(moved))) == moved);

    const BuildRemoved removed{ { "Fallout4.esm", 0x5555 } };
    REQUIRE(std::get<BuildRemoved>(*decodeBytes(encode(removed))) == removed);

    auto badPlaced = placed;
    badPlaced.angle.z = std::numeric_limits<float>::infinity();
    REQUIRE_FALSE(decodeBytes(encode(badPlaced)));
    auto badMoved = moved;
    badMoved.pos.x = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(decodeBytes(encode(badMoved)));

    auto cut = encode(moved);
    cut.pop_back();
    REQUIRE_FALSE(decodeBytes(cut));
}

TEST_CASE("Protocol: an actor state's direction survives encode and decode")
{
    ActorStates states{ 5, 0x3C, {} };
    ActorState state{ { "Fallout4.esm", 0x1234 }, { 1.0f, 2.0f, 3.0f }, 0.5f, 150.0f, ActorState::WEAPON_DRAWN | ActorState::GRAPH_MOTION };
    state.direction = 90.0f;
    states.actors.push_back(state);
    REQUIRE(std::get<ActorStates>(*decodeBytes(encode(states))) == states);

    states.actors[0].direction = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(decodeBytes(encode(states)));
}

TEST_CASE("Protocol: gear and shots survive encode and decode")
{
    const PlayerGear gear{ { { "Fallout4.esm", 0x1EED7 }, { "DLCCoast.esm", 0x0123 } }, true };
    const auto bytes = encode(gear);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::PlayerGear));
    REQUIRE(std::get<PlayerGear>(*decodeBytes(bytes)) == gear);
    REQUIRE(std::get<PlayerGear>(*decodeBytes(encode(PlayerGear{}))) == PlayerGear{});

    // more items than fit are cut
    PlayerGear many;
    for (std::uint32_t i = 0; i < MAX_GEAR_ITEMS + 5; ++i) {
        many.items.push_back({ "Fallout4.esm", i });
    }
    REQUIRE(std::get<PlayerGear>(*decodeBytes(encode(many))).items.size() == MAX_GEAR_ITEMS);

    REQUIRE(std::get<PlayerFired>(*decodeBytes(encode(PlayerFired{ 3 }))) == PlayerFired{ 3 });
    REQUIRE_FALSE(decodeBytes(encode(PlayerFired{ 0 })));
    const PlayerFired withSound{ 2, FormRef{ "Fallout4.esm", 0x0001F2A5 } };
    REQUIRE(std::get<PlayerFired>(*decodeBytes(encode(withSound))) == withSound);
    const PlayerFired withMuzzle{ 1, std::nullopt, Muzzle{ { 1.0f, 2.0f, 3.0f }, { 0.0f, 1.0f, 0.0f } } };
    REQUIRE(std::get<PlayerFired>(*decodeBytes(encode(withMuzzle))) == withMuzzle);
    const PlayerFired shotgun{ 1, FormRef{ "Fallout4.esm", 0x1 }, std::nullopt, FormRef{ "Fallout4.esm", 0x2 }, FormRef{ "Fallout4.esm", 0x3 }, 8 };
    REQUIRE(std::get<PlayerFired>(*decodeBytes(encode(shotgun))) == shotgun);
    REQUIRE_FALSE(decodeBytes(encode(PlayerFired{ 1, std::nullopt, std::nullopt, std::nullopt, std::nullopt, 0 })));
    REQUIRE_FALSE(decodeBytes(encode(PlayerFired{ 1, std::nullopt, Muzzle{ { std::numeric_limits<float>::infinity(), 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } } })));
    REQUIRE(std::get<PlayerXP>(*decodeBytes(encode(PlayerXP{ 25 }))) == PlayerXP{ 25 });
    REQUIRE_FALSE(decodeBytes(encode(PlayerXP{ 0 })));
    const QuestStage stage{ { "Fallout4.esm", 0x0001EDAE }, 30 };
    REQUIRE(std::get<QuestStage>(*decodeBytes(encode(stage))) == stage);
    REQUIRE(std::holds_alternative<PlayerDied>(*decodeBytes(encode(PlayerDied{}))));
    auto diedWithMore = encode(PlayerDied{});
    diedWithMore.push_back(0);
    REQUIRE_FALSE(decodeBytes(diedWithMore));

    const PluginList plugins{ { "Fallout4.esm", "DLCCoast.esm", "FO4VRMP.esl" } };
    REQUIRE(std::get<PluginList>(*decodeBytes(encode(plugins))) == plugins);
    REQUIRE(std::get<PluginList>(*decodeBytes(encode(PluginList{}))).plugins.empty());
    REQUIRE(std::get<PluginList>(*decodeBytes(encode(PluginList{ { std::string(MAX_PLUGIN_LENGTH + 9, 'p') } }))).plugins[0].size() == MAX_PLUGIN_LENGTH);
    REQUIRE_FALSE(decodeBytes(encode(PluginList{ { "" } })));
    auto pluginsWithMore = encode(plugins);
    pluginsWithMore.push_back(0);
    REQUIRE_FALSE(decodeBytes(pluginsWithMore));
}

TEST_CASE("Protocol: dropped items and the world clock survive encode and decode")
{
    const ItemDropped dropped{ { "#Hosty", 0xFF000ABC }, { "Fallout4.esm", 0x59B02 }, 3, { 1.0f, 2.0f, 3.0f } };
    const auto bytes = encode(dropped);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::ItemDropped));
    REQUIRE(std::get<ItemDropped>(*decodeBytes(bytes)) == dropped);
    auto none = dropped;
    none.count = 0;
    REQUIRE_FALSE(decodeBytes(encode(none)));

    const WorldClock clock{ 13.5f, FormRef{ "Fallout4.esm", 0x1F0EA } };
    REQUIRE(std::get<WorldClock>(*decodeBytes(encode(clock))) == clock);
    const WorldClock noWeather{ 2.25f, std::nullopt };
    REQUIRE(std::get<WorldClock>(*decodeBytes(encode(noWeather))) == noWeather);
    REQUIRE_FALSE(decodeBytes(encode(WorldClock{ 25.0f, std::nullopt })));
    REQUIRE_FALSE(decodeBytes(encode(WorldClock{ std::numeric_limits<float>::quiet_NaN(), std::nullopt })));
}

TEST_CASE("Protocol: who a player talks to survives encode and decode")
{
    const PlayerTalking talking{ FormRef{ "Fallout4.esm", 0x2F1E } };
    const auto bytes = encode(talking);
    REQUIRE(bytes[5] == static_cast<std::uint8_t>(PacketType::PlayerTalking));
    REQUIRE(std::get<PlayerTalking>(*decodeBytes(bytes)) == talking);
    REQUIRE(std::get<PlayerTalking>(*decodeBytes(encode(PlayerTalking{}))) == PlayerTalking{});

    auto badFlag = encode(PlayerTalking{});
    badFlag[7] = 2;
    REQUIRE_FALSE(decodeBytes(badFlag));
    auto cut = bytes;
    cut.pop_back();
    REQUIRE_FALSE(decodeBytes(cut));
}

TEST_CASE("Math: turnToward goes the shorter way round, at most a step at a time")
{
    REQUIRE(std::abs(turnToward(0.0f, 1.0f, 0.25f) - 0.25f) < 1e-5f);
    REQUIRE(std::abs(turnToward(0.0f, -1.0f, 0.25f) + 0.25f) < 1e-5f);
    REQUIRE(std::abs(turnToward(0.9f, 1.0f, 0.25f) - 1.0f) < 1e-5f);
    // across the +-pi seam, and from the game's 0 to 2 pi headings
    REQUIRE(std::abs(turnToward(3.1f, -3.1f, 0.02f) - 3.12f) < 1e-4f);
    REQUIRE(std::abs(turnToward(6.2f, 0.1f, 1.0f) - 0.1f) < 1e-4f);
}

TEST_CASE("Protocol: every packet but a Hello names the player it comes from, which the host can rewrite")
{
    auto bytes = encode(ActorKilled{ { "Fallout4.esm", 0x1 } }, 2);
    REQUIRE(senderOf(bytes) == std::optional<PlayerId>{ 2 });
    REQUIRE(setSender(bytes, 3));
    REQUIRE(senderOf(bytes) == std::optional<PlayerId>{ 3 });
    REQUIRE(std::get<ActorKilled>(*decodeBytes(bytes)) == ActorKilled{ { "Fallout4.esm", 0x1 } });

    REQUIRE(senderOf(encode(ActorKilled{ { "Fallout4.esm", 0x1 } })) == std::optional<PlayerId>{ HOST_PLAYER });

    auto hello = encode(Hello{ PROTOCOL_VERSION, "Hosty" });
    REQUIRE_FALSE(senderOf(hello));
    REQUIRE_FALSE(setSender(hello, 1));
    REQUIRE(std::get<Hello>(*decodeBytes(hello)).name == "Hosty");

    auto stranger = encode(Bye{}, 1);
    stranger[6] = static_cast<std::uint8_t>(MAX_PLAYERS);
    REQUIRE_FALSE(decodeBytes(stranger));
}

TEST_CASE("Protocol: who is in the game survives encode and decode exactly")
{
    REQUIRE(std::get<Welcome>(*decodeBytes(encode(Welcome{ 2 }))) == Welcome{ 2 });
    REQUIRE_FALSE(decodeBytes(encode(Welcome{ HOST_PLAYER })));
    REQUIRE_FALSE(decodeBytes(encode(Welcome{ static_cast<PlayerId>(MAX_PLAYERS) })));

    const PlayerJoined joined{ 3, "SJ" };
    REQUIRE(std::get<PlayerJoined>(*decodeBytes(encode(joined))) == joined);
    REQUIRE(std::get<PlayerJoined>(*decodeBytes(encode(PlayerJoined{ 1, std::string(MAX_NAME_LENGTH + 5, 'x') }))).name.size() == MAX_NAME_LENGTH);
    REQUIRE_FALSE(decodeBytes(encode(PlayerJoined{ static_cast<PlayerId>(MAX_PLAYERS), "x" })));

    REQUIRE(std::get<PlayerLeft>(*decodeBytes(encode(PlayerLeft{ 1 }))) == PlayerLeft{ 1 });
    REQUIRE_FALSE(decodeBytes(encode(PlayerLeft{ static_cast<PlayerId>(MAX_PLAYERS) })));
}

TEST_CASE("Protocol: what a player's game made is named by that player")
{
    const auto ref = madeBy("SJ", 0xFF0010A8);
    REQUIRE(ref.plugin == "#SJ");
    REQUIRE(ref.localId == 0xFF0010A8);
    REQUIRE(makerOf(ref) == std::optional<std::string_view>{ "SJ" });
    REQUIRE_FALSE(makerOf({ "Fallout4.esm", 0x1 }));
    REQUIRE_FALSE(makerOf({ "#", 0x1 }));
}
