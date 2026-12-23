#pragma once

// The wire format between copies of the mod: plain std, unit-tested on any machine.
// Every packet starts with a 7-byte header: magic "FVMP", the protocol version, the packet type, and the player it
// comes from (the host relays each player's packets to the others). A Hello has no player byte, so its 6-byte header
// stays readable to any version.
// Numbers are little-endian; floats are IEEE-754 binary32.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "net/MathTypes.h"

namespace fo4vrmp::net
{
    inline constexpr std::uint32_t PROTOCOL_MAGIC = 0x504D5646; // "FVMP" read as little-endian
    inline constexpr std::uint8_t PROTOCOL_VERSION = 17;
    inline constexpr std::size_t MAX_NAME_LENGTH = 32;
    inline constexpr std::size_t MAX_PLUGIN_LENGTH = 255;
    inline constexpr std::size_t MAX_PLUGINS = 4096; // the most plugin names one PluginList carries
    inline constexpr std::size_t MAX_ACTOR_STATES = 32; // per packet: about 1.3 KB, under one UDP datagram
    inline constexpr std::size_t MAX_GEAR_ITEMS = 40;

    // A player in the game: the host is HOST_PLAYER, the players who join get the next free numbers from it
    using PlayerId = std::uint8_t;
    inline constexpr PlayerId HOST_PLAYER = 0;
    inline constexpr std::size_t MAX_PLAYERS = 4; // the host and three who join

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
        ActorStates = 10, // unreliable, from the host 10 times a second: where the actors around it are and how they move
        ActorSpawned = 11, // reliable, from the host: an actor its game made as it ran, for the other game to copy
        PlayerDamage = 12, // reliable, from the host: the other player's character there was hurt
        BuildPlaced = 13, // reliable: the sender built something at a workshop
        BuildMoved = 14, // reliable: the sender moved something at a workshop
        BuildRemoved = 15, // reliable: the sender scrapped or stored something at a workshop
        PlayerGear = 16, // reliable, on a change: what the sender's player wears and holds
        PlayerFired = 17, // reliable: the sender's player fired their weapon
        ItemDropped = 18, // reliable: the sender's player dropped an item on the ground
        WorldClock = 19, // reliable, from the host every few seconds: its time of day and weather
        PlayerTalking = 20, // reliable, on a change: who the sender's player is in a conversation with
        RefMoved = 21, // reliable: the sender's player put down or threw a world object by hand, and it came to rest
        HeldObjects = 22, // unreliable, while the sender's player holds world objects by hand: where they are
        ObjectHit = 23, // reliable: the sender's player hit an object that can be destroyed (a car, a barrel)
        Welcome = 24, // reliable, from the host after its Hello: the number it gave the player who joined
        PlayerJoined = 25, // reliable, from the host: another player is in the game (each one there on joining, then each new one)
        PlayerLeft = 26, // reliable, from the host: another player left
        PlayerXP = 27, // reliable: XP the sender's player got for a kill, for the others to get too
        QuestStage = 28, // reliable: a quest of the sender's game reached a stage
        PlayerDied = 29, // reliable: the sender's player died
        PluginList = 30, // reliable, on linking: the plugins the sender's game has loaded, for the others to compare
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

    // The plugin name of a FormRef that names an actor the host's game made as it ran (form IDs FFxxxxxx), which the
    // other game doesn't have: its localId is the actor's whole form ID in the host's game. The other game keeps a copy.
    inline constexpr std::string_view SPAWNED_ACTOR_PLUGIN = "*";

    inline FormRef spawnedActorRef(std::uint32_t hostFormId)
    {
        return { std::string(SPAWNED_ACTOR_PLUGIN), hostFormId };
    }

    inline bool isSpawnedActorRef(const FormRef& ref)
    {
        return ref.plugin == SPAWNED_ACTOR_PLUGIN;
    }

    // One actor in the host's game at one moment
    struct ActorState
    {
        static constexpr std::uint8_t WEAPON_DRAWN = 1;
        // speed and direction are the actor's animation graph's own ("Speed", "Direction"), not worked out from its moves
        static constexpr std::uint8_t GRAPH_MOTION = 2;
        // it is firing its gun
        static constexpr std::uint8_t FIRING = 4;

        FormRef ref;
        Vec3 pos; // its feet
        float heading = 0.0f; // the game's angle.z, in radians
        float speed = 0.0f; // how fast it moves over the ground, in game units a second
        std::uint8_t flags = 0;
        float direction = 0.0f; // which way it moves against where it faces, as its animation graph has it

        friend bool operator==(const ActorState&, const ActorState&) = default;
    };

