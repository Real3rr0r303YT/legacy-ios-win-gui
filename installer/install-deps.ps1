# Installs everything the kit needs. Used by the installer and by the
# "Set up everything" button. Every download is pinned: winget checks its own
# manifests, the device tools are checked against the SHA-256 values below.
param(
    [Parameter(Mandatory)][string]$ToolsDir,
    [switch]$ToolsOnly,     # device tools only, needs no admin rights
    [switch]$UsbBridge,     # also install usbipd-win (checkm8 via WSL2)
    [switch]$BridgeOnly,    # nothing but usbipd-win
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
if (-not $BridgeOnly) { Step 'Device tools' { Install-DeviceTools } }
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
