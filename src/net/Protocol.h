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
    inline constexpr std::uint8_t PROTOCOL_VERSION = 4;
    inline constexpr std::size_t MAX_NAME_LENGTH = 32;
    inline constexpr std::size_t MAX_PLUGIN_LENGTH = 255;
    inline constexpr std::size_t MAX_ACTOR_POSITIONS = 32; // per packet: about 1 KB, under one UDP datagram

    enum class PacketType : std::uint8_t
    {
        Hello = 1, // sent once on connect: who we are
        Pose = 2, // sent ~30 times a second: where we are
        Bye = 3, // sent on a clean disconnect
        ActorDamage = 4, // reliable: the local player hurt an actor
        ActorKilled = 5, // reliable: an actor died in the sender's game
        RefPickedUp = 6, // reliable: the sender's player picked an item up off the ground
        ContainerItems = 7, // reliable: the sender's player took items from a container or put them in
        RefActivated = 8, // reliable: the sender's player opened or closed a door
        RefUnlocked = 9, // reliable: the sender's player unlocked a door or container
        ActorPositions = 10, // unreliable, from the host a few times a second: where the actors around it are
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

    // A form both games have, such as a placed reference or an item: named by its plugin's file name and its form ID
    // within that plugin, so the two games can have different load orders
    struct FormRef
    {
        std::string plugin; // e.g. "Fallout4.esm", cut to MAX_PLUGIN_LENGTH bytes
        std::uint32_t localId = 0; // the form ID without the load-order index

        friend bool operator==(const FormRef&, const FormRef&) = default;
    };

    // The sender's player hurt `actor` by `amount` health
    struct ActorDamage
    {
        FormRef actor;
        float amount = 0.0f;

        friend bool operator==(const ActorDamage&, const ActorDamage&) = default;
    };

    // `actor` died in the sender's game
    struct ActorKilled
    {
        FormRef actor;

        friend bool operator==(const ActorKilled&, const ActorKilled&) = default;
    };

    // The sender's player picked `ref`, an item lying in the world, up: it is gone from the world
    struct RefPickedUp
    {
        FormRef ref;

        friend bool operator==(const RefPickedUp&, const RefPickedUp&) = default;
    };

    // The sender's player moved `count` of `item` into `container` (count > 0) or out of it (count < 0)
    struct ContainerItems
    {
        FormRef container;
        FormRef item;
        std::int32_t count = 0;

        friend bool operator==(const ContainerItems&, const ContainerItems&) = default;
    };

    // The sender's player activated `ref`, a door: it opened or closed
    struct RefActivated
    {
        FormRef ref;

        friend bool operator==(const RefActivated&, const RefActivated&) = default;
    };

    // The sender's player unlocked `ref`
    struct RefUnlocked
    {
        FormRef ref;

        friend bool operator==(const RefUnlocked&, const RefUnlocked&) = default;
    };

    // One actor's place in the sender's game
    struct ActorPosition
    {
        FormRef ref;
        Vec3 pos; // its feet
        float heading = 0.0f; // the game's angle.z, in radians

        friend bool operator==(const ActorPosition&, const ActorPosition&) = default;
    };

    // Where the actors around the host are, in `spaceId` (as PoseFrame's), up to MAX_ACTOR_POSITIONS of them a packet
    struct ActorPositions
    {
        std::uint32_t spaceId = 0;
        std::vector<ActorPosition> actors;

        friend bool operator==(const ActorPositions&, const ActorPositions&) = default;
    };

    using Packet = std::variant<Hello, PoseFrame, Bye, ActorDamage, ActorKilled, RefPickedUp, ContainerItems, RefActivated, RefUnlocked, ActorPositions>;

    std::vector<std::uint8_t> encode(const Packet& packet);

    // The packet in `bytes`, or nothing for one that is short or long, has another magic, an unknown type, or (other
    // than a Hello) another protocol version. encode writes a Hello with PROTOCOL_VERSION, whatever its field says.
    std::optional<Packet> decode(std::span<const std::uint8_t> bytes);
}
