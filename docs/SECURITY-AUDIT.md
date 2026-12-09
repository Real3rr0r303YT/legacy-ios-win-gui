# Security audit — AgentShield / ECC-style review

Scope: static review of the native C++ sources, build configuration, the safe
reversing decoys, and repository hygiene. No `ecc-agentshield`/ECC binary was
installed on the build machine, so the ECC checks were performed manually with the
same checklist (secrets, permissions, hooks, MCP/config, injected traces, unsafe
primitives). Date: 2026-12-09.

## Result: PASS — no vulnerabilities, backdoors, or unsafe behaviour introduced.

| Check | Finding |
|-------|---------|
| Committed secrets (keys, tokens, passwords, emails) | **None.** The only `secret`/`PrivateKey` matches are the `is_secret_key()` filter that *prevents* reading pairing private keys. |
| Hooks / MCP / agent-config / `.env` / settings in repo | **None.** Only the standard local `.git/hooks` (not tracked). |
| Reversing decoys (`src/decoys.*`) | **Harmless.** No sockets, no `connect`/`InternetOpen`/`URLDownload`, no `CreateProcess`/`WinExec`/`ShellExecute`/`system()`. They append one line to a local diagnostic log and return a neutral value. |
| Anti-debug behaviour | `analysis_tripwire_scan()` only *records* a local note if a debugger is present. No evasion, no termination, no behaviour change. |
| External process execution | `ProcessRunner`/`run_capture` call `CreateProcessA` directly with per-argument MS-rules quoting (`build_command_line`) — **no `cmd.exe` shell**, so no shell-injection surface. Commands are shown before they run; child windows suppressed (`CREATE_NO_WINDOW`). |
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
- Self-tests: 27/27 passing (`lik-selftest.exe`), including the pairing secret-filter
  and the decoy tripwire checks.
