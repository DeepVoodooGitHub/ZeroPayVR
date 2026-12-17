# ZeroPayVR – credential handling (UE 5.9)

Status: mechanism implemented on 2026-12-16; every exposed credential rotated by 2026-12-17; voice room tokens moved to the dedicated server 2026-12-17 (section 2a; player packages no longer carry a voice credential). Not committed, not packaged. Progress and remaining
work are tracked in section 7. Every credential listed in section 1 as "compromised" was in the public GitHub repository `DeepVoodooGitHub/ZeroPayVR`
and must be treated as known to anyone. This document never contains credential values. Fingerprints are the first 6
hex characters of SHA-256 of the value, used only to tell values apart.

## 1. Inventory (values redacted)

Classes: **public ID** (identifies something; no access by itself), **client credential** (ships inside game clients,
so players can extract it; its power must be limited by the provider-side policy), **private secret** (must never
leave the build machine or the server).

| # | Credential | Fingerprint | Class | Consumers | Where it was | Exposure | Action |
|---|---|---|---|---|---|---|---|
| 1 | EOS `ServerArtifact` client ID + **secret** | id `1b9626`, secret `3f0d2d` | **private secret** (dedicated-server client; must be confirmed as TrustedServer policy) | Linux dedicated server (EIK `DedicatedServerArtifactName`) | `DefaultEngine.ini` EIK section **and** the unused `OnlineSubsystemEOS.EOSSettings` section; git history since the first EOS commit; **inside every Windows, Quest and Linux package built so far** (staged `DefaultEngine.ini`, verified) | public repo + client packages | **Done 2026-12-17:** secret reset (fp `beb575`), only in `DedicatedServerEngine.ini` |
| 2 | EOS `VoiceArtifact` client ID + secret | id `659ef0`, secret `6e4e65` | client credential **with privileged use** – clients call the EOS Web API `/auth/v1/oauth/token` (client_credentials) then `/rtc/v1/{deployment}/room/{room}` to mint voice room tokens (`EVIK_Functions::EOSRoomToken`, called by `BP_ZP_PlayerController_r1`). That Web API needs a voice-capable policy, so whoever extracts it can mint tokens for any voice room in the deployment | Windows, Quest (voice chat) – **no longer used** | `DefaultEngine.ini`; history; all packages | public repo + client packages | Secret reset 2026-12-17; new secret **never entered anywhere**. 2026-12-17: removed from `GeneratedEngine.ini` and the template, `VoiceArtifactName=ClientArtifact`, tokens issued by the dedicated server (section 2a). **Delete the client in the portal after the packaged voice test passes** **The client was deleted in the Epic portal on 2026-12-17** after the packaged voice test passed. |
| 3 | EOS `ClientArtifact` client ID + secret | id `100521`, secret `c8a65f` | client credential (player client, GameClient policy) | Windows, Quest, editor PIE; also the default artifact on the server | `DefaultEngine.ini` (both sections); history; all packages | public repo + client packages (unavoidable for a client credential) | **Done 2026-12-17:** secret reset (fp `886cd0`) |
| 4 | EOS Product / Sandbox / Deployment IDs | – | public ID | all | `DefaultEngine.ini` | – | No action (stay the same) |
| 5 | EOS `EncryptionKey` (64 hex, shared by the 3 artifacts) | `3138bb` | client-shipped key (encrypts EOS Player/Title Data Storage); the `IniKeyDenylist=EncryptionKey` rule does **not** strip it because it sits inside the `+Artifacts=(...)` struct | all | `DefaultEngine.ini`; history; all packages | public repo + client packages | **Done 2026-12-17:** new 256-bit random key (fp `57dd58`) in all three artifacts |
| 6 | mod.io game API key | `c5b7a5` | client credential (read-only public API access; also used for the email OAuth request/exchange) | Windows, Quest, Linux server (mod browse/download), email-auth creator flow | `DefaultGame.ini` `[/Script/Modio.ModioSettings]` **and** hardcoded `FAPIKey` in `ZeroPay_ModGlobal.h` (two copies); history; all packages | public repo + client packages | **Done 2026-12-17:** regenerated (fp `592b92`) |
| 7 | Android release keystore `zeropayvr.keystore` + store password (8 chars, `106097`); key password empty (= store password) | – | **private secret** (APK signing identity) | distribution (release) Quest builds only; development APKs are debug-signed | tracked file since `0b663118`; password in `DefaultEngine.ini`; history | public repo (file **and** password) | **Retired** (2026-12-17: only copy left is the offline backup; two identical copies in `I:\GameDev\Backups\` were deleted). New upload key: `I:\GameDev\Secrets\ZeroPayVR\android\zeropayvr-upload.jks`, alias `zeropayvr-upload` (created by the user) |
| 8 | Android File Server `SecurityToken` (32 chars) | old `36b2dd` → **new `eea103`** | dev-only token (UE embeds it in development APKs: found in `classes14.dex`; the config section is already denylisted from staged ini) | Quest development builds/deploys via AFS | `DefaultEngine.ini`; history | public repo + dev APKs | **Replaced 2026-12-17** (cryptographic RNG, 128 bit) in `Config/UserEngine.ini`. Development APKs already on a headset keep the old token until reinstalled |
| 9 | Steam `SteamDevAppId`, `UE_PROJECT_STEAMSHIPPINGID` | – | public ID | Windows | `DefaultEngine.ini`, `*.Target.cs` | – | No action |
| 10 | Meta `OculusAppId` | – | public ID | Quest (Meta Platform entitlement / user ID / nonce) | `DefaultEngine.ini` | – | No action |
| 11 | Meta `OculusApplicationToken` (OculusXR platform tool) | – | would be a private secret | – | `DefaultEditor.ini` – **empty in every revision** | none | No action; never fill it in a tracked file |
| 12 | EIK `ApiKey`, `OneClick_*`, Google client IDs | – | – | – | `DefaultEngine.ini` – empty | none | No action |
| 13 | mod.io creator OAuth access tokens | – | per-user private token | mod upload / edit / delete tools (`ModUpload/*`, `NewModSubmission`) | obtained at runtime from the email-code exchange and held in the editor-only `EUW_ZP_ModioWindow` variable `ModIO_AccessToken`; **no token value is stored in that asset, any tracked file or the history** (JWT scan) | none found | No action; never save a token as a variable default |
| 14 | Pak signing/encryption (`Crypto.json`) | – | would be private | – | `bEnablePakSigning`/encryption all off; no key configured | none | No action |
| 15 | Old engine `X:\UE5-Rel\Engine\Config\DefaultEngine.ini` AFS token | – | dev-only | – | untracked engine file + `I:\GameDev\Backups\UE55_EngineCustomisations\` | local only | Ignore once #8 is replaced |

Scans performed (no values printed): every tracked file and every text blob in the full git history (1,286 blobs,
all refs) for key/secret/token/password/API-key assignments, JWTs, PEM private keys, AWS/GitHub/Google/Slack token
formats; extracted `*.ini` from the current Windows, Linux server and Quest paks; the Quest APK; `Saved/Logs`
and the packaged-build logs (no mod.io key in any log; the mod.io diagnostics never log URLs). Only the items above
were found. The hex value in `Plugins/EOSIntegrationKit/.../EIKSettings.h` is EIK's upstream placeholder default
(identical to the marketplace copy), not a ZeroPay key.

## 2. Storage architecture

Three git-ignored files hold every credential; tracked config holds none. Templates are in
`Tools/Credentials/Templates/` (outside `Config/`, because UAT stages **every** `*.ini` under `Config/` that no rule
denies).

| File (git-ignored) | Holds | UE 5.9 behaviour (verified in source) | Ends up in |
|---|---|---|---|
| `Config/GeneratedEngine.ini` | `ClientArtifact` (the only EOS artifact allowed), `[ZeroPay.ModIO] ApiKey` | "ProjectGenerated" layer `{PROJECT}/Config/Generated{TYPE}.ini` of the runtime config hierarchy (`Runtime/Core/Public/Misc/ConfigHierarchy.h`), read by the editor, cooker and packaged games on every platform. Staged because of `[Staging] +AllowedConfigFiles` in `DefaultGame.ini` | every package (by design: client credentials) |
| `Config/DedicatedServerEngine.ini` | `ServerArtifact` | `ConfigContext.cpp` adds `DedicatedServer` as an extra platform layer only when `IsRunningDedicatedServer()`, mapped to `Config/DedicatedServer{TYPE}.ini`. `CopyBuildToStagingDirectory.Automation.cs` stages `dedicatedserver*` files only when `SC.DedicatedServer` | Linux server package only; never a Windows or Quest package |
| `Config/UserEngine.ini` | Android File Server token; Android release signing (alias, passwords, **absolute** keystore path outside the repo) | "GameDirUser" layer `{PROJECT}/Config/User{TYPE}.ini`, read by the editor and by UBT/UAT (`ConfigHierarchy.cs`); `UEDeployAndroid` reads `KeyStore` with `Path.Combine(BuildPath, KeyStore)`, so an absolute path works. Denied from staging by `[Staging] +DisallowedConfigFiles` | no package |

How EIK resolves artifacts (`EIKSettings.cpp`): with no `-EOSArtifactNameOverride`/`-EpicApp`, a dedicated server
uses `DedicatedServerArtifactName` (`ServerArtifact`), a client uses `DefaultArtifactName` (`ClientArtifact`), voice
uses `VoiceArtifactName`, which is now `ClientArtifact` (the voice platform only joins rooms with a server-issued
token; on the server every name resolves to `ServerArtifact`). `+Artifacts=` entries
from all layers are merged, so the artifacts can live in different files. The names stay in tracked
`DefaultEngine.ini`.

The mod.io key is no longer compiled in. `ZeroPayModIO::GetApiKey()` (`Plugins/ZeroPayMod/.../ZeroPay_ModGlobal.cpp`)
reads `[ZeroPay.ModIO] ApiKey` from `GEngineIni` once and caches it; if it is missing it logs one error (never the
value). All five call sites use it. `[/Script/Modio.ModioSettings] ApiKey` is now empty (the modio plugin is disabled;
fill it from local config if that plugin is ever re-enabled).

Rules that keep it safe:

* Never enter credentials through Project Settings (EIK artifacts, Android Distribution signing, Android File Server):
  the editor writes the whole object into tracked `DefaultEngine.ini`. Edit the local files with a text editor.
* Never put the server artifact (or any admin/creator token) in `GeneratedEngine.ini`. The preflight refuses it.
* Never add `DedicatedServerEngine.ini` to `AllowedConfigFiles`: the allow list is checked before the dedicated-server
  rule and would stage it into clients.
* Keep `bMakeBinaryConfig` off. The binary config is produced by UnrealPak, which is not a dedicated server, so it would
  bypass the server-only layer. Re-verify sections 2 and 5 before ever enabling it.
* No credential is passed on a command line (UAT, scripts, `-ini:` overrides) or printed.
* Do not assume client credentials are confidential: they ship in every client. Their protection is the provider-side
  policy (least privilege) and rotation, not secrecy.

### Preflight

`Tools/Credentials/Check-ZeroPayCredentials.ps1 -Target Windows|Quest|LinuxServer|Editor [-Distribution] [-LeakCheckOnly]`
is called by `WindowsCookInConsole.bat`, `Quest3CookInConsole.bat` and `LinuxServerCookInConsole.bat` before UAT and
stops the script with a clear message when:

* a required local file or artifact field is missing or still a `<placeholder>` (Windows/Quest: client artifact and
  mod.io key; LinuxServer: also the server artifact; Quest `-Distribution`: release signing, keystore
  absolute, existing and outside the repository);
* the server artifact, or **any EOS artifact other than `ClientArtifact`** (e.g. a voice client), is in the
  client-staged file; `VoiceArtifactName` is anything but `ClientArtifact`;
* a local credential file is tracked or not ignored, or a `*.keystore`/`*.jks`/`*.p12`/`*.pfx`/`*.pepk` is tracked;
* any tracked or addable `*.ini` sets `ClientSecret`, `KeyStorePassword`, `KeyPassword`, `SecurityToken`, `ApiKey`,
  `EncryptionKey`… or holds an artifact with a secret;
* any value from the local files appears in any tracked or addable text file.

It prints file and setting names only. Git hook (per clone; **installed in this clone 2026-12-17**):
`cp Tools/Credentials/pre-commit .git/hooks/pre-commit` (runs the leak check; checks the working tree, so stage what
you checked). Tested: a planted copy of a local value in an untracked file makes the hook fail. Never bypass it with
`--no-verify`. Second layer: `.gitignore` ignores the three local files, `Config/*/User*.ini`, `Generated*.ini`,
`DedicatedServer*.ini`, `*.keystore`, `*.jks`, `*.p12`, `*.pfx`, `*.pepk`, `/Secrets/`; `git add` refuses them without
`-f`, and the preflight fails if any of them is ever tracked.

## 2a. Voice chat: dedicated-server-issued EOS room tokens (2026-12-17)

Supported architecture for the current release baseline: **voice chat works only in games hosted by the dedicated
server**. Listen-server and standalone games run normally with voice unavailable (deferred work:
`UE5.9_Migration_TechnicalDebt.md`, "Deferred: listen-server sessions and voice").

Before: every client held a voice client secret and minted its own room token through the EOS Web API
(`EVIK_Functions::EOSRoomToken`), for the fixed room `Test123` shared by every server in the deployment.

Now (code in `Plugins/ZeroPayMod/Source/ZeroPayMod/Voice/`):

1. Server game logic (`BP_ZP_PlayerController_r1`, `SpawnPawn`) calls `ZeroPay Voice Auth → AuthorizeVoiceChannel("Test123")`.
   Only a dedicated server with a remote owning player and loaded server credentials authorises; the result is the
   EOS room `Test123-<random per-server-process id>` (servers no longer share a room). It is sent to the owning client
   as before (`ConnectVoiceChatEvent_OWNER`).
2. The client initialises EIK voice (platform from `ClientArtifact`), logs in to voice with its **EOS Product User ID**
   (`GetLocalVoiceUserId`), then calls `RequestVoiceRoomCredentials`, which sends only its EOS Connect ID token
   (`EOS_Connect_CopyIdToken`) to the server (`ServerRequestVoiceCredentials`, owning connection only). It never names
   the room.
3. The server (`UZeroPay_VoiceTokenService`, a game-instance subsystem that exists **only** when
   `IsRunningDedicatedServer()`): rate limit (2 s between requests, 12 per 10 min per player, one in flight, ID token
   size limit) → `EOS_Connect_VerifyIdToken` on the server's EIK platform; the verified Product User ID must equal the
   connection's `PlayerState` unique ID, and the token's product/sandbox/deployment must match → Web API
   client-credentials login with the server artifact (`DedicatedServerArtifactName`, from
   `DedicatedServerEngine.ini`; access token cached until shortly before expiry, refreshed once on HTTP 401) → `POST
   /rtc/v1/{deployment}/room/{authorised room}` for that one verified participant (`clientIp` only when the connection's
   address is a public IPv4).
4. Before delivery the request must still match the same component, owning connection (open), player ID, room and
   authorisation generation; disconnect, map travel (`EndPlay`), a new `AuthorizeVoiceChannel` or
   `RevokeVoiceAuthorization` cancel it. The credentials go back by `ClientVoiceCredentials` (Client, Reliable: sent
   on the owning connection only) in the JSON EIK's `JoinEOSRoom` expects; the existing join graph is unchanged.
5. Failure and refresh: retryable failures back off (2, 4, 8, 16, 30, 30 s; then "voice unavailable"). Participant
   tokens are single-use join credentials, so an unexpected room disconnect (`OnVoiceChatChannelExited` with an error)
   requests a new token and rejoins through the same Blueprint delegate. A deliberate leave does not.
6. Respawn: membership belongs to the player's connection and authorised room, not the pawn. On a respawn into the
   same room `AuthorizeVoiceChannel` returns false while the client holds delivered credentials or has a request in
   flight, so the client is not told to reconnect and no token is issued. Without delivered credentials it re-prompts
   at most every 30 s. Positional voice follows the new pawn automatically (EIK resolves `PlayerState->GetPawn()` per
   audio frame).

Nothing in this path logs a token, an ID token, a credential, a response body or an `Authorization` header (only HTTP
status / EOS result codes). The legacy client path `EVIK_Functions::EOSRoomToken` is compiled out
(`ZEROPAY_ALLOW_CLIENT_VOICE_ROOM_TOKEN` defaults to 0; the node fails immediately) and its token logging is removed;
the EIK `EOSSDK INFO` console dump redacts access, refresh and ID tokens (`Docs/UnrealEngine_Customisations.md` P5, P6).

**Transport confidentiality (accepted risk, RELEASE-BLOCKING).** Dedicated-server connections use the plain IP net driver
(EIK uses EOS P2P sockets only for non-dedicated hosts, `OnlineSessionEOS.cpp`), and no packet encryption
(`PacketHandler` AES-GCM component + encryption-token key exchange) is configured. An owning-client RPC only selects
the recipient: the ID token (client → server) and the participant token (server → client) travel unencrypted, so an
on-path attacker (same Wi-Fi/LAN, ISP, compromised router) could read them. Impact is bounded: a participant token
is single-use, short-lived and valid for one room and one Product User ID (it lets the attacker join that room as
that player before the player does); an ID token lets the attacker request a voice token for that player on that
server only within its lifetime. The whole game protocol has the same exposure today. Proper fix: enable UE packet
encryption for dedicated-server connections (significant networking change). User decision 2026-12-17: accepted for
development and trusted-network testing only; not implemented now. Secure transport and protection against ID-token
interception and replay must be reviewed and fixed before any public game release.

EOS portal (Product Settings → Clients / Client Policies), see the final report for the full list:

* `ServerArtifact` client (BaseServerPolicyName / TrustedServer-type policy, "User required" **off**): must allow
  Voice **`createRoomToken`** (Web API `/rtc/v1/.../room/...`); `kick`/`mute` are not used and need not be granted.
  ID-token verification and the client-credentials login need no extra action. Do not assume the existing policy
  already has `createRoomToken`: check it; the server log shows `EOS voice room token request failed (HTTP 403)` if not.
  **Verified by the user 2026-12-17:** BaseServerPolicyName grants `createRoomToken`, `mute` and `kick`, "User
  required" disabled.
* `ClientArtifact` client (BaseClient policy): needs **no Voice permissions** (joining with a token makes no
  voice-backend policy request). Keep the Connect/Sessions/etc. permissions the game already uses; remove any Voice
  actions only after testing.
* `VoiceArtifact` client (VoiceClient policy): **deleted in the portal on 2026-12-17** after the packaged
  Windows/Quest ↔ Linux-server voice test passed. Old packages that still contain its secret can no longer use it.

## 3. Setting up a machine (or after rotation)

1. Copy the three templates from `Tools/Credentials/Templates/` to `Config/GeneratedEngine.ini`,
   `Config/DedicatedServerEngine.ini` and `Config/UserEngine.ini` (drop `.template`).
2. Type or paste each value **directly from the provider dashboard into these files** in a local editor. Do not paste
   credentials into chats, tickets, commit messages or terminals.
3. Run `powershell -ExecutionPolicy Bypass -File Tools\Credentials\Check-ZeroPayCredentials.ps1 -Target Windows` (and
   `LinuxServer`, `Quest`). It must report OK.
4. Restart the editor after changing any of the files (config is read at startup).
5. Restrict the three files to your account (done on this machine 2026-12-17):
   `icacls Config\UserEngine.ini /inheritance:r /grant:r "%USERNAME%:F" "SYSTEM:F"` (same for the other two).
   `I:\GameDev\Secrets` is restricted the same way (inherited by `ZeroPayVR\android`).

The current (compromised) values were moved into these three local files on 2026-12-16 so that builds keep working
until rotation. The original tracked files and the retired keystore are in the protected offline folder
`I:\GameDev\Secrets_Offline\ZeroPayVR\2026-12-16_pre-rotation_COMPROMISED\` (access limited to the user account and
SYSTEM; SHA256SUMS inside). Delete that folder after every old credential has been revoked. Note that earlier project
backups under `I:\GameDev\Backups\` also contain the old `DefaultEngine.ini`/`DefaultGame.ini`. That folder holds the
**only** remaining copy of the retired `zeropayvr.keystore` (searched 2026-12-17: `I:\GameDev`, `X:\`, the user profile;
the identical copies in `Backups\69_ModelsWIP` and `Backups\Before5p9` were deleted after hash comparison).

## 4. Rotation procedure (to run only after approval; in this order)

Do every step in the provider's web interface and the local files. Never send a new value to anyone.

1. **EOS trusted-server client (highest priority).** Epic Developer Portal → ZeroPay VR product → Product Settings →
   Clients. Check the client used as `ServerArtifact` (client ID fingerprint `1b9626`) and note its policy. Create a new
   client, policy **TrustedServer** (or a custom policy with only the server actions you use), named e.g.
   `ZeroPay Dedicated Server 2026-12`. Put its ID and secret in `Config/DedicatedServerEngine.ini`. After the new
   server package is deployed and tested, **delete the old client** in the portal (deleting, not just rotating, is what
   invalidates the public secret). Until then anyone can act as a trusted server in your deployment.
2. **EOS voice client.** No longer needed: voice tokens come from the dedicated server (section 2a). Never put a
   voice or other privileged client in `Config/GeneratedEngine.ini`. The `VoiceArtifact` client (fingerprint
   `659ef0`) was deleted on 2026-12-17.
3. **EOS player client.** Create a new client with the **GameClient** policy for `ClientArtifact`; update
   `Config/GeneratedEngine.ini`; delete the old client after testing.
4. **EOS encryption key.** Generate a new 64-hex-character value locally (e.g. PowerShell:
   `-join ((1..32) | % { '{0:x2}' -f (Get-Random -Max 256) })` typed straight into the file, or the EIK settings
   generator **without saving Project Settings**). Use the same value in all three artifacts.
5. **mod.io API key** (game 10012). The key is a client credential: it ships in every package, so regenerating it
   limits the damage of the public copy but does not make the new one secret.
   1. mod.io → your game's admin dashboard → API access (the game's "API key" panel): regenerate the key. The old
      key stops working immediately; every existing build loses mod.io access (acceptable pre-release).
   2. Open `I:\GameDev\ZeroPayVR\Config\GeneratedEngine.ini` in a local text editor (e.g. `notepad
      Config\GeneratedEngine.ini`). In section `[ZeroPay.ModIO]`, replace everything after `ApiKey=` with the new key:
      no quotes, no spaces, one line. Save. Do not paste it anywhere else (chat, terminal, Project Settings,
      `DefaultGame.ini`); clear the clipboard afterwards.
   3. Run the preflight for `Windows`, `Quest`, `LinuxServer` and `-LeakCheckOnly`: all OK. It refuses a placeholder or
      empty key and any copy of the key in a tracked file.
   4. Restart the editor (`ZeroPayModIO::GetApiKey()` caches the key once per process). Check that the mod list loads
      and the log has no "No mod.io API key configured" error.
   5. The key reaches the packages only through `GeneratedEngine.ini`, so all three packages (including the Linux
      server, which also browses/downloads mods) must be rebuilt before they use it.
   6. Also review the mod.io account's personal OAuth access tokens and revoke any that were used for testing uploads.
6. **Android File Server token. Done 2026-12-17** (new 128-bit random value in `Config/UserEngine.ini`, fingerprint
   `eea103`). To repeat: use the snippet in section 4a (it never displays the value). Rebuild the Quest development APK
   and reinstall it (`adb install -r`) so the headset stops accepting the old public token.
7. **Android release key.** The folder `I:\GameDev\Secrets\ZeroPayVR\android\` exists (2026-12-17), restricted to your
   account and SYSTEM. `Config/UserEngine.ini` already contains `KeyStore=I:/GameDev/Secrets/ZeroPayVR/android/zeropayvr-upload-v2.jks`
   and `KeyAlias=zeropayvr-upload`; only the password is missing.
   (2026-12-17: the current key is `zeropayvr-upload-v2.jks`; the first key `zeropayvr-upload.jks` is retired, see
   section 7.) Steps (you type every password at a prompt):
   1. In PowerShell, run the installed Java 21 (Temurin 21.0.13, `JAVA_HOME=X:\UnrealToolchains\Java21`) keytool:
      ```
      & 'X:\UnrealToolchains\Java21\bin\keytool.exe' -genkeypair -v -storetype PKCS12 -keystore 'I:\GameDev\Secrets\ZeroPayVR\android\zeropayvr-upload-v2.jks' -alias zeropayvr-upload -keyalg RSA -keysize 4096 -sigalg SHA256withRSA -validity 10000
      ```
      No `-storepass`/`-keypass`/`-dname` on the line. keytool prompts for the keystore password twice (input is
      hidden), then for the certificate name fields, then asks you to confirm. PKCS12 uses the keystore password for
      the key too, so there is no separate key-password prompt.
   2. Password: long and random from your password manager, **without** `'`, `"`, `\` or `$` (UE writes it into a
      Groovy single-quoted string in `Intermediate/Android/.../buildAdditions.gradle`; the preflight rejects these).
   3. Name fields: they are embedded in the public certificate of every release APK. Use only what you are happy to
      publish (e.g. the studio/game name); they need not be a person's name.
   4. Open `Config\UserEngine.ini` in a local text editor and type the password after `KeyStorePassword=`. Leave
      `KeyPassword=` empty (UE then uses the keystore password). Save.
   5. Back up `zeropayvr-upload-v2.jks` and its password offline (password manager + an encrypted drive). Losing either
      means you can no longer update a store listing signed with it.
   6. Check: `powershell -ExecutionPolicy Bypass -File Tools\Credentials\Check-ZeroPayCredentials.ps1 -Target Quest -Distribution`
      reports OK. Optional: `& 'X:\UnrealToolchains\Java21\bin\keytool.exe' -list -v -keystore 'I:\GameDev\Secrets\ZeroPayVR\android\zeropayvr-upload-v2.jks'`
      (password prompt) shows the certificate SHA-256 fingerprint, which is public and is what store dashboards show.
