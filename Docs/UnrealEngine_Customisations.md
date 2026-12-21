# ZeroPayVR – Unreal Engine and third-party plugin customisations

This file is the permanent record of every local change ZeroPay has made to Unreal Engine itself and to third-party plugins,
what it was for, and what its status is on the current engine. Keep it up to date whenever an engine or plugin is changed
or upgraded. Personal change markers used in the past: `KILLERJIM`, and `KJ -` in log text.

Current engine: **UE 5.9.0**, source build at `X:\UE5.9` (git, tag `5.9.0-release`, commit `3eff67728`). Audited
2026-12-16: no local modifications. **Since 2026-12-18: two engine source modifications, E59-1 (2026-12-17) and E59-2
(2026-12-18) (§2a)**, applied with the user's approval; neither is committed to a local engine branch yet.
**Since 2026-12-21 also E59-4 (§2a E59-4): a Vulkan-conformance correction of the mobile custom resolve (tonemap
subpass) render pass in `VulkanRenderpass.h`, retained by the user's decision. It is not the fix for the Quest GPU hang.**
**Active engine modifications as of 2026-12-21: E59-1, E59-2 and E59-4 only.** E59-3 (temporary GPU diagnostic journal,
2026-12-19 to 2026-12-21) has been removed and archived; E59-5 was cancelled before implementation (§2a).
SHA-256 of the three modified files: `MaterialShader.cpp` `7b1e6c71f301e5f6d00ce596cc7f422164260223429d5d355be85a90fa22ac86`,
`LightmapData.ush` `1e60aadf50de0eeca78151c56a5ebd7430aa1d046c479e31a26d95fae540beb8`,
`VulkanRenderpass.h` `90bf8abb76e7f8d3050eab184b09873b3e7267186385bca29b927c8181c64a97`.

## 1. Old engine installations (UE 5.5) – audit of 2026-12-16

| Install | What it is | Used for | Result |
|---|---|---|---|
| `X:\UE5-Rel` | UE **5.5.4** source build, git clone of `EpicGames/UnrealEngine`, branch `release`, HEAD `2d53fcab0066` = tag `5.5.4-release`. Matches the GUID `EngineAssociation` of the last UE 5.5 project commit `15a7629`, and the old `LinuxServerCookInConsole.bat`. | ZeroPayVR editor, Win64/Android/Linux server builds (UE 5.5) | **5 modified engine files**, 1 untracked engine config, engine-installed marketplace plugins (with changes, §3). 0 local commits, 0 staged, 0 stashes. Engine binaries were removed (clean-up). |
| `X:\UE5.5\UE_5.5` | Epic Games Launcher UE **5.5.4-40574608** installed build (`InstalledBuild.txt`) | Launcher editor | **Unmodified.** All 276,524 manifest files were compared by SHA-1 against the launcher's own manifest (`.egstore`): 0 non-binary files differ. Missing files are optional platform components that were not installed. Only additions: the engine-installed marketplace plugins and one generated `.csproj.props`. |

Method: `git diff` with CR/whitespace-at-EOL ignored (removes 1,295 line-ending-only files), plus a check that local-only
commits, staged changes and stashes are absent; git-ignored files checked against `Engine/Build/Commit.gitdeps.xml`
(only Setup.bat dependencies and UBT logs found); the launcher install checked against Epic's manifest. Backups and
evidence: `I:\GameDev\Backups\UE55_EngineCustomisations\` (README inside).

## 2. Engine source modifications (UE 5.5.4, `X:\UE5-Rel`)

| # | File / function | UE 5.5 original | ZeroPay change | Likely reason | UE 5.9 | Still needed? | Action |
|---|---|---|---|---|---|---|---|
| E1 | `Engine/Source/Editor/UnrealEd/Private/Commandlets/CookCommandlet.cpp`, `UCookCommandlet::CookByTheBook` (+ helpers `MergePerPlatformDirArray`, `MergePerPlatformStringArray`) | Cook-by-the-book adds only `ProjectPackagingSettings.DirectoriesToAlwaysCook` from the normal config hierarchy. | Also reads `Config/<IniPlatform>/DefaultGame.ini` directly and adds its `+AdditionalAssetDirectoriesToCook=(Path=…)` entries as always-cook directories, with `KJ -` warning logs. (`MergePerPlatformStringArray` is unused.) Used by `Config/Android/DefaultGame.ini` to cook `/ZeroPayMod/Oculus` on Quest only. | Per-platform always-cook: cook the soft-loaded Meta game instance for Quest but not for Windows/Linux. | Not implemented. UE 5.9's cooker reads always-cook directories only from the host packaging settings; platform-layer `DirectoriesToAlwaysCook` is ignored (confirmed in the first Quest package). | Behaviour yes, engine change **no**: replaced by the `-AdditionalCookerOptions=-PACKAGE=/ZeroPayMod/Oculus/GameInstanceSupport/BP_ZP_GameInstance_OVR_r1` argument in `Quest3CookInConsole.bat` (the folder contains only that asset). | **Retire** (replaced). `Config/Android/DefaultGame.ini` and `Config/LinuxServer/DefaultGame.ini` are now dead config. |
| E2 | `Engine/Plugins/Experimental/GPULightmass/.../GPULightmassSettings.cpp`, `UGPULightmassSubsystem::IsRunning` | `Cast<UWorld>(GetOuter())`, return false if null. | Early `return false` if `GetOuter()` is null. | Defensive fix for an editor crash. | Same code as 5.5; `Cast` already returns null for a null outer, so the change has no effect. | No | **Retire** |
| E3 | `.../GPULightmassEditor/Private/GPULightmassEditorModule.cpp`, `FGPULightmassEditorModule::IsRunning` | Dereferences `World->GetSubsystem<UGPULightmassSubsystem>()` without a null check. | Checks the subsystem pointer first. | Editor crash in the GPU Lightmass UI when the editor world has no GPULightmass subsystem (e.g. during map load/teardown). | **Unchanged in 5.9** – still dereferences without a check. | Only if the crash recurs (not seen during the 5.9 migration). Editor-only; the project enables GPULightmass. | **Investigate** (port only if it reproduces) |
| E4 | `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEditorObject.cpp`, `SetGizmoSnapMode`, `UpdateComponentLayerAllowList` | Dereference `ParentMode` without a null check. | Null checks on `ParentMode`. | Landscape editor crash when settings change with no active landscape mode. | Fixed upstream: gizmo actor moved off `ParentMode`, and `UpdateComponentLayerAllowList` checks `ParentMode`. | No | **Retire** |
| E5 | `Engine/Source/Runtime/Slate/Private/Framework/Docking/SDockingTabWell.cpp`, `FDockingConstants::MaxMajorTabSize` | 210 × 50 | 275 × 50 | Wider editor major tabs (cosmetic preference). | 5.9 still 210. | No (cosmetic; not used by the game) | **Retire** (optional personal preference) |
| E6 | `Engine/Config/DefaultEngine.ini` (untracked, new) | Not present | `[/Script/AndroidFileServerEditor.AndroidFileServerRuntimeSettings]` (enabled, USB-only, security token, not in Shipping). | Engine-wide Android File Server defaults for Quest deployment. | The project's `Config/DefaultEngine.ini` already has its own AFS section (project config overrides engine). | No | **Retire** |

## 2a. Engine source modifications (UE 5.9.0, `X:\UE5.9`)

| # | File / function | Change | Why | Status |
|---|---|---|---|---|
| E59-1 | `Engine/Source/Runtime/Engine/Private/Materials/MaterialShader.cpp`, `FMaterialShaderMap::Serialize` (loading branch, ~L4079) | If `GetShaderMapHash()` is zero **and** the resource is `FShaderMapResource_InlineCode`, use the inline code's bytecode hash (`GetResourceCode()->ResourceHash`) when building `RuntimeShaderMapIdHash`. Marked `// ZeroPay`. | UE 5.9 regression with `bShareMaterialShaderCode=False`: packaged materials render with another material's shaders. | **Active and retained. Approved and applied 2026-12-17** (sole approved engine modification); Windows verified (DX11/DX12 captures); in the fresh packages of 2026-12-17 evening (§2b); runtime and UGC validation pending manual testing |
| E59-3 | 22 engine files + 3 new files (`ZeroPayDiagJournal.h/.cpp`, `ZeroPayDiagVulkan.cpp`), marked `ZeroPay E59-3`. | Temporary in-memory GPU diagnostic journal, per-draw journal, memory/staging/upload tracking, optional GPU snapshot, fence query and draw isolation (`zp.DiagJournal.*`). | Find the Quest GPU hang after map travel. | **REMOVED 2026-12-21** (`git apply -R`, all 22 files back to `original.sha256`, 3 new files deleted). Archived, not active: `I:\GameDev\Backups\UE59_EngineCustomisations\E59-3_GPUHangDiagnosticJournal\`. Never re-apply without approval. |
| E59-4 | `Engine/Source/Runtime/VulkanRHI/Private/VulkanRenderpass.h`, `FVulkanRenderPassBuilder::BuildCreateInfo` (+ member `ZeroPayPreserveAttachments3`). Marked `ZeroPay E59-4`. | Only for `ESubpassHint::CustomResolveSubpass` passes whose depth/stencil sample count differs from the custom resolve colour target's: the depth/stencil resolve moves from subpass 2 to subpass 1; the 0→1 dependency destination also covers `COLOR_ATTACHMENT_OUTPUT`/`COLOR_ATTACHMENT_READ`; subpass 2 has no depth/stencil attachment or resolve and preserves the resolve target and the depth/stencil attachment. | The pass was invalid Vulkan (VUID 06872, 06853; confirmed by the validation layer on the Quest 3, 2026-12-21). The Quest GPU hang reproduces when this pass's multisampled subpasses contain no draw. | **Active and retained (user decision 2026-12-21)** as a Vulkan correctness correction. Built and device-validated 2026-12-21: validation layer clean for 06872/06853 and the resolve hazard. It does NOT cure the Quest GPU hang and the 1x MSAA workaround does not depend on it (at 1x the pass has one sample count, so E59-4 changes nothing). Details §2a E59-4. |
| E59-5 | none | Proposed multi-variant diagnostic build (render-pass variants, guard draws). | Further GPU-hang experiments. | **CANCELLED 2026-12-21 before any engine edit.** Nothing to remove; no backup folder exists. |
| E59-2 | `Engine/Shaders/Private/LightmapData.ush`, `GetLightmapData(LightmapDataIndex, DrawInstanceId)`, branch `SHADER_USES_PRIMITIVE_UBO && !USE_INSTANCE_CULLING` (~L101) | Resolve the primitive slot through the instance record (`LoadInstanceDataUBO(DrawInstanceId).BatchedPrimitiveSlotIndex`) before reading the lightmap/shadow-map UV scale-bias with `LoadPrimitiveDataElementUBO`, instead of passing `DrawInstanceId` as the slot. Marked `// ZeroPay E59-2`. | UE 5.9 regression on the mobile UBO GPU-Scene path (Quest): meshes merged into one instanced draw used another mesh's lightmap UVs (flicker while moving). | **Active and retained. Approved and applied 2026-12-18; Quest runtime validation passed 2026-12-18** (flicker gone with `UseCachedCommands=1`, user-confirmed; no measurable performance cost, §2a E59-2); Windows/Linux packages not yet rebuilt with it |

