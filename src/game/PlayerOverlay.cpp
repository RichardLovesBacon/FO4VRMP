#include "PlayerOverlay.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "game/Convert.h"
#include "vr/render/PrimitiveDrawRenderer.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr std::uint64_t STREAK_MS = 90;
        constexpr float STREAK_HALF_WIDTH = 0.6f;
        // slower than this, a projectile is drawn flying (missiles, grenades, and energy bolts that glow); faster, as
        // a streak at once. Bullets are mostly slower than 8000 in the game's data, but are seen as instant there:
        // drawn flying at that speed, they looked slow
        constexpr float FLYING_BELOW_SPEED = 3000.0f;
        constexpr float GLOWING_FLYING_BELOW_SPEED = 8000.0f;

        bool fliesVisibly(const PlayerOverlay::ShotLook& look)
        {
            return look.speed > 0.0f && look.speed < (look.glows ? GLOWING_FLYING_BELOW_SPEED : FLYING_BELOW_SPEED);
        }

        constexpr std::uint64_t LONGEST_FLIGHT_MS = 3000;
        // a shotgun's pellets spread about this much each way (radians)
        constexpr float PELLET_SPREAD = 0.035f;
        constexpr float FLASH_SIZE = 7.0f;
        constexpr float UNITS_PER_METER = 70.0f;
        constexpr float NAME_ABOVE_HEAD = 18.0f;
        // nearer than this a player has a name tag; farther, a marker
        constexpr float MARKER_DISTANCE = 15.0f * UNITS_PER_METER;
        constexpr std::size_t MAX_SHOTS = 64;

        // behind the world: hidden by walls
        render::PrimitiveDrawRenderer& worldLayer()
        {
            static render::PrimitiveDrawRenderer instance("FO4VRMP players", render::DRAW_ORDER_HINTS, true);
            return instance;
        }

        // over the world: the markers
        render::PrimitiveDrawRenderer& markerLayer()
        {
            static render::PrimitiveDrawRenderer instance("FO4VRMP markers", render::DRAW_ORDER_HINTS, false);
            return instance;
        }

        net::Vec3 scaled(const net::Vec3& v, const float s)
        {
            return { v.x * s, v.y * s, v.z * s };
        }

        net::Vec3 normalized(const net::Vec3& v)
        {
            const float l = net::length(v);
            return l > 1e-4f ? scaled(v, 1.0f / l) : net::Vec3{ 0.0f, 0.0f, 1.0f };
        }

        RE::NiPoint3 at(const net::Vec3& v)
        {
            return convert::toGame(v);
        }

        // A quad facing the viewer, its corners `size` from `center` along `right` and `up`
        void addFacingQuad(render::PrimitiveDraw& frame, const net::Vec3& center, const net::Vec3& right, const net::Vec3& up, const render::Color& color)
        {
            frame.addQuad(at(center - right - up), at(center + right - up), at(center + right + up), at(center - right + up), color);
        }

        render::Color rgba(const PlayerOverlay::ShotLook::Rgb& c, const float alpha)
        {
            return render::Color::rgba(c.r, c.g, c.b, static_cast<int>(std::clamp(alpha, 0.0f, 255.0f)));
        }

        // A unit vector across `dir`, as the viewer at `toViewer` sees it
        net::Vec3 acrossSeen(const net::Vec3& dir, const net::Vec3& toViewer)
        {
            net::Vec3 side = net::cross(dir, toViewer);
            if (net::length(side) < 1e-3f) {
                side = net::cross(dir, { 0.0f, 0.0f, 1.0f });
            }
            return normalized(side);
        }

        // A small number from `seed` and `i`, from -1 to 1
        float jitter(const std::uint32_t seed, const std::uint32_t i)
        {
            std::uint32_t x = seed * 747796405u + i * 2891336453u + 1u;
            x ^= x >> 15;
            x *= 2246822519u;
            x ^= x >> 13;
            return static_cast<float>(x & 0xFFFF) / 32767.5f - 1.0f;
        }

        void drawBolt(render::PrimitiveDraw& frame, const net::Vec3& from, const net::Vec3& dir, const net::Vec3& viewer, const PlayerOverlay::ShotLook& look,
            const std::uint64_t age)
        {
            const net::Vec3 side = acrossSeen(dir, normalized(viewer - from));
            const float halfWidth = look.glows ? STREAK_HALF_WIDTH * 2.0f : STREAK_HALF_WIDTH * 0.6f;
            const net::Vec3 w = scaled(side, halfWidth);
            if (fliesVisibly(look)) {
                // flying: a short bright body with a tail, where the projectile has got to
                const float travelled = look.speed * static_cast<float>(age) / 1000.0f;
                if (travelled > look.range) {
                    return;
                }
                const float length = std::clamp(look.speed * 0.04f, 30.0f, 250.0f);
                const net::Vec3 head = from + scaled(dir, travelled);
                const net::Vec3 tail = from + scaled(dir, (std::max)(0.0f, travelled - length));
                frame.addQuad(at(tail - w), at(tail + w), at(head + w), at(head - w), rgba(look.bolt, 0), rgba(look.bolt, 0), rgba(look.bolt, 240), rgba(look.bolt, 240));
                frame.addLine(at(tail), at(head), rgba(look.bolt, 200));
                return;
            }
            if (age >= STREAK_MS) {
                return;
            }
            const float fade = 1.0f - static_cast<float>(age) / static_cast<float>(STREAK_MS);
            const net::Vec3 end = from + scaled(dir, look.range);
            const float alpha = look.glows ? 240.0f : 140.0f;
            frame.addQuad(at(from - w),
                at(from + w),
                at(end + w),
                at(end - w),
                rgba(look.bolt, alpha * fade),
                rgba(look.bolt, alpha * fade),
                rgba(look.bolt, 0),
                rgba(look.bolt, 0));
            frame.addLine(at(from), at(end), rgba(look.bolt, (look.glows ? 200.0f : 100.0f) * fade));
        }

        void drawShot(render::PrimitiveDraw& frame, const net::Muzzle& muzzle, const net::Vec3& viewer, const std::uint64_t age, const PlayerOverlay::ShotLook& look,
            const std::uint32_t seed)
        {
            const net::Vec3 dir = normalized(muzzle.dir);
            const net::Vec3 toViewer = normalized(viewer - muzzle.pos);
            const net::Vec3 side = acrossSeen(dir, toViewer);
            const net::Vec3 up = normalized(net::cross(side, dir));

            for (int i = 0; i < look.pellets; ++i) {
                net::Vec3 pelletDir = dir;
                if (look.pellets > 1) {
                    const auto n = static_cast<std::uint32_t>(i) * 2u;
                    pelletDir = normalized(dir + scaled(side, jitter(seed, n) * PELLET_SPREAD) + scaled(up, jitter(seed, n + 1) * PELLET_SPREAD));
                }
                drawBolt(frame, muzzle.pos, pelletDir, viewer, look, age);
            }

            if (age < look.flashMs) {
                // two crossed squares facing the viewer, a little ahead of the muzzle, in the flash's light
                const net::Vec3 seenUp = normalized(net::cross(toViewer, side));
                const net::Vec3 center = muzzle.pos + scaled(dir, FLASH_SIZE * 0.6f);
                const auto flash = rgba(look.flash, 230);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE), scaled(seenUp, FLASH_SIZE * 0.5f), flash);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE * 0.5f), scaled(seenUp, FLASH_SIZE), flash);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE * 0.35f), scaled(seenUp, FLASH_SIZE * 0.35f), render::Color::rgba(255, 250, 220, 255));
            }
        }

        void addMarker(render::PrimitiveDraw& frame, const net::Vec3& head, const net::Vec3& viewer, const std::string& name, const float distance)
        {
            const net::Vec3 toViewer = normalized(viewer - head);
            const net::Vec3 side = normalized(net::cross({ 0.0f, 0.0f, 1.0f }, toViewer));
            // the marker keeps about the same size on screen however far it is
            const float size = (std::max)(4.0f, distance * 0.012f);
            const net::Vec3 center = head + net::Vec3{ 0.0f, 0.0f, NAME_ABOVE_HEAD + size };
            const net::Vec3 r = scaled(side, size * 0.6f);
            const net::Vec3 u{ 0.0f, 0.0f, size };
            frame.addQuad(at(center - u), at(center + r), at(center + u), at(center - r), render::Color::rgba(90, 200, 255, 200));
            frame.addBillboardText(std::format("{}  {:.0f} m", name, distance / UNITS_PER_METER),
                at(center + u + net::Vec3{ 0.0f, 0.0f, size * 0.5f }),
                render::Color::rgba(200, 235, 255),
                1.6f);
        }
    }

    void PlayerOverlay::addShot(const net::Muzzle& muzzle, const std::uint64_t showAtMs, const ShotLook& look)
    {
        if (_shots.size() >= MAX_SHOTS) {
            _shots.erase(_shots.begin());
        }
        std::uint64_t lastsMs = (std::max)(STREAK_MS, look.flashMs);
        if (fliesVisibly(look)) {
            const auto flightMs = static_cast<std::uint64_t>(look.range / look.speed * 1000.0f);
            lastsMs = (std::max)(lastsMs, (std::min)(flightMs, LONGEST_FLIGHT_MS));
        }
        static std::uint32_t nextSeed = 1;
        _shots.push_back({ muzzle, showAtMs, look, lastsMs, nextSeed++ });
    }

    void PlayerOverlay::update(const std::uint64_t nowMs, const std::optional<net::Vec3>& viewer, const std::vector<Tag>& tags, const Settings& settings)
    {
        std::erase_if(_shots, [&](const Shot& shot) {
            return nowMs >= shot.startMs + shot.lastsMs;
        });

        render::PrimitiveDraw world;
        render::PrimitiveDraw markers;
        if (viewer) {
            world.viewerPosition = at(*viewer);
            markers.viewerPosition = world.viewerPosition;
            if (settings.shots) {
                for (const auto& shot : _shots) {
                    if (nowMs >= shot.startMs) {
                        drawShot(world, shot.muzzle, *viewer, nowMs - shot.startMs, shot.look, shot.seed);
                    }
                }
            }
            for (const auto& tag : tags) {
                const float distance = net::length(tag.head - *viewer);
                if (distance < MARKER_DISTANCE) {
                    if (settings.nameTags) {
                        world.addBillboardText(tag.name, at(tag.head + net::Vec3{ 0.0f, 0.0f, NAME_ABOVE_HEAD }), render::colors::White, 1.6f);
                    }
                } else if (settings.markers) {
                    addMarker(markers, tag.head, *viewer, tag.name, distance);
                }
            }
        }
        if (!settings.shots) {
            _shots.clear();
        }

        // nothing to draw: the layers go dormant, and aren't installed until something is
        const bool any = !world.lines.empty() || !world.triangles.empty() || !world.texts.empty() || !markers.triangles.empty() || !markers.texts.empty();
        if (!any && !_drawing) {
            return;
        }
        _drawing = any;
        worldLayer().ensureInstalled();
        markerLayer().ensureInstalled();
        worldLayer().publish(std::move(world));
        markerLayer().publish(std::move(markers));
    }

    void PlayerOverlay::clear()
    {
        _shots.clear();
    }
}
