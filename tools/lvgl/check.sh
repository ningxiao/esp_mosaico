#!/usr/bin/env bash
# Run the ESP LVGL UI on the host. No device access, network calls or credentials.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=.tools/lvgl-build
out=artifacts/lvgl
mkdir -p "$work" "$out"
if [[ ! -f artifacts/media/snow.bin || ! -f artifacts/media/jiangnan.rgb565 ]]; then
    echo "Generate the local media and firmware first with make bundle." >&2
    exit 1
fi
cmake -S tools/lvgl -B "$work" -G Ninja -DCMAKE_BUILD_TYPE=Release >"$work/configure.log"
if ! cmake --build "$work" --target preview preview-standard preview-session preview-daily preview-river-probe --parallel "${LVGL_JOBS:-4}" >"$work/build.log" 2>&1; then
    tail -n 30 "$work/build.log" >&2
    exit 1
fi
"$work/preview"
"$work/preview-standard"
"$work/preview-session"
"$work/preview-daily"
"$work/preview-river-probe"
"$work/preview" --compact
"$work/preview" --controls
for name in arrival cabin cooled lights motifs player settings weather letter offline outside fireworks \
            jiangnan ui-cabin ui-jiangnan \
            countdown-wait countdown-christmas performance session-empty session-ready \
            countdown-fixed wish-sky wish-dark wish-lit story daily-empty daily-saved daily-error daily-temporary daily-pin daily-locked; do
    ffmpeg -v error -nostdin -y -f rawvideo -pixel_format rgb565le -video_size 480x480 \
        -i "$work/$name.raw" -frames:v 1 "$out/$name.png"
done
printf '31 LVGL screenshots including daily settings and error states in %s/\n' "$out"
