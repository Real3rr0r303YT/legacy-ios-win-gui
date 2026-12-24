# Installs everything the kit needs. Used by the installer, the "Set up everything"
# button and the "Set up StikDebug" button. Every download is pinned: winget checks its own
# manifests, the device tools are checked against the SHA-256 values below.
param(
    [Parameter(Mandatory)][string]$ToolsDir,
    [switch]$ToolsOnly,     # device tools only, needs no admin rights
    [switch]$UsbBridge,     # also install usbipd-win (checkm8 via WSL2)
    [switch]$BridgeOnly,    # nothing but usbipd-win
    [switch]$StikDebug,     # nothing but the StikDebug app, saved to Downloads
    [switch]$Checkm8,       # nothing but the checkm8 helpers (gaster + palera1n) in their own WSL distro
    [switch]$Palera1n,      # run palera1n (jailbreak) over checkm8 in WSL; with -Rootful for fakefs
    [switch]$Rootful,       # palera1n rootful (fakefs) instead of the default rootless
    [switch]$NoPause        # do not wait for a key after an error
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$script:failed = @()

# shortcut: MSYS2 deletes old package files some time after an update, then bump
# the version and hash here (the step fails with a 404 until that is done).
$msys = 'https://repo.msys2.org/mingw/ucrt64/mingw-w64-ucrt-x86_64-'
$downloads = @(
    @{ Url = 'https://github.com/jrjr/libimobiledevice-windows/releases/download/v20261213-74585f8/libimobile-suite-latest_w64.zip'; Sha = '7a2909a079e157439b6e89200a82befe39e6d10564a236f246baa8531dee071f' }
    @{ Url = 'https://github.com/1Conan/tsschecker/releases/download/450/tsschecker_win_x86_64.exe'; Sha = 'b9818cc9e95db4cdc187cdbd1e4ed000172f03c4111d57465554c35187d5afb6'; SaveAs = 'tsschecker.exe' }
    @{ Url = 'https://github.com/jkcoxson/idevice/releases/download/v0.1.68/idevice-tools-windows-v0.1.68.zip'; Sha = '1c15e627652db1bc7c68f3d32675be07238b75282b510cd5828e9f4bec692a2f'; Only = 'idevice-tools.exe' }
    @{ Url = "${msys}libirecovery-1.2.1-1-any.pkg.tar.zst"; Sha = '9b1af519db640f4bb9bb25cf947d1c18f413702ca1558e5df463df04ed8e12d7'; Only = 'irecovery.exe', 'libirecovery-1.0.dll' }
    @{ Url = "${msys}readline-8.3.003-1-any.pkg.tar.zst"; Sha = 'de2423c2e10fcd88272a0ab2f833f6a082cfe613d4c17c2f548cc50a5d2190c4'; Only = 'libreadline8.dll' }
    @{ Url = "${msys}termcap-1.3.1-8-any.pkg.tar.zst"; Sha = 'c7891143e252568d8d46df72b3aefea932f4166771e17f22317218d7dd2af23c'; Only = 'libtermcap-0.dll' }
    @{ Url = "${msys}idevicerestore-1.0.0-5-any.pkg.tar.zst"; Sha = '83766e0973cfc64e0b4d04c7c507039bb83b4a965117f563dcdb14a71d53a36a'; Only = 'idevicerestore.exe' }
    @{ Url = "${msys}libzip-1.12.1-1-any.pkg.tar.zst"; Sha = '77fd59f31beb00bd7871a387bd0610c863d3c6cf9505344b4a6cd90e7521063e'; Only = 'libzip.dll' }
    @{ Url = "${msys}bzip2-1.0.8-4-any.pkg.tar.zst"; Sha = 'f03a2174034ddd2d96cecd34f617c5f8e2ef86c812b8d2bb3b8875257f2c8bfa'; Only = 'libbz2-1.dll' }
    @{ Url = "${msys}xz-5.8.4-1-any.pkg.tar.zst"; Sha = 'a9d771f816d8c0c5bde152ffb27a687ede91079b8e77e5b8297efa3b5a835934'; Only = 'liblzma-5.dll' }
    @{ Url = "${msys}curl-8.23.0-3-any.pkg.tar.zst"; Sha = 'b7fbd278e496ee6e796c632d7a1b895b2bdbbd212970f58a6d3f8bc00d76f29c'; Only = 'libcurl-4.dll' }
    @{ Url = "${msys}ngtcp2-1.26.0-3-any.pkg.tar.zst"; Sha = '76e9803547b986f386d61b4dd2d6efd25ab51801a23e159b1f80d41f4157f9fc'; Only = 'libngtcp2-16.dll', 'libngtcp2_crypto_ossl-0.dll' }
    @{ Url = "${msys}zlib-1.4-2-any.pkg.tar.zst"; Sha = '172541cf5e2391a402f092104988699b0163129d22be1d6b4b201bfb84af6fcf'; Only = 'libz-1.dll', 'zlib1.dll' }
)

# Apple's developer image, needed to start the debugger on the device. GitHub lists
# only git object ids for these files, so those are checked: SHA-1 of "blob <size>\0" + content.
$ddiBase = 'https://raw.githubusercontent.com/doronz88/DeveloperDiskImage/a9ae4c1c47105d195d860badf04c0e2a835b99d8/PersonalizedImages/Xcode_iOS_DDI_Cryptex/'
$ddiFiles = [ordered]@{
    'Image.dmg'              = 'dd404fd2770097e3b0799b02ca8fdecb077b3af0'
    'Image.dmg.cryptex_info' = '9be13ce00289d8cc46315ed7f975a89be3af9dd1'
    'Image.dmg.root_hash'    = '85fc5c4d3be2226e9197bfa339a5ad5b7eb61a5c'
    'Image.dmg.trustcache'   = 'c82e227c779a726cf7a8ebf4a12d807d3d0d9ac4'
    'BuildManifest.plist'    = '8a1bdfb94677db0a935749c1daa57ffa0bd4b569'  # last: the app takes it as "complete"
}

# JIT on the device itself. Signed and installed by the user with AltServer.
$stikUrl = 'https://github.com/StikDebug/StikDebug/releases/download/3.4.0/StikDebug-3.4.0.ipa'
$stikSha = '15267b067ee7c7db6d43208fbb644402ee022bc27d1b26ef16247306e88a00aa'

# checkm8 has no Windows build, so gaster is built from source into its own WSL distro.
$cm8Distro = 'Ubuntu-24.04'
$gasterUrl = 'https://github.com/0x7ff/gaster'
$gasterCommit = '7fffffff38a1bed1cdc1c5bae0df70f14395129b'
$palera1nUrl = 'https://github.com/palera1n/palera1n/releases/download/v2.4/palera1n-linux-x86_64'
$palera1nSha = 'ea531df933c0c8edab25ecb8f43faedd010177484482bb3744eaa4cf1cd48658'

function Step([string]$Name, [scriptblock]$Action) {
    Write-Host "`n> $Name" -ForegroundColor Cyan
    try { & $Action; Write-Host '  OK' -ForegroundColor Green }
    catch { Write-Host "  FAILED: $($_.Exception.Message)" -ForegroundColor Red; $script:failed += $Name }
}

function Install-WingetPackage([string]$Id) {
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw 'winget is missing. Install "App Installer" from the Microsoft Store and run this again.'
    }
    winget list --id $Id -e --accept-source-agreements --disable-interactivity | Out-Null
    if ($LASTEXITCODE -eq 0) { Write-Host '  already installed'; return }
    winget install --id $Id -e --source winget --silent --accept-package-agreements --accept-source-agreements --disable-interactivity | Out-Host
    # 3010 = installed, restart needed
    if ($LASTEXITCODE -notin 0, 3010) { throw "winget exit code $LASTEXITCODE" }
}