8. **Meta Developer Dashboard.** The game is not yet uploaded with a release key, and development APKs are signed with
   the Android debug certificate. Check, under the app's Platform Services / Android key hashes (or the equivalent
   "Android keystore hash" field used for entitlement/Platform SDK), whether a key hash for the old
   `zeropayvr.keystore` is registered: if so, remove it and register the new upload key's hash when you first upload a
   release-signed build. Uploading to a Meta release channel binds the app to the first signing certificate, so use
   only the new key for any upload. The debug key hash (if registered for development) is unaffected.
9. Run the preflight for all three targets, then rebuild and validate (section 5).

### 4a. Android File Server (AFS) – verified 2026-12-17

UE 5.9 source (`Engine/Plugins/Runtime/AndroidFileServer/Source/AndroidFileServer/AndroidFileServer_UPL.xml`):
when the build configuration is `Shipping` and `bIncludeInShipping` is false, `bEmbedAFS` is set to false, so the
AFS service, its exported activity/service, the network meta-data and every `$S(SecurityToken)` insertion are left out
of the APK; with `bAllowExternalStartInShipping` false, external start is also off. The project sets
`bIncludeInShipping=False` and `bAllowExternalStartInShipping=False` in `DefaultEngine.ini`; no other config layer
(`Config/Android/`, `UserEngine.ini`) overrides them. **Shipping APKs contain no AFS and no token.**
Development APKs (what `Quest3CookInConsole.bat` builds, `-clientconfig=Development`) do embed AFS and the token; UBT
also writes the token into the local push script under `Binaries/Android` when libraries are not bundled.

