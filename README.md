# legacy-ios-win-gui

A native Windows desktop front-end for the device workflows orchestrated by
[LukeZGD/Legacy-iOS-Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) — restoring,
downgrading, exploiting (checkm8/limera1n) and jailbreaking legacy iOS/iPadOS
devices — plus an **Install apps** page (AltStore sideloading) and a **JIT** page with one
button for iOS 17.4+.

Legacy-iOS-Kit itself is a single large Bash script (`restore.sh`) that runs on
**Linux and macOS only**. This project does **not** fork or re-implement that
script. It is a clean Windows GUI that drives the same family of command-line
tools (libimobiledevice, libirecovery, idevicerestore, gaster, ipwndfu,
tsschecker, …) from a responsive, non-blocking interface, and is honest about
which of those tools can run natively on Windows and which still need a bridge.

The app is a **native C++ Win32** program built with CMake — a single
self-contained `.exe` with **no Python runtime** and no extra runtime DLLs.

---

## Screenshots

![Start page](assets/screenshots/00-start.png)

| Backup & restore | checkm8 | Install apps | JIT | Tools |
|---|---|---|---|---|
| ![Restore/DFU](assets/screenshots/01-restore-dfu.png) | ![checkm8/pongoOS](assets/screenshots/04-checkm8-pongoos.png) | ![AltStore](assets/screenshots/05-altstore-sideload.png) | ![JIT](assets/screenshots/02-stikdebug-jit.png) | ![Tools](assets/screenshots/03-tools-environment.png) |

The same start page in German, Turkish, French and Russian:

![Start page in four languages](assets/screenshots/06-languages.png)

Dark theme, a live device badge, a command preview before every step, and one plain
sentence about the result. The technical log opens with **Show details**.

---

## What this is — and what it is not

**It is:**

- A responsive Windows GUI with a clean separation of UI, backend, and worker
  threads, so a slow or hung device operation never freezes the window.
- Real USB device detection and live mode polling (Normal / Recovery / DFU /
  PwnDFU).
- **Twelve languages**, switched at the top right without a restart.
- Step-by-step workflow selection with **typed confirmation** before any
  destructive or irreversible action.
- A filterable, copyable, saveable **live log console** fed by real
  stdout/stderr streaming.
- A **JIT** page with one button, **Enable JIT** / **Disable JIT**, that works over the USB
  cable without an extra app on the device, and a second one that helps to set up
  StikDebug for JIT without the PC.
- A dedicated **checkm8 / pongoOS / Project Sandcastle** page for A7–A11 devices:
  pwned-DFU orchestration, a pongoOS prompt, and one picker for boot images,
  Sandcastle images included, plus a **Set up checkm8** button that builds the
  Linux helper (`gaster`) into its own WSL distribution.
- An **Install apps** page that checks the prerequisites and opens the real
  AltServer for Windows, where you pick the `.ipa` and sign in. The kit never asks
  for your Apple ID.

**It is not:**

