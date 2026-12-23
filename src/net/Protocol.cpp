#include "net/Protocol.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace fo4vrmp::net
{
    namespace
    {
        constexpr std::size_t TRANSFORM_SIZE = 7 * 4;
        constexpr std::size_t POSE_SIZE = 3 * 4 + 4 * TRANSFORM_SIZE;

        class Writer
        {
        public:
            void u8(std::uint8_t v)
            {
                _out.push_back(v);
            }

            void u16(std::uint16_t v)
            {
                _out.push_back(static_cast<std::uint8_t>(v));
                _out.push_back(static_cast<std::uint8_t>(v >> 8));
            }

            void u32(std::uint32_t v)
            {
                for (int i = 0; i < 4; ++i) {
                    _out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
                }
            }

            void f32(float v)
            {
                u32(std::bit_cast<std::uint32_t>(v));
            }

            void vec3(const Vec3& v)
            {
                f32(v.x);
                f32(v.y);
                f32(v.z);
            }

            void quat(const Quat& q)
            {
                f32(q.x);
                f32(q.y);
                f32(q.z);
                f32(q.w);
            }

            void transform(const Transform& t)
            {
                vec3(t.pos);
                quat(t.rot);
            }

            void bytes(const void* data, std::size_t size)
            {
                const auto* p = static_cast<const std::uint8_t*>(data);
                _out.insert(_out.end(), p, p + size);
            }

            std::vector<std::uint8_t> take()
            {
                return std::move(_out);
            }

        private:
            std::vector<std::uint8_t> _out;
        };

        // Reads from a span; after any read past the end, ok() is false and every read gives zero
        class Reader
        {
        public:
            explicit Reader(std::span<const std::uint8_t> in)
                : _in(in)
            {}

            bool ok() const
            {
                return _ok;
            }

            std::size_t remaining() const
            {
                return _ok ? _in.size() - _pos : 0;
            }

            std::uint8_t u8()
            {
                if (!need(1)) {
                    return 0;
                }
                return _in[_pos++];
            }

            std::uint16_t u16()
            {
                if (!need(2)) {
                    return 0;
                }
                const auto v = static_cast<std::uint16_t>(_in[_pos] | (_in[_pos + 1] << 8));
                _pos += 2;
                return v;
            }

            std::uint32_t u32()
            {
                if (!need(4)) {
                    return 0;
                }
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i) {
                    v |= static_cast<std::uint32_t>(_in[_pos++]) << (8 * i);
                }
                return v;
            }

            float f32()
            {
                return std::bit_cast<float>(u32());
            }

            Vec3 vec3()
            {
                const float x = f32();
                const float y = f32();
                const float z = f32();
                return { x, y, z };
            }

            Quat quat()
            {
                const float x = f32();
                const float y = f32();
                const float z = f32();
                const float w = f32();
                return { x, y, z, w };
            }

            Transform transform()
            {
                const Vec3 pos = vec3();
                const Quat rot = quat();
                return { pos, rot };
            }

            std::string string(std::size_t size)
            {
                if (!need(size)) {
                    return {};
                }
                std::string s(reinterpret_cast<const char*>(_in.data() + _pos), size);
                _pos += size;
                return s;
            }

        private:
            bool need(std::size_t n)
            {
                if (!_ok || _in.size() - _pos < n) {
                    _ok = false;
                    return false;
                }
                return true;
            }

            std::span<const std::uint8_t> _in;
            std::size_t _pos = 0;
            bool _ok = true;
        };

        void writeHeader(Writer& w, PacketType type)
        {
            w.u32(PROTOCOL_MAGIC);
            w.u8(PROTOCOL_VERSION);
            w.u8(static_cast<std::uint8_t>(type));
        }

        void writeFormRef(Writer& w, const FormRef& ref)
        {
            const std::size_t size = std::min(ref.plugin.size(), MAX_PLUGIN_LENGTH);
            w.u8(static_cast<std::uint8_t>(size));
            w.bytes(ref.plugin.data(), size);
            w.u32(ref.localId);
        }

        // False for a ref with no plugin name or cut short
        bool readFormRef(Reader& r, FormRef& ref)
        {
            const std::size_t size = r.u8();
            if (size == 0) {
                return false;
            }
            ref.plugin = r.string(size);
            ref.localId = r.u32();
            return r.ok();
        }

        // A packet that is a FormRef named `ref` and nothing else
        template <typename T>
        std::optional<Packet> decodeRefOnly(Reader& r)
        {
            T x;
            if (!readFormRef(r, x.ref) || r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }

        bool isFinite(const Vec3& v)
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }

        bool isFinite(const Transform& t)
        {
            for (const float f : { t.pos.x, t.pos.y, t.pos.z, t.rot.x, t.rot.y, t.rot.z, t.rot.w }) {
                if (!std::isfinite(f)) {
                    return false;
                }
            }
            return true;
        }
    }

    namespace
    {
        constexpr std::size_t SENDER_OFFSET = 6; // after the magic, the version and the type

        bool hasSender(std::span<const std::uint8_t> bytes)
        {
            return bytes.size() > SENDER_OFFSET && bytes[5] != static_cast<std::uint8_t>(PacketType::Hello);
        }
    }

    std::optional<PlayerId> senderOf(std::span<const std::uint8_t> bytes)
    {
        if (!hasSender(bytes)) {
            return std::nullopt;
        }
        return bytes[SENDER_OFFSET];
    }

    bool setSender(std::span<std::uint8_t> bytes, const PlayerId from)
    {
        if (!hasSender(bytes)) {
            return false;
        }
        bytes[SENDER_OFFSET] = from;
        return true;
    }

    std::vector<std::uint8_t> encode(const Packet& packet, const PlayerId from)
    {
        Writer w;
        std::visit(
            [&w]<typename T>(const T& p) {
                if constexpr (std::is_same_v<T, Hello>) {
                    writeHeader(w, PacketType::Hello);
                    const std::size_t size = std::min(p.name.size(), MAX_NAME_LENGTH);
                    w.u8(static_cast<std::uint8_t>(size));
                    w.bytes(p.name.data(), size);
                } else if constexpr (std::is_same_v<T, PoseFrame>) {
                    writeHeader(w, PacketType::Pose);
                    w.u32(p.seq);
                    w.u32(p.senderTimeMs);
                    w.u32(p.spaceId);
                    w.transform(p.body);
                    w.transform(p.head);
                    w.transform(p.leftHand);
                    w.transform(p.rightHand);
                } else if constexpr (std::is_same_v<T, ActorDamage>) {
                    writeHeader(w, PacketType::ActorDamage);
                    writeFormRef(w, p.actor);
                    w.f32(p.amount);
                } else if constexpr (std::is_same_v<T, ActorKilled>) {
                    writeHeader(w, PacketType::ActorKilled);
                    writeFormRef(w, p.actor);
                } else if constexpr (std::is_same_v<T, RefPickedUp>) {
                    writeHeader(w, PacketType::RefPickedUp);
                    writeFormRef(w, p.ref);
                } else if constexpr (std::is_same_v<T, ContainerItems>) {
                    writeHeader(w, PacketType::ContainerItems);
                    writeFormRef(w, p.container);
                    writeFormRef(w, p.item);
                    w.u32(static_cast<std::uint32_t>(p.count));
                } else if constexpr (std::is_same_v<T, RefActivated>) {
                    writeHeader(w, PacketType::RefActivated);
                    writeFormRef(w, p.ref);
                } else if constexpr (std::is_same_v<T, RefUnlocked>) {
                    writeHeader(w, PacketType::RefUnlocked);
                    writeFormRef(w, p.ref);
                } else if constexpr (std::is_same_v<T, ActorStates>) {
                    writeHeader(w, PacketType::ActorStates);
                    w.u32(p.senderTimeMs);
                    w.u32(p.spaceId);
                    const std::size_t count = std::min(p.actors.size(), MAX_ACTOR_STATES);
                    w.u8(static_cast<std::uint8_t>(count));
                    for (std::size_t i = 0; i < count; ++i) {
                        writeFormRef(w, p.actors[i].ref);
                        w.vec3(p.actors[i].pos);
                        w.f32(p.actors[i].heading);
                        w.f32(p.actors[i].speed);
                        w.u8(p.actors[i].flags);
                        w.f32(p.actors[i].direction);
                    }
                } else if constexpr (std::is_same_v<T, ActorSpawned>) {
                    writeHeader(w, PacketType::ActorSpawned);
                    w.u32(p.hostFormId);
                    writeFormRef(w, p.base);
                    w.vec3(p.pos);
                    w.f32(p.heading);
                } else if constexpr (std::is_same_v<T, PlayerDamage>) {
                    writeHeader(w, PacketType::PlayerDamage);
                    w.f32(p.amount);
                } else if constexpr (std::is_same_v<T, BuildPlaced>) {
                    writeHeader(w, PacketType::BuildPlaced);
                    writeFormRef(w, p.item);
                    writeFormRef(w, p.base);
                    w.vec3(p.pos);
                    w.vec3(p.angle);
                } else if constexpr (std::is_same_v<T, BuildMoved>) {
                    writeHeader(w, PacketType::BuildMoved);
                    writeFormRef(w, p.item);
                    w.vec3(p.pos);
                    w.vec3(p.angle);
                } else if constexpr (std::is_same_v<T, RefMoved>) {
                    writeHeader(w, PacketType::RefMoved);
                    writeFormRef(w, p.ref);
                    w.vec3(p.pos);
                    w.vec3(p.angle);
                } else if constexpr (std::is_same_v<T, BuildRemoved>) {
                    writeHeader(w, PacketType::BuildRemoved);
                    writeFormRef(w, p.ref);
                } else if constexpr (std::is_same_v<T, PlayerGear>) {
                    writeHeader(w, PacketType::PlayerGear);
                    w.u8(p.weaponDrawn ? 1 : 0);
                    const std::size_t count = std::min(p.items.size(), MAX_GEAR_ITEMS);
                    w.u8(static_cast<std::uint8_t>(count));
                    for (std::size_t i = 0; i < count; ++i) {
                        writeFormRef(w, p.items[i]);
                    }
                } else if constexpr (std::is_same_v<T, ItemDropped>) {
                    writeHeader(w, PacketType::ItemDropped);
                    writeFormRef(w, p.item);
                    writeFormRef(w, p.base);
                    w.u32(static_cast<std::uint32_t>(p.count));
                    w.vec3(p.pos);
                } else if constexpr (std::is_same_v<T, WorldClock>) {
                    writeHeader(w, PacketType::WorldClock);
                    w.f32(p.gameHour);
                    w.u8(p.weather ? 1 : 0);
                    if (p.weather) {
                        writeFormRef(w, *p.weather);
                    }
                } else if constexpr (std::is_same_v<T, PlayerTalking>) {
                    writeHeader(w, PacketType::PlayerTalking);
                    w.u8(p.npc ? 1 : 0);
                    if (p.npc) {
                        writeFormRef(w, *p.npc);
                    }
                } else if constexpr (std::is_same_v<T, HeldObjects>) {
                    writeHeader(w, PacketType::HeldObjects);
                    w.u8(static_cast<std::uint8_t>((p.left ? 1 : 0) | (p.right ? 2 : 0)));
                    for (const auto* held : { &p.left, &p.right }) {
                        if (*held) {
                            writeFormRef(w, (*held)->ref);
                            w.vec3((*held)->pos);
                            w.vec3((*held)->angle);
                        }
                    }
                } else if constexpr (std::is_same_v<T, ObjectHit>) {
                    writeHeader(w, PacketType::ObjectHit);
                    writeFormRef(w, p.ref);
                    w.f32(p.damage);
                } else if constexpr (std::is_same_v<T, Welcome>) {
                    writeHeader(w, PacketType::Welcome);
                    w.u8(p.you);
                } else if constexpr (std::is_same_v<T, PlayerJoined>) {
                    writeHeader(w, PacketType::PlayerJoined);
                    w.u8(p.player);
                    const std::size_t size = std::min(p.name.size(), MAX_NAME_LENGTH);
                    w.u8(static_cast<std::uint8_t>(size));
                    w.bytes(p.name.data(), size);
                } else if constexpr (std::is_same_v<T, PlayerLeft>) {
                    writeHeader(w, PacketType::PlayerLeft);
                    w.u8(p.player);
                } else if constexpr (std::is_same_v<T, PlayerFired>) {
                    writeHeader(w, PacketType::PlayerFired);
                    w.u8(p.shots);
                    w.u8(p.sound ? 1 : 0);
                    if (p.sound) {
                        writeFormRef(w, *p.sound);
                    }
                    w.u8(p.muzzle ? 1 : 0);
                    if (p.muzzle) {
                        w.vec3(p.muzzle->pos);
                        w.vec3(p.muzzle->dir);
                    }
                    w.u8(p.tail ? 1 : 0);
                    if (p.tail) {
                        writeFormRef(w, *p.tail);
                    }
                    w.u8(p.projectile ? 1 : 0);
                    if (p.projectile) {
                        writeFormRef(w, *p.projectile);
                    }
                    w.u8(p.pellets);
                } else if constexpr (std::is_same_v<T, PlayerXP>) {
                    writeHeader(w, PacketType::PlayerXP);
                    w.u32(p.amount);
                } else if constexpr (std::is_same_v<T, QuestStage>) {
                    writeHeader(w, PacketType::QuestStage);
                    writeFormRef(w, p.quest);
                    w.u16(p.stage);
                } else if constexpr (std::is_same_v<T, PlayerDied>) {
                    writeHeader(w, PacketType::PlayerDied);
                } else if constexpr (std::is_same_v<T, PluginList>) {
                    writeHeader(w, PacketType::PluginList);
                    const std::size_t count = std::min(p.plugins.size(), MAX_PLUGINS);
                    w.u16(static_cast<std::uint16_t>(count));
                    for (std::size_t i = 0; i < count; ++i) {
                        const std::size_t size = std::min(p.plugins[i].size(), MAX_PLUGIN_LENGTH);
                        w.u8(static_cast<std::uint8_t>(size));
                        w.bytes(p.plugins[i].data(), size);
                    }
                } else {
                    static_assert(std::is_same_v<T, Bye>);
                    writeHeader(w, PacketType::Bye);
                }
            },
            packet);
        auto bytes = w.take();
        if (!std::holds_alternative<Hello>(packet)) {
            bytes.insert(bytes.begin() + SENDER_OFFSET, from);
        }
        return bytes;
    }

    std::optional<Packet> decode(std::span<const std::uint8_t> bytes)
    {
        Reader r(bytes);
        const std::uint32_t magic = r.u32();
        const std::uint8_t version = r.u8();
        const auto type = static_cast<PacketType>(r.u8());
        if (!r.ok() || magic != PROTOCOL_MAGIC) {
            return std::nullopt;
        }

        if (type == PacketType::Hello) {
            Hello hello;
            hello.protocolVersion = version;
            const std::size_t size = r.u8();
            if (size > MAX_NAME_LENGTH) {
                return std::nullopt;
            }
            hello.name = r.string(size);
            if (!r.ok() || r.remaining() != 0) {
                return std::nullopt;
            }
            return hello;
        }

        if (version != PROTOCOL_VERSION) {
            return std::nullopt;
        }
        const PlayerId from = r.u8();
        if (!r.ok() || from >= MAX_PLAYERS) {
            return std::nullopt;
        }

        switch (type) {
        case PacketType::Pose: {
            if (r.remaining() != POSE_SIZE) {
                return std::nullopt;
            }
            PoseFrame f;
            f.seq = r.u32();
            f.senderTimeMs = r.u32();
            f.spaceId = r.u32();
            f.body = r.transform();
            f.head = r.transform();
            f.leftHand = r.transform();
            f.rightHand = r.transform();
            // a NaN would spread through the smoothing and into the game's scene graph
            if (!r.ok() || !isFinite(f.body) || !isFinite(f.head) || !isFinite(f.leftHand) || !isFinite(f.rightHand)) {
                return std::nullopt;
            }
            return f;
        }
        case PacketType::ActorDamage: {
            ActorDamage d;
            if (!readFormRef(r, d.actor)) {
                return std::nullopt;
            }
            d.amount = r.f32();
            if (!r.ok() || r.remaining() != 0 || !std::isfinite(d.amount) || d.amount <= 0.0f) {
                return std::nullopt;
            }
            return d;
        }
        case PacketType::ActorKilled: {
            ActorKilled k;
            if (!readFormRef(r, k.actor) || r.remaining() != 0) {
                return std::nullopt;
            }
            return k;
        }
        case PacketType::RefPickedUp:
            return decodeRefOnly<RefPickedUp>(r);
        case PacketType::ContainerItems: {
            ContainerItems x;
            if (!readFormRef(r, x.container) || !readFormRef(r, x.item)) {
                return std::nullopt;
            }
            x.count = static_cast<std::int32_t>(r.u32());
            if (!r.ok() || r.remaining() != 0 || x.count == 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::RefActivated:
            return decodeRefOnly<RefActivated>(r);
        case PacketType::RefUnlocked:
            return decodeRefOnly<RefUnlocked>(r);
        case PacketType::ActorStates: {
            ActorStates x;
            x.senderTimeMs = r.u32();
            x.spaceId = r.u32();
            const std::size_t count = r.u8();
            if (!r.ok() || count > MAX_ACTOR_STATES) {
                return std::nullopt;
            }
            x.actors.resize(count);
            for (auto& actor : x.actors) {
                if (!readFormRef(r, actor.ref)) {
                    return std::nullopt;
                }
                actor.pos = r.vec3();
                actor.heading = r.f32();
                actor.speed = r.f32();
                actor.flags = r.u8();
                actor.direction = r.f32();
                if (!isFinite(actor.pos) || !std::isfinite(actor.heading) || !std::isfinite(actor.speed) || !std::isfinite(actor.direction)) {
                    return std::nullopt;
                }
            }
            if (!r.ok() || r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::ActorSpawned: {
            ActorSpawned x;
            x.hostFormId = r.u32();
            if (!readFormRef(r, x.base)) {
                return std::nullopt;
            }
            x.pos = r.vec3();
            x.heading = r.f32();
            if (!r.ok() || r.remaining() != 0 || !isFinite(x.pos) || !std::isfinite(x.heading)) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerDamage: {
            PlayerDamage x;
            x.amount = r.f32();
            if (!r.ok() || r.remaining() != 0 || !std::isfinite(x.amount) || x.amount <= 0.0f) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::BuildPlaced: {
            BuildPlaced x;
            if (!readFormRef(r, x.item) || !readFormRef(r, x.base)) {
                return std::nullopt;
            }
            x.pos = r.vec3();
            x.angle = r.vec3();
            if (!r.ok() || r.remaining() != 0 || !isFinite(x.pos) || !isFinite(x.angle)) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::BuildMoved: {
            BuildMoved x;
            if (!readFormRef(r, x.item)) {
                return std::nullopt;
            }
            x.pos = r.vec3();
            x.angle = r.vec3();
            if (!r.ok() || r.remaining() != 0 || !isFinite(x.pos) || !isFinite(x.angle)) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::RefMoved: {
            RefMoved x;
            if (!readFormRef(r, x.ref)) {
                return std::nullopt;
            }
            x.pos = r.vec3();
            x.angle = r.vec3();
            if (!r.ok() || r.remaining() != 0 || !isFinite(x.pos) || !isFinite(x.angle)) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::BuildRemoved:
            return decodeRefOnly<BuildRemoved>(r);
        case PacketType::PlayerGear: {
            PlayerGear x;
            const std::uint8_t drawn = r.u8();
            const std::size_t count = r.u8();
            if (!r.ok() || drawn > 1 || count > MAX_GEAR_ITEMS) {
                return std::nullopt;
            }
            x.weaponDrawn = drawn == 1;
            x.items.resize(count);
            for (auto& item : x.items) {
                if (!readFormRef(r, item)) {
                    return std::nullopt;
                }
            }
            if (!r.ok() || r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::ItemDropped: {
            ItemDropped x;
            if (!readFormRef(r, x.item) || !readFormRef(r, x.base)) {
                return std::nullopt;
            }
            x.count = static_cast<std::int32_t>(r.u32());
            x.pos = r.vec3();
            if (!r.ok() || r.remaining() != 0 || x.count <= 0 || !isFinite(x.pos)) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::WorldClock: {
            WorldClock x;
            x.gameHour = r.f32();
            const std::uint8_t hasWeather = r.u8();
            if (!r.ok() || hasWeather > 1 || !std::isfinite(x.gameHour) || x.gameHour < 0.0f || x.gameHour > 24.0f) {
                return std::nullopt;
            }
            if (hasWeather) {
                FormRef weather;
                if (!readFormRef(r, weather)) {
                    return std::nullopt;
                }
                x.weather = weather;
            }
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::HeldObjects: {
            HeldObjects x;
            const std::uint8_t hands = r.u8();
            if (!r.ok() || hands > 3) {
                return std::nullopt;
            }
            for (auto [held, bit] : { std::pair{ &x.left, 1 }, std::pair{ &x.right, 2 } }) {
                if ((hands & bit) == 0) {
                    continue;
                }
                HeldObject object;
                if (!readFormRef(r, object.ref)) {
                    return std::nullopt;
                }
                object.pos = r.vec3();
                object.angle = r.vec3();
                if (!r.ok() || !isFinite(object.pos) || !isFinite(object.angle)) {
                    return std::nullopt;
                }
                *held = object;
            }
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::ObjectHit: {
            ObjectHit x;
            if (!readFormRef(r, x.ref)) {
                return std::nullopt;
            }
            x.damage = r.f32();
            if (!r.ok() || r.remaining() != 0 || !std::isfinite(x.damage) || x.damage <= 0.0f) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerTalking: {
            PlayerTalking x;
            const std::uint8_t hasNpc = r.u8();
            if (!r.ok() || hasNpc > 1) {
                return std::nullopt;
            }
            if (hasNpc) {
                FormRef npc;
                if (!readFormRef(r, npc)) {
                    return std::nullopt;
                }
                x.npc = npc;
            }
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerFired: {
            PlayerFired x;
            x.shots = r.u8();
            const std::uint8_t hasSound = r.u8();
            if (!r.ok() || x.shots == 0 || hasSound > 1) {
                return std::nullopt;
            }
            if (hasSound) {
                FormRef sound;
                if (!readFormRef(r, sound)) {
                    return std::nullopt;
                }
                x.sound = sound;
            }
            const std::uint8_t hasMuzzle = r.u8();
            if (!r.ok() || hasMuzzle > 1) {
                return std::nullopt;
            }
            if (hasMuzzle) {
                Muzzle m;
                m.pos = r.vec3();
                m.dir = r.vec3();
                if (!r.ok() || !isFinite(m.pos) || !isFinite(m.dir)) {
                    return std::nullopt;
                }
                x.muzzle = m;
            }
            for (auto* ref : { &x.tail, &x.projectile }) {
                const std::uint8_t has = r.u8();
                if (!r.ok() || has > 1) {
                    return std::nullopt;
                }
                if (has) {
                    FormRef read;
                    if (!readFormRef(r, read)) {
                        return std::nullopt;
                    }
                    *ref = read;
                }
            }
            x.pellets = r.u8();
            if (!r.ok() || x.pellets == 0) {
                return std::nullopt;
            }
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerXP: {
            PlayerXP x;
            x.amount = r.u32();
            if (!r.ok() || r.remaining() != 0 || x.amount == 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::QuestStage: {
            QuestStage x;
            if (!readFormRef(r, x.quest)) {
                return std::nullopt;
            }
            x.stage = r.u16();
            if (!r.ok() || r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerDied: {
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return PlayerDied{};
        }
        case PacketType::PluginList: {
            const std::size_t count = r.u16();
            if (!r.ok() || count > MAX_PLUGINS) {
                return std::nullopt;
            }
            PluginList list;
            list.plugins.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t size = r.u8();
                if (size == 0) {
                    return std::nullopt;
                }
                const std::string name = r.string(size);
                if (!r.ok()) {
                    return std::nullopt;
                }
                list.plugins.push_back(name);
            }
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return list;
        }
        case PacketType::Welcome: {
            Welcome x;
            x.you = r.u8();
            if (!r.ok() || r.remaining() != 0 || x.you == HOST_PLAYER || x.you >= MAX_PLAYERS) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerJoined: {
            PlayerJoined x;
            x.player = r.u8();
            const std::size_t size = r.u8();
            if (!r.ok() || x.player >= MAX_PLAYERS || size > MAX_NAME_LENGTH) {
                return std::nullopt;
            }
            x.name = r.string(size);
            if (!r.ok() || r.remaining() != 0) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::PlayerLeft: {
            PlayerLeft x;
            x.player = r.u8();
            if (!r.ok() || r.remaining() != 0 || x.player >= MAX_PLAYERS) {
                return std::nullopt;
            }
            return x;
        }
        case PacketType::Bye:
            if (r.remaining() != 0) {
                return std::nullopt;
            }
            return Bye{};
        default:
            return std::nullopt;
        }
    }
}
