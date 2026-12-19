# Security audit — AgentShield / ECC-style review

Scope: static review of the native C++ sources, build configuration, the safe
reversing decoys, and repository hygiene. No `ecc-agentshield`/ECC binary was
installed on the build machine, so the ECC checks were performed manually with the
same checklist (secrets, permissions, hooks, MCP/config, injected traces, unsafe
primitives). Date: 2026-12-09. Re-run for the v2.2.0 AltStore sideloading module
(previous pass covered the v2.1.0 checkm8 / pongoOS / Project Sandcastle module).

## Result: one vulnerability found in v2.2.0 (AltStore tab, see below), now fixed.

| Check | Finding |
|-------|---------|
| Committed secrets (keys, tokens, passwords, emails) | **None.** Pairing files are only listed by name, never opened. |
| Hooks / MCP / agent-config / `.env` / settings in repo | **None.** Only the standard local `.git/hooks` (not tracked). |
| Reversing decoys (`src/decoys.*`) | **Harmless.** No sockets, no `connect`/`InternetOpen`/`URLDownload`, no `CreateProcess`/`WinExec`/`ShellExecute`/`system()`. They append one line to a local diagnostic log and return a neutral value. |
| Anti-debug behaviour | `analysis_tripwire_scan()` only *records* a local note if a debugger is present. No evasion, no termination, no behaviour change. |
| External process execution | `ProcessRunner`/`run_capture` call `CreateProcessA` directly with per-argument MS-rules quoting (`build_command_line`) — **no `cmd.exe` shell**, so no shell-injection surface. Commands are shown before they run; child windows suppressed (`CREATE_NO_WINDOW`). |
| checkm8 / pongoOS / Sandcastle tab (v2.1.0) | Same model: `pongo_steps()` builds argv for `gaster`/`ipwndfu`/`pongoterm` and runs them through the quoted `CreateProcess` path. User-supplied pongoOS commands and picked file paths are passed as **separate argv elements**, never concatenated into a shell line. Missing tools report a bridge hint instead of faking success; no exploit/boot result is fabricated. |
| AltStore sideloading tab | **Fixed after v2.2.0.** In v2.2.0 the tab passed the Apple ID password to AltServer as `-p <password>`, and `ProcessRunner::run` logged that raw command line, so the password appeared in the log (the `system` filter is on by default) and in anything copied or saved from it. It was also readable in the AltServer process command line. An earlier version of this audit wrongly called this safe. The tab now has no Apple ID or password field and only opens AltServer. |
| Destructive actions | Gated behind a typed confirmation phrase (`Yes, do as I say`) plus a command preview. |
| JIT page | Runs `idevice-tools` through the same quoted `CreateProcess` path; the bundle id comes from the list the device returned and is a separate argument. Sizes and addresses in the debugger dialogue come from the app the user chose and are only sent back to that same app. The pairing export was removed, so the kit no longer copies files with private keys. |
| Privilege level | The app has an `asInvoker` manifest. Only the setup script (`install-deps.ps1`, started by the installer or by "Set up everything") asks for admin rights, through the normal Windows prompt. It lies in the per-user install folder, so anything already running as that user could change it before it is elevated. |
| Setup downloads | Apple packages, AltServer and usbipd-win come through `winget`, the Apple driver through Windows Update. The device tools are checked against SHA-256 values pinned in the script, the developer image against git object ids (SHA-1) of a pinned commit; both are rejected on a mismatch. |
| Runtime dependencies | Statically linked; imports only system DLLs (kernel32, user32, gdi32, comctl32, comdlg32, shell32, ole32, setupapi, dwmapi, uxtheme, msvcrt). |
| Assistant / AI traces | **None** across sources, docs, resources, and build files. |

## Trust model / caveats (by design, not defects)
- The app launches external device tools the user places in `tools/` or on `PATH`
  (irecovery, idevicerestore, gaster, …). It trusts those binaries — the same trust
  model as the upstream Legacy-iOS-Kit CLI. Obtain tools from trusted sources.
- The decoy diagnostic log lives at
  `%LOCALAPPDATA%\legacy-ios-win-gui\diagnostics.log` and contains no sensitive data.
- Self-tests: 67/67 passing (`lik-selftest.exe`), including the checkm8/pongoOS command
  builders, the JIT debugger dialogue, the AltStore prerequisite check, and the decoy tripwire checks.
