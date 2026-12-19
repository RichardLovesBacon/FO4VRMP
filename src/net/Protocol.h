#pragma once

// The wire format between two copies of the mod: plain std, unit-tested on any machine.
// Every packet starts with a 6-byte header: magic "FVMP", the protocol version, the packet type.
// Numbers are little-endian; floats are IEEE-754 binary32.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "net/MathTypes.h"

namespace fo4vrmp::net
{
    inline constexpr std::uint32_t PROTOCOL_MAGIC = 0x504D5646; // "FVMP" read as little-endian
    inline constexpr std::uint8_t PROTOCOL_VERSION = 2;
    inline constexpr std::size_t MAX_NAME_LENGTH = 32;
    inline constexpr std::size_t MAX_PLUGIN_LENGTH = 255;

    enum class PacketType : std::uint8_t
    {
        Hello = 1, // sent once on connect: who we are
        Pose = 2, // sent ~30 times a second: where we are
        Bye = 3, // sent on a clean disconnect
        ActorDamage = 4, // reliable: the local player hurt an actor
        ActorKilled = 5, // reliable: an actor died in the sender's game
    };

    struct Hello
    {
        // the sender's protocol version, from the header: a Hello is decoded whatever its version, so a
        // mismatch can be reported to the player instead of the packets just being dropped
        std::uint8_t protocolVersion = PROTOCOL_VERSION;
        std::string name; // the player's display name, cut to MAX_NAME_LENGTH bytes

        friend bool operator==(const Hello&, const Hello&) = default;
    };

    // One player's pose at one moment
    struct PoseFrame
    {
        std::uint32_t seq = 0; // counts up by one per frame sent
        std::uint32_t senderTimeMs = 0; // the sender's clock, wraps after ~49 days
        // Where the player is: the form ID of the interior cell, or of the worldspace when outside.
        // Two players see each other only while theirs match.
        std::uint32_t spaceId = 0;
        Transform body; // the player's feet, rotated by their heading
        Transform head; // the headset
        Transform leftHand;
        Transform rightHand;

        friend bool operator==(const PoseFrame&, const PoseFrame&) = default;
    };

    struct Bye
    {
        friend bool operator==(const Bye&, const Bye&) = default;
    };

    // An actor both games have: a placed reference, named by its plugin's file name and its form ID within that
    // plugin, so the two games can have different load orders
    struct ActorRef
    {
        std::string plugin; // e.g. "Fallout4.esm", cut to MAX_PLUGIN_LENGTH bytes
        std::uint32_t localId = 0; // the form ID without the load-order index

        friend bool operator==(const ActorRef&, const ActorRef&) = default;
    };

    // The sender's player hurt `actor` by `amount` health
    struct ActorDamage
    {
        ActorRef actor;
        float amount = 0.0f;

        friend bool operator==(const ActorDamage&, const ActorDamage&) = default;
    };

    // `actor` died in the sender's game
    struct ActorKilled
    {
        ActorRef actor;

        friend bool operator==(const ActorKilled&, const ActorKilled&) = default;
    };

    using Packet = std::variant<Hello, PoseFrame, Bye, ActorDamage, ActorKilled>;

    std::vector<std::uint8_t> encode(const Packet& packet);

    // The packet in `bytes`, or nothing for one that is short or long, has another magic, an unknown type, or (other
    // than a Hello) another protocol version. encode writes a Hello with PROTOCOL_VERSION, whatever its field says.
    std::optional<Packet> decode(std::span<const std::uint8_t> bytes);
}
