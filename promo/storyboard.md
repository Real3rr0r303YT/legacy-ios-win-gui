# Storyboard — scene by scene

Format: 1920×1080, 30 fps, ~59 s. Dark background `#16181C` (the app's own canvas),
Apple-blue accent `#0A84FF`, Segoe UI / SF-style type. Soft, slow motion — no hard
cuts, gentle cross-dissolves (300 ms) and a slight Ken Burns push on screenshots.

---

### Scene 1 — Cold open (0:00–0:05)
- **Visual:** Black. A single Apple-blue ring draws on (the app icon motif), then the
  wordmark fades in: **Legacy iOS Kit — Windows**.
- **On-screen text:** "Restore. DFU. SHSH. Jailbreak."
- **Audio:** VO line 1. Low ambient pad.

### Scene 2 — "Native, no runtime" (0:05–0:12)
- **Visual:** Cross-dissolve to `01-restore-dfu.png`, slow push-in on the title bar
  and segmented tabs.
- **On-screen text (lower third):** "Native C++ · no Python · no runtime"
- **Audio:** VO line 2.

### Scene 3 — Live device detection (0:12–0:20)
- **Visual:** Hold on `01-restore-dfu.png`; animate a highlight pulse on the device
  badge (top-right). Quick callout chips slide in: `Normal 05AC` · `Recovery 1281`
  · `DFU 1227/1222` · `PwnDFU`.
- **On-screen text:** "Automatic USB mode detection"
- **Audio:** VO line 3.

### Scene 4 — Workflows + safety (0:20–0:29)
- **Visual:** Push-in on the workflow list and the step/command-preview panel.
  Animate a typed-confirmation overlay reading `Yes, do as I say`.
- **On-screen text:** "Every command shown before it runs · typed confirm for erase"
- **Audio:** VO line 4.

### Scene 5 — checkm8 / pongoOS / Sandcastle (0:29–0:37)
- **Visual:** Cross-dissolve to `04-checkm8-pongoos.png`. Slow pan down the tab:
  the compatibility note → the checkm8 buttons → the boot-image picker. Animate a
  cursor clicking **"Click here and go to your file you want to boot"**.
- **On-screen text:** "checkm8 · pongoOS · Project Sandcastle — A7–A11"
- **Audio:** VO line 5.

### Scene 6 — AltStore sideloading (0:37–0:44)
- **Visual:** Cross-dissolve to `05-altstore-sideload.png`. Pan from the prerequisite
  check (AltServer / AMDS / Bonjour) down to the `.ipa` picker and the masked
  password field. Animate a cursor on **"Sideload .ipa"**.
- **On-screen text:** "AltStore sideloading · password redacted from the log"
- **Audio:** VO line 6.

### Scene 7 — StikDebug / JIT (0:44–0:51)
- **Visual:** Cross-dissolve to `02-stikdebug-jit.png`. Slow pan from the prereq
  panel to the pairing panel.
- **On-screen text:** "StikDebug / JIT · pairing inspected, private keys never read"
- **Audio:** VO line 7.

### Scene 8 — Honest status (0:51–0:56)
- **Visual:** Cross-dissolve to `03-tools-environment.png`. Highlight the
  `[missing]` / `(native)` / `(needs bridge)` lines.
- **On-screen text:** "No fake success — honest tool status"
- **Audio:** VO line 8.

### Scene 9 — CTA (0:56–0:59)
- **Visual:** Return to dark canvas, wordmark centered, GitHub + coffee links.
- **On-screen text:**
  - `github.com/Real3rr0r303YT/legacy-ios-win-gui`
  - **buymeacoffee.com/3rr0r303YT**
- **Audio:** VO line 9. Pad resolves.

---

### Music
Minimal, warm synth pad at ~70 BPM; one soft "ping" on each tab transition. Keep it
under the VO (-18 LUFS bed).

### Captions
Burn in the on-screen text above; also ship an `.srt` from `voiceover-script.md` for
silent autoplay on social.