function Install-DeviceTools {
    New-Item -ItemType Directory -Force $ToolsDir | Out-Null
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('lik-' + [guid]::NewGuid())
    New-Item -ItemType Directory $tmp | Out-Null
    try {
        $added = @()
        foreach ($d in $downloads) {
            $leaf = Split-Path $d.Url -Leaf
            Write-Host "  $leaf"
            $file = Join-Path $tmp $leaf
            Invoke-WebRequest $d.Url -OutFile $file -UseBasicParsing
            if ((Get-FileHash $file -Algorithm SHA256).Hash -ne $d.Sha) { throw "checksum mismatch: $leaf" }
            $out = Join-Path $tmp ([guid]::NewGuid())
            New-Item -ItemType Directory $out | Out-Null
            if ($d.SaveAs) { Copy-Item $file (Join-Path $out $d.SaveAs) }
            else {
                & "$env:SystemRoot\System32\tar.exe" -xf $file -C $out
                if ($LASTEXITCODE -ne 0) { throw "cannot unpack $leaf (needs Windows 11)" }
            }
            # The suite comes first: never overwrite a DLL it was built against.
            foreach ($f in Get-ChildItem $out -Recurse -File -Include *.exe, *.dll) {
                $name = $f.Name -replace '^x86_64-w64-mingw32-', ''
                if ($d.Only -and $d.Only -notcontains $name) { continue }
                $target = Join-Path $ToolsDir $name
                if (-not (Test-Path $target)) { Copy-Item $f.FullName $target; $added += $name }
            }
            foreach ($n in $d.Only) {
                if (-not (Test-Path (Join-Path $ToolsDir $n))) { throw "$n is missing in $leaf" }
            }
        }
    }
    finally {
        # The uninstaller removes exactly these files and leaves the user's own tools alone.
        if ($added) { Add-Content (Join-Path $ToolsDir 'installed-files.txt') $added -Encoding Ascii }
        Remove-Item $tmp -Recurse -Force
    }
}

