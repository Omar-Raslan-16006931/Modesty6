# Modesty 6 (GTA VI, PC, single-player)

A modesty mod for GTA VI story mode on PC (Xbox Series build 1.0.2.1 under **VODKA**, larp, VIctory or darner):
no nudity, no bikinis, no underwear, plus a full Vice City style mod menu.

## Get it
1. Download **`Modesty6Manager.exe`** from the [latest Release](../../releases/latest).
2. Run it. It finds your mods folder (or click **Browse…**).
3. Click **Install** on Modesty 6, then **Install recommended** on ViceHook.
4. Click **Play**. In game: **F4** opens the menu.

The Manager checks for updates every time it opens and updates itself.

## What it does
- **Same NPC, covered outfit.** Revealing NPCs (strip club, beach, nightlife, swimwear, nudists) get a whole covered
  outfit put on. Nobody is hidden, deleted or swapped: same AI, spot, animations and dialogue.
- **Outfit Studio** (in the menu, under Modesty), like the GTA V ModestyMod: walk up to an NPC, **Left/Right** pick one of its looks,
  **Up/Down** borrow a dressed NPC's outfit, **Enter** saves it for every NPC of that type (cutscenes too).
- **Jason & Lucia** get clothes from their own wardrobe when they show skin.
- **Mission Replay, GTA V style**: your saves are backed up and saving is paused; play the mission, then load your
  save and you're back. Also mission skip and auto-skip.
- **Heroes**: Spider-Man style web swinging, Hulk, Iron Man, Superman, The Flash, Thor, Jedi, Ghost Rider, Ice King.
- **Crazy Guns**: bullets that spawn random cars, people, animals or props, rockets, black holes and more.
- **Spawner, Chaos, vehicles, weapons, world, teleport, superpowers**: hundreds of rows.

## The Manager
- Install / update / uninstall Modesty 6 · install ViceHook from its official GitHub (recommended or latest), undo
- Settings (Modesty, auto-dress, range, keybinds, invincibility…) · saved outfits list · turn mods on/off
- Mission Replay: pick any mission, get a save right before it in a replay slot, then Back to my game. Built in, no other apps
- Save backups and restore · open logs · Play button · auto update

> Single-player only. Never use mods online.

## Build
- `sh mod/build.sh` builds `out/Modesty6.asi` with mingw-w64.
- `dotnet publish manager/Modesty6Manager.csproj -c Release` builds the Manager (needs `out/Modesty6.asi` first).
- Releases: change `VERSION`, push to `main`; GitHub Actions builds and publishes.

## Credits

- [ViceHook](https://github.com/0x000NULL/vicehook) by Ethan Aldrich (MIT): the script hook. Version 0.20.0 ships inside the Manager (`manager/vendor`, with its license), so installing Modesty 6 also installs ViceHook.

- [gta6-save-editor](https://github.com/0x000NULL/gta6-save-editor) by Ethan Aldrich (MIT): the story engine behind Story progress (save format, signer and story skip), bundled in `manager/engine` with its license.
- [ViceHook](https://github.com/0x000NULL/vicehook) by 0x000NULL (MIT): the script hook; its SDK headers are in `mod/sdk`.
- [Kerosene](https://github.com/ACDevkit/Kerosene) by ACDevkit (MIT): the game's clothing routines this mod calls were
  found and documented there; the NPC, vehicle, object and place lists in `data/` come from it.
- The mission list (`mod/src/storylist.h`) is ViceHook's, generated from the GTA VI save editor's story flow.