Current settings (tracked `DefaultEngine.ini`, 2026-12-17): `bEnablePlugin=True` (development deploys),
`bAllowNetworkConnection=False` (**USB only**: the AFS server inside a development APK is told via manifest meta-data
not to accept network connections; set 2026-12-17, effective from the next Quest build), `ConnectionType=USBOnly`
(host side), `bIncludeInShipping=False`, `bAllowExternalStartInShipping=False`. Only switch network back on for a
specific Wi-Fi deploy need, and switch it off again afterwards.

Regenerating the token without displaying it (PowerShell, from the project root):

```
$b = New-Object byte[] 16; [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b)
$t = -join ($b | % { $_.ToString('X2') }); $f = "$PWD\Config\UserEngine.ini"
[IO.File]::WriteAllText($f, ([IO.File]::ReadAllText($f) -replace '(?m)^SecurityToken=.*$', "SecurityToken=$t"), (New-Object Text.UTF8Encoding($false)))
```

Never set `SecurityToken` to `[AUTO]` or open the Android File Server Project Settings page and save: the editor would
generate a token and write it into tracked `DefaultEngine.ini` (`AndroidFileServerRuntimeSettings::PostInitProperties`).

## 5. Verification and packaging tests (proposed, after approval)

1. Preflight OK for `Windows`, `Quest`, `LinuxServer`; `-LeakCheckOnly` OK.
2. Editor: starts, EIK login in PIE works (client artifact from `GeneratedEngine.ini`), mod list loads (mod.io key).
   Open Project Settings → EOS Integration Kit and Android without saving, then confirm `git diff Config` is empty.
