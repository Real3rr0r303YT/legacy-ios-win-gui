# Security audit — AgentShield / ECC-style review

Scope: static review of the native C++ sources, build configuration, the safe
reversing decoys, and repository hygiene. No `ecc-agentshield`/ECC binary was
installed on the build machine, so the ECC checks were performed manually with the
same checklist (secrets, permissions, hooks, MCP/config, injected traces, unsafe
primitives). Date: 2026-12-09. Re-run for the v2.2.0 AltStore sideloading module
(previous pass covered the v2.1.0 checkm8 / pongoOS / Project Sandcastle module).

## Result: PASS — no vulnerabilities, backdoors, or unsafe behaviour introduced.

| Check | Finding |
|-------|---------|
| Committed secrets (keys, tokens, passwords, emails) | **None.** The only `secret`/`PrivateKey` matches are the `is_secret_key()` filter that *prevents* reading pairing private keys. |
| Hooks / MCP / agent-config / `.env` / settings in repo | **None.** Only the standard local `.git/hooks` (not tracked). |
| Reversing decoys (`src/decoys.*`) | **Harmless.** No sockets, no `connect`/`InternetOpen`/`URLDownload`, no `CreateProcess`/`WinExec`/`ShellExecute`/`system()`. They append one line to a local diagnostic log and return a neutral value. |
| Anti-debug behaviour | `analysis_tripwire_scan()` only *records* a local note if a debugger is present. No evasion, no termination, no behaviour change. |
| External process execution | `ProcessRunner`/`run_capture` call `CreateProcessA` directly with per-argument MS-rules quoting (`build_command_line`) — **no `cmd.exe` shell**, so no shell-injection surface. Commands are shown before they run; child windows suppressed (`CREATE_NO_WINDOW`). |
| checkm8 / pongoOS / Sandcastle tab (v2.1.0) | Same model: `pongo_steps()` builds argv for `gaster`/`ipwndfu`/`pongoterm` and runs them through the quoted `CreateProcess` path. User-supplied pongoOS commands and picked file paths are passed as **separate argv elements**, never concatenated into a shell line. Missing tools report a bridge hint instead of faking success; no exploit/boot result is fabricated. |
| AltStore sideloading tab (v2.2.0) | `altstore_steps()` builds argv for `AltServer` (UDID / Apple ID / `.ipa` as **separate argv elements**, no shell line) and streams its real output; a missing AltServer is reported, never a faked install. The **Apple ID password is never in `build_command`, never logged, and never persisted**: the UI inserts `-p <password>` into the child argv only at `CreateProcess` time and shows it as `-p ****` in the log. A self-test asserts the built command contains no `-p`. The password field uses `ES_PASSWORD` (masked on screen). |
| Destructive actions | Gated behind a typed confirmation phrase (`Yes, do as I say`) plus a command preview. |
| Pairing records (StikDebug/JIT) | Inspected without decoding any private-key field (`is_secret_key` skips their values); export is a plain file copy. Private keys are never read or logged. |
| Privilege level | `asInvoker` manifest — no elevation requested. |
| Runtime dependencies | Statically linked; imports only system DLLs (kernel32, user32, gdi32, comctl32, comdlg32, shell32, ole32, setupapi, dwmapi, msvcrt). |
| Assistant / AI traces | **None** across sources, docs, resources, and build files. |

## Trust model / caveats (by design, not defects)
- The app launches external device tools the user places in `tools/` or on `PATH`
  (irecovery, idevicerestore, gaster, …). It trusts those binaries — the same trust
  model as the upstream Legacy-iOS-Kit CLI. Obtain tools from trusted sources.
- The decoy diagnostic log lives at
  `%LOCALAPPDATA%\legacy-ios-win-gui\diagnostics.log` and contains no sensitive data.
- Self-tests: 45/45 passing (`lik-selftest.exe`), including the pairing secret-filter,
  the checkm8/pongoOS/Sandcastle command builders, the AltStore sideload builder
  (with the no-password-in-command assertion), and the decoy tripwire checks.
