# ZeroPayVR – Third-party code kept outside Git, and how to restore it

Recorded 2026-12-14 at the UE 5.9 migration checkpoint (branch `UE5.9-Migration`).

A fresh clone of this repository **does not build or run** until the items below are restored. They were kept out
of source control because their licences could not be verified for repository storage, which is a separate
question from distributing them inside a shipped game.

## Verified local backup

The backup is `I:\GameDev\Backups\ZeroPayVR_UE59_PostFix_2026-12-14\`, verified with SHA-256 manifests
(`manifest_*.sha256`). It holds the exact, successfully compiling post-fix state:

| Backup path | Contents |
|---|---|
| `Plugins\EOSIntegrationKit\` | Full EIK plugin **including** `Source\ThirdParty\EIKSDK\{Bin,Include,Lib,Tools}` (EOS SDK 1.16.4) |
| `Plugins\MetaXRPlatform\` | Full Meta XR Platform plugin (OVRPlatform SDK 1.210.0, with `Source\Thirdparty` libraries) |
| `Plugins\PakLoader\` | Full PakLoader plugin |
| `ProjectFiles\` | Every modified tracked file, the new VRE sources, all project `Config\*.ini`, `.uproject` and `Target.cs` files |
| `tracked_changes_vs_15a7629.patch` | Binary-safe `git diff` of all tracked changes against `15a7629` |
| `UserConfig\UserEngine.ini` | The user-wide `UserEngine.ini` as it was before the NDK/Java overrides were removed |

`Binaries\` and `Intermediate\` are not backed up because UBT regenerates them.

The older pre-fix backup is `I:\GameDev\Backups\ZeroPayVR_UE59_CppMigration_2026-12-14\`. It also contains
the build outputs.

## Items not in Git

| Item | Why it is excluded | Size |
|---|---|---|
| `Plugins/EOSIntegrationKit/Source/ThirdParty/EIKSDK/{Bin,Include,Lib}` | EOS SDK. Epic's EOS SDK licence is behind an Epic developer login and could not be verified. EIK's own `.gitignore` excludes these folders, and EIK's public upstream repository does not publish them, apart from two Android headers. | ~258 MB |
| `Plugins/EOSIntegrationKit/Source/ThirdParty/EIKSDK/Tools` | EOS DevAuthTool, bootstrapper and anti-cheat installers. Not needed for any build target. | ~514 MB |
| `Plugins/MetaXRPlatform/` (whole plugin) | Meta Platform Technologies SDK Licence §4.1 (confidentiality) and §2.3 (no sublicensing). It is unclear whether repository storage shared with collaborators is covered. | ~10 MB |

The EOS SDK is required to compile **and** run every target. MetaXRPlatform is required for Win64 and Android
(Quest entitlement and `OVRPlatform`).

## Restore procedure (fresh clone or new machine)

Run this from PowerShell, with the repository at `I:\GameDev\ZeroPayVR`:

```powershell
$bk = 'I:\GameDev\Backups\ZeroPayVR_UE59_PostFix_2026-12-14'
$pr = 'I:\GameDev\ZeroPayVR'
# EOS SDK (required for every target)
robocopy "$bk\Plugins\EOSIntegrationKit\Source\ThirdParty\EIKSDK" "$pr\Plugins\EOSIntegrationKit\Source\ThirdParty\EIKSDK" /E /XC /XN /XO
# Meta XR Platform plugin (required for Win64 and Quest)
robocopy "$bk\Plugins\MetaXRPlatform" "$pr\Plugins\MetaXRPlatform" /E /XC /XN /XO
```

`/XC /XN /XO` means files already present in the clone are never overwritten.

To verify the restore, compare hashes against the `manifest_EOSIntegrationKit.sha256` and
`manifest_MetaXRPlatform.sha256` files in the backup. `sha256sum -c` from Git Bash works for this, run inside
each plugin folder.

**Alternative sources:**
* The EOS SDK 1.16.4 is available from the Epic Developer Portal. Install it into `EIKSDK/{Bin,Include,Lib}` with
  the same layout.
* MetaXRPlatform 1.210.0 is available from Fab or Meta. After installing, re-apply the UE 5.9 descriptor edit
  (`"EngineVersion": "5.9.0"`) from the backup's `OculusPlatform.uplugin`.

## Licence notes for items that ARE in Git

* **EOS Integration Kit (Betide Studio):** Its `LICENSE` states it is governed by the Unreal Engine EULA. Every file
  committed from it, apart from its own `.gitignore` and `.github/FUNDING.yml`, is also published by the author in
  the public `betidestudio/EOSIntegrationKit` GitHub repository. That includes the Google Sign-In and Play Games
  Android/iOS bundles and the Discord C++ wrapper.
* **PakLoader (Blue Mountains, Fab):** No licence file. Fab's licence summary permits sharing a purchased asset
  "via a private repository" with collaborators working on the project, but forbids standalone redistribution.
  **Do not make this repository public** without removing PakLoader and EIK.
* **VRExpansionPlugin (MIT):** Unaffected.

## Git LFS

`.gitattributes` contains path-scoped LFS rules for the EIKSDK `Bin/Lib/Tools` folders and the MetaXRPlatform
`Thirdparty` binaries. If their licences are cleared later, they will be stored through LFS automatically. To add
them, you would also need to override the EIK `.gitignore` and the root `/Plugins/MetaXRPlatform/` ignore rule.
Use explicit `git add -f <path>` for those folders only, never a broad add.
