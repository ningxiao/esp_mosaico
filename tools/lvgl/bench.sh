#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
if [[ $# == 0 || ${1:-} == --flight ]]; then cd "$root"; fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/mosaico-bench.XXXXXXXX")
trap 'rm -f "$tmp/bench" "$tmp/esp_err.h" "$tmp/static.o"; rmdir "$tmp"' EXIT
app="$root/projects/christmas_ai"
if [[ ${1:-} == --flight ]]; then
    if [[ $# != 1 ]]; then echo 'Usage: bench.sh --flight' >&2; exit 2; fi
    # Same source, compiler and optimization. Only the flying layer differs.
    flags=(-O3 -std=c11 -I"$app/core")
    "${CC:-cc}" "${flags[@]}" -DJIANGNAN_NO_FLIGHT -Djiangnan_render=jiangnan_static_scene \
        -c "$app/core/jiangnan.c" -o "$tmp/static.o"
    "${CC:-cc}" "${flags[@]}" -DBENCH_FLIGHT "$root/tools/lvgl/bench.c" \
        "$app/core/jiangnan.c" "$app/core/theater.c" "$tmp/static.o" -o "$tmp/bench"
    "$tmp/bench"
    exit
fi
# ports.h supplies esp_err_t itself, as in the full LVGL host build.
: > "$tmp/esp_err.h"
read -r -a turbo <<< "$(pkg-config --cflags --libs libturbojpeg)"
"${CC:-cc}" -O3 -std=c11 -I"$tmp" -I"$app/main" -I"$app/core" -I"$root/sdk/ms_direct/include" \
    "$root/tools/lvgl/bench.c" "$app/core/jiangnan.c" "$app/core/theater.c" "${turbo[@]}" -o "$tmp/bench"
"$tmp/bench" "$@"
