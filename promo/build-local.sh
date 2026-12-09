#!/usr/bin/env bash
# Render promo.mp4 from the real screenshots. Requires ffmpeg.
# If ffmpeg is missing it prints the exact commands and exits WITHOUT producing
# any file — this package never ships a fabricated video.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
shots="$here/../assets/screenshots"
out="$here/promo.mp4"

if ! command -v ffmpeg >/dev/null 2>&1; then
  cat <<'EOF'
ffmpeg not found — nothing was rendered.

Install it, then re-run this script:

  # Windows (winget):
  winget install --id Gyan.FFmpeg -e
  # or Chocolatey:
  choco install ffmpeg
  # or download a static build from https://www.gyan.dev/ffmpeg/builds/

  bash promo/build-local.sh

The voiceover (promo/voiceover-script.md) can be recorded or synthesized
separately and muxed in with:
  ffmpeg -i promo/promo.mp4 -i voiceover.wav -c:v copy -c:a aac -shortest promo/promo-vo.mp4
EOF
  exit 2
fi

sec=15                    # seconds per screenshot -> ~45s total
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# Pick a font for the end-card text, if available.
font=""
for f in /c/Windows/Fonts/segoeui.ttf /c/Windows/Fonts/arial.ttf; do
  [ -f "$f" ] && font="$f" && break
done
cta="github.com/Real3rr0r303YT/legacy-ios-win-gui      buymeacoffee.com/3rr0r303YT"

i=0
for png in "$shots/01-restore-dfu.png" "$shots/02-stikdebug-jit.png" "$shots/03-tools-environment.png"; do
  i=$((i+1))
  vf="scale=1920:1080:force_original_aspect_ratio=decrease,pad=1920:1080:(ow-iw)/2:(oh-ih)/2:color=0x16181C,format=yuv420p,fade=t=in:st=0:d=0.5,fade=t=out:st=$((sec-1)):d=1"
  if [ "$i" -eq 3 ] && [ -n "$font" ]; then
    vf="$vf,drawtext=fontfile='$font':text='$cta':fontcolor=white:fontsize=34:x=(w-text_w)/2:y=h-90:box=1:boxcolor=0x0A84FF@0.85:boxborderw=16"
  fi
  ffmpeg -y -loop 1 -t "$sec" -i "$png" -vf "$vf" -r 30 -c:v libx264 -pix_fmt yuv420p "$tmp/clip$i.mp4" </dev/null
  echo "file '$tmp/clip$i.mp4'" >> "$tmp/list.txt"
done

ffmpeg -y -f concat -safe 0 -i "$tmp/list.txt" -c copy "$out" </dev/null
echo "rendered: $out"