function Get-GitBlobId([string]$Path) {
    $content = [IO.File]::ReadAllBytes($Path)
    $head = [Text.Encoding]::ASCII.GetBytes("blob $($content.Length)`0")
    $sha = [Security.Cryptography.SHA1]::Create()
    [void]$sha.TransformBlock($head, 0, $head.Length, $null, 0)
    [void]$sha.TransformFinalBlock($content, 0, $content.Length)
    -join ($sha.Hash | ForEach-Object { $_.ToString('x2') })
}

function Install-DeveloperImage {
    $dir = Join-Path $ToolsDir 'ddi'
    New-Item -ItemType Directory -Force $dir | Out-Null
    foreach ($name in $ddiFiles.Keys) {
        $target = Join-Path $dir $name
        if ((Test-Path $target) -and (Get-GitBlobId $target) -eq $ddiFiles[$name]) { continue }
        Write-Host "  $name"
        $part = "$target.part"
        Invoke-WebRequest ($ddiBase + $name) -OutFile $part -UseBasicParsing
        if ((Get-GitBlobId $part) -ne $ddiFiles[$name]) { Remove-Item $part; throw "checksum mismatch: $name" }
        Move-Item $part $target -Force
    }
}

function Save-StikDebug {
    $downloadsDir = (New-Object -ComObject Shell.Application).NameSpace('shell:Downloads').Self.Path
    $target = Join-Path $downloadsDir (Split-Path $stikUrl -Leaf)
    Write-Host "  $target"
    if ((Test-Path $target) -and (Get-FileHash $target -Algorithm SHA256).Hash -eq $stikSha) { Write-Host '  already downloaded'; return }
    $part = "$target.part"
    Invoke-WebRequest $stikUrl -OutFile $part -UseBasicParsing
    if ((Get-FileHash $part -Algorithm SHA256).Hash -ne $stikSha) { Remove-Item $part; throw 'checksum mismatch: StikDebug' }
    Move-Item $part $target -Force
}

function Install-Checkm8Linux {
    if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
        throw 'WSL is missing. Run "wsl --install" once, restart Windows, then press this again.'
    }
    $env:WSL_UTF8 = '1'
    $ErrorActionPreference = 'Continue'  # wsl, git and apt write progress to stderr; judge by exit code
    $have = @(wsl.exe -l -q 2>$null | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    if ($have -notcontains $cm8Distro) {
        Write-Host "  installing $cm8Distro (a few hundred MB, first time only)"
        wsl.exe --install -d $cm8Distro --no-launch --web-download | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "could not install $cm8Distro. If WSL was just enabled, restart Windows and press this again." }
    } else { Write-Host '  distribution already there' }
    # Build target 'libusb' is gaster's non-macOS path; xxd generates its payload headers.
    # One bash -c line, not a here-string: a CRLF script over stdin breaks the shell.
    $build = "export DEBIAN_FRONTEND=noninteractive && apt-get update && " +
             "apt-get install -y build-essential libusb-1.0-0-dev libssl-dev pkg-config git ca-certificates xxd && " +
             "rm -rf /opt/gaster && git clone -q $gasterUrl /opt/gaster && cd /opt/gaster && git -c advice.detachedHead=false checkout -q $gasterCommit && " +
             "{ make clean >/dev/null 2>&1 || true; } && make libusb && install -m755 gaster /usr/local/bin/gaster"
    wsl.exe -d $cm8Distro -u root -- bash -c $build
    if ($LASTEXITCODE -ne 0) { throw 'building gaster inside WSL did not work' }
}