**The regression.** UE 5.9 identifies a cooked shader map by `RuntimeShaderMapIdHash = CookedShaderMapContentHash +
GetShaderMapHash()`. The content hash covers the frozen shader-map layout (shader types, bindings, uniform expression
set), not the bytecode. For inline shader code `GetShaderMapHash()` is not overridden and returns 0. Two cooked materials
with the same structure but different literal constants therefore get the same ID, and `FMaterial::BeginCacheShaders`
(`MaterialShared.cpp` ~L3147) silently reuses the first registered map. UE 5.5 used a SHA1 of the material's own
shader-map ID (`GetMaterialHash`), so it was unaffected. The editor (uncooked IDs) is unaffected; this is why the
editor, PIE and Standalone looked correct.

**Evidence (2026-12-17).** CigarRoom `M_ZP_MM_Lvl_ExteranLExtraBright` planes: white in the editor, black (DX11) / red
(DX12) packaged. RenderDoc showed the plane drawn with the pixel shader stored only in
`/Engine/EngineMaterials/RemoveSurfaceMaterial` (DXBC `b7dd895f…`, emissive = SelectionColor × toggle = 0), while the
material's own cooked package contains the correct shader (`0de9a7cc…`, emissive 34.11/45.78/50). Fresh recompiles
(`-nomaterialshaderddc`) produced byte-identical cooked material files, ruling out the DDC. A trial cook with shared
shader code (command-line override only) rendered correctly. Evidence:
`I:\GameDev\Backups\ZeroPayVR_Win64Package_PreShaderDebug_2026-12-17\Evidence_1531_cook`. The red/pink Quest tint still seen
after E59-1 was traced to a separate Blueprint bug (§2b); the earlier "Quest levels sometimes red" reports were
probably the same bug (it dates from 2026-10-11). Confirm in the Quest runtime test.

**Why an engine patch and not a setting.** `bShareMaterialShaderCode=True` avoids the bug but **must stay `False`**:
shared shader code broke materials in dynamically mounted UGC mods in earlier engine versions, and UGC compatibility is
a project requirement. No upstream fix was found (2026-12-17; check Epic's `ue5-main`/hotfix `MaterialShader.cpp` on
every upgrade and drop E59-1 if Epic fixes it).

**Safety.** Only two resource types exist: `FShaderMapResource_SharedCode` (non-zero library hash, never reaches the
fallback) and `FShaderMapResource_InlineCode`, whose `Code` has just been loaded by `FShaderMapBase::Serialize`
(`ShaderMap.cpp` ~L383; the bytecode hash `ResourceHash` is serialised with every inline code block on all platforms).
No serialization format change, no new data; the fix only changes how loaded data is identified, before the map is
registered, on the loading thread that owns it. Identical shader maps (same bytecode) are still shared.

**No recook needed.** Existing UE 5.9 cooked content (base game and UGC) already contains the hash. Verified: the
Windows package rebuilt with `-skipcook` from content cooked by the unpatched engine (cooked material byte-identical to
the broken build) renders correctly. Only binaries need rebuilding: editor, Windows game, Linux server, Android.

