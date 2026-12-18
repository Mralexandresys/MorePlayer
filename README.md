# MorePlayer_Plugin

French README: `README.fr.md`

`MorePlayer_Plugin` is a StarRupture Mod Loader plugin for the **dedicated server**. It raises the game's hard limit of 4 players (default 8, up to 16) and makes the 5th player and beyond fully playable: own character, skin, movement, weapon.

Only the server installs it. Players keep playing with the normal game, with or without the Mod Loader.

## What it does

The game ties the number of players to its 4 professions (Engineer, Soldier, Medic, Scientist), one player per profession. The plugin lifts each place where that shows:

| What | How |
| --- | --- |
| Connection refused at 4 players | the player limit compared in `ACrGameModeBase::PreLogin` is replaced by `MaxPlayers` |
| Server crash at the 5th player | `GetProfessionForNewPlayer` divided by zero when no profession was free; it now hands out a profession in rotation (a duplicate) |
| 5th player without skin, invisible to others, weapon stuck | the game returned "no profession" for them; any new player now gets a real profession |
| Menu refuses a taken profession | the checks that refuse a profession already taken (`SetProfession`, `CanBePossessed`) are removed, and the owner is no longer written into the replicated profession slots, so vanilla clients see every profession as free |
| Not enough profession slots | `PlayerProfessionStates` grows from 4 to `4 * (MaxPlayers - 3)` entries |
| Engine and session limits | `net.MaxPlayersOverride` and `UCrExperienceDefinition::SessionMaxPlayerCount` are set to `MaxPlayers` |

Consequence: **several players can share a profession**, including the first four. The game's one-player-per-profession rule is gone while the plugin is active.

The plugin observes nothing else, opens no network port, and does not change saves.

## Requirements

- A StarRupture **dedicated server**.
- [AlienX's Mod Loader](https://github.com/AlienXAXS/StarRupture-ModLoader) **1.28.1 or newer** on the server (server build of the Mod Loader).
- Nothing on the clients.

## Install

1. Copy the content of the archive's `Plugins/` folder into the server's `StarRupture/Binaries/Win64/ModLoader/Plugins/`.
2. Restart the server. The plugin only applies its patches at start; a running server must be restarted.
3. Check `modloader.log` for `MorePlayer active, MaxPlayers=8`.

`MorePlayer_Plugin.json` is the Mod Loader update sidecar. Its only field is `manifest_url`, pointing at the `latest/download` release manifest. While it is present, the Mod Loader checks for a newer version at startup and replaces the DLL itself. Installing only the standalone DLL asset disables automatic updates. Automatic updates can be turned off Mod Loader-wide with `[AutoUpdate] Enabled=0` in `modloader.ini`.

## Configuration

The plugin creates `ModLoader/Plugins/config/MorePlayer_Plugin.ini`:

```ini
[General]
Enabled=true
MaxPlayers=8
```

- `General.Enabled`: set to `false` to turn the plugin off without removing it (default `true`).
- `General.MaxPlayers`: maximum number of players, clamped to 4..16 (default `8`). Only 5 players have been tested.

## After a game update

The game addresses (`PreLogin`, `GetProfessionForNewPlayer`, the member offsets) are asked of the Mod Loader by name, so the same DLL follows game updates as long as the Mod Loader's version map covers the new build. Three small code patches are located by byte pattern in the game executable instead:

- the refusal in `SetProfession`,
- the check in `CanBePossessed`,
- the owner store in `SetPlayerSelectedProfession`.

If a pattern no longer matches after an update, the plugin logs it and skips that patch (the 5th player may then be refused a profession or have no skin); nothing else is touched. Verified on game build CL 131596. Report a mismatch with the `MorePlayer_Plugin` lines of `modloader.log`.

## Known limits

- Tested with 5 players on CL 131596; 6 to 16 are untested.
- Players beyond 4 are not counted in the game's per-profession replicated survival data (`CopyPlayerCharacterDataToReplicatedArray` loops over 4 professions): team indicators in the UI may omit them.
- The Blueprint code (menus, cosmetics, spawn points) is not visible in the game dump and may assume 4 players.
- Another mod that adds a fake player to the server (for example a keep-alive mod) takes a slot.

## Diagnostics

The plugin logs `GetProfessionForNewPlayer -> N` at every join, and a `Pawns:` list (pawn, profession, owner, controller) whenever a player pawn appears, changes or leaves. Send those lines with any bug report.

## Build (WSL + Windows Visual Studio, v143 toolset)

```bash
git clone <this repo>
cd MorePlayer_Plugin
# the Plugin SDK is not tracked here: clone it next to the sources (its Game SDK is a submodule, Server/ is used)
git clone --recurse-submodules https://github.com/AlienXAXS/StarRupture-Plugin-SDK.git
./build.sh release --summary
```

Output: `build/Server Release/Plugins/MorePlayer_Plugin.dll`. See `DEVELOPERS.md` for the layout and the release workflow.

## License

The `MorePlayer_Plugin` code is distributed under the MIT license. See `LICENSE`. Third-party components and references are in `THIRD_PARTY_NOTICES.md`.
