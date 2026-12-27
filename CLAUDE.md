# CLAUDE.md

FO4VR Multiplayer (`FO4VRMP`) is a C++23 F4SE plugin for Fallout 4 VR, built on the [FO4 Common Framework](external/FO4-CommonFramework/README.md).

Multiplayer for up to four players over ENet: one hosts, up to three join, and the host relays each player's packets to the others. Each player sends their pose (feet and heading, headset, both controllers) ~30 times a second and sees each other player as an NPC placed with PlaceAtMe, moved to their feet each frame, with its head turned and arms bent (two-bone IK) toward the headset and controllers. Enemies (the host's game moves them), the world, building, gear, gunshots, conversations and Heisenberg hands are shared too. The plan and its steps: `docs/SETUP.md`.

## Build and test

Needs `VCPKG_ROOT` set, Visual Studio 2022 or 2026 (x64), CMake 4.2+, and `git submodule update --init --recursive`.

```bash
cmake --preset default                                    # VS 2026; the vs2022 preset for VS 2022
cmake --build --preset release                            # or debug / tracy / package
ctest --test-dir build -C Release --output-on-failure     # the unit tests
```

- **Presets:** `default` is `cmake-dev + vcpkg + windows + vs2026`, and the `release` / `debug` / `tracy` / `package` build presets build it into `build/`. `tracy` is Release with the Tracy profiler client. In-source builds are blocked.
- **Copy to the game:** `CMakeUserPresets.json` (git-ignored, from `CMakeUserPresets.json.template`) defines a `custom` preset whose `POST_BUILD_COPY_PLUGIN` and `COPY_PLUGIN_BASE_PATH` copy the DLL and PDB to `<path>/F4SE/Plugins/` and `data/mod/`'s content to `<path>/` on each build, for each of several `;`-separated paths (the framework's `f4cf_copy_to_game`, `cmake/copy-to-game.cmake`). The data is copied on every build, even when the DLL is up to date, and only the files that changed; a file deleted from `data/mod/` stays in the game folder. `COPY_PLUGIN_CONFIGURATIONS` limits it to some configurations: `all` (default) or a list such as `Release;Tracy`.
- **Packaging** is its own target, `package_mod` (the `package` preset): it builds the plugin if needed and runs `cmake/package.cmake`, which writes a versioned `.7z` of the DLL and `data/mod/` to `build/package/`. A non-Release archive has the configuration in its name.
- **CI:** `.github/workflows/build.yml` builds Release and runs the unit tests on each push and pull request to `main`; `maintenance.yml` runs pre-commit there and commits its fixes back (a fork's pull request is only checked).

### Without Windows: the host build

`src/net`, its tests and fakepeer build with any compiler from [host/CMakeLists.txt](host/CMakeLists.txt), which fetches Catch2 and ENet. On the Linux box this is developed on there's no system compiler: `.venv/` holds CMake, Ninja and Zig, `.venv/bin/zig-cc`/`zig-c++`/`zig-ar`/`zig-ranlib` wrap Zig, and `host/check.sh` builds and runs the tests (configure `build-host/` first, as at the top of `host/CMakeLists.txt`, with `CC=zig-cc CXX=zig-c++ -DCMAKE_AR=.../zig-ar -DCMAKE_RANLIB=.../zig-ranlib`). `build-syntax/check.sh <file.cpp>` is a syntax-only clang check of the Windows plugin sources against the real CommonLibF4 headers (mingw target, header deps cloned in `build-syntax/deps`, case shims in `build-syntax/shim`): the libraries' own errors are noise, so only look at errors in `src/` and `tests/` (`grep -E "^(src|tests)/.*error"`). It is not a build; the real one is Visual Studio's.

### Unit tests

Catch2, in two executables set up in [tests/CMakeLists.txt](tests/CMakeLists.txt), where a new test file and the sources it covers are listed ([the framework's guide](external/FO4-CommonFramework/docs/mod-tests.md)). `MOD_BUILD_TESTS` (ON) builds them.

- `tests/<area>/*Tests.cpp`: **plain std** logic, compiled with the sources it covers and no PCH, F4SE or CommonLibF4. The first choice: keep game-independent logic in a plain-std file of its own and test it here.
- `tests/linked/<area>/*Tests.cpp`: code that needs the framework and CommonLibF4, linked with them and the mod's embedded resources. There is no game in the process: a test that calls the game crashes with an access violation, so nodes, forms, the player and OpenVR stay out of reach.
- The mod's name and the folder start each test's CTest name (`FO4VRMP: linked: Config: ...`), which the VS Code Testing panel shows as a tree. A test file's name is unique across the folders.

Behavior in the game is tested by hand, in the game.

## Code style

- After editing code, run `pre-commit run --files <changed files>`: clang-format for `src/` and `tests/`, Prettier for JSON outside `data/config/`, and the repo's other checks (`.pre-commit-config.yaml`). After cloning, `pre-commit install` once.
- clang-format (`.clang-format`): 180 columns, 4-space indent, CRLF, `T* p`, indented namespaces, braces on their own line for classes, functions and namespaces.
- camelCase variables and functions, PascalCase types; all project code in `namespace fo4vrmp`.
- Log with the framework's `logger::trace/debug/info/warn/error`.
- Widely used includes go in the precompiled header [src/PCH.h](src/PCH.h).

## Architecture

[src/FO4VRMP.cpp](src/FO4VRMP.cpp) holds the F4SE exports, which forward to the mod class: a `ModBase` subclass (global `g_fo4vrmp`) implementing the framework's lifecycle hooks:

- `onModLoaded()`: F4SE load; register Papyrus functions and install hooks.
- `onGameLoaded()`: once, when the game finishes loading.
- `onGameSessionLoaded()`: on a new game and on every save load.
- `onGameSessionUnloading()`: optional, before each new game and save load, while the old world is still there.
- `onFrameUpdate()`: every frame, at the main menu and while a game loads too: it returns early while `game::isPlayerLoaded()` is false.

| Component  | Files                                                 | Responsibility                                                                    |
| ---------- | ----------------------------------------------------- | --------------------------------------------------------------------------------- |
| **FO4VRMP**  | [src/FO4VRMP.h](src/FO4VRMP.h) / [.cpp](src/FO4VRMP.cpp)    | The mod class, the F4SE entry points; each frame: (re)starts the link on a config change, polls it, sends the local pose, samples the remote one, drives the avatar |
| **Config** | [src/Config.h](src/Config.h) / [.cpp](src/Config.cpp) | The mod's TOML config through `ConfigBase` (global `g_config`), reloaded live      |
| **net** (plain std) | [src/net/](src/net/) | `Protocol` (wire format), `PoseBuffer` (smoothing), `Session` (ENet link), `MathTypes`, `ArmIK`, `FakePeerScript` (fakepeer's and the mirror test's poses). Built as the `fo4vrmp_net` library from [cmake/net.cmake](cmake/net.cmake) |
| **LocalPose** | [src/game/LocalPose.h](src/game/LocalPose.h) | Reads the player's pose from the game; `spaceIdOf` |
| **RemoteAvatar** | [src/game/RemoteAvatar.h](src/game/RemoteAvatar.h) | Places, moves and removes the NPC, drives its Head and arm bones; one left without a body near the player (in its old cell after a fast travel) is moved to them, and placed again after a few tries |
| **Convert** | [src/game/Convert.h](src/game/Convert.h) | Game types to pose types; NiMatrix3 is stored transposed from the column-vector form the pose types use |
| **PlayerOverlay** | [src/game/PlayerOverlay.h](src/game/PlayerOverlay.h) | The other players' shots (flash and streak), name tags and markers, drawn with the framework's overlay layers |
| **ActorSync** | [src/game/ActorSync.h](src/game/ActorSync.h) | The host's game runs the actors near the players: it sends their states (and the actors it spawned, for copying); the joining game moves its own as puppets, held in place, and brings ones with no body to where the host has them |
| **EnemySync** | [src/game/EnemySync.h](src/game/EnemySync.h) | Health lost and deaths of actors both games have, given to the same actor in the other game |
| **SpawnedActors** | [src/game/SpawnedActors.h](src/game/SpawnedActors.h) | Names for the actors a game spawned as it ran (FFxxxxxx): the host's by form ID, mapped to the joining game's copies |
| **GameActors** | [src/game/GameActors.h](src/game/GameActors.h) | Reading and driving the actors around the player for EnemySync and ActorSync; the stand-ins list; the walk drive (Speed, Direction, move start and stop) |
| **GearSync** | [src/game/GearSync.h](src/game/GearSync.h) | Each stand-in wears and holds what its player does, draws its weapon with them (the native call, then Papyrus DrawWeapon), and sounds their shots |
| **WorldSync** | [src/game/WorldSync.h](src/game/WorldSync.h) | What the player does to the world: pickups, containers, doors, harvests, locks, dropped items |
| **BuildSync** | [src/game/BuildSync.h](src/game/BuildSync.h) | Workshop building: placed, moved and scrapped objects, copied into the other games (CopiedRefs) |
| **CopiedRefs** | [src/game/CopiedRefs.h](src/game/CopiedRefs.h) | Which of this game's references copy another game's, named by their maker; kept in the co-save |
| **DestructSync** | [src/game/DestructSync.h](src/game/DestructSync.h) | The player's hits on destructible objects, done to the same object in the other game with DamageObject |
| **ClockSync** | [src/game/ClockSync.h](src/game/ClockSync.h) | The joining game's time of day and weather kept with the host's |
| **TalkSync** | [src/game/TalkSync.h](src/game/TalkSync.h) | Who each player talks to: a notification for the others, and the host's game turns the character toward a joined player's stand-in |
| **HeisenbergSync** | [src/game/HeisenbergSync.h](src/game/HeisenbergSync.h) | Heisenberg's hands: objects stashed, put down, thrown or held by hand, shared |
| **FormRefs** | [src/game/FormRefs.h](src/game/FormRefs.h) | Naming forms by plugin and form ID so all games agree (`net::FormRef`) |
| **AddressCheck** | [src/game/AddressCheck.h](src/game/AddressCheck.h) | Whether the Address Library has given IDs, without the lookup that stops the game on a miss |
| **XpSync** | [src/game/XpSync.h](src/game/XpSync.h) | Kill XP: the player's kills from the death events, their XP measured by `net::XpMeter`, given to the others with RewardPlayerXP |
| **PluginCheck** | [src/game/PluginCheck.h](src/game/PluginCheck.h) | Each game sends its loaded plugins on linking (PluginList); differences are logged and shown, once per player |
| **QuestSync** | [src/game/QuestSync.h](src/game/QuestSync.h) | Quest stages from the quest stage events, sent for Pip-Boy quests and set (console SetStage) where the quest runs and is behind |
| **CombatShare** | [src/game/CombatShare.h](src/game/CombatShare.h) | The host's enemies set on the other players' characters (Papyrus StartCombat), as those aren't in the player's faction |
| **HeisenbergInputFix** | [src/game/HeisenbergInputFix.h](src/game/HeisenbergInputFix.h) | At game load, skips Heisenberg 0.8.6's input context check, which reads VR's ControlMap at flat offsets and crashes when a flag there is set |
| **EarlyWalk** | [src/game/EarlyWalk.h](src/game/EarlyWalk.h) | The driven characters' walk Speed and Direction, given in a hook on the characters' animation pre-update (vtable slot 0x16), so the game doesn't overwrite them first |
| **ShotSounds** | [src/game/ShotSounds.h](src/game/ShotSounds.h) | The other players' and the host's actors' shot sounds: Papyrus Sound.Play, stopped with StopInstance soon after, as an automatic's is a loop (`bStopShotSounds` off: only played) |
| **SpeechWatch** | [src/game/SpeechWatch.h](src/game/SpeechWatch.h) | Logs who speaks which line (topic info events): the first step to shared dialogue |
| **fakepeer** | [tools/fakepeer/main.cpp](tools/fakepeer/main.cpp) | A console stand-in for the second player |

### Config

[data/config/FO4VRMP.toml](data/config/FO4VRMP.toml) is the shipped config. It is embedded in the DLL (resource `IDR_CONFIG`) and written on first run to `%USERPROFILE%\Documents\My Games\Fallout4VR\Mods_Config\FO4VRMP\FO4VRMP.toml`.

- The main section is `[FO4VRMP]`: it must match `NAME` in `CMakeLists.txt`, which the config reads as both the file name and the default section.
- `[Debug]` holds the framework's keys (log level and pattern, flow flags, data dumps, debug draw): [debug-config.md](external/FO4-CommonFramework/docs/debug-config.md).
- To add a value: a member in `Config.h`, a read in `Config::loadConfigInternal()` (`config[SECTION]["key"].value_or(default)`, the default for a key that is missing or of another type), and the key in the shipped file. Write a float with a decimal point (`1.0`), a string in quotes, and a Windows path in single quotes (`'Textures\FO4VRMP\icon.dds'`), where a backslash is not an escape.
- The file is watched and reloaded on change, applied at the start of the next frame, and `loadConfigInternal()` only reads values (an override loads on its setter's thread). Anything that calls into the engine goes in a `subscribeForConfigChangedEvent` callback, which runs on the game thread before the next frame, or in `onFrameUpdate()`.
- Bump `iVersion` in `[Debug]` when the shipped file changes, so existing users' files are migrated; a value whose type changes is left to `updateConfigToLatestVersionCustom`. Saves go through `saveConfigValue(s)`, which change only the values and keep the file's comments and layout.

### Mod data

`data/mod/` is the mod's game `Data` tree, packaged beside the DLL. `Meshes\FO4VRMP\f4cf\` and `Textures\FO4VRMP\f4cf\` hold the framework's assets (activation sphere, binding icons, shared VR UI icons): ship them as they came, and copy them again from `external/FO4-CommonFramework/mod-template/` when updating the framework. The mod's own assets go beside them.

`data/mod/ModsConfigFO4/Config/FO4VRMP/spec.json` is the mod's page in Mods Config FO4 VR, a config spec of the settings in the TOML. A key added to, renamed in or removed from the TOML changes its row there, with the same default, which pre-commit's `config-spec-check` checks ([the config spec guide](https://github.com/ArthurHub/FO4-Mods-Config/blob/main/docs/for-mod-authors/README.md)).

## Framework

The framework's [CLAUDE.md](external/FO4-CommonFramework/CLAUDE.md) maps its subsystems and lists its traps: most bugs come from running code on the wrong thread (the render, config load, OpenVR and devbench threads) or from a lifetime that ends too soon. Read the matching README, under `external/FO4-CommonFramework/`, before using a subsystem:

| Need                                                         | Read                                                |
| ------------------------------------------------------------ | --------------------------------------------------- |
| Config values, live reload, overrides, migration             | `src/core/config/README.md`                              |
| Controller input, input suppression, haptics                 | `src/vr/input/README.md`                                |
| Rebindable controller bindings                               | `docs/input-binding.md`                             |
| Activation spheres (reach-into-a-zone gestures)              | `docs/activation-spheres.md`, `src/core/game/README.md`  |
| In-world VR UI: panels and buttons from text and images      | `src/vr/vrui/README.md`                                |
| Lines, images and text drawn over the VR view                | `src/core/render/README.md`                              |
| Dear ImGui content on world-space quads, its themed controls | `src/core/imgui/README.md`, `src/core/imgui/controls/README.md` |
| Game state: nodes, skeleton, weapon and menu state, HUD      | `src/core/game/README.md`                                |
| Papyrus: native functions, calling scripts                   | `src/core/game/README.md` (Papyrus)                      |
| Debug draw overlay, the `[Debug]` config keys                | `src/vr/debug/README.md`, `docs/debug-config.md`       |
| Timing a hot path (`F4CF_PERF_SCOPE`), Tracy                 | `src/core/perf/README.md`                                |
| The mod's devbench tool (drive and inspect the running game): keep its description and `state` current as features land | `src/core/devbench/README.md` |
| The mod's page in Mods Config FO4 VR                         | `src/core/modsconfig/README.md`                          |

## License

GPL-3.0-or-later with the Modding Exception (`LICENSE`, `EXCEPTIONS.md`), the framework's terms: the framework and FO4-CommonLib are linked into the DLL. Code or a library added to the mod is under a GPL-compatible license.

## Dependencies

`vcpkg.json` lists them. Its `builtin-baseline` is the framework's, `5cd4931b18d49c77074703cf293a7837ac7506fa`, which CommonLibF4 builds with: keep it, unless CommonLibF4 is verified to build with the new one.
