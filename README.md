# legacy-ios-win-gui

A native Windows desktop front-end for the device workflows orchestrated by
[LukeZGD/Legacy-iOS-Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) — restoring,
downgrading, exploiting (checkm8/limera1n) and jailbreaking legacy iOS/iPadOS
devices — plus a dedicated **AltStore sideloading** tab and a **StikDebug (JIT)**
preparation module for iOS 17.4+.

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

| Restore / DFU | checkm8 / pongoOS | AltStore | StikDebug (JIT) | Tools & Environment |
|---|---|---|---|---|
| ![Restore/DFU](assets/screenshots/01-restore-dfu.png) | ![checkm8/pongoOS](assets/screenshots/04-checkm8-pongoos.png) | ![AltStore](assets/screenshots/05-altstore-sideload.png) | ![StikDebug](assets/screenshots/02-stikdebug-jit.png) | ![Tools](assets/screenshots/03-tools-environment.png) |

Dark Apple/Hackintosh-inspired theme: segmented tabs, a live device badge, a command
preview before every step, and a filterable live log console.

---

## What this is — and what it is not

**It is:**

- A responsive Windows GUI with a clean separation of UI, backend, and worker
  threads, so a slow or hung device operation never freezes the window.
- Real USB device detection and live mode polling (Normal / Recovery / DFU /
  PwnDFU).
- Step-by-step workflow selection with **typed confirmation** before any
  destructive or irreversible action.
- A filterable, copyable, saveable **live log console** fed by real
  stdout/stderr streaming.
- A StikDebug/JIT preparation module for pairing-file generation, inspection and
  export.
- A dedicated **checkm8 / pongoOS / Project Sandcastle** tab for A7–A11 devices:
  pwned-DFU orchestration, raw pongoOS commands, a custom boot-image picker, and
  Project Sandcastle image booting.
- An **AltStore sideloading** tab that drives the real AltServer for Windows to
  install `.ipa` files with your Apple ID, with an honest prerequisite check and a
  password that is injected into AltServer at launch and **redacted from the log**.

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
| `gaster`, `ipwndfu` (checkm8/limera1n) | ⚠️ bridge | checkm8 needs low-level USB/DFU access; practically Linux-side (WSL2 + `usbipd-win`, or a Linux box). |

The **Tools & Environment** tab shows, live, which tools resolved on your machine
and whether each is native-Windows or needs a bridge. Nothing is faked: if a tool
is missing, the matching workflow step reports exactly that instead of pretending
to work.

**Bridging options for the non-native tools:**

