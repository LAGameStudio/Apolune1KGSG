<#
.SYNOPSIS
  Installs Apolune 1K GSG on a GameStation Go running community custom firmware.

.DESCRIPTION
  Two methods:
    SD   copies the apolune1k_gsg folder to <card>\bin\apolune1k_gsg\ on the Go's
         microSD card, mounted on this PC.
    SSH  copies it over the network to /sdcard/bin/apolune1k_gsg/ with the OpenSSH
         client built into Windows 10 and 11, then marks the programs executable.
  With no -Method, a menu asks. Nothing outside apolune1k_gsg is changed or deleted,
  and an existing install's data folder (settings, scores) is kept.

.EXAMPLE
  .\install-windows.ps1
  .\install-windows.ps1 -Method SD -Card E:\
  .\install-windows.ps1 -Method SSH -HostName 192.168.1.50 -KeyFile $HOME\.ssh\id_ed25519 -Check
  .\install-windows.ps1 -Method SD -Card E:\ -DryRun
#>
[CmdletBinding()]
param(
    [ValidateSet('SD', 'SSH', '')] [string]$Method = '',
    [string]$Card = '',          # SD: drive or folder that is the card's root, e.g. E:\
    [string]$HostName = '',      # SSH: device address
    [string]$User = 'root',      # SSH: login
    [string]$KeyFile = '',       # SSH: private key; without one, ssh asks for the password itself
    [int]$Port = 22,
    [switch]$Check,              # SSH: run compatibility checks after copying
    [switch]$Yes,                # overwrite an existing install without asking
    [switch]$Force,              # SD: install on a card that does not look like a firmware card
    [switch]$DryRun              # show every step, change nothing
)
$ErrorActionPreference = 'Stop'
$GameDir = 'apolune1k_gsg'
$Src = Join-Path $PSScriptRoot $GameDir
$Programs = @('gsgrun', 'run-apolune1k_gsg.sh')

function Say([string]$m) { Write-Host $m }
function Step([string]$m) { if ($DryRun) { Write-Host "[dry run] $m" -ForegroundColor Yellow } else { Write-Host "> $m" -ForegroundColor Cyan } }
function Fail([string]$m) { Write-Host "ERROR: $m" -ForegroundColor Red; exit 1 }
function Confirm-Step([string]$q) {
    if ($Yes) { return $true }
    try { $a = Read-Host "$q [y/N]" } catch { Say "$q no answer possible here (pass -Yes)"; return $false }
    return $a -match '^(y|yes)$'
}

if (-not (Test-Path (Join-Path $Src 'apolune1k_gsg.so'))) { Fail "game folder not found beside this script: $Src" }

if (-not $Method) {
    Say ''
    Say 'Apolune 1K GSG installer for GameStation Go (community custom firmware)'
    Say '  1  SD card mounted on this PC'
    Say '  2  SSH over Wi-Fi'
    $c = Read-Host 'Choose 1 or 2'
    if ($c -eq '1') { $Method = 'SD' } elseif ($c -eq '2') { $Method = 'SSH' } else { Fail 'no method chosen' }
}

