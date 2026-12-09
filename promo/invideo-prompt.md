# InVideo — ready-to-paste prompt + connector status

## Connector status (verified this run)
- Authenticated: **yes** (user `adminoy`, workspace `free` plan)
- Credits remaining: **20**
- `generation_included`: **false** → generating media spends credits and is not
  covered by the plan.
- Decision: a full ~59 s render was **not** auto-started, to avoid spending the
  user's limited credits without approval. This prompt is prepared so the render
  can be kicked off deliberately.

## To generate (when you choose to spend credits)
Open the InVideo studio (or drive the connector) and paste the prompt below. Then
upload the five screenshots from `assets/screenshots/` when asked for footage, and
use `voiceover-script.md` as the VO track.

## Prompt
```
Create a 59-second product promo video, 1920x1080, for a native Windows desktop app
called "Legacy iOS Kit — Windows".

Style: Apple keynote meets jailbreak/Hackintosh. Dark charcoal background (#16181C),
Apple-blue accent (#0A84FF), clean Segoe UI / SF-style typography, slow smooth
cross-dissolves, subtle Ken Burns push on screenshots, minimal warm synth pad at
~70 BPM, calm confident male/neutral voiceover.

Structure (use the uploaded screenshots as the app footage):
1. Cold open on black: an Apple-blue ring draws in, then wordmark "Legacy iOS Kit —
   Windows" with subtitle "Restore. DFU. SHSH. Jailbreak."
2. Reveal screenshot 01 (Restore/DFU). Lower third: "Native C++ · no Python · no
   runtime".
3. Highlight the device badge; chips: Normal 05AC, Recovery 1281, DFU 1227/1222,
   PwnDFU. Caption: "Automatic USB mode detection".
4. Push in on the workflow list + command preview; overlay the typed phrase
   "Yes, do as I say". Caption: "Every command shown before it runs".
5. Reveal screenshot 04 (checkm8/pongoOS). Pan the checkm8 buttons and the
   boot-image picker; click "Click here and go to your file you want to boot".
   Caption: "checkm8 · pongoOS · Project Sandcastle — A7–A11".
6. Reveal screenshot 05 (AltStore). Pan the prerequisite check, the .ipa picker and
   the masked password field; click "Sideload .ipa". Caption: "AltStore sideloading ·
   password redacted from the log".
7. Reveal screenshot 02 (StikDebug/JIT). Caption: "StikDebug / JIT · private keys
   never read".
8. Reveal screenshot 03 (Tools). Caption: "No fake success — honest tool status".
9. End card on dark canvas: "github.com/Real3rr0r303YT/legacy-ios-win-gui" and
   "buymeacoffee.com/3rr0r303YT".

Voiceover: use the provided script. Burn in the on-screen captions. Export MP4 (H.264).
```

## No fabrication
No `promo.mp4` is committed by this package. The video exists only after InVideo
renders it, or after `build-local.sh` runs with ffmpeg present.
