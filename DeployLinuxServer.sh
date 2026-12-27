#!/usr/bin/env bash
# ============================================================================================================
# ZeroPayVR - deploy a staged Linux dedicated server package into the Ubuntu VM share (UE 5.9).
# Runs on WINDOWS (Git Bash), not on the Ubuntu VM: it writes into the share folder the VM mounts. Called
# automatically by LinuxServerCookInConsole.bat after every successful build; it can also be run by hand:
#     bash DeployLinuxServer.sh               ordinary update (same engine version): keeps downloaded mods
#     bash DeployLinuxServer.sh --drop-mods   engine upgrade / incompatible mod format: mods stay only in the backup
# * No prompt: the live files are replaced. Stop the Ubuntu server first; a running server keeps the old build
#   until it is restarted.
#
# * Source : I:\GameDev\Builds\LinuxServer_Dev_UE59   (output of LinuxServerCookInConsole.bat)
# * Target : I:\GameDev\ZP_Bin_LinuxServer\LinuxServer (= /media/sf_LinuxServer on the VM)
# * The share root folder itself is never removed or renamed; only its contents are moved to a timestamped backup
#   (same volume: a move, no data is deleted), then the new package is copied in.
# * Restores server configuration from the backup: ServerSample.json (both copies) and ZeroPayVR/Saved/Config.
# * Downloaded mods (ZeroPayVR/Saved/Mods) are copied back by default (the backup keeps the original copy). Use
#   --drop-mods when the engine version or mod format changes: mods cooked for another engine version must not be
#   mounted, and the server then re-downloads compatible versions from mod.io.
# * Never starts or stops the server.
# ============================================================================================================
set -euo pipefail

KEEP_MODS=1
for ARG in "$@"; do
    case "$ARG" in
        --drop-mods) KEEP_MODS=0 ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) echo "Unknown option: $ARG (supported: --drop-mods)"; exit 1 ;;
    esac
done

LIVE=/i/GameDev/ZP_Bin_LinuxServer/LinuxServer
NEW=/i/GameDev/Builds/LinuxServer_Dev_UE59
BACKUP=/i/GameDev/Backups/ZP_Bin_LinuxServer_$(date +%Y-%m-%d_%H%M%S)

[ -f "$NEW/ZeroPayVR/Binaries/Linux/ZeroPayVRServer" ] || { echo "No staged server package in $NEW"; exit 1; }
[ -f "$NEW/ZeroPayVRServer.sh" ] || { echo "Staged package has no ZeroPayVRServer.sh"; exit 1; }
[ -d "$LIVE" ] || { echo "Deployment share $LIVE not found"; exit 1; }

echo "Replacing the contents of $LIVE with $NEW."
echo "The current contents are moved to $BACKUP/LinuxServer."
if [ "$KEEP_MODS" = 1 ]; then
    echo "Downloaded mods (ZeroPayVR/Saved/Mods) WILL be kept (same-engine update). Use --drop-mods after an engine upgrade."
else
    echo "Downloaded mods will NOT be restored (--drop-mods); they remain in the backup only."
fi
# 1. Back up (move) the current deployment contents.
mkdir -p "$BACKUP/LinuxServer"
shopt -s dotglob nullglob
CURRENT=("$LIVE"/*)
if [ ${#CURRENT[@]} -gt 0 ]; then mv "${CURRENT[@]}" "$BACKUP/LinuxServer/"; fi
echo "Previous deployment moved to $BACKUP/LinuxServer"

# 2. Copy the new package into the share root.
cp -rp "$NEW"/* "$LIVE/"

# 3. Restore server-specific configuration.
OLD="$BACKUP/LinuxServer"
[ -f "$OLD/ServerSample.json" ] && cp -p "$OLD/ServerSample.json" "$LIVE/ServerSample.json"
[ -f "$OLD/ZeroPayVR/ServerSample.json" ] && cp -p "$OLD/ZeroPayVR/ServerSample.json" "$LIVE/ZeroPayVR/ServerSample.json"
if [ -d "$OLD/ZeroPayVR/Saved/Config" ]; then
    mkdir -p "$LIVE/ZeroPayVR/Saved/Config"
    cp -rp "$OLD/ZeroPayVR/Saved/Config/." "$LIVE/ZeroPayVR/Saved/Config/"
    rm -rf "$LIVE/ZeroPayVR/Saved/Config/CrashReportClient"
fi
if [ "$KEEP_MODS" = 1 ] && [ -d "$OLD/ZeroPayVR/Saved/Mods" ]; then
    mkdir -p "$LIVE/ZeroPayVR/Saved/Mods"
    cp -rp "$OLD/ZeroPayVR/Saved/Mods/." "$LIVE/ZeroPayVR/Saved/Mods/"
    echo "Downloaded mods restored: $(ls -1 "$LIVE/ZeroPayVR/Saved/Mods" | wc -l) mod folder(s)."
elif [ -d "$OLD/ZeroPayVR/Saved/Mods" ]; then
    echo "Downloaded mods NOT restored (--drop-mods). They remain in $OLD/ZeroPayVR/Saved/Mods."
fi

# 4. Verify.
cmp -s "$NEW/ZeroPayVR/Binaries/Linux/ZeroPayVRServer" "$LIVE/ZeroPayVR/Binaries/Linux/ZeroPayVRServer" && echo "Server binary verified."
grep -q "Binaries/Linux/ZeroPayVRServer\"" "$LIVE/ZeroPayVRServer.sh" && echo "ZeroPayVRServer.sh targets the Development binary."
echo
echo "Deployed. On Ubuntu:  cd /media/sf_LinuxServer && ./ZeroPayVRServer.sh -log"
echo "Rollback: move the contents of $LIVE aside and move $OLD/* back."
