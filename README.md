# legacy-ios-win-gui

A native Windows desktop front-end for the device workflows orchestrated by
[LukeZGD/Legacy-iOS-Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) — restoring,
downgrading, exploiting (checkm8/limera1n) and jailbreaking legacy iOS/iPadOS
devices — plus a dedicated **StikDebug (JIT)** preparation module for iOS 17.4+.

Legacy-iOS-Kit itself is a single large Bash script (`restore.sh`) that runs on
**Linux and macOS only**. This project does **not** fork or re-implement that
script. It is a clean Windows GUI that drives the same family of command-line
tools (libimobiledevice, libirecovery, idevicerestore, gaster, ipwndfu,
tsschecker, …) from a responsive, non-blocking interface, and is honest about
which of those tools can run natively on Windows and which still need a bridge.

The GUI is pure Python standard library (tkinter). There are no pip
dependencies.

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

Two layers that never share Tk state:

```
legacy_ios_win_gui/
  app.py                 main window; the single after() pump that marshals
                         backend queues onto the Tk main loop
  backend/               no tkinter imports anywhere in here
    process.py           ProcessRunner: streams stdout/stderr to a queue on
                         worker threads; cancellable; run_capture() for probes
    tools.py             ToolRegistry: resolve tools from bundled dir / PATH,
                         classify native-Windows vs. bridge
    device.py            DevicePoller + pure parsers (USB PIDs, irecovery -q)
    workflows.py         Workflow/Step model distilled from restore.sh
    stikdebug.py         prerequisites, pairing-record inspect/export (no key leak)
  ui/                    tkinter widgets; drain queues, never block
    devicepanel.py       coloured mode badge + identifiers
    logconsole.py        filter / copy / save live console
    workflowtab.py       workflow runner + typed destructive confirmation
    stikdebugtab.py      StikDebug/JIT preparation tab
    toolstab.py          live tool-presence table
tests/                   assert-based unit tests (stdlib unittest)
```

- **Non-blocking by construction.** Every external command runs in
  `ProcessRunner` on its own threads; the UI only ever reads a `queue.Queue`
  from a ~120 ms `after()` pump. Device polling runs on a separate thread and
  posts snapshots to its own queue.
- **Modular backend adapters.** Adding a tool/workflow is a data change in
  `tools.py` / `workflows.py`; the UI needs no edits.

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

- **Windows 10 or 11.**
- **Python 3.9+** from [python.org](https://www.python.org/) (the official
  installer includes tkinter). No pip packages are required.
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

---

## Setup & run

```powershell
git clone https://github.com/Real3rr0r303YT/legacy-ios-win-gui.git
cd legacy-ios-win-gui
python -m legacy_ios_win_gui
```

or:

```powershell
python run.py
```

Run the tests:

```powershell
python -m unittest discover -s tests
```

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