    // The actors around the host, in `spaceId` (as PoseFrame's), up to MAX_ACTOR_STATES of them a packet
    struct ActorStates
    {
        std::uint32_t senderTimeMs = 0; // the host's clock, as PoseFrame's
        std::uint32_t spaceId = 0;
        std::vector<ActorState> actors;

        friend bool operator==(const ActorStates&, const ActorStates&) = default;
    };

    // The host's game made actor `hostFormId` from `base` (an NPC, or the leveled list it came from) at `pos`
    struct ActorSpawned
    {
        std::uint32_t hostFormId = 0;
        FormRef base;
        Vec3 pos;
        float heading = 0.0f;

        friend bool operator==(const ActorSpawned&, const ActorSpawned&) = default;
    };

    // The receiving player's character in the host's game lost `amount` health: it is theirs to lose
    struct PlayerDamage
    {
        float amount = 0.0f;

        friend bool operator==(const PlayerDamage&, const PlayerDamage&) = default;
    };

    // Names for what players build or drop, which the other games have only as copies of their own: MADE_BY_MARK and
    // the name of the player whose game made it, with the form ID it has there (madeBy). Each game names its copy as
    // the original. Things that came with a plugin are named by plugin as ever.
    inline constexpr char MADE_BY_MARK = '#';

    inline FormRef madeBy(std::string_view player, std::uint32_t formId)
    {
        return { MADE_BY_MARK + std::string(player), formId };
    }

    // The name of the player whose game made `ref`, for one named by madeBy
    inline std::optional<std::string_view> makerOf(const FormRef& ref)
    {
        if (ref.plugin.size() < 2 || ref.plugin.front() != MADE_BY_MARK) {
            return std::nullopt;
        }
        return std::string_view(ref.plugin).substr(1);
    }

    // The sender built `item` (named by madeBy) from `base` at `pos`, turned by `angle` (radians, as the game's
    // reference angles)
    struct BuildPlaced
    {
        FormRef item;
        FormRef base;
        Vec3 pos;
        Vec3 angle;

        friend bool operator==(const BuildPlaced&, const BuildPlaced&) = default;
    };

    // The sender moved `item` to `pos`, turned by `angle`
    struct BuildMoved
    {
        FormRef item;
        Vec3 pos;
        Vec3 angle;

        friend bool operator==(const BuildMoved&, const BuildMoved&) = default;
    };

    // The sender scrapped or stored `ref`
    struct BuildRemoved
    {
        FormRef ref;

        friend bool operator==(const BuildRemoved&, const BuildRemoved&) = default;
    };

    // What the sender's player has equipped (armor, clothes, the weapon), up to MAX_GEAR_ITEMS, and whether the weapon is out
    struct PlayerGear
    {
        std::vector<FormRef> items;
        bool weaponDrawn = false;

        friend bool operator==(const PlayerGear&, const PlayerGear&) = default;
    };

    // Where a shot left the gun and the way it went, in the shooter's world: for drawing it in the other games
    struct Muzzle
    {
        Vec3 pos;
        Vec3 dir; // a unit vector

        friend bool operator==(const Muzzle&, const Muzzle&) = default;
    };

    // The sender's player fired `shots` rounds since the last one
    struct PlayerFired
    {
        std::uint8_t shots = 1;
        // the sound the weapon in their hands makes (its mods set it, so the weapon's record may have none)
        std::optional<FormRef> sound;
        // where the last of them left the gun
        std::optional<Muzzle> muzzle;
        // the far echo the weapon makes outdoors (its sound keyword mapping's exterior tail), heard much farther
        std::optional<FormRef> tail;
        // what each shot fires (the weapon's mods can set it), and how many at once (a shotgun's pellets)
        std::optional<FormRef> projectile;
        std::uint8_t pellets = 1;

        friend bool operator==(const PlayerFired&, const PlayerFired&) = default;
    };

    // The sender's player got `amount` XP for killing something: the others get it too
    struct PlayerXP
    {
        std::uint32_t amount = 0;

        friend bool operator==(const PlayerXP&, const PlayerXP&) = default;
    };

    // A quest of the sender's game reached `stage`: the others' games are set to it too
    struct QuestStage
    {
        FormRef quest;
        std::uint16_t stage = 0;

        friend bool operator==(const QuestStage&, const QuestStage&) = default;
    };

    // The sender's player died: their game is about to load a save
    struct PlayerDied
    {
        friend bool operator==(const PlayerDied&, const PlayerDied&) = default;
    };

