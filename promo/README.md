# Promo package — Legacy iOS Kit (Windows)

Everything needed to produce a ~45-second promo for the native C++ app. Nothing
here is a pre-rendered video: the final clip is built either by InVideo or by the
local `build-local.sh` script, both gated on a real renderer being available.

## Contents
| File | Purpose |
|------|---------|
| `voiceover-script.md` | Word-for-word narration (~45 s), timed per scene. |
| `storyboard.md` | Scene-by-scene shot list: visuals, on-screen text, timing, which screenshot. |
| `invideo-prompt.md` | A single ready-to-paste prompt for the InVideo connector/studio, plus exact connector status. |
| `build-local.sh` | Renders `promo.mp4` from the real screenshots with ffmpeg; if ffmpeg is missing it prints the exact install + run commands and exits (no fake output). |

## Assets used
The five real screenshots in `../assets/screenshots/`:
- `01-restore-dfu.png` — Restore / DFU workflows + live log console
- `04-checkm8-pongoos.png` — checkm8 / pongoOS / Project Sandcastle tab
- `05-altstore-sideload.png` — AltStore `.ipa` sideloading tab
- `02-stikdebug-jit.png` — StikDebug (JIT) prerequisites + pairing inspection
- `03-tools-environment.png` — honest tool/environment status

A rendered vertical cut for TikTok (`legacy-ios-promo-tiktok.mp4`, 1080×1920, ~27 s,
built locally with ffmpeg from these screenshots) is included in this folder.

## Connector status (checked this run)
InVideo connector is authenticated (user `adminoy`, workspace free plan) but
**limited**: 20 credits remaining and `generation_included = false`, so media
generation would consume the user's credits and cannot cover a full render.
Per the task's fallback, the package is prepared here rather than auto-spending
credits. To generate anyway, see `invideo-prompt.md`.

## Call to action
All scenes end on the support link: **https://buymeacoffee.com/3rr0r303YT**