3. Build all three packages with the project scripts (incremental; preserve previous packages).
4. Extract the staged `*.ini` from each pak into a scratch folder and compare fingerprints only (never print):
   * Windows and Quest: contain `GeneratedEngine.ini` (Client artifact only, mod.io key); **no**
     `DedicatedServerEngine.ini`, **no** `UserEngine.ini`; the server secret appears in **no** file.
   * Linux server: contains `GeneratedEngine.ini` and `DedicatedServerEngine.ini`; no `UserEngine.ini`.
   * No package contains the keystore password, AFS token (except the dex embedding in development APKs) or keystore.
   * Then delete the extracted files.
5. Never-cook exclusions still verified in the paks (`/Game/NEW`, `/Game/ZeroPayMods`, `/Game/CodZombies`), the Quest pak
   contains `BP_ZP_GameInstance_OVR_r1`, AI/MCP tooling absent.
6. Runtime: Windows ↔ Linux server ↔ Quest sessions, EOS login (Meta auth on Quest), voice chat (section 2a and the
   voice regression list in `UE5.9_Migration_TechnicalDebt.md`), mod download.
   The server log must show the server artifact in use (EIK logs the artifact name, not the secret).
7. Quest distribution test (once the new key exists): `-Distribution` preflight, `apksigner verify --print-certs` shows
   the new certificate; install only with `adb install -r` (a different certificate needs a manual uninstall first,
   which wipes app data – acceptable now, the user's decision).
8. After the old EOS clients are deleted: an old package must fail EOS login (proves revocation).

## 6. Residual risks and decisions needed

* **Git history still contains every old value** (public). Rotation/revocation is what neutralises them; a history
  rewrite (git filter-repo + force push) is optional, cosmetic after revocation, and needs the user's decision.
  Do not push the cleaned `main` until the old EOS server client has been deleted or at least rotated.
* **Voice tokens travel unencrypted** between the dedicated server and the client (section 2a, "Transport
  confidentiality"). Accepted for development/trusted-network testing only (2026-12-17); **release-blocking**.
* **Linux server packages contain the trusted-server secret** (`DedicatedServerEngine.ini` in the pak). Every Linux
  server package is a private development build: never distribute it. Secure credential provisioning for future
  community-hosted servers is deferred (`UE5.9_Migration_TechnicalDebt.md`, "Deferred" item 5).
* Packages built before 2026-12-17 still contain the old voice client secret; the client itself was deleted on
  2026-12-17, so the secret is useless.
* Client credentials (EOS player client, mod.io key) are extractable from any client by design; least-privilege
  policies and rotation are the controls.
* UE itself writes the Android keystore password into `Intermediate/Android/.../gradle.properties` during distribution
  builds (git-ignored `Intermediate/`); `apksigner` repackaging passes it as an argument. This is engine behaviour,
  not changed (the engine stays unmodified).
* Development APKs embed the AFS token by design. The development APK currently installed on the headset still has
  the **old, public** token and network AFS enabled until a rebuilt APK is installed with `adb install -r`. Keep the
  headset off untrusted networks until then.
* Signing passwords sit in plain text in `Config/UserEngine.ini` (account-restricted ACL) and in UE's generated
  `Intermediate/Android` Gradle files during distribution builds; rely on disk encryption / account security for the
  build machine. The release APK carries only the public certificate, never the keystore or its passwords.

## 7. Progress and remaining tasks

Done (local, uncommitted):

| Date | Item |
|---|---|
| 2026-12-16 | Storage mechanism, preflight, templates, staging rules; secrets removed from tracked files; keystore untracked; offline backup |
| 2026-12-17 | AFS `SecurityToken` replaced (fingerprint `eea103`); `bAllowNetworkConnection=False` (USB only); Shipping exclusion verified in UE source |
| 2026-12-17 | Release-key folder `I:\GameDev\Secrets\ZeroPayVR\android\` (account-only ACL); `UserEngine.ini` pre-filled with keystore path and alias; preflight rejects passwords Gradle cannot take |
| 2026-12-17 | Old keystore only in the offline backup (two backup copies deleted) |
| 2026-12-17 | Local credential files restricted to the user account; pre-commit hook installed and tested |
| 2026-12-17 | mod.io consumers verified: all five C++ call sites (`ZeroPay_HTTPEngine.cpp` x2, `ZeroPay_ModQueryFunctionLib.h`, `ZeroPay_ModAuthRequestFunctionLib.cpp`, `ZeroPay_ModAuthExchangeFunctionLib.cpp`) use `ZeroPayModIO::GetApiKey()`; a byte scan (ASCII + UTF-16) of 18,332 source, config, doc and asset files (`.uasset`/`.umap`, excluding `/Game/NEW`) found the key only in `Config/GeneratedEngine.ini` and no Blueprint/asset `api_key` literal; `[/Script/Modio.ModioSettings] ApiKey` and EIK `ApiKey` are empty |
| 2026-12-17 | User: release keystore `zeropayvr-upload.jks` created; `-Target Quest -Distribution` preflight OK |
| 2026-12-17 | User: mod.io game API key regenerated and entered in `GeneratedEngine.ini` (old `c5b7a5` → new `592b92`) |
| 2026-12-17 | User: EOS server client (`ServerArtifact`, BaseServerPolicyName policy, client ID `1b9626` unchanged) **secret reset** in the portal, new secret in `DedicatedServerEngine.ini` (old `3f0d2d` → new `beb575`). The reset invalidates the public secret |
| 2026-12-17 | User: EOS player client (`ClientArtifact`, BaseClient policy, client ID `100521` unchanged) secret reset, new secret in `GeneratedEngine.ini` (old `c8a65f` → new `886cd0`) |
| 2026-12-17 | User: EOS voice client (`VoiceArtifact`, client ID `659ef0`) secret reset in the portal. **The new secret was deliberately not entered anywhere**: `GeneratedEngine.ini` still holds the old, now invalid secret (`6e4e65`), so voice room tokens cannot be minted until the redesign |
| 2026-12-17 | Voice redesign (section 2a): ZeroPayMod `UZeroPay_VoiceTokenService` + `UZeroPay_VoiceAuthComponent`; EIK legacy `EOSRoomToken` compiled out, token logging removed / redacted; `VoiceArtifactName=ClientArtifact`; `VoiceArtifact` removed from local `GeneratedEngine.ini` (only `ClientArtifact` remains) and from the template; preflight refuses any other EOS artifact in player config |
| 2026-12-17 | EOS `EncryptionKey`: usage checked (EIK passes it to `EOS_Platform_Create` for Player/Title Data Storage and requires it for voice; no ZeroPay C++, Blueprint or asset uses Title or Player Data Storage, so no stored data depends on it; no `EOSSDK.Platform.*` or `[EOSVoiceChat]` config section exists). Replaced with a new 256-bit CSPRNG value (64 hex) in all three artifacts of the two local EOS files (old `3138bb` → new `57dd58`); never displayed |

| 2026-12-17 | Packages rebuilt (Win64, LinuxServer, Quest) and verified by fingerprint: clients hold only `ClientArtifact` + mod.io key; Linux holds `ServerArtifact`; no old value, signing password, keystore or token in any package (`UE5.9_Migration_Packaging.md` §6). Linux server deployed (backup `I:\GameDev\Backups\ZP_Bin_LinuxServer_2026-12-17_110809`, private) |
| 2026-12-17 | **Voice validated at runtime** (user test + log review): Windows and Quest each logged in to voice with their EOS Product User ID, received server-issued credentials and joined the per-server room `Test123-<id>` on the first attempt; positional audio and attenuation work (user); a Quest standby of ~21 s broke the RTC connection and the EOS SDK reconnected the same room in ~4 s without a new token. No identity-verification, HTTP 401/403, rate-limit or token-request failures; no token, ID token, secret or response body in the server, Windows or Quest logs. Respawn and map travel were **not** exercised (no deaths, no server travel in the logs) |

| 2026-12-17 | User: EOS `VoiceArtifact` client **deleted** in the portal |
| 2026-12-17 | User: release key `zeropayvr-upload-v2.jks` with a new password; `UserEngine.ini` updated. Verified: password fingerprint differs from all exposed values; real signing test passed (certificate `F8:87:CE:10:…:95:17:6E`) |
| 2026-12-17 | `EUW_ZP_ModioWindow.uasset`: removed the node in `Construct` that wrote a hard-coded personal e-mail address into the editor configuration on every open (it also overwrote the address the user had entered). The address entered by the user is still saved on "Send e-mail" and restored on open. Backup: `I:\GameDev\Backups\PrivacyFix_2026-12-17\` |

Credential checks after these changes (2026-12-17): `Windows`, `Quest`, `Quest -Distribution`, `LinuxServer`, `Editor`
and `-LeakCheckOnly` all OK.

Remaining:

1. **Voice (section 2a).** Server policy verified, packaged voice test passed and the `VoiceArtifact` client deleted
   (2026-12-17). Remaining: check BaseClient has no Voice actions (least-privilege review); test respawn, map travel
   and the other untested voice cases (`UE5.9_Migration_TechnicalDebt.md`, voice section). Old logs from pre-rotation builds contain expired tokens and the old voice client ID (the Quest's
   `ZeroPayVR-backup-2026.12.16-20.21.10.log`, logs inside the deployment and package backups): delete them or keep
   them private. Before any public release: secure transport and ID-token interception/replay protection
   (release-blocking, section 2a).
2. **Optional hardening:** the server and player clients kept their client IDs (secret reset, not new clients). That
   invalidates the leaked secrets. Creating new clients and deleting the old ones (section 4) is no longer required.
   Review that the player client's policy (BaseClient) grants nothing beyond what a game client needs.
3. Meta dashboard: remove any key hash of the old keystore; first release upload only with the new key (section 4
   step 8).
4. mod.io: revoke any personal OAuth tokens used for testing (if not done).
5. **Resolved 2026-12-17 – guessable release keystore password.** The leak scan found that the first upload key's
   password (fingerprint `807a77`) also occurred as plain text in the public asset `EUW_ZP_ModioWindow.uasset` (a
   hard-coded default e-mail address). The user created `zeropayvr-upload-v2.jks` (alias `zeropayvr-upload`, RSA 4096,
   certificate SHA-256 `F8:87:CE:10:…:95:17:6E`) and set a new password (fingerprint `095029`, differs from every
   exposed value; not present in any tracked file). A real signing test (jarsigner, password passed through the
   environment, temporary jar deleted) succeeded with that certificate. The e-mail default was removed from the asset
   (section 7). Nothing was ever signed with the first upload key.
6. **Retire the first upload key** `I:\GameDev\Secrets\ZeroPayVR\android\zeropayvr-upload.jks` (guessable password,
   never used): move it to the offline folder or delete it (user decision). Never use it.
7. The local mod.io creator access token used by the editor utility is stored in the git-ignored
   `Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini` (`ModIO_AccessToken`); it is never staged or packaged.
   Log out in the utility (or revoke the token on mod.io) when it is no longer needed.

Then, each only with the user's approval: compile the ZeroPayMod change, rebuild and validate all three packages
(section 5; every package built before 2026-12-17 has the old, now invalid EOS secrets and mod.io key and will fail
EOS login and mod.io), reinstall the development APK (`adb install -r`; replaces the old AFS token on the headset),
commit, optional history rewrite, push. The push precondition (old EOS server secret invalidated) is met by the
server secret reset.