**Windows verification (2026-12-17).** Development Editor and Win64 Development rebuilt; package with inline shader code
(no shader archive in the pak, pak list identical to the previous build, 0 excluded-folder entries). DX11 and DX12: the
plane uses its own shader (`0de9a7cc…` / DXIL with 34.1146/45.7783), output (68.2, 91.6, 100) = emissive × pre-exposure
≈ 2, matching the editor; the frame matches the shared-code reference (≤ 87 of 1,037,952 pixels differ, animated hands/fire);
log errors/warnings identical to the unpatched build, no shader or material errors.

**Backup, patch and restore.** `I:\GameDev\Backups\UE59_EngineCustomisations\E59-1_InlineShaderMapIdentity\` (outside
the public repo): original file (SHA-256 `1bfc8317…66492de`), patched SHA-256 `7b1e6c71…a22ac86`, git patch, README.
Re-apply: `git apply <patch>` in `X:\UE5.9` (`--check` first). Restore: `git apply -R <patch>` or
`git checkout -- Engine/Source/Runtime/Engine/Private/Materials/MaterialShader.cpp`, then rebuild the editor and all
targets (no recook).

**Cross-platform builds with E59-1 (2026-12-17).** All three Development packages were rebuilt with the patched engine
(`-skipcook`, reusing the UE 5.9 cooked content; `MaterialShader.cpp` recompiled for each target), using the project's
credential-aware packaging scripts (pauses removed). Nothing was deployed or installed.

| Package | Output | Checks |
|---|---|---|
| Win64 Development | now `I:\GameDev\Builds\Win64_Dev_UE59_E59-1_preQuestFix_2026-12-17` (superseded by §2b) | Credential preflight OK, UAT exit 0; 0 entries from `NEW`/`ZeroPayMods`/`CodZombies`, no ShaderArchive; DX11 + DX12 RenderDoc captures correct (above) |
| Linux server Development | now `I:\GameDev\Builds\LinuxServer_Dev_UE59_E59-1_preQuestFix_2026-12-17` (superseded by §2b; unpatched: `LinuxServer_Dev_UE59_preE59-1_2026-12-17`) | Credential preflight OK, UAT exit 0; 0 excluded-content entries; `ServerArtifact` only in `DedicatedServerEngine.ini`, client config `ClientArtifact`; no retired credential; credential layout identical to the previous package |
| Quest ASTC Development | now `I:\GameDev\Builds\Android_ASTC_Dev_UE59_E59-1_preQuestFix_2026-12-17` (superseded by §2b; unpatched: `Android_ASTC_Dev_UE59_preE59-1_2026-12-17`) | Credential preflight OK, UAT exit 0; 0 excluded-content entries; `BP_ZP_GameInstance_OVR_r1` included; client credentials only, no retired credential; dev AFS token as before (USB-only); identical to the previous package |

**Pending manual testing (user):** see §2b (current packages).

**UGC regression test (status: pending manual testing).** Not run to completion on 2026-12-17: the temporary test assets
were removed again at the user's request; no result was obtained. While preparing it, a mod pipeline defect was found:
UE 5.9's cooker discards packages in `DirectoriesToNeverCook` even when they are requested with `-map=`, so the unchanged
mod cook command produces no `/Game/ZeroPayMods/UGC<ID>` content while still reporting `Success - 0 error(s)` (the
resulting pak would hold only `AssetRegistry.bin`). **Fixed 2026-12-17 (approved; project editor plugin, not an engine
change):** `ExecuteCookShellCmd` (`Plugins/ZeroPayEditorButtonsPlugin/.../ZeroPayEditorButtonsPlugin_CookPak.cpp`) now
adds `-ini:Game:[/Script/UnrealEd.ProjectPackagingSettings]:-DirectoriesToNeverCook=(Path=\"/Game/ZeroPayMods\")`
(array-entry removal for that cook process only; `DefaultGame.ini` unchanged, base-game and server cooks still exclude
`/Game/ZeroPayMods`), and `CookAndPackWindows`/`Android`/`LinuxServer` stop with an error instead of building a pak when
no `ZeroPayMods/UGC<ID>/` file was cooked (empty-mod-pak guard). Filtering, pak lists and the `AssetRegistry.bin` step
are unchanged. The Development Editor was rebuilt. **Not yet exercised: the user performs all UGC cooks and tests.**
Original source: `I:\GameDev\Backups\ZeroPayVR_QuestColourFadeFix_2026-12-17\`. Planned matrix (for manual testing): Content: two test mods cooked through the existing ZeroPay mod
pipeline (no pipeline change), each with a copy of a simple unlit material that differs only in a constant emissive
colour (mod A red, mod B green), plus a third copy in mod A that matches the base-game `ExtraBright` structure with a
blue constant; each on a plane in a small mod map. Matrix (Windows first, then Quest and the Linux server for loading):
1. Base game only: CigarRoom planes white.
2. Mount A, then B; load each mod map, then CigarRoom: red, green, blue and white, each correct.
3. Mount B, then A (reverse order): same result.
4. Load CigarRoom first, then mount the mods: same result.
5. Travel CigarRoom → mod A map → mod B map → CigarRoom three times; unmount and remount a mod in one session.
6. Negative control: the same mods with the unpatched package (backup) must show wrong colours, proving the test detects
   the bug.
Pass criteria: every material shows its own colour (RenderDoc: its own shader hash), no `Missing shader resource`,
no fallback to `WorldGridMaterial`/`DefaultMaterial`, no new log errors. Mod content stays in `/Game/ZeroPayMods`,
which base-game packages never cook.

### E59-2 – mobile lightmap UV primitive-slot fix (approved and applied 2026-12-18)

**Symptom.** Quest 3 only: individual static meshes (e.g. floor planes) switch between lighting states as the camera
moves (stable for a few mm, then switching; both eyes). Windows is unaffected. Runtime tests (2026-12-17):
`r.MeshDrawCommands.UseCachedCommands 0` removes it (cost: about +0.5 ms render thread, +0.4 ms RHI thread and
+0.3–0.7 ms GPU); `r.Mobile.MeshSortingMethod 1` pushes it beyond about 10 m; `DynamicInstancing 0`, `ForceLOD`, shadow,
occlusion and foveation switches have no effect.

**The regression.** On ES3.1 uniform-buffer platforms (Quest Vulkan) UE 5.9 merges consecutive cached draws with the same
state bucket into one instanced draw (`InstanceCullingContext.cpp` ~L1690–1805, at most 64 instances). Each merged draw has
a table of its distinct primitives (`BuildBatchedPrimitiveData.usf`), and each instance record stores its primitive's
slot (`BatchedPrimitiveSlotIndex`, written by `BuildInstanceDrawCommands.usf` L300). `LoadPrimitiveDataElementUBO`'s first
parameter changed from a draw instance index (UE 5.5: primitive data per instance) to that slot
(`SceneDataMobileLoader.ush` L13). `GetLightmapData(LightmapDataIndex, DrawInstanceId)` was not updated and still passes
`SV_InstanceID`, so in a merged draw instance *n* used slot *n*'s lightmap/shadow-map UV scale-bias. Instance order
(atomic) and merge grouping (view-dependent sort and visibility) change as the camera moves. Quest's local vertex
factory does not define `USE_INSTANCE_CULLING` (`LocalVertexFactory.cpp` ~L298–351), so it takes this branch.
Lightmapped static meshes share a state bucket because UE 5.9 creates no per-mesh lightmap uniform buffer when
GPU Scene supplies the data (`SceneManagement.cpp` ~L1423). The Vulkan uniform-block-offset path was reviewed and
is not involved. No Epic fix found (2026-12-18); an identical UE 5.6.1 forum report has no answer.

**Validity of the fix.** The 2-argument `GetLightmapData` exists only under `VF_USE_PRIMITIVE_SCENE_DATA`, and the
patched branch only under `SHADER_USES_PRIMITIVE_UBO` (vertex/pixel shaders on ES3.1 UBO platforms). Every caller
(`LocalVertexFactory.ush`, `LandscapeVertexFactory.ush`, `GeometryCollectionVertexFactory.ush`, through
`VF_GPUSCENE_GET_LIGHTMAP_UV_SCALE_BIAS`/`..._SHADOWMAP_...`) already obtains its transforms, primitive data and
`LightmapDataIndex` from `GetSceneDataIntermediatesUBO(DrawInstanceId)`, i.e. from the same instance record and
`BatchedPrimitiveSlotIndex`. The fix therefore uses exactly the lookup every draw on this path already depends on:
for unmerged and dynamic draws (one primitive) the slot is 0, as before; for merged draws, instanced static meshes and
draws split into several 64-instance batches it is the instance's own primitive. Compute shaders that include the file
(`BuildBatchedPrimitiveData.usf`, `BuildInstanceDrawCommands.usf`) and Nanite never compile this branch; desktop
(SM5/SM6) shaders are unchanged.

**Cost and impact.** One extra uniform-buffer read per vertex at most (the instance record is already loaded by the same
vertex shader). Keeps `UseCachedCommands=1` and draw merging. Windows/Linux server: shader output unchanged (Linux server
does not render). Editing a common shader include changes the shader DDC keys, so every platform recompiles the
affected shaders once (first editor start, every cook). No C++ rebuild, no serialization change. UGC: mods carry inline
shader code (`bShareMaterialShaderCode=False`, unchanged); mod materials get the fix on Quest only after being recooked
with the patched engine (the user handles UGC recooks). E59-1 is independent and stays applied.

**Backup, patch and restore.** `I:\GameDev\Backups\UE59_EngineCustomisations\E59-2_MobileLightmapPrimitiveSlot\`
(outside the public repo): original file (SHA-256 `80651e6b…29e762fb`), patched SHA-256 `1e60aadf…e540beb8`, git patch,
README. Re-apply: `git apply <patch>` in `X:\UE5.9` (`--check` first). Restore: `git apply -R <patch>` or
`git checkout -- Engine/Shaders/Private/LightmapData.ush`, then recook (shaders only). **On every engine upgrade**
check whether Epic changed `GetLightmapData`/`LoadPrimitiveDataElementUBO`; drop E59-2 if fixed upstream.

**Packages.** Quest 3 Development only, 2026-12-18: `I:\GameDev\Builds\Android_ASTC_Dev_UE59` (previous package
moved aside as `Android_ASTC_Dev_UE59_preE59-2_2026-12-17`). `Quest3CookInConsole.bat`, credential preflight OK, C++
target up to date (no rebuild), FULL COOK 0 errors / 65 warnings (as before), UAT exit 0. Shader DDC was not deleted:
740 shaders recompiled (dominated by the mobile lightmap base-pass permutations), unaffected shaders came from the DDC.
Pak: 16,567 entries, file list identical to the previous package; 0 entries from `NEW`/`ZeroPayMods`/`CodZombies`;
`BP_ZP_GameInstance_OVR_r1` present; staged client config byte-identical to the previous package; no
`DedicatedServerEngine.ini`/`UserEngine.ini`. Windows and Linux server packages deferred until the user
confirms the Quest fix.

**Runtime validation (Quest 3, 2026-12-18): passed.** Installed APK verified identical to the build (SHA-256);
`r.MeshDrawCommands.UseCachedCommands = "1"` (LastSetBy: Constructor, i.e. engine default; no config or device-profile
override). The user confirmed the lightmap flicker is completely gone.

**Performance (same spot and view as the 2026-12-17 baseline; CSV profiler + VrApi, 40 s captures, 72 Hz, budget 13.89 ms).**
Baseline = 2026-12-17 unpatched package, `UseCachedCommands=1` (A1, A2). E59-2 = patched package, `UseCachedCommands=1`
(C2, C3). Control = patched package, `UseCachedCommands=0` (D1, runtime only, restored to 1).

| Metric (avg; p99) | Baseline (A1/A2) | E59-2 (C2/C3) | Δ E59-2 vs baseline | Control, cached 0 (D1) |
|---|---|---|---|---|
| Frame time (vsync-bound game thread) | 13.93; 16.12 ms | 13.94; 16.68 ms | +0.01 ms (0.0 %); p99 +0.56 ms | 14.01; 19.73 ms |
| Render thread | 5.02; 6.01 ms | 5.08; 6.08 ms | +0.06 ms (+1.3 %) | 5.47 ms |
| RHI thread | 4.26; 5.78 ms | 4.24; 5.71 ms | −0.01 ms (−0.3 %) | 4.56 ms |
| GPU App time (VrApi) | 11.07 ms (max 12.17) | 10.71 ms (max 11.41) | −0.36 ms (−3.3 %) | 11.30 ms |
| GPU utilisation | 0.91 | 0.885 | −0.025 | 0.92 |
| FPS (min / avg) | 69–71 / 72.4 | 71 / 72.3 | – | 69 / 72.0 |
| Stale frames per 40 s | 17 | 20–25 | +3 to +8 | 44 |

Within run-to-run noise, E59-2 costs nothing measurable on CPU or GPU and keeps the full cached-command saving: the
control reproduces the 2026-12-17 workaround cost (+0.39 ms render thread, +0.32 ms RHI, +0.6 ms GPU, about twice the
stale frames). The slightly lower GPU time is probably thermal (headset 35–39 °C vs 41–45 °C the day before), not
the patch. Peak single frames 28–30 ms in all runs (one-off hitches, unchanged). Remaining headroom against 13.89 ms:
GPU about 3.2 ms, render thread about 8.8 ms. One further capture (C1) was discarded: the headset had just woken,
the system shell was also rendering, and the GPU ran at a lower performance level (2 instead of 4).

### E59-3 – temporary GPU-hang diagnostic journal (REMOVED 2026-12-21; archived)

**Status: removed from the engine on 2026-12-21.** The user closed the Quest GPU hang investigation and adopted the
Quest 3 1x MSAA workaround (`UE5.9_Migration_TechnicalDebt.md`, "Quest 3 GPU hang"). E59-3 was temporary diagnostic
instrumentation (approved 2026-12-19, revision 2 the same day, revision 3 on 2026-12-20). It was never a fix.

**What it was.** An in-memory journal in the RHI module (`ZeroPayDiagJournal.h/.cpp`, `ZeroPayDiagVulkan.cpp`) with
hooks in VulkanRHI, OpenXRHMD, Engine, RenderCore and Renderer: Vulkan submissions and completions, render passes,
query pools, breadcrumbs, OpenXR frame calls, map load and travel, a per-draw CPU journal, producer, staging, upload
and memory records, an optional indirect-argument GPU snapshot, a fence-event query and world-targeted draw isolation
(`zp.DiagJournal.*` console variables and commands). 22 modified and 3 new engine files.

**Removal (2026-12-21).** `git apply -R` of the revision 3 patch, after checking the patch against `patch.sha256` and
the engine files against `modified.sha256`. Result: all 22 files match `original.sha256` (git HEAD), the 3 new files
are deleted, and no `ZeroPayDiag`, `E59-3`, `zp.DiagJournal` or `ZEROPAY_DIAG` text remains under `Engine/Source`,
`Engine/Plugins/Runtime/OpenXR` or `Engine/Shaders`. E59-1, E59-2 and E59-4 checksums were re-verified afterwards and
each of the three patches still passes `git apply -R --check` on its own. `git status` in `X:\UE5.9` lists exactly
three modified files (`MaterialShader.cpp`, `LightmapData.ush`, `VulkanRenderpass.h`).

**Archive (kept, not active).** `I:\GameDev\Backups\UE59_EngineCustomisations\E59-3_GPUHangDiagnosticJournal\`:
revision 3 patch, original and modified files, checksums, `README.txt`, `TestPlan_rev3.md`, `tools\`,
`superseded_rev1\`, `superseded_rev2\`, `REMOVED_2026-12-21.txt`, and
`UnrealEngine_Customisations_asOfRemoval_2026-12-21.md` (this document's full E59-3 description before it was
condensed). Device evidence: `I:\GameDev\E59-3_rev3_runs\`. Re-applying it needs the user's approval.

**Binaries.** The Development Editor and the Quest package were rebuilt without E59-3 on 2026-12-21 (16:48 and 16:56;
verified: no journal text in the APK library or its symbols). Older Quest APKs kept as evidence still contain it. Presence check for an APK: the UTF-16LE string
`zp.DiagJournal.Isolate.Map` in `libUnreal.so`.

### E59-5 – multi-variant diagnostic build (CANCELLED 2026-12-21, never implemented)

Proposed after Run 7 (render-pass variants selected at startup plus guard draws). Approved, paused the same day before
any engine edit, then cancelled when the investigation was closed. No engine file was changed and there is nothing to
remove. The specification is kept in the evidence folder
(`I:\GameDev\E59-3_rev3_runs\scratchpad_evidence_2026-12-21\plan-for-review.md`) in case the work is reopened.

### E59-4 – Vulkan-conformant custom resolve render pass (approved 2026-12-21; active and retained)

**Status (2026-12-21 10:27): built and installed by the user (APK SHA-256 `ea821e59…e6b5053b`, build-id `6abde3dc…`). Conformance result: PASS – validation layer no longer reports 06872, 06853 or the depth/stencil resolve hazard, no new identifier (`I:\GameDev\E59-3_rev3_runs\V2_validation_layer_E59-4\`). Hang result: NOT CURED – main-menu isolation mask 7 at 4x MSAA still produces the kernel GPU hang on the first isolated frames, same signature as Run 5 (`I:\GameDev\E59-3_rev3_runs\R6_menu_isolation_E59-4\`). E59-4 is a valid correctness fix but is not the fix for the Quest GPU hang.**

**Decision (user, 2026-12-21): keep E59-4 applied.** It resolves genuine Vulkan validation violations. It did not
resolve the GPU hang and the Quest 3 1x MSAA workaround does not need it: with every attachment at one sample the
mixed-sample condition is false and the pass is built exactly as stock UE 5.9. It therefore only takes effect on a
Vulkan mobile device that still runs MSAA above 1 (other Quest models, or the Quest 3 during a retest).

Backup, patch and checksums: `I:\GameDev\Backups\UE59_EngineCustomisations\E59-4_ConformantCustomResolvePass\`
(`ZeroPay_E59-4_ConformantCustomResolvePass.patch`, `original\`, `modified\`, `*.sha256`, `README.txt`, `TestPlan.md`).
SHA-256 of `VulkanRenderpass.h`: original `5b44cb10…d6904f4e`, modified `90bf8abb…81c64a97`; patch `7a0c3f29…c071d19`.

**Defect.** With the mobile forward renderer's inline tonemap subpass (`ESubpassHint::CustomResolveSubpass`) at
MSAA > 1, subpass 2 referenced a single-sample colour attachment together with the multisampled depth/stencil
attachment and carried the depth/stencil resolve. Without `VK_EXT_multisampled_render_to_single_sampled` or the
AMD/NV mixed-sample extensions (none enabled; the first is not offered by the Adreno 740 driver) this violates
`VUID-VkSubpassDescription2-multisampledRenderToSingleSampled-06872`, and the tonemap pipeline
(`rasterizationSamples = 1`) violates `VUID-VkGraphicsPipelineCreateInfo-multisampledRenderToSingleSampled-06853`.
The construction is identical in UE 5.5.

**Device evidence (2026-12-21, revision 3 APK, `I:\GameDev\E59-3_rev3_runs\V1_validation_layer\`).**
`VK_LAYER_KHRONOS_validation` (in the Development APK) enabled with
`adb shell setprop debug.ue.commandline "-vulkanvalidation=2 -vulkandebugsync"` (cleared afterwards) reported 06872 at
`vkCreateRenderPass2KHR`, 06853 at `vkCreateGraphicsPipelines`, and `SYNC-HAZARD-READ-AFTER-WRITE` for the
depth/stencil resolve read. The 18 December session (questlog17) had the layer loaded through Android's GPU
debug-layer settings but no message callback, so it delivered nothing; that is why no error was seen then.

**The synchronisation hazard (complete messages: `evidence_original_build\validation_messages.txt` in the backup folder).**
Resource: the 4x scene depth/stencil image (`SceneDepthZ`). Earlier write: the automatic layout transition at the first
`vkCmdNextSubpass` (subpass 0 depth/stencil layout → `DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL`). Later access: the
fixed-function depth/stencil resolve read at the end of subpass 2, stage `COLOR_ATTACHMENT_OUTPUT`, access
`COLOR_ATTACHMENT_READ`. Dependency responsible: 0→1, whose destination scope was only `FRAGMENT_SHADER` /
`INPUT_ATTACHMENT_READ`, so nothing ordered the resolve read after the transition; the 1→2 dependency (source
`COLOR_ATTACHMENT_WRITE`) covers neither. E59-4 addresses this explicitly rather than moving it: the resolve now runs in
subpass 1, the destination of the 0→1 dependency, and that dependency's destination scope now contains exactly the stage
and access the message asks for. Subpass 1's own stencil writes are ordered before the resolve by the spec's
same-subpass rule. A second review pass (2026-12-21) checked this against the captured message and found no defect; its
statements about the validation layer's internals were from memory, so the post-build validation run is the proof.

**Change (mixed sample counts only; every other pass is built exactly as before).**

1. Subpass 1 carries the depth/stencil resolve (chained after the shading-rate info so subpass 0 does not inherit it).
2. The 0→1 dependency's destination adds `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT` /
   `VK_ACCESS_COLOR_ATTACHMENT_READ_BIT`, the stage and access of the resolve's read of the multisampled source.
3. Subpass 2 has no depth/stencil attachment and no resolve; its preserve list holds the resolve target (when depth is
   resolved) and the depth/stencil attachment (always, so the pass structure does not depend on store operations).

No vendor or platform check, no `VK_QCOM_render_pass_shader_resolve` flag, no extra draw, target or pass. The tonemap
draw uses no depth or stencil test. Layout hashes, framebuffers and attachment descriptions are unchanged.

**Independent review (2026-12-21, read-only).** No blocking defect. Its one actionable finding (preserve the
depth/stencil attachment regardless of store operation, for render-pass compatibility) is included above.

**Known limitations.**

* The Android external PSO compile service (`r.Vulkan.EnablePipelineLRUCache`, default 0, unused here) serialises
  subpasses without their preserve list. Keep it disabled while E59-4 is applied.
* Not addressed, pre-existing and reported by the same validation run: the 0→1 dependency does not cover subpass 1's
  stencil writes (`SYNC-HAZARD-WRITE-AFTER-WRITE`); `VUID-vkCmdDraw-None-09600` (scene colour input-attachment
  descriptor layout); `VUID-vkCmdDrawIndexed-None-07839` (stencil reference). Each needs its own approval.
* The invalid pass is not the cause of the hang: Run 6 (2026-12-21) reproduced the hang with E59-4 installed.

**Independence.** `VulkanRenderpass.h` is not modified by E59-1 or E59-2 (nor was it by the removed E59-3). After the
E59-3 removal on 2026-12-21 the file still matches `modified.sha256`, and `git apply -R --check` succeeds separately for
the E59-1, E59-2 and E59-4 patches.

**Rebuild and rollback.** C++ header of the VulkanRHI module: rebuild every target using it (Android game, Windows,
Linux). No shader recompile, no recook. Roll back with `git apply -R` of the E59-4 patch (or
`git checkout -- Engine/Source/Runtime/VulkanRHI/Private/VulkanRenderpass.h`), verify against `original.sha256`, rebuild.

## 2b. Final UE 5.9 corrections and packages (2026-12-17 evening)

Not engine changes; recorded here because they were found while validating E59-1.

**Quest colour-fade correction (project Blueprints).** Symptom on native Quest 3: every level faded in with correct
colours, then after about 1 s the whole view turned red/pink. Cause: a leftover test in `BP_ZP_PlayerController_r1`
BeginPlay (client) waited 3.0 s and called `SetHMDColor((R=1,G=0,B=0.3046,A=1), FadeAmount=0)`. On Windows this is
`SetManualCameraFade(0)` (invisible); on Android it called `SetHMDColorScaleAndBias(MakeColor(R,G,B,FadeAmount))`, i.e.
OpenXR compositor colour scale (1, 0, 0.30, 0), never reset. Present since 2026-10-11 (UE 5.5 era); not a UE 5.9
engine change (`SetHMDColorScaleAndBias`/`FOpenXRHMD::SetColorScaleAndBias` behave the same in 5.5 and 5.9). Fix,
made node by node with Unreal MCP (graph layouts and comment boxes kept; both Blueprints compile with no errors or
warnings):
* BeginPlay: the `Delay 3.0` → `SetHMDColor` (pink) nodes removed.
* `SetHMDColor`: `FadeAmount` clamped to 0–1 (both platforms). Windows still uses `SetManualCameraFade`. Android now
  uses colour **scale only**, bias left at 0: scale = `LinearColorLerp(white, MakeColor(R,G,B,1), FadeAmount)`, so
  `FadeAmount 0` restores (1,1,1,1) and the red damage flash (0.4) is (1, 0.6, 0.6, 1). Bias is not relied on: the
  Quest runtime advertises `XR_KHR_composition_layer_color_scale_bias`, but whether its compositor honours bias was not
  verified.
* New variable `HMDTransitionFadeActive` (set true where the headset is blacked out: `OnCameraManagerCreated`,
  `SetVRHeadsetBlack_OWNER`, the fade-down branch of `TriggerVRHeadsetFade_OWNER`; set false just before the fade-in
  `ReverseFromEnd`). The Android branch of `SetHMDColor` does nothing while it is true or the `Fade Timeline` is playing,
  so damage feedback cannot override a level-transition fade. The transition fade logic itself is unchanged.
* New function `RestoreHMDColour_Quest` (Android only: `SetHMDColor(white, 0)`); `BP_ZP_VRCharacter_r1`
  `CancelDamage_OWNING` calls it before stopping `FadeHeadsetOnDamageTimeline`. A finished damage flash restores
  colours through the timeline's last update (alpha 0).
* Backups of both assets (pre-change) and DSL snapshots: `I:\GameDev\Backups\ZeroPayVR_QuestColourFadeFix_2026-12-17\`.

**UGC mod cook correction (project editor plugin):** see the UGC paragraph in §2a (process-only never-cook override and
empty-mod-pak guard). The Development Editor was rebuilt (`ZeroPayEditorButtonsPlugin` only; Result: Succeeded).

**Fresh Development packages (full base-game cook, credential-aware project scripts with pauses removed; nothing
deployed or installed).** Previous packages moved aside (renamed, not copied) as `*_E59-1_preQuestFix_2026-12-17`.
The locked runtime folder `Win64_Dev_UE59\ZeroPayVR\Saved` (logs/config from earlier test runs) stayed in place.

| Package | Output | Build | Validation |
|---|---|---|---|
| Win64 | `I:\GameDev\Builds\Win64_Dev_UE59` | Preflight OK; FULL COOK 0 errors / 71 warnings; UAT exit 0 | 16,461 pak entries; 0 `NEW`/`ZeroPayMods`/`CodZombies`; 0 ShaderArchive/`.ushaderbytecode` (inline shader code); 0 ToolsetRegistry/MCP/AI tooling entries; client credentials only (`ClientArtifact` + mod.io key), no server secret, no retired credential; pak list identical to the previous package except the quarantined empty `Engine/Config/DefaultEngine.ini` |
| Linux server | `I:\GameDev\Builds\LinuxServer_Dev_UE59` | Preflight OK; FULL COOK 0 errors / 65 warnings; UAT exit 0 | 15,125 entries; same exclusion/inline-shader/tooling results; `ServerArtifact` only in `DedicatedServerEngine.ini` (private build), client config `ClientArtifact`; no retired credential; pak list identical except the same `DefaultEngine.ini` |
| Quest 3 ASTC | `I:\GameDev\Builds\Android_ASTC_Dev_UE59\ZeroPayVR-arm64.apk` | Preflight OK; FULL COOK 0 errors / 65 warnings; UAT exit 0 | 16,567 entries; same exclusion/inline-shader/tooling results; `BP_ZP_GameInstance_OVR_r1` present (2); `com.GingerNinja.ZeroPayVR`, versionCode 7, arm64-v8a, targetSdk 32; debug certificate SHA-256 `16578da5…0c9c28` (same as the previous APK); AFS USB-only (`bAllowNetworkConnection=false` in the manifest; config `ConnectionType=USBOnly`, `bIncludeInShipping=False`, `bAllowExternalStartInShipping=False`); dev AFS token in the dex as before; client credentials only |

All three: the cooked `BP_ZP_PlayerController_r1`/`BP_ZP_VRCharacter_r1` contain the fix (`HMDTransitionFadeActive`,
`RestoreHMDColour_Quest`); E59-1 is in every binary (`MaterialShader.cpp` SHA-256 `7b1e6c71…a22ac86`; per-target
`MaterialShader.cpp.o(bj)` and the game/server binaries built after the patch; staged binaries identical to the built
ones); `bShareMaterialShaderCode=False` and the three `DirectoriesToNeverCook` entries unchanged (`Config/` identical to
`HEAD`). Cook metadata for the UGC pipeline regenerated in `Saved/Cooked/<Platform>/ZeroPayVR/Metadata/`; copies
(without `Crypto.json`), logs, pak lists and fingerprint-only verification reports:
`Saved/PackagingDiagnostics_QuestFadeFix_2026-12-17/`.

**Outstanding manual testing (user):**
* Quest 3 (`adb install -r`, never the UAT install bats): no red/pink tint after the fade-in on every level; red damage
  flash appears and clears (also when killed mid-flash); level travel and respawn fades still work; CigarRoom planes
  white (E59-1).
* Windows desktop and PCVR: fades and damage flash unchanged; CigarRoom planes correct.
* Linux server: deploy manually with `DeployLinuxServer.sh`; Windows and Quest clients join.
* UGC: recook mods with the corrected pipeline (check each mod pak contains `ZeroPayMods/UGC<ID>/` files), then the
  UGC regression matrix in §2a. The user performs all UGC cooking, uploading and testing.

## 3. Third-party plugins installed in the old engines (now project-level in UE 5.9)

In UE 5.5 these plugins lived in `Engine/Plugins/MarketPlace/`. For UE 5.9 the used ones were moved into the project
(`Plugins/`, commit `6b06a9d`). Changes to them are **project-level plugin changes**, not engine changes.

| # | Plugin / file / function | Original | ZeroPay change (UE 5.5) | Reason | UE 5.9 project copy | Action |
|---|---|---|---|---|---|---|
| P1 | MetaXRPlatform 1.110.0, `OVRPlatformSubsystem.cpp`, `UOvrPlatformSubsystem::ShouldCreateSubsystem` | Creates the subsystem on every platform except commandlets/build machines. | `#if PLATFORM_WINDOWS return false;` – marked `KILLERJIM - We don't "do" OVR on windows, this subsystem kills PIE start times as it inits and delays for some network stuff`. | Windows/PCVR uses Steam; Meta Platform (entitlement, user ID/nonce → EOS) is only needed on Quest. | **Not present** in MetaXRPlatform 1.210.0. UE 5.9 builds now initialise Meta Platform on Windows (confirmed in the packaged Win64 log: `InitWithWindowsPlatform: ovr_PlatformInitializeWindows successful`). This is why the Meta telemetry crash only appeared after the migration, and is a likely contributor to the deferred 4–5 s PIE start delay. | **Restored 2026-12-16** (§3.1) |
| P2 | EIK 4.8, `EIKVoiceChat/Private/EOSVoiceChatUser.cpp`, channel-exit callback (`OnChannelExited`) | `if (Objects[0])` – indexes an empty array. | `if (Objects.Num() > 0)` | Array-out-of-bounds crash when leaving a voice channel with no bound listener object. | **Not present** (still `if(Objects[0])`). | **Restored 2026-12-16** (§3.1) |
| P3 | EIK 4.8, `OnlineSubsystemEIK/AsyncFunctions/Extra/EIK_BlueprintFunctions.cpp`, `UEIK_BlueprintFunctions::GetUserUniqueID` | Dereferences `PlayerController` without a null check (UE 5 branch). | Returns invalid ID when `PlayerController` is null. | Crash when Blueprints query a player whose controller is gone (e.g. during logout). | **Not present**. | **Restored 2026-12-16** (§3.1) |
| P4 | EIK 4.8, `OnlineSubsystemEIK/AsyncFunctions/Sessions/EIK_FindSessionByID_AsyncFunction.cpp`, `UEIK_FindSessionByID_AsyncFunction::FindSession` | Dereferences `GetUniquePlayerId(0)` without a null check. | Returns early when no user is logged in. | Crash when FindSessionByID runs before EOS login completes. Note: the early return never fires the node's failure delegate, so a Blueprint waiting on it stalls; a port should broadcast failure instead. | **Not present**. | **Restored 2026-12-16** (§3.1) |
| – | EIK 4.8 – 6 other files (`.uplugin`, `EIKSettings.h`, two `Build.cs`, `EIK_SharedFunctionFile.h`, `GoogleOneTap_APL.xml`) | – | Differ from the launcher manifest, but identical in both UE 5.5 installs and in the UE 5.9 project copy's base. | Upstream EIK revision, not ZeroPay edits. | – | None |
| – | PakLoader 1.7, AutoSettings, Tether, MetaXR (OculusXR) 1.106, modio_ue5 / modio_ue5_ui 2.0 | – | No ZeroPay changes found (identical across both UE 5.5 installs apart from stray empty `UnrealEditor.modules` files). No original download is available to diff against, so this is “no evidence of change”, not a proof. | – | PakLoader is project-level (UE 5.9 API port only). OculusXR, modio and ModioComponentUI are disabled in the UE 5.9 project; AutoSettings and Tether are not used. | None |

### 3.1 Restored in UE 5.9 (2026-12-16, project-level only; the engine stays unmodified)

| # | File | UE 5.9 change | Verification before the change |
|---|---|---|---|
| P1 | `Plugins/MetaXRPlatform/Source/OVRPlatform/Private/OVRPlatformSubsystem.cpp`, `ShouldCreateSubsystem` | Returns false when `PLATFORM_WINDOWS && ZEROPAY_DISABLE_OVR_SUBSYSTEM_ON_WINDOWS` (defaults to 1; build with 0 to undo). Android unchanged; `OculusPlatform` stays enabled; the telemetry workaround stays in place as a second line of defence. | No project C++ uses the subsystem (EIK's Oculus auto-login is commented out and compiled out). The only active asset referencing `/Script/OVRPlatform` is `BP_ZP_GameInstance_OVR_r1`, which is cooked for Android only. `BP_ZP_GameInstance_r1` selects by platform: "WINDOWS FLOW" = Steam (`EIK_ECT_STEAM_SESSION_TICKET`), "QUEST 3 / OCULUS FLOW" = soft-loaded OVR helper. The plugin's own request helpers null-check `GetSubsystem<UOvrPlatformSubsystem>()`. |
| P2 | `Plugins/EOSIntegrationKit/Source/EIKVoiceChat/Private/EOSVoiceChatUser.cpp` | `if(Objects[0])` → `if (Objects.Num() > 0 && IsValid(Objects[0]))` at all three sites with the same pattern in UE 5.9: `OnChannelDisconnected` (the UE 5.5 fix), and the participant-joined and participant-left branches of `OnChannelParticipantStatusChanged`. Voice routing, delegate order (`OnVoiceChatChannelExitedDelegate`, `RemoveChannelSession`) unchanged. | UE 5.9 EIK still indexed the possibly-empty array at all three sites. |
| P3 | `Plugins/EOSIntegrationKit/Source/OnlineSubsystemEIK/AsyncFunctions/Extra/EIK_BlueprintFunctions.cpp`, `GetUserUniqueID` | `!IsValid(PlayerController)` → `bIsValid = false`, empty `FEIKUniqueNetId` (the same result the function already returns for a missing player state). Build fix in the same file: three unreachable `break;` after `return` in `GetLoginStatus` removed (clang `-Wunreachable-code-break` once the file compiles outside the unity build). | – |
| P4 | `Plugins/EOSIntegrationKit/Source/OnlineSubsystemEIK/AsyncFunctions/Sessions/EIK_FindSessionByID_AsyncFunction.cpp`, `FindSession` | Null-checks the identity interface and the local user ID. On failure: `OnFail` broadcast once (guarded by `bDelegateCalled`), then `SetReadyToDestroy` + `MarkAsGarbage`, exactly like the node's existing failure paths, so the Blueprint node completes instead of waiting or crashing. | Improves on the UE 5.5 fix, which returned silently. |
| P5 | `Plugins/EOSIntegrationKit/Source/EIKVoiceChat/Functions/EVIK_Functions.cpp`, `UEVIK_Functions::EOSRoomToken` (2026-12-17) | Client-side room-token minting disabled: unless `ZEROPAY_ALLOW_CLIENT_VOICE_ROOM_TOKEN` is defined to 1 (default 0) the function logs one error and fires its delegate with failure; the original body is compiled out. The four `UE_LOG` lines that printed the OAuth response, the room response, the client base URL and the participant token are deleted (also from the compiled-out body). | The path needed a privileged voice client secret in every player build. Tokens are now issued by the dedicated server (`ZeroPayMod/Voice`, `Docs/Credentials.md` §2a). Backup of the original: `I:\GameDev\Backups\VoiceRedesign_2026-12-17\EVIK_Functions.cpp.orig`. |
| P6 | `Plugins/EOSIntegrationKit/Source/EIKShared/Private/EOSSDKManager.cpp`, `LogAuthInfo` / `LogConnectInfo` (the `EOSSDK INFO` console dump) (2026-12-17) | `AccessToken`, `RefreshToken` and both `IdToken` lines print `<redacted>` instead of the value (they were already excluded from Shipping; now also from Development). | Tokens must never reach logs. Backup: `...\VoiceRedesign_2026-12-17\EOSSDKManager.cpp.orig`. |

Backups: `I:\GameDev\Backups\ZeroPayVR_MetaXRPlatform_WindowsSubsystemOff_2026-12-16\` (P1, because MetaXRPlatform is
not in git: original, modified, patch, checksums). P2–P4 are in git with the EIK source. The UE 5.5 originals stay in
`I:\GameDev\Backups\UE55_EngineCustomisations\`.

P5–P6 (2026-12-17) are compiled but not yet packaged or runtime-tested; their regression tests are the voice tests in
`Docs/UE5.9_Migration_TechnicalDebt.md` ("Voice: dedicated-server tokens").

Status: the rebuilt packages passed runtime regression testing on Windows, Quest 3, Linux server connectivity and voice
(reported by the user, 2026-12-16). The edge cases below were not individually confirmed.

Regression tests: Windows desktop/PCVR – Steam login, EOS login, join the Linux server, no `LogOvrPlatform`
initialisation lines in the log, faster PIE start. Quest – Meta entitlement, Meta user ID/nonce → EOS login,
`UOvrPlatformSubsystem::Initialize` still logged. Voice – join/leave voice channels, a player leaving while in voice,
quitting the Quest client mid-session. FindSessionByID before and after EOS login (before login it must fire OnFail).

## 4. Project-level plugin customisations already tracked

* **VRExpansionPlugin** – ZeroPay `VRSliderComponent` progress events (`// ZeroPay`), restored in UE 5.9. Re-apply on
  every VRE upgrade. Details: `UE5.9_Migration_ProjectRules.md` §2.
* **MetaXRPlatform 1.210.0** – P1 above, plus the Windows-only telemetry crash workaround in `OVRPlatformEngineTelemetry.cpp`
  (`ZEROPAY_DISABLE_OVR_UNIFIED_TELEMETRY`). Details and patch: `UE5.9_Migration_ThirdParty.md`.
* **EOSIntegrationKit** – P2–P6 above, plus UE 5.9 API/memory-safety migration changes (e.g. `EIKStringBuffers` in
  `EIK_SharedFunctionFile.h`); known defects in `UE5.9_Migration_TechnicalDebt.md`.
* **PakLoader** – UE 5.9 API port (`FPakFile::FFilenameIterator` no longer copyable).
* ZeroPay's own plugins (`ZeroPayMod`, `ZeroPayModCore`, editor plugins) are project code, not customisations.

## 5. Engine-level rules from now on

* Do not modify `X:\UE5.9`. Prefer project-level solutions (command-line options, project config, project plugins).
* If an engine change becomes unavoidable, commit it in the engine repo on a local branch (for example
  `zeropay/5.9`), export it as a patch to `I:\GameDev\Backups\`, and add a row to this file.
* **`bShareMaterialShaderCode` must stay `False`** (`Config/DefaultGame.ini`): UGC mods depend on inline shader code.
  Never enable shared material shader code permanently, not even to work around a rendering problem.
* **On every Unreal Engine upgrade, review E59-1 (§2a):** check whether Epic changed `FMaterialShaderMap::Serialize` /
  `RuntimeShaderMapIdHash` or fixed the inline-code collision; re-apply the patch only if still needed, then rerun the
  CigarRoom capture test and the UGC regression test.
* **On every Unreal Engine upgrade, review E59-2 (§2a):** check `GetLightmapData(LightmapDataIndex, DrawInstanceId)` in
  `LightmapData.ush` against `LoadPrimitiveDataElementUBO`/`BatchedPrimitiveSlotIndex`; re-apply only if still needed,
  then retest the Quest lightmap flicker with `r.MeshDrawCommands.UseCachedCommands 1`.
* **E59-3 was removed on 2026-12-21 (§2a) and is archived only.** Never carry it forward to a new engine version and
  never re-apply it without the user's approval. E59-5 was cancelled before implementation.
* **E59-4 (§2a) is a retained Vulkan conformance correction, not the hang fix.** On every engine upgrade check whether Epic changed the custom resolve subpass in
  `FVulkanRenderPassBuilder::BuildCreateInfo`; re-apply only if subpass 2 still mixes sample counts. Keep the Android
  external PSO compile service disabled while it is applied.
* **Quest 3 standalone runs at `r.MSAACount=1`** (`Config/DefaultDeviceProfiles.ini`, profile `Meta_Quest_3`; a project
  setting, not an engine change). It is a workaround for the unresolved Quest GPU hang. On every engine or Quest
  driver upgrade follow the retest checklist in `UE5.9_Migration_TechnicalDebt.md` ("Quest 3 GPU hang") before
  removing it. Never restore MSAA automatically.
* Untracked engine items seen on 2026-12-17: `Engine/Config/DefaultEngine.ini` (E6 equivalent, created 2026-12-14;
  holds an older Android File Server token, not the current one; staged into packages as an empty 0-byte file) and
  `Engine/Binaries/Win64/vw_backup/` (configs extracted on 2026-12-17 by a package-verification script, including the
  project `DefaultEngine.ini` of the pre-rotation package with old credential entries). **Both quarantined 2026-12-17**
  to `I:\GameDev\Backups\UE59_EngineQuarantine_2026-12-17\` (private; README + `MANIFEST.sha256`, 109 files) and
  removed from `X:\UE5.9`: UE 5.9 has no `{ENGINE}/Config/Default*.ini` config layer, and the project config holds the
  AFS settings. Kept in place: `.mcp.json` (local Unreal MCP endpoint), `SetEnvironment.bat` (2026-12-14: toolchain paths for Linux
  clang, Android SDK/NDK, Java 21; no credentials) and `Engine/Extras/AgentTools/Skills/unreal-trim/content/SKILL.md`
  (2026-12-14, agent skill text). None are engine source changes.
