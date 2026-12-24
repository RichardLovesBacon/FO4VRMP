# FO4VR Multiplayer

> See and be seen by another Fallout 4 VR player in your world.

**Early and barely tested in game.** Two players link over the network. Each sees the other as a
character that walks where they walk, with its head turning with their headset and its arms reaching
for their controllers. The host's game runs the characters around you: in the joining game they
follow it, damage and kills are shared both ways, and the host's enemies can hurt the joining player. Items picked up, containers looted, doors opened and locks picked are shared too; quests
and the rest of the world stay each player's own. Use Discord or similar for voice.

Built on the [FO4 Common Framework](https://github.com/ArthurHub/FO4-CommonFramework).

## Features

- Host or join by IP address, over UDP (ENet), with a LAN, port forwarding or a VPN such as Tailscale
- Up to four players: one hosts and up to three join; the host passes on what each player sends to the others
- The other player's head and arms follow their headset and controllers (two-bone arm IK)
- Movement smoothed over a short delay, so late or lost packets don't make them jitter
- Their character shows only while you're in the same interior cell or the same worldspace
- Shared enemy damage and deaths: an enemy you hurt or kill is hurt or killed in the other player's game too
- Shared characters: the joining game's NPCs and enemies walk where the host's are, including ones the host's game spawned
- Gear: each player's stand-in wears and holds what they do, draws its weapon with them, and sounds their gunshots
- See who the other player is talking to; the character turns to face them
- Dropped items appear for the other player; time of day and weather follow the host's
- Shared settlement building: what either player builds, moves or scraps at a workshop changes in both games
- Characters kept where the host has them: one that drifts more than about 2 m in the joining player's game is moved
  back to the host's place
- Shared world changes: items picked up, items taken from or put in containers, doors, harvested plants and picked locks
- Their shots seen: a flash at the gun and a streak where each shot went
- Name tags over the other players' heads, and markers that show where they are through walls and from afar
- Shared kill XP: the XP one player gets for a kill, the others get too
- "Go to a player" in Mods Config FO4 VR's quick launch: takes you to another player, the next one on each press
- Shared explosions: a car or barrel you shoot takes the same damage in the other game, so it burns and blows up there too
- Made to work with [Heisenberg](https://www.nexusmods.com/fallout4/mods/99105): what you hold is seen in your hand, what
  you stash by hand is picked up in both games, and what you put down or throw by hand ends up in the same place in both
- A mirror test, and a `fakepeer` tool that plays a second player, for testing with one headset

## Requirements

- [Fallout 4 VR](https://store.steampowered.com/app/611660/) 1.2.72
- [Fallout 4 VR Script Extender (F4SEVR)](https://f4se.silverlock.org/)
- [VR Address Library for F4SEVR](https://www.nexusmods.com/fallout4/mods/64879)
- Both players on the same version of this mod

Recommended:

- [Mods Config FO4 VR](https://www.nexusmods.com/games/fallout4/mods/110945): the mod's settings in the game's menu
- [Buffout 4 NG](https://github.com/alandtse/Buffout4/releases): a crash log if the game crashes

Optional: [Heisenberg](https://www.nexusmods.com/fallout4/mods/99105), to pick things up with your hands, with
[FRIK](https://github.com/rollingrock/Fallout-4-VR-Body/releases), which it needs. Both players should have it, or neither.

`tools\install-mods.cmd` downloads and installs all of these (Heisenberg with `-WithHeisenberg`, the Steam Frame controller binding with `-WithSteamFrame`, the Index controller fix with `-WithIndexFix`, Creation Club packs from your own flat Fallout 4 with `-WithCreationClub`): see
[the setup guide](docs/SETUP.md#2-set-up-the-game-once).

## Installation

**With a mod manager (recommended):** install the release archive with Mod Organizer 2 or Vortex and
enable it. Launch the game through F4SEVR (`f4sevr_loader.exe`).

**Manual:** extract the archive into your `Fallout 4 VR` folder so the plugin lands at
`Data\F4SE\Plugins\FO4VRMP.dll`, then launch through F4SEVR.

## Configuration

Settings live in a TOML file created on first run at:

```
%USERPROFILE%\Documents\My Games\Fallout4VR\Mods_Config\FO4VRMP\FO4VRMP.toml
```

Edits apply **live** while the game is running — no restart needed. With
[Mods Config FO4 VR](https://github.com/ArthurHub/FO4-Mods-Config) installed, the settings are also on FO4VR Multiplayer's
page of its in-game menu.

| Key | Default | What it does |
| --- | --- | --- |
| `sMode` | `"off"` | `"host"`, `"join"`, `"mirror"` (a test copy of you, no network) or `"off"` |
| `sAddress` | `"127.0.0.1"` | For `join`: the host's IP address or name |
| `iPort` | `27960` | The UDP port the host listens on |
| `sPlayerName` | `"Player"` | Your name, as the other players see it; each player needs a different one |
| `iSendRateHz` | `30` | Pose updates sent per second |
| `iSmoothingDelayMs` | `100` | How far behind the other player their body moves |
| `bDriveBones` | `true` | Head and arms follow the headset and controllers |
| `sAvatarPlugin`, `iAvatarFormID` | `"Fallout4.esm"`, `0x7` | The NPC that stands in for the other player |
| `fMirrorDistance` | `140.0` | Mirror test: how far in front of you your copy stands |
| `bShareEnemies` | `true` | Damage and kills on enemies happen in both games |
| `bShareWorld` | `true` | Items picked up, containers, doors and picked locks change in both games |
| `bShareBuilding` | `true` | Settlement building: what you build, move or scrap at a workshop changes in both games (read at game start) |
| `bShareXP` | `true` | The XP for a kill goes to every player |
| `bShareQuests` | `true` | A stage a Pip-Boy quest reaches is set in the other games, where that quest is running and behind (off at game start: quest stages aren't listened to) |
| `bWatchSpeech` | `true` | Log who speaks which line; off at game start, the spoken-line events aren't listened to |
| `bAvatarAIOff` | `false` | The other player's character has its AI off instead of being held in place: it walks instead of sliding, but in one test it wasn't seen at all (when it is next placed) |
| `bFixHeisenbergInput` | `true` | Skip Heisenberg 0.8.6's input context check, which reads VR's ControlMap at flat Fallout 4's offsets and crashed some games on the first frame after a load (read at game start) |
| `bStopShotSounds` | `true` | The other players' gunshot sounds are stopped soon after they play, as an automatic's is a loop; off if the game crashes when someone fires (a minigun's sound then keeps going) |
| `bEarlyWalkSpeed` | `true` | The other players' characters and the host's actors in a joining game get their walk speed at the start of each animation update, from a hook in the game, so their legs walk instead of sliding; off if the game crashes while someone walks |
| `bReturnAfterDeath` | `true` | After you die and a save loads, you are taken back to the other player |
| `bShowShots` | `true` | A flash and a streak for the other players' shots |
| `bNameTags` | `true` | The other players' names over their heads |
| `bPlayerMarkers` | `true` | Markers for the other players through walls and from afar (past 15 m) |

Logging and debug keys: [debug-config guide](https://github.com/ArthurHub/FO4-CommonFramework/blob/main/docs/debug-config.md).
The log is `Documents\My Games\Fallout4VR\F4SE\FO4VRMP.log`.

## Building from source

Needs Visual Studio 2022 or 2026 (x64), CMake 4.2+ and `VCPKG_ROOT` set to a vcpkg checkout; the
framework's [Creating a new mod](https://github.com/ArthurHub/FO4-CommonFramework/blob/main/docs/creating-a-new-mod.md)
guide has the full toolchain.

```sh
git clone --recurse-submodules <your-repo-url>
cd FO4VRMP
cmake --preset default                  # VS 2026, the solution is build/FO4VRMP.slnx; the vs2022 preset for VS 2022
cmake --build --preset release          # or debug
ctest --test-dir build -C Release       # the unit tests
cmake --build --preset package          # a versioned .7z in build/package/, ready for a mod manager
```

- **First time?** [docs/SETUP.md](docs/SETUP.md) walks through installing the tools, building, and testing in game step by step.
- **Without Visual Studio:** the network code, its tests and `fakepeer` build on any OS from [host/](host/CMakeLists.txt).
- **Profiling:** the `tracy` preset is a Release build whose perf sites are also [Tracy](https://github.com/wolfpld/tracy) zones.
- **Code style:** [pre-commit](https://pre-commit.com/) runs clang-format for C++ and Prettier for JSON (`.prettierrc.json`;
  JSON under `data/config/` keeps its layout), and checks the config spec against the shipped config with the framework's
  [config spec checker](external/FO4-CommonFramework/tools/config-spec-check/README.md). Run `pre-commit install` once
  after cloning.
- **CI:** the same checks, a Release build, the unit tests and the config spec check run on GitHub for each push and
  pull request to `main`.

## Support

Open an issue on this repository with your `FO4VRMP.log`.


## Credits

- Built on the [FO4 Common Framework](https://github.com/ArthurHub/FO4-CommonFramework) by Arthur T.
- [ENet](https://github.com/lsalzman/enet) by Lee Salzman (MIT), the network library.
- [FRIK](https://github.com/ArthurHub/F4VR-FRIK), whose handling of the VR player's nodes showed the way.

## License

[GPL-3.0-or-later](LICENSE) WITH [Modding Exception AND GPL-3.0 Linking Exception (with Corresponding Source)](EXCEPTIONS.md).
Specifically, the Modded Code is Fallout 4 and Fallout 4 VR, and the Modding Libraries are
[F4SE and F4SEVR](https://f4se.silverlock.org/) and Windows.

TODO: confirm your license. These are the framework's terms: the framework and FO4-CommonLib are linked into
the mod's DLL, so the mod stays under the GPL-3.0-or-later (or a GPL-compatible license), with its source
released with its binaries. Keep `EXCEPTIONS.md` beside `LICENSE`: it is what lets a GPL mod link with the
game and F4SE.