- **MSYS2 / MinGW** — run the POSIX builds under an MSYS environment.
- **WSL2 + [`usbipd-win`](https://github.com/dorssel/usbipd-win)** — attach the
  USB device into a Linux distro and run the Linux binaries there. This is the
  most reliable route for checkm8/DFU work.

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
                         distilled from restore.sh, and StikDebug pairing inspect/
                         export (never reads private keys)
  ui.cpp                 Win32 GUI: one top-level window, segmented tabs, device
                         header, log console; marshals worker output via PostMessage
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

- **Device panel** — colour-coded mode badge (Disconnected / Normal / Recovery /
  DFU / PwnDFU) with model, iOS version, ECID, CPID and serial; auto-refresh
  toggle and manual refresh.
- **Workflows tab** — Inspect, Recovery mode, checkm8 PwnDFU, Save SHSH,
  Restore/downgrade (destructive), and User data backup/erase (destructive).
  Manual steps (e.g. entering DFU by button combination) show instructions and
  run nothing; tool steps build their argv and stream output live.
- **Typed confirmation** — destructive steps require typing the exact phrase
  `Yes, do as I say` and show the full command before running.
- **Live log console** — per-stream colouring (stdout/stderr/system), substring
  filter, stream toggles, autoscroll, copy and save.
- **AltStore tab** — `.ipa` sideloading via AltServer for Windows; see below.
- **StikDebug (JIT) tab** — see below.
- **Tools & Environment tab** — live presence/resolution table.

---

## StikDebug / JIT workflow notes

StikDebug enables JIT for sideloaded apps on **iOS/iPadOS 17.4+** by pairing with
the device and running an on-device tunnel (StikDebug + LocalDevVPN). The JIT
trigger happens on the device, not on the PC — so this module prepares the
pairing material and guides you, and deliberately does **not** fake a one-click
USB JIT trigger.

The tab lets you:

1. **Check prerequisites** — Apple Lockdown folder, `idevicepair`, `iproxy`, and
   the iOS 17.4+ requirement.
2. **List pairing records** from `%ProgramData%\Apple\Lockdown` (or any folder
   you browse to).
3. **Inspect** a record — shows UDID, HostID, SystemBUID and whether
   certificates/private keys are present. **Private keys are never read into the
   UI or logs** — only their presence is reported.
4. **Export** a record as a `.mobiledevicepairing` file to hand to StikDebug,
   with a clear warning that the file embeds your host's private key and should
   be treated as a credential.

It is kept cleanly separate from the restore/DFU workflows.

---

## Prerequisites

- **Windows 10 or 11.** The app is self-contained — no Python, no runtime DLLs.
- **Apple USB stack** — install *Apple Devices* (Microsoft Store) or iTunes so
  Windows can enumerate and pair with the device.
- **External device tools** — supply the native binaries yourself. Put them on
  `PATH`, or drop them into a `tools/` folder at the repo root (this folder is
  git-ignored). The GUI resolves bundled `tools/` first, then `PATH`:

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

---

## Install

**Easiest — download the installer.** Grab `legacy-ios-win-gui-setup.exe` from the
[Releases](https://github.com/Real3rr0r303YT/legacy-ios-win-gui/releases) page and
run it. It is a per-user install (no admin / UAC), adds a Start-menu shortcut, and
can be removed from *Apps & features*. The standalone `legacy-ios-win-gui.exe` is
attached too if you prefer no installer.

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

Current status: **45 / 45 passing** — USB/`irecovery` parsers, mode classification,
command building, the checkm8/pongoOS/Sandcastle command builders, the AltStore
sideload builder (incl. a check that the Apple ID password never enters the built
command), the pairing secret-filter, and the decoy tripwire.

---

## Troubleshooting

- **Device panel stays "Disconnected".** Install the Apple USB stack (Apple
  Devices / iTunes), use a data-capable cable and a rear USB port, and unlock
  the device. For Recovery/DFU, the device screen is expected to be black.
- **A workflow step says "tool not found".** The tool is not on `PATH` or in
  `tools/`. Check the Tools & Environment tab; if it is marked *bridge*, run it
  via MSYS2/MinGW or WSL2 instead.
- **checkm8/DFU won't work on Windows.** Low-level DFU access is unreliable on
  native Windows. Use WSL2 with `usbipd-win` to attach the device to Linux, or a
  Linux machine.
- **"Trust this computer" never appears.** Unlock the device first; try another
  cable/port; reinstall the Apple USB drivers.
- **StikDebug: no pairing records listed.** Pair once (`idevicepair pair`) after
  trusting the computer, then Rescan.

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

The **checkm8 / pongoOS** tab is for A7–A11 devices (iPhone 5s through iPhone X —
e.g. iPhone 6/6s and iPhone 7; on A9–A11 this is the iOS 15.x rootful-jailbreak
context). It keeps the exploit, the pongoOS shell and image booting in one place:

- **Enter pwned DFU (checkm8)** — runs `gaster pwn` (or `ipwndfu -p`) against a
  device already in DFU, to reach pwned DFU. Nothing fakes the exploit result.
- **Send pongoOS command** — passes a single command to the pongoOS client
  (`pongoterm`) and streams its real output.
- **Boot a custom image** — the button **"Click here and go to your file you want
  to boot"** opens a file picker; **Boot image** then boots the selected
  payload/boot image through pongoOS.
- **Project Sandcastle** — pick a Sandcastle (Linux/Android) image and **Boot
  Sandcastle** to boot it via pongoOS. Supported on a subset of A7–A11 devices;
  the tab makes no promise your specific device boots.

On Windows the exploit and pongoOS talk to the device over USB, which needs a
bridge: **WSL2 + usbipd-win**, or **MSYS2/MinGW**. If `gaster`, `ipwndfu` or
`pongoterm` is missing, the command preview says so with a bridge hint instead of
pretending it ran. The command builders live in `core.cpp` (`pongo_steps()`) and
are covered by the self-tests.

## AltStore sideloading

The **AltStore** tab drives [AltServer for Windows](https://altstore.io) to install
`.ipa` files onto a connected device with your Apple ID. AltServer installs the app;
the AltStore app then re-signs your apps on-device before each free-account
certificate expires (7 days).

- **Check prerequisites** — reports, honestly, whether AltServer, Apple's *Mobile
  Device Support* (from iTunes), *Bonjour* (from iCloud) and a lockdown pairing
  record are present, with setup guidance for whatever is missing.
- **Click here and choose the .ipa to sideload** — a file picker for the package
  (pick `AltStore.ipa` the first time so AltStore itself is installed).
- **Apple ID + password** — the password field is masked; it is **never saved,
  never part of the command builder, and redacted (`-p ****`) in the log**. It is
  injected into the AltServer child process only at launch. With two-factor auth
  on, use an app-specific password from appleid.apple.com.
- **Sideload .ipa** — runs the real `AltServer -u <udid> -a <appleid> <ipa>` and
  streams its output. If AltServer is missing, the log says so instead of faking a
  successful install.

Free Apple IDs are limited to 3 sideloaded apps and a 7-day re-sign cycle. The
command builder lives in `core.cpp` (`altstore_steps()`) and is covered by the
self-tests.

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
phrase, and pairing private keys never read.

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

## License

Copyright (C) 2026 Real3rr0r303YT

Licensed under the GNU General Public License v3.0 (GPLv3). See [LICENSE](LICENSE).
