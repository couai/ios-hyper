# tools/ios-hyper/windows/ios-hyper.ps1: the guide's sections 0 to 4 from Windows, one question at a time: check this PC and
# the phone, install the build's tools in Ubuntu (WSL 2), copy the phone's files (read only), get iOS from Apple, build.
#
# NOTHING IS WRITTEN TO THE PHONE. Putting the result on the phone stays the guide's sections 5 to 7.
#
#   ios-hyper.cmd              the whole way; each step that is already done is skipped, so it can be stopped and run again
#   ios-hyper.cmd -CheckOnly   only the checks: changes nothing on the PC or the phone
#   -Distro NAME               the WSL distribution (default: the default one)
#   -Folder PATH               the folder in Ubuntu (default: ~/ios-hyper)
#
# Windows PowerShell 5.1; ASCII only (5.1 reads a file without a byte-order mark in the system's code page).
param([switch]$CheckOnly, [string]$Distro = '', [string]$Folder = '~/ios-hyper')
$ErrorActionPreference = 'Stop'
$env:WSL_UTF8 = '1'

$Repository = 'https://github.com/melvincarroz/ios-hyper.git'
$Ios = @{
    Name   = 'iPhone12,1_27.0_24A437_Restore.ipsw'
    Url    = 'https://updates.cdn-apple.com/2026FallFCS/d47bac10-cddf-4f79-a014-411e2fea1fdb/iPhone12,1_27.0_24A437_Restore.ipsw'
    Sha256 = 'e6975490354ada847d76141b15b6e397828f737266f47cc04f7da57fe3ee904f'
    Bytes  = 10706997265
}
$script:Problems = @()

function Write-Title([string]$text) { Write-Host ''; Write-Host "== $text" -ForegroundColor Cyan }
function Write-Good([string]$text) { Write-Host '  [ok]   ' -ForegroundColor Green -NoNewline; Write-Host $text }
function Write-Note([string]$text) { Write-Host '  [note] ' -ForegroundColor Yellow -NoNewline; Write-Host $text }
function Write-Bad([string]$text, [string]$fix) {
    Write-Host '  [stop] ' -ForegroundColor Red -NoNewline; Write-Host $text
    if ($fix) { Write-Host "         $fix" }
    $script:Problems += $text
}
function Read-Yes([string]$question) { return (Read-Host "$question [y/n]").Trim() -match '^(y|yes)$' }

# a command of the PC: its output lines; $script:Code = its exit code (never stops the script by itself)
function Invoke-Quiet([string]$program, [string[]]$arguments) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { $lines = @(& $program @arguments 2>$null | ForEach-Object { "$_".TrimEnd("`r") }); $script:Code = $LASTEXITCODE }
    finally { $ErrorActionPreference = $old }
    return ,$lines
}