# Drops the pinned palera1n Linux binary into the same WSL distro, SHA-256 checked.
function Install-Palera1nLinux {
    if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) { throw 'WSL is missing.' }
    $env:WSL_UTF8 = '1'
    $ErrorActionPreference = 'Continue'  # curl writes progress to stderr; judge by exit code
    $get = "curl -fsSL -o /usr/local/bin/palera1n '$palera1nUrl' && " +
           "echo '$palera1nSha  /usr/local/bin/palera1n' | sha256sum -c - && " +
           "chmod 755 /usr/local/bin/palera1n"
    wsl.exe -d $cm8Distro -u root -- bash -c $get
    if ($LASTEXITCODE -ne 0) { throw 'installing palera1n inside WSL did not work' }
}

# Runs palera1n over checkm8 in WSL, bridging the connected device with usbipd.
# Interactive: palera1n drives the user through recovery and DFU in this window.
function Invoke-Palera1n([bool]$rootful) {
    foreach ($c in 'wsl.exe', 'usbipd') {
        if (-not (Get-Command $c -ErrorAction SilentlyContinue)) { throw "$c is missing. Run 'Set up checkm8' first." }
    }
    $env:WSL_UTF8 = '1'
    $ErrorActionPreference = 'Continue'
    if (@(wsl.exe -l -q 2>$null | ForEach-Object { $_.Trim() }) -notcontains $cm8Distro) {
        throw "The $cm8Distro distribution is missing. Run 'Set up checkm8' first."
    }
    wsl.exe -d $cm8Distro -u root -- test -x /usr/local/bin/palera1n
    if ($LASTEXITCODE -ne 0) { throw "palera1n is not installed in WSL. Run 'Set up checkm8' first." }
    # The connected Apple device, by its USB vendor id (works in normal, recovery and DFU).
    # Skip ghost entries with no BusId that usbipd state sometimes lists alongside the real one.
    $apple = @((usbipd state | ConvertFrom-Json).Devices | Where-Object { $_.InstanceId -like '*VID_05AC*' -and $_.BusId })
    if (-not $apple) { throw 'No Apple device on USB. Connect the iPhone and try again.' }
    $busid = $apple[0].BusId
    # Apple Mobile Device Service holds the normal-mode device, so usbipd cannot hand it
    # to WSL ("busy (exported)"). Free it for the run, like quitting iTunes before a jailbreak.
    $stoppedAmds = $false
    $amds = Get-Service 'Apple Mobile Device Service' -ErrorAction SilentlyContinue
    if ($amds -and $amds.Status -eq 'Running') {
        Stop-Service $amds -Force -ErrorAction SilentlyContinue; $stoppedAmds = $true
    }
    usbipd bind --busid $busid --force 2>$null    # first time needs this; harmless after
    usbipd detach --busid $busid 2>$null          # clear any stale export from an earlier run
    # usbipd can only attach into a WSL distro that is already running, so hold it open.
    $keeper = Start-Job -ScriptBlock { param($d) wsl.exe -d $d -u root -- sleep 3600 } -ArgumentList $cm8Distro
    Start-Sleep 3
    # Each mode switch (normal->recovery->DFU, and the pwned-DFU reconnect after checkm8)
    # re-enumerates the device as a new, unbound USB device on the same busid. Re-bind and
    # re-attach it, but ONLY while it is not currently attached (ClientIPAddress empty): binding
    # or attaching during the running exploit disrupts its USB transfers and stalls checkm8.
    $bridge = Start-Job -ScriptBlock {
        param($b, $d) $env:WSL_UTF8 = '1'
        while ($true) {
            $dev = (usbipd state | ConvertFrom-Json).Devices | Where-Object { $_.BusId -eq $b }
            if ($dev -and -not $dev.ClientIPAddress) {
                if (-not $dev.IsForced) { usbipd bind --busid $b --force 2>$null }
                usbipd attach --wsl $d --busid $b 2>$null
            }
            Start-Sleep -Milliseconds 250
        }
    } -ArgumentList $busid, $cm8Distro
    Start-Sleep 3
    try {
        $flag = if ($rootful) { '-f' } else { '-l' }
        Write-Host "Starting palera1n $flag. Follow its steps (it reboots to recovery, then asks for DFU)." -ForegroundColor Cyan
        wsl.exe -d $cm8Distro -u root -- /usr/local/bin/palera1n $flag
    } finally {
        foreach ($j in $bridge, $keeper) { Stop-Job $j -ErrorAction SilentlyContinue; Remove-Job $j -Force -ErrorAction SilentlyContinue }
        usbipd detach --busid $busid 2>$null
        if ($stoppedAmds) { Start-Service 'Apple Mobile Device Service' -ErrorAction SilentlyContinue }
    }
}