- A port of `restore.sh` — the Bash logic stays upstream.
- A bundle of iOS device tools. The native tools are separate binaries you
  supply (see [Prerequisites](#prerequisites)). Legacy-iOS-Kit ships prebuilt
  **Linux and macOS** binaries only; it ships **no Windows binaries**.
- A way to run checkm8/limera1n or a full restore with zero setup on a bare
  Windows machine. Some tools are Linux/macOS-only and require a bridge.

---

## Windows vs. macOS/Linux scope & limitations

| Capability | Native Windows | Notes |
|---|---|---|
| USB device detection (Normal/Recovery/DFU) | ✅ | Via Windows PnP enumeration of Apple VID `05AC` + `irecovery -q`. |
| `irecovery`, `ideviceinfo`, `idevicepair`, `iproxy`, `idevicebackup2`, `ideviceenterrecovery` | ✅ (usually) | libimobiledevice / libirecovery have working native Windows builds. |
| `tsschecker` (SHSH) | ✅ (usually) | Native Windows builds exist. |
| `idevicerestore`, `futurerestore` | ⚠️ bridge | Best run via MSYS2/MinGW or WSL2 with USB passthrough. |
| `gaster`, `ipwndfu` (checkm8/limera1n) | ⚠️ bridge | checkm8 needs low-level USB/DFU access. WSL2 + `usbipd-win` runs the exploit up to "Checkmate!", but the pwned-DFU reconnect does not survive USB-over-IP; for a full jailbreak use [palen1x](https://github.com/palera1n/palen1x) (USB boot) or a Linux box. |

The **Tools** page shows which tools were found on your machine and what each one does. Nothing is faked: if a tool
is missing, the matching workflow step reports exactly that instead of pretending
to work.

**Bridging options for the non-native tools:**

- **MSYS2 / MinGW** — run the POSIX builds under an MSYS environment.
- **WSL2 + [`usbipd-win`](https://github.com/dorssel/usbipd-win)** — attach the
  USB device into a Linux distro and run the Linux binaries there. Good for
  restores and for running checkm8 up to "Checkmate!", but the pwned-DFU reconnect
  does not reliably survive the USB-over-IP latency, so the jailbreak itself loops.
- **[palen1x](https://github.com/palera1n/palen1x) (USB boot) or a native Linux
  machine** — the reliable route for the actual checkm8 jailbreak: palera1n runs
  with direct USB access, so the pwned-DFU reconnect succeeds. The in-app
  **palen1x** page links to it.

---

## Reverse-engineering basis

The upstream project was analysed before this GUI was designed, with two
distinct methods used deliberately:

- **Direct repository/source inspection** covered `restore.sh` (≈13.4k lines,
  ~170 functions) and the repo layout. This is shell *source*, so it was read
  directly rather than with a binary reverse-engineering tool. Key findings
  mirrored here: device-mode detection (`device_find_mode` — USB PID `1281`
  Recovery, `1227`/`1222` DFU; `irecovery -q` `MODE:`/`PWND:` lines), exploit
  tool selection (`gaster pwn`, `ipwnder`, `ipwndfu -p`), the restore path
  (`idevicerestore -e …`), and the destructive-action guard in `device_erase`
  (which demands the operator type **`Yes, do as I say`** — reproduced verbatim
  as this GUI's confirmation phrase).
- **Binary reverse-engineering (`rea`) scope:** the only shipped binaries are
  prebuilt **third-party Linux/macOS** tools under `bin/` (e.g. `a6meowing`,
  `apfs-tool`, `aria2c`, `asr64_patcher`, `bspatch`). They are vendored
  dependencies, not the project's own code, and none is a Windows binary, so a
  binary RE pass on them does not inform a Windows front-end. The scoping
  decision was therefore: shell logic → direct analysis; shipped binaries → out
  of scope for this port.

---

## Architecture overview

Two layers that never share window state:

```
src/
  core.hpp / core.cpp    UI-agnostic backend: ProcessRunner (threaded, cancellable
                         stdout/stderr streaming), run_capture() probes, SetupAPI
                         USB enumeration, ToolRegistry, the Workflow/Step model
                         distilled from restore.sh
  jit.hpp / jit.cpp      JIT over USB: drives idevice-tools and answers the memory
                         requests of the app through its debugger connection
  ui.cpp                 Win32 GUI: one top-level window, pages, device header,
                         language menu, log; marshals worker output via PostMessage
  i18n.hpp / i18n.cpp    the translation table: one row per text, one column per
                         language; the English text is the key
  main.cpp               WinMain + `--selftest` dispatch
  selftest.cpp           assert-based unit tests (own console target: lik-selftest)
  decoys.hpp / .cpp      safe reversing tripwires (local diagnostic log only)
  resource.rc            icon, Common-Controls v6 manifest, version info
cmake/nomanifest.specs   drops the toolchain's bare default manifest
```

- **Non-blocking by construction.** Every external command runs in `ProcessRunner`
  on its own threads; output is marshalled to the UI thread with `PostMessage`.
  Device polling runs on a separate thread. A hung tool can never freeze the window.
- **Data-driven adapters.** Adding a tool/workflow is a data change in
  `known_tools()` / `workflows()`; the UI needs no edits.

---

## Features

- **Start page** — says in plain words which device is connected and what to do
  next, offers one button per task, and shows what is installed. **Set up
  everything** installs whatever is missing.
- **Device badge** — shows the mode (normal, recovery, DFU, pwned DFU), the model and
  the iOS version; updates by itself.
- **Languages** — English, German, Turkish, French, Russian, Spanish, Italian,
  Portuguese, Dutch, Polish, Ukrainian and Simplified Chinese. The app starts in the
  language of Windows or the one chosen in the installer. Output of the device tools
  and the window of the setup script stay English.
- **Backup & restore** — check the device, recovery mode, checkm8, save SHSH blobs,
  restore iOS (erases data), and backup or erase. Steps done by hand (such as entering
  DFU mode) show instructions and run nothing.
- **Typed confirmation** — destructive steps require typing the exact phrase
  `Yes, do as I say` and show the full command before running.
- **Result line and details** — one sentence says whether a step worked. The log with
  search, filters, copy and save opens on request, and by itself after a failure.
- **Install apps** — `.ipa` sideloading via AltServer for Windows; see below.
- **JIT** — see below.
- **Tools** — shows what each tool does and whether it was found.
- **Checklists** — the checkm8, JIT, Install apps and Tools pages list what is ready (`✓`)
  and what is missing (`✗`), with one sentence about the next thing to do.
- **palen1x** — a hint page that points to the official USB-boot palen1x for the
  actual checkm8 jailbreak, which the in-Windows WSL bridge cannot finish reliably.

---

## JIT

Emulators and similar apps need JIT to run fast. Choose the app and press **Enable JIT**;
while it is on, the same button says **Disable JIT**.

1. The kit loads Apple's developer image onto the device, which is needed once after
   every restart.
2. It starts the app and connects the debugger.
3. On devices that need it (iOS 27: nearly all, iOS 26: A15/M2 and newer), the debugger stays
   connected and answers the memory requests of the app. Keep the window open and the cable
   connected. On all others it disconnects at once, and JIT stays on until the app closes.

Requirements: **iOS/iPadOS 17.4+**, Developer Mode, and an app signed with a development
certificate, as AltStore does it. If Developer Mode is off, the button makes its switch
appear on the device.

Limits:

- iOS cannot take JIT away from a running app, so **Disable JIT** closes the app.
- On devices that need the open debugger, the app itself must support this way. Apps that
  send their own script still need StikDebug on the device.
- Tested on one device, an iPad (A16) with iPadOS 27.2.1. The answers to the app's memory
  requests are covered only by a scripted debugger in the self-tests.

### JIT without the PC (StikDebug)

[StikDebug](https://github.com/StikDebug/StikDebug) turns JIT on from the device itself.
**Set up StikDebug** on the JIT page does what a PC can do for it:

1. It downloads a fixed StikDebug release to your Downloads folder and checks its SHA-256.
2. It opens AltServer. You choose the file there and sign in, because the kit never
   handles your Apple ID.
3. Once StikDebug is on the device, the button shows the remaining steps. Pairing and the
   loopback VPN (the free app Clash Mi) can only be set up on the device.

With a free Apple ID, StikDebug takes one of the 3 places for sideloaded apps and has to
be renewed every 7 days. Before iOS 27 it needs a pairing file, which the kit does not create.

---

## Prerequisites

- **Windows 10 or 11.** The app is self-contained — no Python, no runtime DLLs.
- **Apple USB stack and device tools** — the installer sets these up, see
  [Install](#install). To supply your own binaries instead, put them on `PATH` or
  into a `tools/` folder next to the exe. The GUI looks in `tools/` first, then
  on `PATH`:

  | Tool | Role |
  |---|---|
  | `irecovery` | Recovery/DFU communication; send iBSS/iBEC |
  | `ideviceinfo` | Read device info in Normal mode |
  | `ideviceenterrecovery` | Send Normal → Recovery |
  | `idevicebackup2` | Backup / restore / erase user data |
  | `idevicepair` | Create/validate a lockdown pairing record |
  | `iproxy` | USB tunnel (usbmuxd) |
  | `tsschecker` | Signing status / save SHSH blobs |
  | `idevicerestore` | Restore/update/erase firmware *(bridge)* |
  | `futurerestore` | SHSH-based restore *(bridge)* |
  | `gaster` / `ipwndfu` | checkm8/limera1n exploit *(bridge)* |
  | `img4tool`, `pzb` | IMG4 / partial-IPSW helpers *(bridge)* |
  | `AltServer` | AltStore `.ipa` sideloading (needs Apple AMDS + Bonjour) |
  | `idevicedevmodectl` | Shows the Developer Mode switch on the device |
  | `idevice-tools` | Starts the debugger for JIT |

---

## Install

**Easiest — download the installer.** Grab `legacy-ios-win-gui-setup.exe` from the
[Releases](https://github.com/Real3rr0r303YT/legacy-ios-win-gui/releases) page and
run it. The kit itself is a per-user install with a Start-menu and a desktop shortcut.
The standalone `legacy-ios-win-gui.exe` has no setup of its own.

The installer then runs `install-deps.ps1`, which asks for admin rights once, skips
what you already have and installs:

| What | Source |
|---|---|
| iTunes (Apple Mobile Device Support, Bonjour), iCloud, AltServer | `winget` |
| Apple USB driver, if a device is connected and needs it | Windows Update |
| libimobiledevice tools, `irecovery`, `idevicerestore`, `tsschecker` | GitHub and MSYS2, checked against pinned SHA-256 values |
| [`idevice-tools`](https://github.com/jkcoxson/idevice) for JIT | GitHub, checked against a pinned SHA-256 value |
| Apple's developer image for JIT | [DeveloperDiskImage](https://github.com/doronz88/DeveloperDiskImage), a pinned commit, checked against its git object ids |
| `usbipd-win`, the USB bridge for checkm8 | `winget` |

By continuing you accept the licenses of these packages. You can deselect them on the
components page, and run the setup again later from the start page of the app.

**checkm8 runs through a Linux helper.** `gaster` and `ipwndfu` have no official
Windows build. **Set up checkm8** on the checkm8 page installs usbipd-win and builds
`gaster` (a pinned commit) into its own `Ubuntu-24.04` WSL distribution, so your own
`KryonBuild` or other distros stay untouched. You still need an A7 to A11 device, and
the actual exploit is run by hand: put the device in DFU, attach it with
`usbipd attach --wsl`, then `wsl -d Ubuntu-24.04 -u root gaster pwn`. The button shows
these steps once the helper is built.

Uninstalling removes the kit and the tools it downloaded. iTunes, iCloud, AltServer and
usbipd-win stay and can be removed in *Apps & features*. Backups in
`Documents\Legacy iOS Kit - Windows` stay too.

## Build from source

Requires CMake 3.16+, Ninja, and a MinGW-w64 g++ toolchain (MSVC also works).

```powershell
git clone https://github.com/Real3rr0r303YT/legacy-ios-win-gui.git
cd legacy-ios-win-gui
cmake -S . -B build -G Ninja
cmake --build build
.\build\legacy-ios-win-gui.exe
```

Build the installer (needs NSIS `makensis` on PATH):

```powershell
makensis installer\installer.nsi
```

## Tests

The build produces a console self-test runner; the GUI exe can also run it via a flag:

```powershell
.\build\lik-selftest.exe
.\build\legacy-ios-win-gui.exe --selftest
```

Current status: **70 / 70 passing** — USB/`irecovery` parsers, mode classification,
command building, the checkm8/pongoOS command builders, the AltStore prerequisite
check, the JIT debugger dialogue against a scripted device, complete translations in
every language, and the decoy tripwire.

---

## Troubleshooting

- **The badge stays "Not connected".** Install the Apple USB stack (Apple
  Devices / iTunes), use a data-capable cable and a rear USB port, and unlock
  the device. For Recovery/DFU, the device screen is expected to be black.
- **A step says "is not installed".** Use **Set up everything** on the start page.
  If the text says there is no official Windows version, run the tool via WSL2.
- **checkm8/DFU won't work on Windows.** Low-level DFU access is unreliable on
  native Windows. Use WSL2 with `usbipd-win` to attach the device to Linux, or a
  Linux machine.
- **"Trust this computer" never appears.** Unlock the device first; try another
  cable/port; reinstall the Apple USB drivers.
- **Developer Mode is missing in the settings.** iOS hides it until a computer asks for
  it. Open the **JIT** page and press the button, then look under *Settings > Privacy &
  Security*.
- **JIT is on, but the app still says it is off.** The app has to support JIT on your iOS
  version, see [JIT](#jit).

---

## Authorized & responsible device usage

Use this only on devices you own or are explicitly authorized to service.
Restoring, downgrading, erasing, exploiting and jailbreaking can **permanently
destroy user data, may be irreversible, and can brick a device** if the firmware
is unsigned or the wrong image is used. Back up first, verify signing status,
and confirm the device and firmware before running any destructive step. You are
responsible for complying with the laws and warranty terms that apply to you.

This project is not affiliated with Apple Inc. "iOS", "iPadOS" and "iPhone" are
trademarks of Apple Inc., used here for identification only.

---

## checkm8, pongoOS & Project Sandcastle

The **checkm8** page is for A7–A11 devices (iPhone 5s through iPhone X —
e.g. iPhone 6/6s and iPhone 7; on A9–A11 this is the iOS 15.x rootful-jailbreak
context). It keeps the exploit, the pongoOS shell and image booting in one place:

- **Run checkm8** — runs `gaster pwn`, or `ipwndfu -p` if gaster is missing, against a
  device already in DFU, to reach pwned DFU. Nothing fakes the exploit result.
- **`pongoOS>`** — pick or type a command and press Enter. It goes to the pongoOS client
  (`pongoterm`), and the details show its real output.
- **Boot a custom image** — the button **"Click here and go to your file you want
  to boot"** opens a file picker; **Boot** then boots the selected
  payload/boot image through pongoOS. This is also the way for a Project Sandcastle
  (Linux/Android) image, which supports only some A7–A11 devices; the app makes no
  promise your specific device boots.

On Windows the exploit and pongoOS talk to the device over USB, which needs a
bridge: **WSL2 + usbipd-win**, or **MSYS2/MinGW**. **Set up checkm8** builds `gaster`
and installs the pinned **palera1n** Linux binary into an `Ubuntu-24.04` WSL
distribution and installs usbipd-win for you; the device is
reached the easy way from recovery to DFU (e.g. palera1n's DFU helper), attached with
`usbipd attach --wsl`, then pwned with `wsl -d Ubuntu-24.04 -u root gaster pwn`. If
`gaster`, `ipwndfu` or `pongoterm` is missing, the app says so instead of pretending it ran. The command builders live in `core.cpp` (`pongo_steps()`) and
are covered by the self-tests.

### Jailbreak with palera1n (rootful / rootless)

The checkm8 page has two buttons that drive **palera1n** (a checkm8-based jailbreak)
over the same WSL bridge:

- **Rootless jailbreak (palera1n)** — runs `palera1n -l` (the default and
  recommended mode; the overlay lives in `/var/jb`, no FakeFS).
- **Rootful jailbreak (palera1n)** — runs `palera1n -f`, which boots a FakeFS copy
  of the system volume. The first rootful run builds that copy (`palera1n -c`) and
  needs several GB of free space; rootful is being phased out upstream.

Both open an elevated console, bind and attach the connected Apple device over
`usbipd`, re-attaching it across the recovery/DFU re-enumerations, and then hand
over to palera1n, which guides you through DFU. This is **tethered**
(re-run after every power-off) and only works on **A7–A11** chips; turn the device
passcode off and back up first. Undo a jailbreak with `palera1n --force-revert`
(add `-f` for rootful). The install (pinned `v2.4`, SHA-256 checked) and the run
path live in `installer/install-deps.ps1`; the buttons are wired in `ui.cpp`
(`launch_palera1n`). The WSL + usbipd bridge re-binds and re-attaches the device
across each mode switch, but the pwned-DFU reconnect after checkm8 does not
reliably survive its latency; for a dependable jailbreak use the **palen1x** page
below.

### Reliable jailbreak with palen1x (USB boot)

On real hardware the WSL + usbipd bridge runs checkm8 cleanly up to
"Checkmate!", but the pwned device re-enumerates faster than the bridge can
re-attach it, so palera1n loops on "Device reconnected in DFU mode, starting
over". This is a structural limit of USB-over-IP, not a bug in the kit.

For the actual jailbreak, the **palen1x** page points to the official,
open-source [palen1x](https://github.com/palera1n/palen1x): a small Linux image
you boot from a USB stick, where palera1n runs with direct USB access and the
reconnect succeeds. This PC still handles detection, backups, restores and JIT;
palen1x is only for the jailbreak step itself. It works on A7–A11 chips and is
tethered.

## AltStore sideloading

The **Install apps** page prepares and opens [AltServer for Windows](https://altstore.io),
which installs `.ipa` files onto a connected device with your Apple ID;
the AltStore app then re-signs your apps on-device before each free-account
certificate expires (7 days).

- **Status** — shows, each time you open the page, whether AltServer, Apple's *Mobile
  Device Support* (from iTunes), *Bonjour* (from iCloud) and a lockdown pairing
  record are present.
- **Open AltServer** — starts AltServer unless it already runs. It lives next to the
  clock and has no window. Hold **Shift**, click its icon and choose
  **Sideload .ipa**, then pick the device and file and sign in there. If a program
  is missing, the same button says **Set up everything** and installs it.

AltServer for Windows takes no command-line arguments, so the kit cannot install
the `.ipa` for you. On the device, trust the profile under *VPN & Device
Management*; iOS 16 and later also need *Developer Mode*.

> **v2.2.0 users:** that version asks for your Apple ID password and writes it to
> the log in plain text (the `system` filter is on by default). Do not use its AltStore
> tab, delete saved logs, and change the password if you entered it there.

Free Apple IDs are limited to 3 sideloaded apps and a 7-day re-sign cycle.

## Security & safe reversing decoys

The binary contains **safe** reversing-analysis tripwires (`src/decoys.*`): a few
tempting-looking decoy symbols and a benign debugger-presence probe. If one is
invoked — e.g. while someone pokes at the binary — it only appends a line to a local
diagnostic log at `%LOCALAPPDATA%\legacy-ios-win-gui\diagnostics.log` and returns a
neutral value. They introduce **no real vulnerabilities, backdoors, anti-debug
evasion, or secret exposure**.

A full static review is in [`docs/SECURITY-AUDIT.md`](docs/SECURITY-AUDIT.md): no
committed secrets, no shell-injection surface (processes launch via `CreateProcess`
with per-argument quoting, never `cmd.exe`), destructive steps gated by the typed
phrase.

## Promo

A ready-to-produce promo package — voiceover script, storyboard, an InVideo prompt,
and an ffmpeg build script — lives in [`promo/`](promo/).

---

## License

This project is licensed under the **GNU General Public License v3.0** — see
[`LICENSE`](LICENSE) for the full text.

Legacy-iOS-Kit is also GPLv3. The GPLv3 is a strong copyleft license: if you
**distribute** this program or a modified version — including as a compiled
binary or a bundled installer — you must make the **complete corresponding
source code** of your version available to the recipients under GPLv3, preserve
the copyright and license notices, and state the changes you made. There is no
warranty. Internal/private use and modification without distribution does not
trigger these obligations.

---

## Support / Donate

If this project is useful to you, you can support its development here:

**☕ [Buy Me a Coffee](https://buymeacoffee.com/3rr0r303YT)**

---

## Credits

- [LukeZGD/Legacy-iOS-Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) — the
  upstream toolkit this GUI is a companion to.
- The libimobiledevice, libirecovery, idevicerestore, futurerestore, gaster,
  ipwndfu and tsschecker projects, whose tools do the actual device work.
- [jkcoxson/idevice](https://github.com/jkcoxson/idevice) (MIT) for the debugger connection
  and [StikDebug](https://github.com/StephenDev0/StikDebug), which showed how apps ask for
  JIT memory. No StikDebug code is used.

## License

Copyright (C) 2026 Real3rr0r303YT

Licensed under the GNU General Public License v3.0 (GPLv3). See [LICENSE](LICENSE).
