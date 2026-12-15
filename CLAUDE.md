# ZeroPayVR – project instructions

Unreal Engine 5.9 VR project (PCVR + Meta Quest, EOS multiplayer, UGC mods). Before any migration, upgrade or
audit work, read `Docs/UE5.9_Migration_ProjectRules.md`. The details live there; this file holds only the permanent rules.

## /Game/NEW is legacy content (permanent rule)

- Everything under `/Game/NEW/` (`Content/NEW/`), in any subfolder and any capitalisation, is legacy conversion source
  material. It is not expected to compile, validate or function.
- Exclude it completely from Blueprint compilation audits, error/warning statistics and repair work.
- Never repair, delete, move or resave these assets without the user's explicit authorisation.
- Keep references from active assets to useful resources in it (meshes, sounds, textures).
- Keep the existing `DirectoriesToNeverCook` entries in `Config/DefaultGame.ini`.
- If an active asset has a genuine broken dependency on a legacy asset, report it against the active asset.

## Plugins and architecture

- `Plugins/VRExpansionPlugin` carries ZeroPay-specific changes (VRSliderComponent progress events, marked
  `// ZeroPay`). Re-apply them on every VRE upgrade; see the project rules doc for the full list.
- Keep the existing VR character movement and the current (non-Iris) replication architecture unless the user
  explicitly says otherwise. Do not migrate movement to Mover.
- The EOS SDK binaries (`EIKSDK/{Bin,Include,Lib,Tools}`) and `Plugins/MetaXRPlatform` are deliberately kept out of
  git for licensing reasons. Never stage them. Their restore procedure is in `Docs/UE5.9_Migration_ThirdParty.md`.