# ---- SD card ------------------------------------------------------------------
function Install-SD {
    if (-not $Card) {
        $drives = @(Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=2' | Where-Object { $_.Size -gt 0 })
        if ($drives.Count -eq 0) { Fail 'no removable drive with media found. Insert the card, or pass -Card E:\' }
        Say 'Removable drives:'
        for ($i = 0; $i -lt $drives.Count; $i++) {
            $d = $drives[$i]
            $mark = if ((Test-Path "$($d.DeviceID)\bin") -or (Test-Path "$($d.DeviceID)\Games")) { 'firmware folders found' } else { 'no bin or Games folder' }
            Say ("  {0}  {1}  {2,-12} {3,8:N1} GB  {4}" -f ($i + 1), $d.DeviceID, $d.VolumeName, ($d.Size / 1GB), $mark)
        }
        $pick = Read-Host "Card number (1-$($drives.Count))"
        $n = 0
        if (-not [int]::TryParse($pick, [ref]$n) -or $n -lt 1 -or $n -gt $drives.Count) { Fail 'no card chosen' }
        $script:Card = $drives[$n - 1].DeviceID + '\'
    }
    if (-not (Test-Path $Card -PathType Container)) { Fail "card not found: $Card" }
    $root = (Resolve-Path $Card).Path
    # A community firmware card carries its SD package: native apps live in bin\,
    # launcher entries in Games\. Either one marks the right card.
    $looks = (Test-Path (Join-Path $root 'bin')) -or (Test-Path (Join-Path $root 'Games'))
    if (-not $looks) {
        Say "Warning: $root has no bin or Games folder, so it may not be a GameStation Go firmware card."
        if (-not ($Force -or (Confirm-Step 'Install there anyway?'))) { Fail 'cancelled' }
    }
    $dest = Join-Path (Join-Path $root 'bin') $GameDir
    if (Test-Path $dest) {
        Say "Found an existing install at $dest. Game files will be replaced; its data folder is kept."
        if (-not (Confirm-Step 'Overwrite?')) { Fail 'cancelled, nothing changed' }
    }
    Step "create $dest"
    if (-not $DryRun) { New-Item -ItemType Directory -Force -Path $dest | Out-Null }
    Get-ChildItem -Path $Src -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($Src.Length).TrimStart('\')
        $to = Join-Path $dest $rel
        Step "copy $rel"
        if (-not $DryRun) {
            New-Item -ItemType Directory -Force -Path (Split-Path $to) | Out-Null
            Copy-Item -LiteralPath $_.FullName -Destination $to -Force
        }
    }
    if (-not $DryRun) {
        $missing = @(Get-ChildItem -Path $Src -Recurse -File | Where-Object {
            $rel = $_.FullName.Substring($Src.Length).TrimStart('\')
            $t = Join-Path $dest $rel
            -not (Test-Path $t) -or (Get-Item $t).Length -ne $_.Length })
        if ($missing.Count) { Fail "copy incomplete: $($missing.Count) file(s) differ" }
    }
    Say ''
    Say "$(if ($DryRun) { 'Would install to' } else { 'Installed to' }) $dest"
    Say 'Next: eject the card safely, put it in the Go, then start'
    Say '  /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh'
    Say 'over SSH or from your firmware launcher. FAT cards can drop the executable flag;'
    Say 'if it will not start, run once over SSH:'
    Say '  chmod +x /sdcard/bin/apolune1k_gsg/gsgrun /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh'
}

# ---- SSH ----------------------------------------------------------------------
function Install-SSH {
    $ssh = Get-Command ssh.exe -ErrorAction SilentlyContinue
    $scp = Get-Command scp.exe -ErrorAction SilentlyContinue
    if (-not $ssh -or -not $scp) { Fail 'OpenSSH client not found. Add it in Settings > System > Optional features > OpenSSH Client.' }
    if (-not $HostName) { $script:HostName = Read-Host 'GameStation Go address (IP)' }
    if (-not $HostName) { Fail 'no address given' }
    if ($HostName -notmatch '^[A-Za-z0-9.\-:]+$') { Fail "address has unexpected characters: $HostName" }
    if ($User -notmatch '^[A-Za-z0-9._\-]+$') { Fail "user name has unexpected characters: $User" }
    $opts = @('-p', "$Port", '-o', 'ConnectTimeout=10')
    $scpOpts = @('-P', "$Port", '-o', 'ConnectTimeout=10')
    if ($KeyFile) {
        if (-not (Test-Path $KeyFile)) { Fail "key file not found: $KeyFile" }
        $opts += @('-i', $KeyFile); $scpOpts += @('-i', $KeyFile)
    } else {
        Say 'No key file given: ssh will ask for the password up to three times (it is never stored).'
    }
    $target = "$User@$HostName"

    # 1. Find the card's mount (/sdcard on firmware 1.2, /mnt/sdcard on some builds) and make the folder.
    $prep = 'b=/sdcard; [ -d /sdcard/bin ] || { [ -d /mnt/sdcard ] && b=/mnt/sdcard; }; ' +
            "if [ -d `$b/bin/$GameDir ]; then echo EXISTS; fi; mkdir -p `$b/bin && echo BASE=`$b"
    Step "ssh $target : find card mount, create bin/"
    $base = '/sdcard'
    if (-not $DryRun) {
        $out = & ssh.exe @opts $target $prep
        if ($LASTEXITCODE -ne 0) { Fail "ssh failed (exit $LASTEXITCODE). Check address, user and key." }
        $line = $out | Where-Object { $_ -like 'BASE=*' } | Select-Object -First 1
        if (-not $line) { Fail 'could not find the card mount on the device' }
        $base = $line.Substring(5)
        if ($out -contains 'EXISTS') {
            Say "Found an existing install at $base/bin/$GameDir. Game files will be replaced; its data folder is kept."
            if (-not (Confirm-Step 'Overwrite?')) { Fail 'cancelled, nothing changed' }
        }
    }
    $dest = "$base/bin/$GameDir"

    # 2. Copy. scp -r puts the folder inside bin/, replacing files of the same name only.
    Step "scp -r $GameDir $target`:$base/bin/"
    if (-not $DryRun) {
        & scp.exe @scpOpts -r $Src "$target`:$base/bin/"
        if ($LASTEXITCODE -ne 0) { Fail "scp failed (exit $LASTEXITCODE)" }
    }

    # 3. Executable flags, then the optional checks.
    $post = "chmod +x $dest/gsgrun $dest/run-apolune1k_gsg.sh && echo CHMOD_OK"
    if ($Check) {
        $post += '; echo "--- glibc (needs 2.7 or newer):"; (ldd --version 2>&1 || /lib/libc.so.6 2>&1) | head -n 1' +
                 '; echo "--- SDL2 library:"; ls /usr/lib/libSDL2-2.0.so.0 /usr/lib/*/libSDL2-2.0.so.0 /lib/libSDL2-2.0.so.0 2>/dev/null || echo "libSDL2-2.0.so.0 NOT FOUND in /usr/lib or /lib"' +
                 '; echo "--- key mode node:"; if [ -e /sys/devices/platform/usb_control/key_mode ]; then echo "present, mode $(cat /sys/devices/platform/usb_control/key_mode)"; else echo "absent: launch with GSG_KEY_MODE=keep"; fi'
    }
    Step "ssh $target : chmod +x gsgrun run-apolune1k_gsg.sh$(if ($Check) { ' and run checks' })"
    if (-not $DryRun) {
        $out = & ssh.exe @opts $target $post
        if ($LASTEXITCODE -ne 0 -or -not ($out -contains 'CHMOD_OK')) { Fail 'could not mark programs executable' }
        $out | Where-Object { $_ -ne 'CHMOD_OK' } | ForEach-Object { Say $_ }
    }
    Say ''
    Say "$(if ($DryRun) { 'Would install to' } else { 'Installed to' }) $dest on $HostName"
    Say "Start it with:  ssh $target $dest/run-apolune1k_gsg.sh"
    Say 'or from your firmware launcher. Hold Home for one second to exit.'
}

if ($Method -eq 'SD') { Install-SD } else { Install-SSH }
exit 0
