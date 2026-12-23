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
        constexpr std::uint64_t FLASH_MS = 60;
        constexpr std::uint64_t STREAK_MS = 90;
        constexpr float STREAK_LENGTH = 4000.0f; // game units: about 57 m
        constexpr float STREAK_HALF_WIDTH = 0.6f;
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

        float length(const net::Vec3& v)
        {
            return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        }

        net::Vec3 scaled(const net::Vec3& v, const float s)
        {
            return { v.x * s, v.y * s, v.z * s };
        }

        net::Vec3 cross(const net::Vec3& a, const net::Vec3& b)
        {
            return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        }

        net::Vec3 normalized(const net::Vec3& v)
        {
            const float l = length(v);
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

        void addShot(render::PrimitiveDraw& frame, const net::Muzzle& muzzle, const net::Vec3& viewer, const std::uint64_t age)
        {
            const net::Vec3 dir = normalized(muzzle.dir);
            const net::Vec3 toViewer = normalized(viewer - muzzle.pos);
            // the streak's width, across it as the viewer sees it
            net::Vec3 side = cross(dir, toViewer);
            if (length(side) < 1e-3f) {
                side = cross(dir, { 0.0f, 0.0f, 1.0f });
            }
            side = normalized(side);

            if (age < STREAK_MS) {
                const float fade = 1.0f - static_cast<float>(age) / static_cast<float>(STREAK_MS);
                const net::Vec3 end = muzzle.pos + scaled(dir, STREAK_LENGTH);
                const net::Vec3 w = scaled(side, STREAK_HALF_WIDTH);
                const auto hot = render::Color::rgba(255, 230, 150, static_cast<int>(220 * fade));
                const auto cold = render::Color::rgba(255, 200, 100, 0);
                frame.addQuad(at(muzzle.pos - w), at(muzzle.pos + w), at(end + w), at(end - w), hot, hot, cold, cold);
                frame.addLine(at(muzzle.pos), at(end), render::Color::rgba(255, 220, 140, static_cast<int>(160 * fade)));
            }
            if (age < FLASH_MS) {
                // two crossed squares facing the viewer, a little ahead of the muzzle
                const net::Vec3 up = normalized(cross(toViewer, side));
                const net::Vec3 center = muzzle.pos + scaled(dir, FLASH_SIZE * 0.6f);
                const auto flash = render::Color::rgba(255, 190, 80, 230);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE), scaled(up, FLASH_SIZE * 0.5f), flash);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE * 0.5f), scaled(up, FLASH_SIZE), flash);
                addFacingQuad(frame, center, scaled(side, FLASH_SIZE * 0.35f), scaled(up, FLASH_SIZE * 0.35f), render::Color::rgba(255, 250, 220, 255));
            }
        }

        void addMarker(render::PrimitiveDraw& frame, const net::Vec3& head, const net::Vec3& viewer, const std::string& name, const float distance)
        {
            const net::Vec3 toViewer = normalized(viewer - head);
            const net::Vec3 side = normalized(cross({ 0.0f, 0.0f, 1.0f }, toViewer));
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

    void PlayerOverlay::addShot(const net::Muzzle& muzzle, const std::uint64_t showAtMs)
    {
        if (_shots.size() >= MAX_SHOTS) {
            _shots.erase(_shots.begin());
        }
        _shots.push_back({ muzzle, showAtMs });
    }

    void PlayerOverlay::update(const std::uint64_t nowMs, const std::optional<net::Vec3>& viewer, const std::vector<Tag>& tags, const Settings& settings)
    {
        std::erase_if(_shots, [&](const Shot& shot) {
            return nowMs >= shot.startMs + STREAK_MS;
        });

        render::PrimitiveDraw world;
        render::PrimitiveDraw markers;
        if (viewer) {
            world.viewerPosition = at(*viewer);
            markers.viewerPosition = world.viewerPosition;
            if (settings.shots) {
                for (const auto& shot : _shots) {
                    if (nowMs >= shot.startMs) {
                        addShot(world, shot.muzzle, *viewer, nowMs - shot.startMs);
                    }
                }
            }
            for (const auto& tag : tags) {
                const float distance = length(tag.head - *viewer);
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