# a bash script in Ubuntu, given as text (so that no quoting goes through two shells). -Show: on the screen, with the keyboard
function Invoke-Ubuntu([string]$text, [switch]$Show) {
    $file = Join-Path $env:TEMP ('ios-hyper-' + [guid]::NewGuid().ToString('N') + '.sh')
    [IO.File]::WriteAllText($file, $text.Replace("`r", '') + "`n", (New-Object Text.UTF8Encoding($false)))
    $to = @(); if ($script:Distro) { $to = @('-d', $script:Distro) }
    try {
        $inside = (Invoke-Quiet 'wsl.exe' ($to + @('--', 'wslpath', '-a', $file.Replace('\', '/'))))[0]
        if ($Show) {
            & wsl.exe @to -- bash $inside | Out-Host
            $script:Code = $LASTEXITCODE
            return
        }
        return ,(Invoke-Quiet 'wsl.exe' ($to + @('--', 'bash', $inside)))
    } finally { Remove-Item $file -Force -ErrorAction SilentlyContinue }
}

function Get-FreeGB([string]$root) { return [math]::Floor((New-Object IO.DriveInfo($root)).AvailableFreeSpace / 1GB) }

# ---- this PC
function Test-Computer {
    Write-Title 'This PC'
    if (-not [Environment]::Is64BitOperatingSystem -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
        Write-Bad 'This needs a 64-bit Intel or AMD PC.' ''
        return
    }
    $memory = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB)
    if ($memory -ge 15) { Write-Good "$memory GB of memory" } else { Write-Note "$memory GB of memory: 16 GB or more is recommended, the build may be slow or stop" }

    if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
        Write-Bad 'Windows Subsystem for Linux (WSL) is not installed.' 'Open PowerShell as administrator, run:  wsl --install -d Ubuntu-26.04   then restart the PC and start this again.'
        return
    }
    $found = @(Get-ChildItem 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Lxss' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ItemProperty $_.PSPath } | Where-Object { $_.PSObject.Properties['DistributionName'] -and $_.BasePath })
    if (-not $script:Distro -and $found.Count) {
        $id = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Lxss').DefaultDistribution
        $first = $found | Where-Object { $_.PSChildName -eq $id } | Select-Object -First 1
        if ($first) { $script:Distro = $first.DistributionName }
    }
    $mine = $found | Where-Object { $_.DistributionName -eq $script:Distro } | Select-Object -First 1
    if (-not $mine) {
        Write-Bad 'No Ubuntu in WSL yet.' 'Open PowerShell as administrator, run:  wsl --install -d Ubuntu-26.04   make the user it asks for, then start this again.'
        return
    }
    if ($mine.Version -ne 2) {
        Write-Bad "$($mine.DistributionName) runs in WSL 1; WSL 2 is needed." "Run:  wsl --set-version $($mine.DistributionName) 2"
        return
    }
    $os = Invoke-Ubuntu '. /etc/os-release; echo "$PRETTY_NAME"; id -u'
    if ($script:Code -ne 0 -or $os.Count -lt 2) { Write-Bad "$($mine.DistributionName) does not start." 'Start it once from the Start menu and finish its setup.'; return }
    Write-Good "$($os[0]) in WSL 2 ($($mine.DistributionName))"
    if ($os[1] -eq '0') { Write-Bad 'Ubuntu starts as root; the tools need a normal user.' 'Make a user in Ubuntu and set it as the default one.' }

    $drive = [IO.Path]::GetPathRoot($mine.BasePath.Replace('\\?\', ''))
    $free = Get-FreeGB $drive
    $have = Invoke-Ubuntu "test -f $script:Folder/build/ios-hyper/ios27/BuildManifest.plist && echo yes"
    if ($free -ge 80) { Write-Good "$free GB free on $drive (Ubuntu's drive)" }
    elseif ($have -contains 'yes') { Write-Note "$free GB free on $drive; an earlier build is there already, so less is needed" }
    else { Write-Bad "Only $free GB free on $drive; the build needs about 80 GB." 'Free some space there and start this again.' }
}

# ---- the build's tools
function Get-PrepareScript { return [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'prepare.sh')) }
function Test-Tools {
    Write-Title "The build's tools in Ubuntu"
    $lines = Invoke-Ubuntu ("set -- --check`n" + (Get-PrepareScript))
    $script:MissingTools = @($lines | Where-Object { $_ -like 'missing *' })
    foreach ($line in $lines) {
        if ($line -like 'ok *') { Write-Good $line.Substring(3) }
        elseif ($line -like 'missing ubuntu*') { Write-Bad $line.Substring(8) 'Install it:  wsl --install -d Ubuntu-26.04   and start this with  -Distro Ubuntu-26.04' }
        elseif ($line -like 'missing *') { Write-Note "to install: $($line.Substring(8))" }
    }
    if (-not $lines.Count) { Write-Bad 'The tools could not be checked.' '' }
}

# ---- the phone (only reads)
function Test-Phone {
    Write-Title 'The phone'
    $script:Adb = $null
    $command = Get-Command adb.exe -ErrorAction SilentlyContinue
    if ($command) { $script:Adb = $command.Source }
    if (-not $script:Adb) {
        Write-Bad 'adb (Android platform-tools) is not on this PC.' 'Get it from https://developer.android.com/tools/releases/platform-tools , unpack it and add its folder to PATH.'
        return
    }
    $devices = @((Invoke-Quiet $script:Adb @('devices')) | Where-Object { $_ -match "`t" })
    if ($devices.Count -eq 0) { Write-Bad 'No phone found.' 'Start HyperOS, turn on USB debugging (Developer options), connect the cable and allow this computer on the phone.'; return }
    if ($devices.Count -gt 1) { Write-Bad 'More than one Android device is connected.' 'Leave only the Xiaomi 17 Pro Max connected.'; return }
    if ($devices[0] -match 'unauthorized') { Write-Bad 'The phone has not allowed this computer.' 'Unlock the phone and accept the USB debugging question.'; return }
    if ($devices[0] -notmatch "`tdevice$") { Write-Bad 'The phone is not in HyperOS (or still starting).' 'Start HyperOS, unlock it, and try again.'; return }

    $answers = Invoke-Quiet $script:Adb @('shell', 'getprop ro.product.device; getprop ro.boot.slot_suffix; getprop ro.mi.os.version.incremental; getprop ro.boot.flash.locked')
    if ($answers[0] -ne 'popsicle') {
        Write-Bad "This phone is '$($answers[0])', not a Xiaomi 17 Pro Max (popsicle)." 'ios-hyper only works on the Xiaomi 17 Pro Max. Do not go on with another phone.'
        return
    }
    Write-Good "Xiaomi 17 Pro Max, HyperOS $($answers[2])"
    $root = Invoke-Quiet $script:Adb @('shell', 'su -c id -u')
    if ($root -contains '0') { Write-Good 'root works (so the bootloader is unlocked)' }
    elseif ($answers[3] -eq '1') { Write-Bad 'No root, and the phone says its bootloader is locked.' "Unlock the bootloader (Xiaomi's own way; it erases the phone), then root it with KernelSU." ; return }
    else { Write-Bad 'No root for the computer.' 'In KernelSU (or Magisk), allow root for "Shell", then try again.'; return }
    if ($answers[1] -eq '_a') { Write-Good 'HyperOS runs from slot a' }
    else { Write-Note "HyperOS runs from slot $($answers[1].TrimStart('_')), not a. You can build, but the boot menu cannot be installed until HyperOS is back on slot a (guide, section 0)." }
    $space = (Invoke-Quiet $script:Adb @('shell', 'df -k /data | tail -1')) -join ' '
    if ($space -match '\s\d+\s+\d+\s+(\d+)\s+\d+%') {
        $gb = [math]::Floor([double]$Matches[1] / 1MB)
        if ($gb -ge 84) { Write-Good "$gb GB free on the phone" } else { Write-Note "$gb GB free on the phone: iOS needs 64 GB or more, plus about 20 GB" }
    }
}

# ---- the steps
function Install-Tools {
    if (-not $script:MissingTools.Count) { return }
    Write-Title 'Installing the missing tools in Ubuntu'
    if (-not (Read-Yes 'They come from Ubuntu, theos, Rust, Go and ipsw, and stay inside Ubuntu. Install them?')) { throw 'Stopped: the build needs these tools.' }
    Invoke-Ubuntu ("set -- --install`n" + (Get-PrepareScript)) -Show
    if ($script:Code -ne 0) { throw 'The tools were not all installed. Read the message above, then start this again.' }
}

function Get-Repository {
    Write-Title "The project, in Ubuntu ($script:Folder)"
    Invoke-Ubuntu @"
set -e
F=$script:Folder
if [ -d "`$F/.git" ]; then
	git -C "`$F" pull --ff-only
elif [ -e "`$F" ]; then
	echo "`$F exists and is not the project" >&2; exit 1
else
	git clone $Repository "`$F"
fi
git -C "`$F" log --oneline -1
"@ -Show
    if ($script:Code -ne 0) { throw "The project could not be fetched into $script:Folder." }
}

function Get-Ios {
    Write-Title "Apple's iOS 27.0 (24A437), iPhone 11"
    Invoke-Ubuntu @"
set -e
mkdir -p ~/ios-hyper-files
cd ~/ios-hyper-files
F='$($Ios.Name)'
if [ -f "`$F" ]; then echo 'already downloaded and checked'; exit 0; fi
echo 'from Apple, about 10 GB; a stopped download goes on where it was'
[ "`$(stat -c %s "`$F.part" 2>/dev/null || echo 0)" = $($Ios.Bytes) ] || curl -fL -C - --retry 10 --progress-bar -o "`$F.part" '$($Ios.Url)'
echo 'checking it'
echo '$($Ios.Sha256)  '"`$F.part" | sha256sum -c --quiet || { rm -f "`$F.part"; echo 'the download is damaged: start again' >&2; exit 1; }
mv "`$F.part" "`$F"
"@ -Show
    if ($script:Code -ne 0) { throw 'iOS was not downloaded. Start this again: it goes on where it stopped.' }
}

function Copy-PhoneFiles {
    Write-Title "Your phone's own files (about 500 MB, only read)"
    $adb = $script:Adb.Replace('\', '/')
    Invoke-Ubuntu @"
set -e
OUT=~/ios-hyper-files/phone
if [ -f "`$OUT/SOURCE.txt" ]; then echo "already copied (delete `$OUT to copy again, e.g. after a HyperOS update)"; exit 0; fi
rm -rf "`$OUT"
# Windows' adb has the phone: an 'adb' for pull-phone.sh that calls it
S=`$(mktemp -d); trap 'rm -rf "`$S"' EXIT
A=`$(wslpath -a '$adb')
printf '#!/bin/sh\nexec "%s" "`$@"\n' "`$A" > "`$S/adb"; chmod +x "`$S/adb"
PATH="`$S:`$PATH" bash $script:Folder/tools/ios-hyper/phone/pull-phone.sh "`$OUT"
"@ -Show
    if ($script:Code -ne 0) { throw "The phone's files were not copied. Read the message above, then start this again." }
}

function Invoke-Build {
    Write-Title 'Building (1 to 2 hours the first time)'
    Write-Host '  Keep the PC on. If it stops, start this again: what is done is kept.'
    Invoke-Ubuntu @"
set -e
cd $script:Folder
if [ ! -f ios-hyper.conf ]; then
	printf 'IPSW=%s\nPHONE_PULL=%s\n' "`$HOME/ios-hyper-files/$($Ios.Name)" "`$HOME/ios-hyper-files/phone" > ios-hyper.conf
fi
export PATH="`$HOME/.local/bin:`$HOME/.cargo/bin:`$HOME/go/bin:`$HOME/.local/go/bin:`$PATH"
bash ios-hyper-build.sh
cd build/ios-hyper/out
ls -la system27.apfs boot_b-avb.img test-boot.img
"@ -Show
    if ($script:Code -ne 0) { throw 'The build stopped. The last lines above say why; the whole log is build/ios-hyper/build.log in the project folder.' }
}

# ---- the whole way
try {
    Write-Host 'ios-hyper: iOS 27 for the Xiaomi 17 Pro Max' -ForegroundColor White
    Write-Host 'This program checks, downloads and builds on this PC. It writes nothing to your phone.'
    $script:MissingTools = @()
    Test-Computer
    if (-not $script:Problems.Count) { Test-Tools }
    Test-Phone
    if ($script:Problems.Count) {
        Write-Title "Not ready yet: $($script:Problems.Count) thing(s) to fix"
        $script:Problems | ForEach-Object { Write-Host "  - $_" }
        Write-Host '  Nothing was changed. Start this again when they are fixed.'
        exit 1
    }
    if ($CheckOnly) { Write-Title 'Ready (only checked, nothing was changed)'; exit 0 }
    Write-Title 'What happens next'
    Write-Host '  1. the missing tools   2. the project   3. iOS from Apple (10 GB)   4. a copy of your phone''s files   5. the build'
    Write-Host '  Your phone is only read. What is made is for YOUR phone: never share it.'
    if (-not (Read-Yes 'Start?')) { Write-Host '  Stopped; nothing was changed.'; exit 0 }
    Install-Tools
    Get-Repository
    Copy-PhoneFiles
    Get-Ios
    Invoke-Build
    Write-Title 'Built'
    Write-Host "  In Ubuntu: $script:Folder/build/ios-hyper/out"
    Write-Host '  Your phone has not been changed. To put iOS on it, go on with sections 5 to 7 of the guide:'
    Write-Host '  https://github.com/melvincarroz/ios-hyper/blob/main/Documentation/ios-hyper-guide.md'
} catch {
    Write-Host ''
    Write-Host "  $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