function Install-AppleUsbDriver {
    $devices = @(Get-PnpDevice -PresentOnly | Where-Object InstanceId -match '^USB\\VID_05AC&PID_12[0-9A-F]{2}\\')
    if (-not $devices) { Write-Host '  no iPhone or iPad connected, iTunes brings the driver along'; return }
    $other = @($devices | Where-Object {
        (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverProvider).Data -ne 'Apple, Inc.' })
    if (-not $other) { Write-Host '  already installed'; return }
    Write-Host '  asking Windows Update, this can take a few minutes'
    $session = New-Object -ComObject Microsoft.Update.Session
    $found = $session.CreateUpdateSearcher().Search("IsInstalled=0 and Type='Driver'").Updates
    $list = New-Object -ComObject Microsoft.Update.UpdateColl
    foreach ($u in $found) {
        if ($u.DriverProvider -eq 'Apple, Inc.' -and $u.DriverHardwareID -like 'usb\vid_05ac&pid_12*') {
            if (-not $u.EulaAccepted) { $u.AcceptEula() }
            [void]$list.Add($u)
        }
    }
    if ($list.Count -eq 0) { throw 'Windows Update offers no Apple driver. Unplug the device, plug it in again and repeat.' }
    $dl = $session.CreateUpdateDownloader(); $dl.Updates = $list; [void]$dl.Download()
    $in = $session.CreateUpdateInstaller(); $in.Updates = $list
    if ($in.Install().ResultCode -ne 2) { throw 'Windows could not install the Apple driver.' }
    pnputil /scan-devices | Out-Null
}

Write-Host 'Legacy iOS Kit - setup' -ForegroundColor White
if ($StikDebug) {
    Step 'StikDebug' { Save-StikDebug }
    exit $script:failed.Count
}
if ($Palera1n) {
    Write-Host "`n> palera1n $(if ($Rootful) { 'rootful' } else { 'rootless' })" -ForegroundColor Cyan
    try { Invoke-Palera1n $Rootful.IsPresent }
    catch { Write-Host "  FAILED: $($_.Exception.Message)" -ForegroundColor Red }
    if (-not $NoPause) { Read-Host 'Press Enter to close' | Out-Null }
    exit 0
}
if ($Checkm8) {
    Step 'usbipd-win (USB bridge)' { Install-WingetPackage 'dorssel.usbipd-win' }
    Step 'checkm8 helper (gaster in WSL)' { Install-Checkm8Linux }
    Step 'palera1n (jailbreak, in WSL)' { Install-Palera1nLinux }
    exit $script:failed.Count
}
if (-not $BridgeOnly) {
    Step 'Device tools' { Install-DeviceTools }
    Step 'Developer image (for JIT)' { Install-DeveloperImage }
}
if (-not $ToolsOnly -and -not $BridgeOnly) {
    Step 'iTunes (Apple device support)' { Install-WingetPackage 'Apple.iTunes' }
    Step 'Apple USB driver' { Install-AppleUsbDriver }
    Step 'iCloud (needed by AltServer)' { Install-WingetPackage 'Apple.iCloud' }
    Step 'AltServer' { Install-WingetPackage 'RileyTestut.AltServer' }
}
if ($UsbBridge) { Step 'usbipd-win (USB bridge for checkm8)' { Install-WingetPackage 'dorssel.usbipd-win' } }

if ($script:failed) { Write-Host "`nNot finished: $($script:failed -join ', ')" -ForegroundColor Yellow }
else { Write-Host "`nAll done. Connect your device, unlock it and tap Trust." -ForegroundColor Green }
if ($script:failed -and -not $NoPause) { Read-Host 'Press Enter to close' | Out-Null }
exit $script:failed.Count
