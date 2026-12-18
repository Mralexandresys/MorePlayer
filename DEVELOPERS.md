# MorePlayer_Plugin developers

## Repository layout

- `src/plugin.cpp`: everything the plugin does (patches, hooks, diagnostics)
- `src/plugin_config.h`: config schema (`[General] Enabled`, `MaxPlayers`)
- `src/plugin.h`, `src/dllmain.cpp`, `src/plugin_helpers.h`: exported entry points, DLL attach, accessors
- `StarRupture-Plugin-SDK/`: local clone of AlienXAXS/StarRupture-Plugin-SDK, ignored by git (the Game SDK is its own submodule). Never edit it; check out the tag you want to build against
- `PLAN.md`: analysis (what blocks the 5th player and why), test checklist
- `.github/workflows/release.yml`: release packaging

Only `Server Debug|x64` and `Server Release|x64` exist: the plugin is dedicated-server only.

## Patches in `plugin.cpp`

| ID | What | How it is found | Restored at shutdown |
| --- | --- | --- | --- |
| A | `PreLogin` compares the player count with a literal 4 (`cmp reg, 4`) | loader key `ACrGameModeBase::PreLogin`, then a search for the compare in the function start; exactly one match or nothing | yes |
| B | `GetProfessionForNewPlayer` hook: divide by zero when no profession is free, and a result of NONE (4) leaves the pawn without skin | loader key `ACrGameModeBase::GetProfessionForNewPlayer` | hook removed |
| C | console variable `net.MaxPlayersOverride` | `Console->ExecuteWithEngine` at world begin play | no |
| D | `UCrExperienceDefinition::SessionMaxPlayerCount` | reflected field, written on every loaded definition at start and each world begin play | no |
| E | `ACrGameStateBase::PlayerProfessionStates` grown to `4 + 4 * (MaxPlayers - 4)` entries (`type = i % 4`, `PlayerId = -1`) | reflected field, at world begin play, experience load and player join | no |
| F | NOP `je` in `SetProfession` (refuses a profession taken by another pawn) | byte pattern in `.text`, one match required | yes |
| F | NOP `jne` in `CanBePossessed` | byte pattern | yes |
| F | NOP `mov [rdx+4], ebp` in `SetPlayerSelectedProfession` (writes the owner into the slot) | byte pattern `89 6A 04 48 63 86 ?? ?? 00 00 48 8B 96 ?? ?? 00 00` | yes |

Why F's third patch: clients decide whether a profession is taken with `IsProfessionSelected` on the replicated slots. If the owner is never stored, every profession stays free for them and the menu accepts any choice.

Order matters: B must be installed before A, otherwise the 5th player crashes the server. A game-memory read goes through `PluginMap` keys (`SR_FIELD`), never a compiled offset; the three byte patterns are the only code-specific data and are valid for the builds listed below.

## Validated game builds

| Game CL | Result |
| --- | --- |
| 131596 | 5 players, skin, movement and weapon working (2026-12-18). Patch addresses: `SetProfession` refusal `0x146EB0B34`, `CanBePossessed` `0x146E76D73`, owner store `0x146EF5667` |
| 127004 | Game-SDK headers only; not run |

The plugin is `PLUGIN_MAP_MIGRATED` (see the SDK's `MultiVersionGuide.md`): the headers are CL 127004, the server may be newer. A new game build needs: the Mod Loader's version map to cover it, and the three byte patterns to still match (the log says `... check removed at <address>` or reports the miss).

## Build

WSL + Windows MSBuild (v143 toolset):

```bash
git clone --recurse-submodules https://github.com/AlienXAXS/StarRupture-Plugin-SDK.git   # once, untracked
./build.sh release --summary       # or: ./build.sh debug --summary
```

Output: `build/Server <Configuration>/Plugins/MorePlayer_Plugin.dll`. `--sdk-root <path>` points at another SDK checkout. `PLUGIN_GAME_BUILT_CL` comes from `StarRupture SDK/Server/build_cl.txt` through `PluginGameBuild.props`.

Source is ASCII-only; `*.sh` keep LF line endings.

## Release

Run the **Release** workflow (GitHub Actions, `workflow_dispatch`):

| Input | Meaning |
| --- | --- |
| `modloader_tag` | Plugin SDK tag to build against; empty = latest published release |
| `plugin_version` | plain number, `v0.1`: the Mod Loader compares versions numerically, so no suffix. The DLL reports it and the release tag is `ML-<sdk>-<version>` |
| `draft` | `true` (default) creates a draft GitHub release and skips Nexus Mods |
| `changelog` | optional Nexus Mods changelog |

It builds `Server Release`, then publishes:

- `MorePlayer_Plugin-<tag>-server.zip`: `Plugins/MorePlayer_Plugin.dll` + `.pdb` + `MorePlayer_Plugin.json` (update sidecar), plus `README.md` and `LICENSE`
- `MorePlayer_Plugin-Server.dll`: standalone asset the auto-updater downloads
- `MorePlayer_Plugin-server-manifest.json`: `plugin_name`, `version`, `interface_version_min/max`, `download_url`, `download_sha256`

Nexus Mods upload (only when `draft=false`) needs the repository secrets `NEXUSMODS_API_KEY` and `NEXUSMODS_FILE_ID` and the variable `NEXUSMODS_MOD_ID`; without them the upload is skipped and the GitHub release is still created.

The first release of a plugin must be installed by hand; later ones update through the sidecar.

## Debugging a new player problem

1. Read `GetProfessionForNewPlayer -> N` and the `Pawns:` lines: a pawn at `prof=4` has no skin; `owner=0` means no connection owns it (RPCs fail with "No owning connection").
2. Check each patch line at startup: `check removed at ...` for the three F patches, `PreLogin player limit 4 -> N`.
3. Client-side evidence is in the player's `StarRupture/Saved/Logs/StarRupture.log` (timestamps in UTC).
