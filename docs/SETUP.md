# Setting up, building and testing FO4VR Multiplayer

From a Windows PC with Fallout 4 VR to up to four players in one game, one step at a time. Each step ends with
what you should see. If you see something else, stop there and send the log
(`Documents\My Games\Fallout4VR\F4SE\FO4VRMP.log`) and a description or short clip of what happened.

## 1. Install the tools (once)

1. **Git:** <https://git-scm.com/download/win>. The default options are fine.
2. **Visual Studio 2026 Community:** <https://visualstudio.microsoft.com/>. In the installer, tick the
   **Desktop development with C++** workload.
3. **CMake 4.2 or newer:** <https://cmake.org/download/>, the Windows x64 installer. Tick "Add CMake to the PATH".
   (Visual Studio's own CMake is too old for the framework.)
4. **vcpkg**, the library manager. Open **PowerShell** and run:

   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\vcpkg
   C:\vcpkg\bootstrap-vcpkg.bat
   setx VCPKG_ROOT C:\vcpkg
   ```

   Close PowerShell and open a new one, so it sees `VCPKG_ROOT`.

## 2. Set up the game (once)

Every player does this on their own PC. Close the game first.

**The quick way:** after step 3 below has the code on your PC, run `tools\install-mods.cmd` from PowerShell in the repo
folder (or double-click it for the basics alone). It finds the game through Steam and installs items 2 to 5 below:
F4SEVR, the VR Address Library, Mods Config FO4 VR and Buffout 4 NG, which writes a crash log if the game crashes. Its
options add more:

| Option | What it adds | Who |
| --- | --- | --- |
| `-WithHeisenberg` | Heisenberg (picking things up with your hands) and FRIK (full body), which it needs | everyone, or no one: see step 6d |
| `-WithIndexFix` | fholger's `openvr_api.dll`, which makes the game take Index controllers for Oculus Touch ones, for a binding such as FRIK's | whoever plays with Index controllers |
| `-WithSteamFrame` | SteamFrameControls' SteamVR binding for the Steam Frame controllers (not its plugin) | whoever plays with Steam Frame controllers, even only sometimes |
| `-WithSteamFrameDll` | SteamFrameControls' plugin too (`SteamFrameControls.dll`) | not recommended: with FRIK the controls were better without it |
| `-WithCreationClub -CreationClub <packs>` | Creation Club packs copied from your own flat Fallout 4 (below) | everyone the same packs, or no one |

For example:

```powershell
# a player with Index controllers
tools\install-mods.cmd -WithHeisenberg -WithIndexFix
# a player with Steam Frame controllers, sometimes or always
tools\install-mods.cmd -WithHeisenberg -WithSteamFrame
```

Running it again is safe: it installs the same things again, and the newest version of the ones from GitHub.

- F4SEVR, Buffout 4, FRIK and SteamFrameControls come from their authors' own downloads. The Address Library, Mods Config and
  Heisenberg are only on Nexus Mods, which only lets premium members download through its API. With a premium API key
  (on nexusmods.com: your account, then API keys), pass `-NexusApiKey <key>` and it downloads everything itself. Without
  one it opens each mod's Files page in your browser: click "Manual download" on the main file and it picks the file up
  from your Downloads folder when the download finishes.
- With Mod Organizer 2, add `-Mo2ModsPath "<your MO2 folder>\mods"`: the mods go there, and you tick them in MO2.
- It backs up any file it replaces to `FO4VRMP-backup` in the game folder and lists what it copied in
  `FO4VRMP-mod-install.log`. A mod with an installer that asks questions is left for your mod manager; it says which.
- `-Skip Buffout4` (or `F4SEVR`, `AddressLibrary`, `ModsConfig`, `FRIK`, `Heisenberg`, `SteamFrame`) leaves one out, if
  you already have it.
- With FRIK it also turns on archive invalidation in `Documents\My Games\Fallout4VR\Fallout4Custom.ini` (step 6),
  backing the file up first.

### Controllers

Each player sets up their own controllers: they don't have to match. Turn the controllers on before starting the game,
and don't swap them while it runs: the game can crash. The settings below are all in the game, in the SteamVR dashboard:
**Settings, Controllers, Manage Controller Bindings, Fallout 4 VR**. SteamVR keeps one binding for each kind of
controller, so a PC used with both Index and Steam Frame controllers sets each up once, and SteamVR picks the right one.

- **Valve Index:** with `-WithIndexFix`, the game takes the Index for Oculus Touch controllers, so the sticks work as
  sticks. Keep or pick your binding there (FRIK's, say), and Save. It replaces the game's `openvr_api.dll` (the
  original is in `FO4VRMP-backup`) and sets `fo4_openvr.cfg` beside it: the fix on, and its sharpening filter off, as
  that would wrap the SteamVR compositor our name tags and shots are drawn through. Its author says newer SteamVR may
  not need the fix: without it, choose a binding that makes the Index act as Oculus Touch controllers instead.
- **Index and Steam Frame on one PC:** the fix makes every controller report as Oculus, the Frame's too. The Frame's
  binding acts as Touch controllers anyway, so it should be fine, but it hasn't been tried: if the Frame's buttons
  misbehave, set `"enable_oculus_emulation_fix": false` in `fo4_openvr.cfg` in the game folder while you use it.
- **Steam Frame:** after `-WithSteamFrame`, with the Frame controllers on, choose **Custom**, then **Fallout 4 VR - Steam
  Frame Controls**, and Save. The binding alone makes the game take the Frame controllers for Oculus Touch ones, which
  FRIK supports. SteamFrameControls' plugin is left out: tried with FRIK, the controls were much better without it. If
  an earlier install put `SteamFrameControls.dll` and `SteamFrameControls.ini` in `Data\F4SE\Plugins`, move them out
  (the installer warns when it finds them).

### Other mods: what has to match

Our mod names everything it shares by the plugin it comes from. So:

- **Must match on every PC:** anything with a plugin (`.esm`, `.esp`, `.esl`) that adds or changes items, characters,
  enemies, quests or places, the Creation Club packs among them. If one player lacks a plugin, what comes from it is
  missing or out of step for them. When you link, the mod compares your plugins and says what someone lacks (step 6f).
- **Can differ:** controller bindings, SteamFrameControls' plugin, textures and other looks-only mods, sound, ENB and
  performance settings, FRIK's settings.

### Creation Club content from flat Fallout 4 (experimental)

Fallout 4 VR never got the Creation Club content, the next-gen update's free packs among them (Enclave Remnants and
others). If you own flat Fallout 4, the installer can copy the packs your flat game has into Fallout 4 VR, as VR can
load them: each `.esl` copied as an `.esm`, and the archives' next-gen header version set back to the old one (the files
are otherwise the same). Your flat game isn't changed, and nothing is downloaded: every player copies their own.

1. List the packs your flat game has:

   ```powershell
   tools\install-mods.cmd -WithCreationClub -Skip F4SEVR,AddressLibrary,ModsConfig,Buffout4
   ```

   It prints each pack's name and size. `-FlatGamePath "C:\...\Fallout 4"` points at flat Fallout 4 if Steam doesn't
   find it.
2. Agree on the packs, and everyone copies the same ones:

   ```powershell
   tools\install-mods.cmd -WithCreationClub -CreationClub ccOTMFO4001-Remnants -Skip F4SEVR,AddressLibrary,ModsConfig,Buffout4
   ```

   Several are separated by commas. `all` copies every pack but the ones known to crash VR (the Tesla Cannon,
   `ccBGSFO4046-TesCan`, is reported to crash the game when it spawns).
3. Try them on a spare save, one pack at a time: some next-gen packs were made for the updated flat game and may not
   work in VR. If the game crashes at start or on loading, send the crash log, and take the pack out: delete its
   `.esm` and `.ba2` files from the game's `Data` folder (they're listed in `FO4VRMP-mod-install.log`), and its line
   from `%LOCALAPPDATA%\Fallout4VR\plugins.txt`.

The usual way to load `.esl` files in VR, FalloutVRESL, isn't used: it is reported to crash the game whenever a
workshop is used, and building is shared.

By hand:

1. **Fallout 4 VR** from Steam, version 1.2.72 (the current one).
2. **F4SEVR**, the script extender: <https://f4se.silverlock.org/>. Copy its files into the game folder (where
   `Fallout4VR.exe` is) and start the game with `f4sevr_loader.exe` from now on. If F4SEVR doesn't load, no plugin will.
3. **VR Address Library for F4SEVR**, from Nexus Mods (search for its name). Install it with your mod manager, or copy
   its `Data` folder into the game folder.
4. **Mods Config FO4 VR**, which puts this mod's settings on a page in the game's menu (and its "Go to a player" button).
5. Optional: **Buffout 4 NG** (<https://github.com/alandtse/Buffout4/releases>, the latest `Buffout4_NG` archive), which
   writes a crash log to send me if the game crashes.
6. Optional: **Heisenberg** (Nexus Mods 99105), for picking things up with your hands, with **FRIK**
   (<https://github.com/rollingrock/Fallout-4-VR-Body/releases>), which it needs: see step 6d. FRIK needs archive
   invalidation, or the game crashes on a new game or a save load: in `Documents\My Games\Fallout4VR\Fallout4Custom.ini`
   (make it if it isn't there), put these lines under `[Archive]`:

   ```ini
   [Archive]
   bInvalidateOlderFiles=1
   sResourceDataDirsFinal=
   ```

## 3. Get the code and build it

```powershell
git clone --recurse-submodules <the repository's URL> C:\dev\fo4vr-mp
cd C:\dev\fo4vr-mp
copy docs\user-presets.example.json CMakeUserPresets.json
notepad CMakeUserPresets.json
```

In Notepad, check `COPY_PLUGIN_BASE_PATH`: it is where each build copies the mod. Use your game's `Data` folder, or
your Mod Organizer 2 mod folder for it (`.../mods/FO4VR Multiplayer`). Use forward slashes `/`. Save and close.

Then build:

```powershell
cmake --preset custom
cmake --build --preset custom-release
ctest --test-dir build -C Release
```

The first `cmake --preset custom` takes a while (10-30 minutes): vcpkg builds the libraries. The last line runs the
unit tests; they should all pass. The build copies `FO4VRMP.dll` to `<your path>\F4SE\Plugins\`.

To open it in Visual Studio instead: open `build\FO4VRMP.slnx`, pick **Release**, and build the solution.

## 4. Test in the game, one step at a time

The settings file is `Documents\My Games\Fallout4VR\Mods_Config\FO4VRMP\FO4VRMP.toml`. It appears after the first run,
and changes to it apply while the game runs: save it and the mod picks it up.

### Step 1: the mod loads

Start the game with `f4sevr_loader.exe`.

**You should see:** "FO4VR Multiplayer 0.1.0 loaded" in the top left once the main menu is up, and `FO4VRMP.log`
starting with "FO4VRMP loaded". If not, check `Documents\My Games\Fallout4VR\F4SE\f4sevr.log` for a line about
`FO4VRMP.dll`.

### Step 2: the mirror test (no network)

Load a save outdoors, somewhere quiet. In `FO4VRMP.toml`, set `sMode = "mirror"` and save.

**You should see:** a copy of your character appear about 2 m in front of you, facing you. It follows you as you walk
and turn. Its head turns as you turn yours, and its arms reach where your hands are (as you see them from the front).

Things that may go wrong, and what they tell me:

- Nothing appears: the log says why ("no NPC ..." or "placing NPC ... failed").
- It appears but stands still, or slides back to one place: moving it each frame doesn't stick.
- It moves, but the head or arms don't, or twist the wrong way: the bone handling needs adjusting. Try
  `bDriveBones = false` to check the body alone.

Set `sMode = "off"` and save: the copy should disappear.

### Step 3: fakepeer (one PC, through the network)

`fakepeer` is a small program that acts as a second player: it walks in a circle around you and waves. The build
puts it at `build\Release\fakepeer.exe`.

1. In `FO4VRMP.toml`: `sMode = "host"`, then save. The game says "hosting on port 27960".
2. In PowerShell: `build\Release\fakepeer.exe --join 127.0.0.1`. Windows may ask about the firewall: allow it.

**You should see:** "FakePeer linked" in the game, then a character walking in a circle around you, about 2 m away,
waving its right hand. fakepeer prints where you are every 5 seconds. Go through a door: it disappears during the load and
comes back inside, as fakepeer always copies where you are. Close fakepeer
(Ctrl+C): after a few seconds the game says the link was lost and the character disappears.

### Step 4: two players

Both of you install the mod, the same version.

- **The host:** `sMode = "host"`. Your router must forward UDP port 27960 to your PC, unless you both use
  [Tailscale](https://tailscale.com/) (free, simplest: no router changes; use the host's `100.x.x.x` address).
- **The other player:** `sMode = "join"` and `sAddress = "<the host's address>"`.
- Both: set `sPlayerName`.

**You should see:** "<name> linked", and once you are both in the same place (the same interior, or both outdoors in
the Commonwealth), each other's character, moving with you. Tell me how smooth it looks: `iSmoothingDelayMs` trades
smoothness for delay.

### Step 4b: a third (and fourth) player

Up to three players can join one host. Everyone joins the same host the same way (`sMode = "join"`, the host's
address), everyone runs the same version of the mod, and each player picks a different `sPlayerName`: a game that
joins with the host's name is turned away ("the host has your name"), and a fifth is told "the game is full". A
player who joins again under their own name (after a crash, say) takes the place of their old link at once, without
waiting for it to time out.

**You should see:** "<name> linked" for each player who joins, and each of them as their own character. When one
leaves, only their character goes. The host still moves the enemies and other characters for everyone.

### Step 5: shared enemies

Both of you rebuild first (`git pull`, then `cmake --build --preset custom-release`): this version speaks a new
protocol, and a game with the old one is refused with "the other player has another version of the mod".

Both load the same save (copy the host's `.fos` and `.f4se` to the other player) and stand together near some enemies,
such as the raiders at Corvega, or the mole rats at Red Rocket.

**You should see:** an enemy one of you shoots loses the same health in the other's game, and one that dies in either
game falls down in both. The console flashes the commands the mod runs (`DamageActorValue`, `Kill`). Each game still
moves its own enemies, so the same raider can stand in different places for the two of you: aim at your own.

The log shows `EnemySync:` lines: "died here", "killed by the other player", and every 30 seconds how many reports
were sent and applied. Send both logs.

To check the sending side alone: host, run `build\Release\fakepeer.exe --join 127.0.0.1`, and shoot an enemy:
fakepeer prints "the game says Fallout4.esm:xxxxxx lost NN health".

The host's game runs every character near the two of you. In the joining player's game they are puppets: their own
AI is switched off and they walk where the host's game has them, a fraction of a second behind. Characters the host's
game spawned as it went (wandering raiders, form IDs starting FF) are copied into the joining game, and the ones the
joining game spawned itself are hidden, so you both meet the same group. A copy of a leveled raider may look or be
armed differently, as each game rolls its own. Enemies attack the host's stand-in for the joining player, and the
health it loses is taken from the joining player in their own game: the stand-in itself never dies.

Their animation follows the host's too: the joining game gives each one the walking speed and direction the host's
game has, draws or holsters its weapon when the host's does, and plays its gunshot sound when the host's fires.

**You should see:** a settler or a raider walking (legs moving, not sliding) in the same place for both of you,
weapons out in a fight, and gunfire heard from them in the joining game. When the joining player is shot
in the host's game, they lose health in theirs (the console flashes `DamageActorValue`). The joining player's log has
`ActorSync:` lines: every 30 seconds how many actors "follow the host's game", "copied the host's ...", and "hid N
actors this game spawned". It also reports how the walk animations took ("start/stop events taken ... refused" and
whether "their Speed was kept ... overwritten by the game") and "gunshots of the host's actors sounded"; the host's
log says how often it read their motion "from their animation's Speed" and how many were "firing". Those lines tell
me what to change if they still slide. The walking speed is given at the start of each character's animation update,
through a hook in the game (`bEarlyWalkSpeed`): the log says "EarlyWalk: hooked the characters' animation pre-update"
once, and every 30 seconds how many updates were given it first. If it says "not hooked", send that line.

The stand-in for the other player is removed when the link drops, and it stays put through a pause (a load screen)
rather than being placed again. Copies left by an earlier version, or kept in a save made while linked, are removed
when you come near them ("removed N stray copies of the other player's character" in the log).

### Step 6: shared world

With the same save loaded and standing together:

- One of you picks up an item lying around (a weapon, ammo, junk): it should vanish for the other.
- One takes something from a container or a body, or puts something in: the other opens the same container and sees
  the change.
- One opens or closes a normal door (not one that loads another area): it opens or closes for the other.
- One picks a lock and opens the door or container: it is unlocked for the other.
- One drops an item from their inventory: it lands at the same spot for the other, and whoever picks it up takes it
  from both worlds. Each of you keeps your own copy of the item in hand, so only the one who picks it up gets it.
- The joining player's time of day and weather follow the host's (set within a few seconds of linking, and when the
  host's weather changes).
- One harvests a plant (tato, corn, mutfruit): it is harvested for the other, who doesn't get the produce. The other
  player's character has to be in your world for this.
- One shoots a car or an explosive barrel until it burns and blows up: it should burn and blow up for the other too
  ("DestructSync: hit ..." in the shooter's log, "the other player hit ..." in the other's).

The log says "the game's container events are coming" and "the game's activate events are coming" once each, as soon
as the game sends any: if those lines are missing, the mod doesn't hear the game.

The log shows `WorldSync:` lines for each, on both sides ("picked up", "took", "used door", "unlocked", and "by the
other player" on the receiving side), "dropped ... as", "the other player dropped ... placed as", and `ClockSync:`
lines on the joining side when the time or weather is set. With fakepeer, the host sees fakepeer print each one.

### Step 6b: what you wear and carry

Each player's stand-in in the other game now wears the same armor and clothes and holds the same weapon (the base
item: weapon mods and legendary effects aren't carried), draws it when you draw yours, and sounds your gunshots. Its
legs walk as you move. Your own face and body shape aren't carried yet: it still looks like the other game's player.

**You should see:** the other player's character dressed as they are; change an outfit or a weapon and it follows
within a second or two. Draw your weapon, fire a few rounds: they hear the shots from your character. The log has
`GearSync:` lines ("your gear changed", "the other player's gear changed", and every 30 seconds the shots sent and
heard).

### Step 6c: conversations

Stand together and have one of you talk to a settler. The other gets a notification, "<name> is talking to <settler>".
When it is the joining player who talks, the host's game turns the settler to face their character, if the settler is
standing still and not fighting. Try it from both sides, and check that the joining player can still talk to
characters at all: theirs follow the host's, with their own AI off.

What is said isn't shared: neither the voices nor the choices. The log has `TalkSync:` lines, one at game start
saying what it found in the Address Library.

### Step 6d: Heisenberg (hands)

Only if you both have Heisenberg, and FRIK: without FRIK, `HeisenbergF4VR.log` says "ROCK DISABLED" and grabbing
doesn't work. At game start our log says "HeisenbergSync: Heisenberg found (build ...)". If it says
Heisenberg isn't installed or gave no API, objects moved by hand aren't shared, but the rest works as before.

1. Pick an item up off a table with your hand and put it on your body to stash it: it should go from the other
   player's game too (the log says "WorldSync: picked up").
2. Pick something up and hold it: the other player should see it in your character's hand, following it ("HeisenbergSync:
   holding ... by hand" in your log, "the other player holds ..." in theirs).
3. Put it down somewhere else (or throw it) and let go: about a second after it stops, it should jump to the same place
   in the other game ("HeisenbergSync: put down ... by hand").
4. Try both of you at once, and check nothing grabs the other player's character oddly.

If the game
crashes at start with Heisenberg and not without it, send the crash log (Buffout 4 writes it to
`Documents\My Games\Fallout4VR\F4SE\`).

### Step 6e: shots, names, XP, going to a player

All of you rebuild first: this version speaks protocol 14 or later.

1. Stand a few metres apart and fire: the other player should see a flash at your gun and a short streak where the shot
   went, as well as hear it. The first shot's log line ("GearSync: your first shot left the gun at ... going ...; your
   head looks ...") says which way the mod thinks your gun points: when you aim down the sights, the two directions
   should be about the same. If the streak goes the wrong way, send that line.
2. Each other's name should float over the other's head. Walk more than 15 m apart, or behind a wall: a blue marker with
   the name and distance shows where they are.
3. One of you kills an enemy: the other should get the same XP (the XP bar moves; the log says "XpSync: N XP from
   <name>'s kill", and every 30 seconds how many kills and XP went each way). If the log says the death events "aren't
   in the Address Library", the XP of that player's kills isn't sent: send the log.
4. Open the game's menu, then Mods Config FO4 VR, and in its quick launch press **Go to a player**, then close the
   menu: you should be moved to the other player, in another area too. With two others, each press goes to the next.
   If it says it can't take you there, walk to the same area (the same interior, or outdoors) and try again, and send
   the log's "Go to:" line.

`bShareXP`, `bShowShots`, `bNameTags` and `bPlayerMarkers` turn each of these off.

### Step 6f: fights, quests, dying, saves

All of you rebuild first: this version speaks protocol 17.

1. Fight something together, the joining player nearer to it: the enemies should go for them too, not only for the
   host. The host's log says every 30 seconds how many enemies were turned ("CombatShare: ...").
2. Move a quest on (talk to the quest's character, reach its marker): the other game should show the quest update too,
   with a "<name> moved '<quest>' on" message. The log has a "QuestSync:" line for each stage, sent or left alone and
   why; send those lines if a quest didn't follow. Only quests both of you have running are moved on.
3. One of you dies: the other gets a "<name> died" message. Once the dying player's save loads, they should be taken
   back to the other player ("Link: back after dying" in their log).
4. Save while the other player is beside you: the log says "Save: took 1 other players' characters out of the world",
   and they come back at once. Loading that save later has no stray copy of them.
5. Outdoors, walk 100 m or more apart and fire: the other player should still hear the shot's far echo, as with an
   NPC's. The log says "far echoes played" every 30 seconds, and once your weapon's sound, echo and projectile. Fire
   different guns near each other: a laser should show a red beam and flash, plasma a green bolt that flies, a
   shotgun several streaks, a pistol a faint tracer.
6. Talk to someone: the log lists who says what ("SpeechWatch: ..."). Nothing is shared yet; the lines are for the next
   step.
7. On linking, each game sends the list of plugins it has loaded. With the same mods on both PCs the log says
   "Plugins: <name>'s game has the same N plugins". If not, a message says what one of you lacks ("<name> lacks your
   ccBGSFO4116.esl"), and the log lists them all. What comes from a missing plugin (its enemies, items, places) can be
   missing or out of step; a plugin that only changes looks (textures, lighting) is fine to differ.

`bShareQuests` and `bReturnAfterDeath` turn the quest and death parts off.

### Step 6g: walking, the stand-in's gun, sounds, fast travel

All of you rebuild first. The switches named here are in Mods Config FO4 VR and `FO4VRMP.toml`, and take effect live.

1. Walk and run near each other, and near the host's settlers or enemies: their legs should walk, not slide. Both
   logs say "after the animation update its Speed was kept N times, overwritten by the game M times" every 30
   seconds: M should be far smaller than N. If the game crashes while someone walks, turn `bEarlyWalkSpeed` off and
   send the crash log.
2. Draw your gun: the other player should see it in your character's hands. The log says "GearSync: the stand-in's
   weapon matched after asking ..." with how many times each way was needed (the game's own draw call, or Papyrus's
   `DrawWeapon`), or "was away when the other player's was out" when neither drew it.
3. Fire an automatic weapon (a minigun, a submachine gun) and stop: its sound should stop soon after you do. A log
   line "ShotSounds: ... gave no playback instance back" means it can't be stopped: send it. If the game crashes when
   someone fires, turn `bStopShotSounds` off (the sounds then play as before, and a minigun's keeps going).
4. Fast travel to the same place, one after the other: within a few seconds each should see the other's character,
   not only their name tag. The log says "RemoteAvatar: ... has had no body for N ms ... moved to you" and then "has
   its body again". If it says "placed again", the move didn't work and it was placed anew.
5. Fire a gun a few metres away: the shot's streak or bolt should fly at its real speed, not in slow motion.

### Step 7: shared building

At a settlement, one of you opens the workshop and builds something (a wall, a bed, a turret), moves something, then
scraps or stores something. The other player should see each appear, move and go. Both of you can build.

The log says "BuildSync: listening for things built at workshops" at game start, and lines for each "built", "moved",
"scrapped" (and "by the other player" on the receiving side, with "placed as ..."). If it says the game's Address
Library has no workshop event, building can't be heard in VR: send the log. If the game won't start after this
update, set `bShareBuilding = false` in `FO4VRMP.toml` and tell me.

Copies are remembered in the save (the `.f4se` file beside the `.fos`), so after both of you load your saves, moving or
scrapping something built before still reaches the other game.

## Known limits

- Quest stages are shared for quests every game has running; dialogue, choices and loot stay each player's own. The
  joining players' characters follow the host's, but they don't fight on their own there: attacks and animations are
  only the host's game's, so in a joining game an enemy walks with its weapon but may not show its swing or shot.
  Everyone needs the same plugins (the mod checks on linking) and the same save.
- The world is shared only through what the player does: picking up, containers, doors, locks. Terminals and anything a
  quest changes aren't shared.
- Building is shared as placed objects: something the other player built isn't part of your settlement, so it doesn't
  count for its food, water, beds or defense, its power wires don't carry over, and the components came only out of
  the builder's workbench. Items moved in a workbench's inventory are, as it is a container.
- The other player looks like your own character (the NPC is a copy of the player's base form). `sAvatarPlugin` and
  `iAvatarFormID` can point at any other NPC.
- Their character is placed in your world. The mod takes it out while the game saves, and removes any copy an older
  save kept when you come near it.
- Hands follow the controllers' positions, not yet their rotation, and fingers don't move.
- The other player's character is held in place, so the game may still stop its walk animation (it slides) or put its
  gun away. Turning its AI off (`bAvatarAIOff`) let it walk, but in one test it then wasn't seen at all.
