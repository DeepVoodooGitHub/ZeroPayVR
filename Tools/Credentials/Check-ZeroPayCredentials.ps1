<#
.SYNOPSIS
    ZeroPayVR credential preflight. Run by the packaging scripts before UAT; can also be run by hand or as a git
    pre-commit hook (-LeakCheckOnly). See Docs/Credentials.md.

.DESCRIPTION
    Checks that the git-ignored local credential files required for the requested target exist and are complete,
    that trusted-server credentials are not in the client-staged file, and that no local secret value (and no
    secret-looking setting) appears in any file git tracks or could add.

    It NEVER prints a credential value: only file names, setting names and artifact names.
    It takes no secret on the command line and writes no file.

.PARAMETER Target
    Windows | Quest | LinuxServer | Editor. Which package (or editor use) is about to be built.

.PARAMETER Distribution
    Quest only: a distribution (release-signed) build is intended, so the release signing settings are mandatory.

.PARAMETER LeakCheckOnly
    Skip the per-target completeness checks; only run the "nothing secret is tracked" checks (pre-commit use).

.OUTPUTS
    Exit code 0 = OK, 1 = a required credential is missing/invalid or a secret would leak.
#>
[CmdletBinding()]
param(
    [ValidateSet('Windows', 'Quest', 'LinuxServer', 'Editor')]
    [string]$Target = 'Editor',
    [switch]$Distribution,
    [switch]$LeakCheckOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$ConfigDir   = Join-Path $ProjectRoot 'Config'
$ClientFile  = Join-Path $ConfigDir 'GeneratedEngine.ini'        # player-client credentials, staged into every package
$ServerFile  = Join-Path $ConfigDir 'DedicatedServerEngine.ini'  # trusted-server credentials, dedicated server packages only
$LocalFile   = Join-Path $ConfigDir 'UserEngine.ini'             # build-machine only, never staged

$EikSection     = '/Script/EOSIntegrationKit.EIKSettings'
$AndroidSection = '/Script/AndroidRuntimeSettings.AndroidRuntimeSettings'
$AfsSection     = '/Script/AndroidFileServerEditor.AndroidFileServerRuntimeSettings'
$ModioSection   = 'ZeroPay.ModIO'
$ArtifactFields = @('ClientId', 'ClientSecret', 'ProductId', 'SandboxId', 'DeploymentId', 'EncryptionKey')

$script:Errors   = New-Object System.Collections.Generic.List[string]
$script:Warnings = New-Object System.Collections.Generic.List[string]
$script:Secrets  = New-Object System.Collections.Generic.List[string]   # values only kept in memory, never output

function Add-Err([string]$m)  { $script:Errors.Add($m) }
function Add-Warn([string]$m) { $script:Warnings.Add($m) }
function Add-Secret([string]$v) { if ($v -and $v.Length -ge 8) { $script:Secrets.Add($v) } }

# Minimal UE ini reader: returns @{ 'Section' = @( @{Key=..; Value=..}, ... ) } preserving +/- prefixes and order.
function Read-Ini([string]$Path) {
    $result = @{}
    $section = ''
    foreach ($line in [System.IO.File]::ReadAllLines($Path)) {
        $t = $line.Trim()
        if ($t.Length -eq 0 -or $t.StartsWith(';') -or $t.StartsWith('#')) { continue }
        if ($t.StartsWith('[') -and $t.EndsWith(']')) { $section = $t.Substring(1, $t.Length - 2); continue }
        $eq = $t.IndexOf('=')
        if ($eq -lt 1) { continue }
        if (-not $result.ContainsKey($section)) { $result[$section] = New-Object System.Collections.ArrayList }
        [void]$result[$section].Add(@{ Key = $t.Substring(0, $eq).Trim(); Value = $t.Substring($eq + 1).Trim() })
    }
    return $result
}

function Get-IniValue($Ini, [string]$Section, [string]$Key) {
    if (-not $Ini.ContainsKey($Section)) { return $null }
    $v = $null
    foreach ($e in $Ini[$Section]) { if ($e.Key -eq $Key) { $v = $e.Value } }
    return $v
}

# Parses +Artifacts=(ArtifactName="X",ClientId="..",...) entries of the EIK section into hashtables.
function Get-Artifacts($Ini) {
    $list = @()
    if (-not $Ini.ContainsKey($EikSection)) { return $list }
    foreach ($e in $Ini[$EikSection]) {
        if ($e.Key -notmatch '^[+]?Artifacts$') { continue }
        $a = @{}
        foreach ($m in [regex]::Matches($e.Value, '(\w+)\s*=\s*"?([^",)]*)"?')) { $a[$m.Groups[1].Value] = $m.Groups[2].Value }
        $list += , $a
    }
    return $list
}

function Test-Artifact($Artifacts, [string]$Name, [string]$FileLabel) {
    $found = @($Artifacts | Where-Object { $_['ArtifactName'] -eq $Name })
    if ($found.Count -eq 0) { Add-Err "$FileLabel has no EOS artifact '$Name' in [$EikSection]."; return }
    if ($found.Count -gt 1) { Add-Err "$FileLabel defines EOS artifact '$Name' more than once." }
    foreach ($f in $ArtifactFields) {
        $v = $found[0][$f]
        if (-not $v -or $v -match '^<.*>$' -or $v -match 'REPLACE|CHANGEME|TODO') { Add-Err "$FileLabel artifact '$Name': $f is empty or still a template placeholder." }
    }
    Add-Secret $found[0]['ClientSecret']; Add-Secret $found[0]['EncryptionKey']
}

# --- Artifact names come from the tracked project config ---------------------------------------------------------
$DefaultEngine = Read-Ini (Join-Path $ConfigDir 'DefaultEngine.ini')
$ClientArtifactName = Get-IniValue $DefaultEngine $EikSection 'DefaultArtifactName'
$VoiceArtifactName  = Get-IniValue $DefaultEngine $EikSection 'VoiceArtifactName'
$ServerArtifactName = Get-IniValue $DefaultEngine $EikSection 'DedicatedServerArtifactName'

# --- Collect secret values from whichever local files exist (needed by the leak check in every mode) ---------------
$ClientIni = $null; $ServerIni = $null; $LocalIni = $null
if (Test-Path $ClientFile) {
    $ClientIni = Read-Ini $ClientFile
    foreach ($a in (Get-Artifacts $ClientIni)) { Add-Secret $a['ClientSecret']; Add-Secret $a['EncryptionKey'] }
    Add-Secret (Get-IniValue $ClientIni $ModioSection 'ApiKey')
}
if (Test-Path $ServerFile) {
    $ServerIni = Read-Ini $ServerFile
    foreach ($a in (Get-Artifacts $ServerIni)) { Add-Secret $a['ClientSecret']; Add-Secret $a['EncryptionKey'] }
}
if (Test-Path $LocalFile) {
    $LocalIni = Read-Ini $LocalFile
    Add-Secret (Get-IniValue $LocalIni $AfsSection 'SecurityToken')
    Add-Secret (Get-IniValue $LocalIni $AndroidSection 'KeyStorePassword')
    Add-Secret (Get-IniValue $LocalIni $AndroidSection 'KeyPassword')
}

# --- Per-target completeness checks ----------------------------------------------------------------------------------
if (-not $LeakCheckOnly) {
    if (-not $ClientArtifactName) { Add-Err "Config/DefaultEngine.ini: [$EikSection] DefaultArtifactName is empty." }
    if ($VoiceArtifactName -and $VoiceArtifactName -ne $ClientArtifactName) {
        Add-Err "Config/DefaultEngine.ini: [$EikSection] VoiceArtifactName must be '$ClientArtifactName' (voice tokens come from the dedicated server; no separate voice client in player builds)."
    }

    # Player-client file: needed by every target (clients, server for mod.io, editor PIE).
    if (-not $ClientIni) {
        Add-Err "Missing Config/GeneratedEngine.ini (player-client credentials). Copy Tools/Credentials/Templates/GeneratedEngine.ini.template and fill it in (Docs/Credentials.md)."
    } else {
        $clientArtifacts = Get-Artifacts $ClientIni
        if ($Target -ne 'LinuxServer') {
            Test-Artifact $clientArtifacts $ClientArtifactName 'Config/GeneratedEngine.ini'
        }
        # Player packages may carry the player-client artifact only. Voice room tokens are issued by the dedicated
        # server (Docs/Credentials.md), so a voice client or any other EOS client secret here is a leak.
        foreach ($a in $clientArtifacts) {
            if ($a['ArtifactName'] -ne $ClientArtifactName) {
                Add-Err "Config/GeneratedEngine.ini contains EOS artifact '$($a['ArtifactName'])'. Only '$ClientArtifactName' may be in player-client configuration: remove it (privileged or voice clients belong on the dedicated server only)."
            }
        }
        if ($ServerArtifactName -and @($clientArtifacts | Where-Object { $_['ArtifactName'] -eq $ServerArtifactName }).Count -gt 0) {
            Add-Err "Config/GeneratedEngine.ini contains the trusted-server artifact '$ServerArtifactName'. It is staged into client packages: move it to Config/DedicatedServerEngine.ini."
        }
        $modio = Get-IniValue $ClientIni $ModioSection 'ApiKey'
        if (-not $modio -or $modio -match '^<.*>$') { Add-Err "Config/GeneratedEngine.ini: [$ModioSection] ApiKey is empty or a placeholder." }
    }

    # Trusted-server file: required for the dedicated server package only.
    if ($Target -eq 'LinuxServer') {
        if (-not $ServerArtifactName) { Add-Err "Config/DefaultEngine.ini: [$EikSection] DedicatedServerArtifactName is empty." }
        elseif (-not $ServerIni) { Add-Err "Missing Config/DedicatedServerEngine.ini (trusted-server credentials). Copy Tools/Credentials/Templates/DedicatedServerEngine.ini.template and fill it in." }
        else { Test-Artifact (Get-Artifacts $ServerIni) $ServerArtifactName 'Config/DedicatedServerEngine.ini' }
    } elseif ($Target -eq 'Editor' -and -not $ServerIni) {
        Add-Warn "Config/DedicatedServerEngine.ini is missing: a local dedicated server started with -server will have no EOS server credentials."
    }

    # Build-machine-only file: Android File Server token and release signing.
    if ($Target -eq 'Quest') {
        $afs = if ($LocalIni) { Get-IniValue $LocalIni $AfsSection 'SecurityToken' } else { $null }
        if (-not $afs) { Add-Warn "No Android File Server SecurityToken in Config/UserEngine.ini: development APKs will accept unauthenticated AFS connections." }
        $ks = if ($LocalIni) { Get-IniValue $LocalIni $AndroidSection 'KeyStore' } else { $null }
        if ($Distribution) {
            foreach ($k in @('KeyStore', 'KeyAlias', 'KeyStorePassword')) {
                if (-not $LocalIni -or -not (Get-IniValue $LocalIni $AndroidSection $k)) { Add-Err "Distribution build: Config/UserEngine.ini [$AndroidSection] $k is empty." }
            }
        }
        if ($ks) {
            if (-not [System.IO.Path]::IsPathRooted($ks)) { Add-Err "Config/UserEngine.ini KeyStore must be an absolute path outside the repository." }
            elseif ([System.IO.Path]::GetFullPath($ks).StartsWith($ProjectRoot, [System.StringComparison]::OrdinalIgnoreCase)) { Add-Err "The release keystore is inside the project folder. Keep it outside the repository (e.g. I:\GameDev\Secrets\ZeroPayVR\android)." }
            elseif (-not (Test-Path -LiteralPath $ks)) {
                # Development builds are debug-signed and never read the release keystore.
                if ($Distribution) { Add-Err "Config/UserEngine.ini KeyStore file does not exist." }
                else { Add-Warn "Config/UserEngine.ini KeyStore file does not exist yet (only needed for -Distribution builds)." }
            }
        }
        # UE writes the signing passwords into a Groovy single-quoted string (UEDeployAndroid.cs), which these break.
        foreach ($k in @('KeyStorePassword', 'KeyPassword')) {
            $pw = if ($LocalIni) { Get-IniValue $LocalIni $AndroidSection $k } else { $null }
            if ($pw -and $pw -match "['`"\\`$]") { Add-Err "Config/UserEngine.ini $k contains a quote, backslash or dollar sign, which breaks UE's Gradle signing config. Choose a password without them." }
        }
    }
}

# --- Leak checks: nothing secret may be tracked, or be addable (untracked and not ignored) -------------------------
Push-Location $ProjectRoot
try {
    $git = Get-Command git -ErrorAction SilentlyContinue
    if (-not $git) { Add-Err "git not found: cannot run the tracked-file leak check." }
    else {
        foreach ($f in @('Config/GeneratedEngine.ini', 'Config/DedicatedServerEngine.ini', 'Config/UserEngine.ini')) {
            if (& git ls-files -- $f) { Add-Err "$f is tracked by git. Untrack it: git rm --cached $f" }
            if (Test-Path $f) { & git check-ignore -q -- $f; if ($LASTEXITCODE -ne 0) { Add-Err "$f is not git-ignored. Restore the credential rules in .gitignore." } }
        }
        foreach ($k in @(& git ls-files -- '*.keystore' '*.jks' '*.p12' '*.pfx' '*.pepk')) { Add-Err "Signing key material is tracked by git: $k" }

        # Secret-looking settings with a value in the tracked/addable project config.
        $configFiles = @(& git ls-files -co --exclude-standard -- 'Config/*.ini' 'Config/**/*.ini' 'Plugins/*/Config/*.ini')
        foreach ($cf in $configFiles) {
            if (-not (Test-Path -LiteralPath $cf)) { continue }
            $n = 0
            foreach ($line in [System.IO.File]::ReadAllLines((Join-Path $ProjectRoot $cf))) {
                $n++
                $t = $line.Trim()
                if ($t.StartsWith(';')) { continue }
                if ($t -match '^[+]?Artifacts=.*ClientSecret\s*=\s*"?[^",)\s]') { Add-Err "${cf}:$n contains an EOS artifact with a ClientSecret." }
                elseif ($t -match '^(KeyStorePassword|KeyPassword|DebugKeyStorePassword|SecurityToken|ApiKey|ClientSecret|OneClick_ClientSecret|EncryptionKey|ClientEncryptionKey)\s*=\s*\S') {
                    $key = $Matches[1]
                    Add-Err "${cf}:$n sets '$key'. Secrets belong in the git-ignored local files (Docs/Credentials.md)."
                }
            }
        }

        # Every local secret value must be absent from every tracked or addable text file.
        if ($script:Secrets.Count -gt 0) {
            $textExt = '\.(ini|h|hpp|cpp|c|cs|bat|cmd|ps1|sh|py|json|txt|md|xml|uplugin|uproject|cfg|gradle|properties|java|kt)$'
            $files = @(& git ls-files -co --exclude-standard) | Where-Object { $_ -match $textExt }
            foreach ($f in $files) {
                $p = Join-Path $ProjectRoot $f
                if (-not (Test-Path -LiteralPath $p)) { continue }
                if ((Get-Item -LiteralPath $p).Length -gt 20MB) { continue }
                $content = [System.IO.File]::ReadAllText($p)
                foreach ($s in $script:Secrets) {
                    if ($content.Contains($s)) { Add-Err "$f contains a value from the local credential files."; break }
                }
            }
        }
    }
} finally { Pop-Location }

# --- Report (names only, never values) ---------------------------------------------------------------------------
$mode = if ($LeakCheckOnly) { 'leak check' } else { "target $Target" + $(if ($Distribution) { ' (distribution)' } else { '' }) }
foreach ($w in $script:Warnings) { Write-Host "[credentials] WARNING: $w" }
if ($script:Errors.Count -gt 0) {
    foreach ($e in $script:Errors) { Write-Host "[credentials] ERROR: $e" }
    Write-Host "[credentials] FAILED ($mode): $($script:Errors.Count) problem(s). Nothing was built. See Docs/Credentials.md."
    exit 1
}
Write-Host "[credentials] OK ($mode)."
exit 0