    // The plugins (.esm, .esp, .esl) the sender's game has loaded: forms are named by plugin, so a plugin one game
    // lacks leaves what comes from it unsynced
    struct PluginList
    {
        std::vector<std::string> plugins; // each cut to MAX_PLUGIN_LENGTH bytes, at most MAX_PLUGINS of them

        friend bool operator==(const PluginList&, const PluginList&) = default;
    };

    // The sender's player dropped `count` of `base` on the ground at `pos`: `item` is the new reference's name there
    // (madeBy), which picking it up names
    struct ItemDropped
    {
        FormRef item;
        FormRef base;
        std::int32_t count = 1;
        Vec3 pos;

        friend bool operator==(const ItemDropped&, const ItemDropped&) = default;
    };

    // The host's time of day (its GameHour global, 0 to 24) and its weather, when it has one from a plugin
    struct WorldClock
    {
        float gameHour = 0.0f;
        std::optional<FormRef> weather;

        friend bool operator==(const WorldClock&, const WorldClock&) = default;
    };

    // The sender's player is in a conversation with `npc`, or with nobody
    struct PlayerTalking
    {
        std::optional<FormRef> npc;

        friend bool operator==(const PlayerTalking&, const PlayerTalking&) = default;
    };

    // The sender's player moved world object `ref` by hand (picked up and put down, or thrown): it came to rest at `pos`,
    // turned by `angle`
    struct RefMoved
    {
        FormRef ref;
        Vec3 pos;
        Vec3 angle;

        friend bool operator==(const RefMoved&, const RefMoved&) = default;
    };

    // A world object in one of the sender's player's hands, where its 3D is now: `angle` is its rotation as
    // NiMatrix3::ToEulerAnglesXYZ gives it, turned back with FromEulerAnglesXYZ
    struct HeldObject
    {
        FormRef ref;
        Vec3 pos;
        Vec3 angle;

        friend bool operator==(const HeldObject&, const HeldObject&) = default;
    };

    // What the sender's player holds by hand (Heisenberg): sent several times a second while either hand holds a world
    // object, and a few times with nothing once both let go
    struct HeldObjects
    {
        std::optional<HeldObject> left;
        std::optional<HeldObject> right;

        friend bool operator==(const HeldObjects&, const HeldObjects&) = default;
    };

    // The sender's player did `damage` to `ref`, an object that can be destroyed (one that burns or blows up, such as a
    // car), so it takes the same damage, and goes through the same stages, in the other game
    struct ObjectHit
    {
        FormRef ref;
        float damage = 0.0f;

        friend bool operator==(const ObjectHit&, const ObjectHit&) = default;
    };

    // From the host to a player who joined: their number in the game
    struct Welcome
    {
        PlayerId you = 0;

        friend bool operator==(const Welcome&, const Welcome&) = default;
    };

    // From the host: another player, who joined, is in the game
    struct PlayerJoined
    {
        PlayerId player = 0;
        std::string name; // cut to MAX_NAME_LENGTH bytes

        friend bool operator==(const PlayerJoined&, const PlayerJoined&) = default;
    };

    // From the host: another player left the game
    struct PlayerLeft
    {
        PlayerId player = 0;

        friend bool operator==(const PlayerLeft&, const PlayerLeft&) = default;
    };

    using Packet = std::variant<Hello, PoseFrame, Bye, ActorDamage, ActorKilled, RefPickedUp, ContainerItems, RefActivated, RefUnlocked, ActorStates, ActorSpawned, PlayerDamage,
        BuildPlaced, BuildMoved, BuildRemoved, PlayerGear, PlayerFired, ItemDropped, WorldClock, PlayerTalking, RefMoved, HeldObjects, ObjectHit, Welcome, PlayerJoined, PlayerLeft,
        PlayerXP, QuestStage, PlayerDied, PluginList>;

    // `from` is the player it comes from, written in the header of every packet but a Hello
    std::vector<std::uint8_t> encode(const Packet& packet, PlayerId from = HOST_PLAYER);

    // The player a packet's header says it comes from; none for a Hello, or bytes too short to have one
    std::optional<PlayerId> senderOf(std::span<const std::uint8_t> bytes);
    // Writes `from` as the player a packet comes from, as the host does to what it relays; false for a Hello or bytes
    // too short
    bool setSender(std::span<std::uint8_t> bytes, PlayerId from);

    // The packet in `bytes`, or nothing for one that is short or long, has another magic, an unknown type, or (other
    // than a Hello) another protocol version. encode writes a Hello with PROTOCOL_VERSION, whatever its field says.
    std::optional<Packet> decode(std::span<const std::uint8_t> bytes);
}
