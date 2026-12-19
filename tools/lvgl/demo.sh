#!/usr/bin/env bash
# Local verification reels using simulated touch input.
set -euo pipefail
cd "$(dirname "$0")/../.."
bash tools/lvgl/check.sh
record_ui() {
    local player=".tools/lvgl-build/$1" mode="$2" out="artifacts/lvgl/$3.mp4"
    local fade="$4" quiet="$5" rate="${6:-18}"
    "$player" "--$mode" | ffmpeg -v error -nostdin -y \
        -f rawvideo -framerate "$rate" -pixel_format rgb565le -video_size 480x480 -i pipe:0 \
        -f s16le -ar 24000 -ac 1 -i <("$player" "--$mode-audio") \
        -map 0:v:0 -map 1:a:0 \
        -vf "scale=out_color_matrix=bt709,format=yuv420p,fade=t=out:st=$fade:d=0.74" \
        -af "volume=0.45,afade=t=in:st=0:d=0.12,afade=t=out:st=$quiet:d=1.5" \
        -c:v libx264 -crf 17 -preset medium -colorspace bt709 -color_primaries bt709 -color_trc bt709 \
        -c:a aac -b:a 80k -movflags +faststart "$out"
    ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,r_frame_rate,sample_rate,duration \
        -of compact "$out"
    printf 'Local LVGL demo in %s\n' "$out"
}
.tools/lvgl-build/preview --flight | ffmpeg -v error -nostdin -y \
    -f rawvideo -framerate 30 -pixel_format rgb565le -video_size 480x480 -i pipe:0 \
    -an -vf 'scale=out_color_matrix=bt709,format=yuv420p' \
    -c:v libx264 -qp 16 -g 240 -bf 0 -sc_threshold 0 -preset medium \
    -colorspace bt709 -color_primaries bt709 -color_trc bt709 -movflags +faststart \
    artifacts/lvgl/flight.mp4
ffmpeg -v error -nostdin -y -f rawvideo -pixel_format rgb565le -video_size 480x480 \
    -i .tools/lvgl-build/flight.raw -frames:v 1 artifacts/lvgl/flight.png
ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,r_frame_rate,duration \
    -of compact artifacts/lvgl/flight.mp4
# Start the small looping preview mid-flight. Keep the original RGB565 frames
# for quantization so video compression does not make the static town shimmer.
.tools/lvgl-build/preview --flight | ffmpeg -v error -nostdin -y \
    -f rawvideo -framerate 30 -pixel_format rgb565le -video_size 480x480 -i pipe:0 \
    -filter_complex 'select=between(n\,120\,359),setpts=PTS-STARTPTS,split[frames][sample];[sample]palettegen[colors];[frames][colors]paletteuse=dither=none' \
    -loop 0 artifacts/lvgl/flight.gif
.tools/lvgl-build/preview --swipe | ffmpeg -v error -nostdin -y \
    -f rawvideo -framerate 30 -pixel_format rgb565le -video_size 480x480 -i pipe:0 \
    -an -vf 'scale=out_color_matrix=bt709,format=yuv420p' \
    -c:v libx264 -crf 16 -preset medium -colorspace bt709 -color_primaries bt709 \
    -color_trc bt709 -movflags +faststart artifacts/lvgl/swipe.mp4
ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,r_frame_rate,duration \
    -of compact artifacts/lvgl/swipe.mp4
record_ui preview jiangnan jiangnan 23.2 22.5 30
ffmpeg -v error -nostdin -y -f rawvideo -pixel_format rgb565le -video_size 480x480 \
    -i .tools/lvgl-build/jiangnan-full.raw -frames:v 1 artifacts/lvgl/jiangnan-full.png
record_ui preview demo theatre 30.2 29.5
# Exactly the first 186 frames at 18 fps, including the final bell release.
.tools/lvgl-build/preview --opening-audio | ffmpeg -v error -nostdin -y \
    -f s16le -ar 24000 -ac 1 -i pipe:0 \
    -c:a pcm_s16le artifacts/lvgl/opening.wav
record_ui preview walk walk 12.2 11.5
