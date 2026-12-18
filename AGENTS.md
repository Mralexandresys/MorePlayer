# MorePlayer_Plugin

Dedicated-server-only Mod Loader plugin that raises the 4-player limit. Plan, analysis and test checklist: `PLAN.md`.

- Build: `./build.sh <debug|release> --summary` (WSL, Windows MSBuild). Only `Server Debug|Release` configurations exist.
- `StarRupture-Plugin-SDK/` is a local clone of AlienXAXS/StarRupture-Plugin-SDK (with the Game SDK as its own submodule), ignored by git: never stage or vendor it, never edit its files or its generated game SDK.
- Not part of the MapExtension_Plugin repository (nor of the parent repository: listed in its `.gitignore`).
- Game reads go through loader keys (`ACrGameModeBase::PreLogin`, `ACrGameModeBase::GetProfessionForNewPlayer`); no hard-coded addresses. Verify patched bytes on the installed server exe before relying on them.
- Source is ASCII-only; shell scripts keep LF line endings.
- Release: `.github/workflows/release.yml` (workflow_dispatch). `plugin_version` must be a plain number (`v0.1`) so the Mod Loader can compare versions. Packages: server zip, standalone DLL, manifest JSON, update sidecar `MorePlayer_Plugin.json`.
- Docs to keep aligned when behavior, config or release changes: `README.md`, `README.fr.md`, `DEVELOPERS.md`, `descriptionbbcode`, `THIRD_PARTY_NOTICES.md`, `PLAN.md`.
- The three byte-pattern patches (`SetProfession`, `CanBePossessed`, owner store in `SetPlayerSelectedProfession`) are the only code tied to a game build: re-verify them on each new game CL and update `DEVELOPERS.md`.
