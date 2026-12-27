#include "GearSync.h"

#include <algorithm>
#include <format>
#include <unordered_set>

#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "game/Convert.h"
#include "game/FormRefs.h"
#include "game/GameActors.h"
#include "game/ShotSounds.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr std::uint64_t GEAR_CHECK_MS = 300;

        // A node's forward (its +Y, which a gun's barrel points along) in the world
        net::Vec3 forwardOf(const RE::NiAVObject* node)
        {
            const auto& m = node->world.rotate;
            return { m.entry[1][0], m.entry[1][1], m.entry[1][2] };
        }

        // Where the drawn weapon's shots leave it, and the way they go: its ProjectileNode, else the weapon itself
        std::optional<net::Muzzle> muzzleOf()
        {
            const auto weapon = game::getWeaponNode();
            if (!weapon) {
                return std::nullopt;
            }
            const RE::NiAVObject* node = weapon;
            if (const auto projectile = RE::NiNodeUtils::FindNode(weapon, "ProjectileNode")) {
                node = projectile;
            }
            return net::Muzzle{ convert::toNet(node->world.translate), forwardOf(node) };
        }

        // Calls `visit` for each item in `ref`'s inventory with its count and whether some of it is equipped
        template <class Visit>
        void forEachItem(RE::TESObjectREFR* ref, Visit visit)
        {
            const auto list = ref ? ref->inventoryList : nullptr;
            if (!list || !list->rwLock.try_lock_read()) {
                return;
            }
            for (const auto& item : list->data) {
                if (!item.object) {
                    continue;
                }
                std::uint32_t count = 0;
                bool equipped = false;
                for (auto stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    count += stack->GetCount();
                    equipped = equipped || stack->IsEquipped();
                }
                visit(item.object, count, equipped);
            }
            list->rwLock.unlock_read();
        }

        net::PlayerGear readGear(RE::PlayerCharacter* player)
        {
            net::PlayerGear gear;
            RE::TESObjectWEAP* weapon = nullptr;
            forEachItem(player, [&](RE::TESBoundObject* object, std::uint32_t, const bool equipped) {
                if (!equipped || gear.items.size() >= net::MAX_GEAR_ITEMS) {
                    return;
                }
                if (object->GetFormType() == RE::ENUM_FORM_ID::kWEAP) {
                    weapon = object->As<RE::TESObjectWEAP>();
                    return;
                }
                if (object->GetFormType() != RE::ENUM_FORM_ID::kARMO) {
                    return;
                }
                if (const auto ref = forms::refOf(object->GetFormID())) {
                    gear.items.push_back(*ref);
                }
            });
            // the weapon last, so it is equipped after the clothes
            if (weapon) {
                if (const auto ref = forms::refOf(weapon->GetFormID())) {
                    gear.items.push_back(*ref);
                }
            }
            gear.weaponDrawn = player->GetWeaponMagicDrawn();
            return gear;
        }

        std::uint32_t countOf(RE::TESObjectREFR* ref, const RE::TESBoundObject* object)
        {
            std::uint32_t total = 0;
            forEachItem(ref, [&](const RE::TESBoundObject* item, const std::uint32_t count, bool) {
                if (item == object) {
                    total += count;
                }
            });
            return total;
        }
    }

    // ---- local

    void GearSync::updateLocal(net::Session& session, const std::uint64_t nowMs)
    {
        const auto player = game::getPlayer();
        if (!player) {
            return;
        }

        if (nowMs >= _nextSentSummaryMs) {
            _nextSentSummaryMs = nowMs + 30000;
            if (_shotsSent) {
                logger::info("GearSync: {} of your shots sent in the last 30 s", _shotsSent);
            }
            _shotsSent = 0;
        }

        if (nowMs >= _nextGearCheckMs) {
            _nextGearCheckMs = nowMs + GEAR_CHECK_MS;
            const auto gear = readGear(player);
            if (gear != _sentGear) {
                logger::info("GearSync: your gear changed: {} items, weapon {}", gear.items.size(), gear.weaponDrawn ? "out" : "away");
                session.sendPlayerGear(gear);
                _sentGear = gear;
            }
        }

        // a shot takes a round from the inventory at once (reloading doesn't): the ammo of the drawn weapon going
        // down is a shot. Melee weapons and ones with no ammo aren't heard.
        const auto weapon = player->GetWeaponMagicDrawn() ? game::getEquippedWeapon() : nullptr;
        const auto ammo = weapon ? weapon->weaponData.ammo : nullptr;
        if (!ammo) {
            _ammoWeapon = nullptr;
            _ammoCount.reset();
            return;
        }
        const auto count = countOf(player, ammo);
        if (weapon == _ammoWeapon && _ammoCount && count < *_ammoCount) {
            const auto shots = std::min<std::uint32_t>(*_ammoCount - count, 255);
            const auto sound = actors::attackSoundOf(player);
            const auto tail = actors::attackTailOf(player);
            int pellets = 1;
            const auto projectile = actors::projectileOf(player, pellets);
            const auto muzzle = muzzleOf();
            session.sendPlayerFired({ static_cast<std::uint8_t>(shots),
                sound ? forms::refOf(sound->GetFormID()) : std::nullopt,
                muzzle,
                tail ? forms::refOf(tail->GetFormID()) : std::nullopt,
                projectile ? forms::refOf(projectile->GetFormID()) : std::nullopt,
                static_cast<std::uint8_t>(std::clamp(pellets, 1, 32)) });
            if (!_shotKindLogged) {
                _shotKindLogged = true;
                logger::info("GearSync: your weapon's shot: sound {:08X}, far echo {}, projectile {}, {} at once",
                    sound ? sound->GetFormID() : 0,
                    tail ? std::format("{:08X}", tail->GetFormID()) : "none",
                    projectile ? std::format("{:08X}", projectile->GetFormID()) : "none",
                    pellets);
            }
            if (!_muzzleLogged) {
                _muzzleLogged = true;
                // for checking the streak's way: it should be near where the head looks when aiming down the sights
                const auto camera = game::getPlayerCamera();
                const auto look = camera && camera->cameraRoot ? forwardOf(camera->cameraRoot.get()) : net::Vec3{};
                if (muzzle) {
                    logger::info("GearSync: your first shot left the gun at ({:.0f}, {:.0f}, {:.0f}) going ({:.2f}, {:.2f}, {:.2f}); your head looks ({:.2f}, {:.2f}, {:.2f})",
                        muzzle->pos.x,
                        muzzle->pos.y,
                        muzzle->pos.z,
                        muzzle->dir.x,
                        muzzle->dir.y,
                        muzzle->dir.z,
                        look.x,
                        look.y,
                        look.z);
                } else {
                    logger::info("GearSync: your weapon's node wasn't found, so your shots are heard but not seen");
                }
            }
            if (!sound && !_noLocalSoundLogged) {
                _noLocalSoundLogged = true;
                logger::info("GearSync: your weapon has no attack sound the game gives, so the other player hears it with their stand-in's weapon");
            }
            _shotsSent += static_cast<int>(shots);
        }
        _ammoWeapon = weapon;
        _ammoCount = count;
    }

    void GearSync::resend()
    {
        _sentGear.reset();
        _nextGearCheckMs = 0;
    }

    // ---- remote

    void GearSync::applyRemote(const net::PlayerGear& gear)
    {
        if (gear == _remoteGear) {
            return;
        }
        logger::info("GearSync: the other player's gear changed: {} items, weapon {}", gear.items.size(), gear.weaponDrawn ? "out" : "away");
        _remoteGear = gear;
        _remoteGearChanged = true;
    }

    void GearSync::updateAvatar(RE::Actor* avatar, const std::uint64_t nowMs)
    {
        if (!avatar || !_remoteGear) {
            return;
        }

        // a new stand-in starts in its base's outfit: stripped first
        const bool fresh = avatar->GetFormID() != _dressedAvatar;
        if (fresh || _remoteGearChanged) {
            if (fresh) {
                game::callPapyrusMethod(avatar, "UnequipAll");
                _equipped.clear();
                _dressedAvatar = avatar->GetFormID();
            }
            std::unordered_set<RE::TESFormID> wanted;
            RE::TESObjectWEAP* weapon = nullptr;
            int missing = 0;
            for (const auto& item : _remoteGear->items) {
                const auto form = forms::lookup(item);
                if (!form || (form->GetFormType() != RE::ENUM_FORM_ID::kARMO && form->GetFormType() != RE::ENUM_FORM_ID::kWEAP)) {
                    ++missing;
                    continue;
                }
                wanted.insert(form->GetFormID());
                if (form->GetFormType() == RE::ENUM_FORM_ID::kWEAP) {
                    weapon = form->As<RE::TESObjectWEAP>();
                }
            }
            for (const auto id : _equipped) {
                if (!wanted.contains(id)) {
                    game::callPapyrusMethod(avatar, "UnequipItem", RE::TESForm::GetFormByID(id), false, true);
                }
            }
            for (const auto& item : _remoteGear->items) {
                const auto form = forms::lookup(item);
                if (form && wanted.contains(form->GetFormID()) && !_equipped.contains(form->GetFormID())) {
                    // EquipItem gives the stand-in the item first if it hasn't one
                    game::callPapyrusMethod(avatar, "EquipItem", form, true, true);
                }
            }
            if (missing) {
                logger::info("GearSync: {} of the other player's items aren't in this game", missing);
            }
            _equipped = std::move(wanted);
            _remoteWeapon = weapon;
            _remoteGearChanged = false;
            _drawTries = 0;
            _lastDrawMethod = DrawMethod::None;
            _nextWeaponCheckMs = nowMs + 1000; // equipping takes a moment
        }

        // weapon out or away, as theirs is; asked again a few times, as equipping can put it away. Not for ever: each
        // ask restarts the draw animation, which over and over looks like an idle starting again
        if (nowMs >= _nextWeaponCheckMs) {
            _nextWeaponCheckMs = nowMs + 1000;
            if (avatar->GetWeaponMagicDrawn() != _remoteGear->weaponDrawn) {
                ++_drawMismatches;
                // the native call first; it hasn't drawn a held-in-place stand-in's weapon yet, so then Papyrus's
                // DrawWeapon (it can only draw: putting away stays the native call's)
                if (_drawTries < 2 || (_drawTries < 4 && !_remoteGear->weaponDrawn)) {
                    ++_drawTries;
                    _lastDrawMethod = DrawMethod::Native;
                    avatar->DrawWeaponMagicHands(_remoteGear->weaponDrawn);
                } else if (_drawTries < 4) {
                    ++_drawTries;
                    _lastDrawMethod = DrawMethod::Papyrus;
                    game::callPapyrusMethod(avatar, "DrawWeapon");
                }
            } else if (_lastDrawMethod != DrawMethod::None) {
                ++(_lastDrawMethod == DrawMethod::Native ? _drawnByNative : _drawnByPapyrus);
                _lastDrawMethod = DrawMethod::None;
            }
        }

        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_shotsHeard) {
                logger::info("GearSync: {} of the other player's shots heard in the last 30 s, {} far echoes played", _shotsHeard, _tailsPlayed);
            }
            _shotsHeard = 0;
            _tailsPlayed = 0;
            if (_drawMismatches) {
                logger::info("GearSync: the stand-in's weapon was {} when the other player's was {}, {} times in the last 30 s",
                    _remoteGear->weaponDrawn ? "away" : "out",
                    _remoteGear->weaponDrawn ? "out" : "away",
                    _drawMismatches);
            }
            if (_drawnByNative || _drawnByPapyrus) {
                logger::info("GearSync: the stand-in's weapon matched after asking {} times with DrawWeaponMagicHands, {} times with Papyrus DrawWeapon, in the last 30 s",
                    _drawnByNative,
                    _drawnByPapyrus);
            }
            _drawMismatches = 0;
            _drawnByNative = 0;
            _drawnByPapyrus = 0;
        }
    }

    void GearSync::applyRemote(const net::PlayerFired& fired, RE::Actor* avatar)
    {
        if (!avatar) {
            return;
        }
        // the sound their weapon makes in their game, else the one the stand-in's makes here
        const auto sent = fired.sound ? forms::lookup(*fired.sound) : nullptr;
        auto sound = sent ? sent->As<RE::BGSSoundDescriptorForm>() : nullptr;
        if (!sound) {
            sound = actors::attackSoundOf(avatar);
        }
        if (!sound && _remoteWeapon) {
            sound = _remoteWeapon->weaponData.attackSound;
        }
        if (!sound) {
            if (!_noRemoteSoundLogged) {
                _noRemoteSoundLogged = true;
                logger::info("GearSync: the other player fired, but no sound was found for it (sent {}, stand-in's weapon {})",
                    fired.sound ? forms::describe(*fired.sound) : "none",
                    _remoteWeapon ? std::format("{:08X}", _remoteWeapon->GetFormID()) : "none");
            }
            return;
        }
        // an automatic's burst comes as one report: up to three shots are sounded
        for (int i = 0; i < std::min<int>(fired.shots, 3); ++i) {
            shot_sounds::play(sound, avatar);
        }
        // and outdoors the far echo, which carries much farther than the shot itself, as an NPC's does
        const auto tailForm = fired.tail ? forms::lookup(*fired.tail) : nullptr;
        auto tail = tailForm ? tailForm->As<RE::BGSSoundDescriptorForm>() : nullptr;
        if (!tail) {
            tail = actors::attackTailOf(avatar);
        }
        const auto cell = avatar->GetParentCell();
        if (tail && (!cell || cell->IsExterior())) {
            game::callPapyrusMethod(tail, "Play", static_cast<RE::TESObjectREFR*>(avatar));
            ++_tailsPlayed;
        }
        _shotsHeard += fired.shots;
    }

    PlayerOverlay::ShotLook GearSync::shotLook(const net::PlayerFired& fired, RE::Actor* avatar)
    {
        PlayerOverlay::ShotLook look;
        look.pellets = fired.pellets;
        const auto form = fired.projectile ? forms::lookup(*fired.projectile) : nullptr;
        auto projectile = form ? form->As<RE::BGSProjectile>() : nullptr;
        if (!projectile) {
            int pellets = 1;
            projectile = actors::projectileOf(avatar, pellets);
        }
        if (!projectile) {
            return look;
        }
        const auto& data = projectile->data;
        look.speed = data.speed;
        if (data.range > 0.0f) {
            look.range = std::clamp(data.range, 500.0f, 12000.0f);
        }
        // game thread only, as the rest; each projectile once, the first 20
        static std::unordered_set<RE::TESFormID> projectilesLogged;
        if (projectilesLogged.size() < 20 && projectilesLogged.insert(projectile->GetFormID()).second) {
            logger::info("GearSync: the other player's projectile {:08X}: speed {:.0f}, range {:.0f}, {}",
                projectile->GetFormID(),
                data.speed,
                data.range,
                data.light ? "glows" : "no light");
        }
        if (data.muzzleFlashLight) {
            const auto& c = data.muzzleFlashLight->data.color;
            look.flash = { c.red, c.green, c.blue };
        }
        if (data.light) {
            const auto& c = data.light->data.color;
            look.bolt = { c.red, c.green, c.blue };
            look.glows = true;
        }
        if (data.muzzleFlashDuration > 0.0f) {
            look.flashMs = static_cast<std::uint64_t>(std::clamp(data.muzzleFlashDuration * 1000.0f, 30.0f, 150.0f));
        }
        return look;
    }

    void GearSync::clearRemote()
    {
        _remoteGear.reset();
        _remoteGearChanged = false;
        _dressedAvatar = 0;
        _equipped.clear();
        _remoteWeapon = nullptr;
    }
}
