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

**Required follow-up for MetaXRPlatform: the telemetry crash workaround.** The PostFix backup above holds Meta's
original 1.210.0 files. **Restoring only that backup brings back a fatal crash** on the first PIE or game start on
Windows: an access violation inside `EngineTelemetry.dll`, called from `UOvrPlatformSubsystem::Initialize`.

* **Cause:** the plugin's telemetry wrapper passes 12 arguments to `engineTelemetry_SendUnifiedEvent`, but
  `EngineTelemetry.dll` 210.0.0.2.541 reads at least 15. The evidence is in `Saved/CrashEvidence_2026-12-15/`.
* **Fix:** ZeroPay applies a small Windows-only compatibility patch to one Meta source file,
  `Plugins/MetaXRPlatform/Source/Thirdparty/EngineTelemetry/Private/OVRPlatformEngineTelemetry.cpp`.
  * `SendUnifiedEvent` returns false without calling the DLL, and logs one warning per process.
  * Meta developer telemetry is the only thing lost. Platform SDK init, login, entitlement and user APIs are
    unaffected.
  * Android is unchanged, because that path was already a no-op.
  * The DLL itself is not modified.
* **Patch and backups:** `I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_TelemetryWorkaround_2026-12-15\`
  contains:
  * the patch;
  * `original/` and `modified/` copies;
  * SHA-256 manifests;
  * a README.

After restoring MetaXRPlatform, apply the patch from the repository root, then rebuild the editor target:

```powershell
$wk = 'I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_TelemetryWorkaround_2026-12-15'
git apply --unsafe-paths "$wk\ZeroPay_OVRTelemetry_Workaround.patch"
```

To check it worked, the patched file should match `manifest_modified.sha256`. The editor log should show
"ZeroPay workaround: engineTelemetry_SendUnifiedEvent is disabled" once, when PIE starts.

**To remove the workaround:** install a Meta release whose wrapper and DLL match, then delete the block marked
`ZEROPAY COMPATIBILITY WORKAROUND`. Alternatively, build with `ZEROPAY_DISABLE_OVR_UNIFIED_TELEMETRY=0`.
The same patch must be re-applied after any reinstall of MetaXRPlatform 1.210.0 from Fab or Meta.

**Second required ZeroPay patch: no Meta Platform subsystem on Windows (2026-12-16).** `UOvrPlatformSubsystem::
ShouldCreateSubsystem` in `Source/OVRPlatform/Private/OVRPlatformSubsystem.cpp` returns false on Windows
(`ZEROPAY_DISABLE_OVR_SUBSYSTEM_ON_WINDOWS`, default 1). This restores the UE 5.5 behaviour: Windows desktop/PCVR uses
Steam, and only Quest uses Meta Platform (entitlement, user ID/nonce → EOS). Keep the telemetry patch as well. Backup,
patch and checksums: `I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_WindowsSubsystemOff_2026-12-16\`. After restoring
MetaXRPlatform, apply both patches from the repository root and rebuild:

```powershell
git apply --unsafe-paths 'I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_TelemetryWorkaround_2026-12-15\ZeroPay_OVRTelemetry_Workaround.patch'
git apply --unsafe-paths 'I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_WindowsSubsystemOff_2026-12-16\ZeroPay_OVRSubsystem_WindowsOff.patch'
```

The patched files must match each backup's `manifest_modified.sha256`. In a Windows log, `LogOvrPlatform:
UOvrPlatformSubsystem::Initialize` must no longer appear; on Quest it must.

To verify the restore, compare hashes against the `manifest_EOSIntegrationKit.sha256` and
`manifest_MetaXRPlatform.sha256` files in the backup. `sha256sum -c` from Git Bash works for this, run inside
each plugin folder.

**Last verified 2026-12-16 (final migration checkpoint):** all 208 EIK SDK files (`EIKSDK/{Bin,Include,Lib,Tools}`)
match `manifest_EOSIntegrationKit.sha256`. Every MetaXRPlatform file matches `manifest_MetaXRPlatform.sha256`
except the two ZeroPay-patched files (`OVRPlatformEngineTelemetry.cpp`, and since 2026-12-16 `OVRPlatformSubsystem.cpp`, plus the rebuilt binaries), which is expected: the PostFix manifest records Meta's original file, and the
working copy matches `modified/` in the TelemetryWorkaround backup. Both paths are still untracked and git-ignored.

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
