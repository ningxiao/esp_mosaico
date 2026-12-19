#!/usr/bin/env bash
# Install only the repository-local SDK. No physical device commands.
set -eo pipefail
cd "$(dirname "$0")/.."
tools="$PWD/.tools"
vibe="$tools/vibe"
idf="$tools/esp-idf"
app=projects/hello_mosaico
case "${1:-}" in
    ''|--verify|--doctor) ;;
    *) echo "Usage: bash scripts/setup-esp.sh [--doctor|--verify]" >&2; exit 2 ;;
esac

ensure_checkout() {
    local dir="$1" url="$2" commit="$3" current
    if [[ ! -d "$dir/.git" ]]; then
        if [[ -e "$dir" ]]; then
            echo "路径已被占用，保留现有目录 $dir" >&2
            return 1
        fi
        git init -q "$dir"
        git -C "$dir" remote add origin "$url"
    fi
    current=$(git -C "$dir" rev-parse --verify HEAD 2>/dev/null || true)
    if [[ -z "$current" ]]; then
        git -C "$dir" fetch --depth=1 origin "$commit"
        git -C "$dir" checkout -q --detach "$commit"
    elif [[ "$current" != "$commit" ]]; then
        echo "$dir 不是锁定的版本 $commit。已保留当前检出。" >&2
        return 1
    fi
}

install_local() {
    local item py
    for item in git python3.12 cmake ninja cc; do
        command -v "$item" >/dev/null || { echo "缺少 $item" >&2; return 1; }
    done
    py=$(python3.12 -c 'import os,sys;print(os.path.realpath(sys.executable))')
    mkdir -p "$tools"
    ensure_checkout "$vibe" https://github.com/esp-mosaico/esp-mosaico-vibe.git 9c647e224a7afd3c61de50a2c947eb2331ea1395
    git -C "$vibe" submodule update --init --depth 1 --jobs 4 submodule/esp-mosaico-utils submodule/esp-mosaico-bsp
    if [[ ! -e "$vibe/$app" ]]; then
        (cd "$vibe" && "$py" mosaico.py project init hello_mosaico)
    fi
    ensure_checkout "$idf" https://github.com/espressif/esp-idf.git 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe
    git -C "$idf" submodule update --init --recursive --depth 1 --jobs 6
    export IDF_PATH="$idf" IDF_TOOLS_PATH="$tools/espressif"
    unset IDF_PYTHON_ENV_PATH
    "$py" "$idf/tools/idf_tools.py" install --targets=esp32s31
    "$py" "$idf/tools/idf_tools.py" install-python-env
    "$py" -m venv "$tools/iris"
    "$tools/iris/bin/python" -m pip install -r \
        "$vibe/submodule/esp-mosaico-utils/ESP-Iris/components/esp_iris/tools/requirements.txt"
}

if [[ -z "${1:-}" ]]; then install_local; fi
. scripts/esp-env.sh
cd "$vibe"
for repo in "$vibe" "$idf"; do
    status=$(git -C "$repo" submodule status --recursive)
    if grep -q '^[-+U]' <<< "$status"; then
        echo "$repo 的子模块未锁定，请重新运行初始化脚本。" >&2
        exit 1
    fi
    git -C "$repo" rev-parse HEAD
done
"$ESP_IRIS_PYTHON" -c 'import aiohttp, cryptography, serial, zeroconf'
python submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py \
    --project "$app" doctor
if [[ "${1:-}" != --doctor ]]; then
    idf.py -C "$app" -D IDF_TARGET=esp32s31 reconfigure
    python mosaico.py project sim --project "$app" --headless --duration 3
fi

# Simulator-only user interaction, with no USB connection. The pinned product CLI
# uses scene-only mode for extra flags, so observations use its native bridge.
if [[ "${1:-}" == --verify ]]; then
    run=$(mktemp -d "$tools/hello-run-XXXXXX")
    cat > "$run/input.json" <<'JSON'
{
  "schema_version": 1,
  "steps": [
    {"action": "wait", "frames": 4},
    {"action": "screenshot", "file": "before.png"},
    {"action": "tap", "name": "say_hello", "callbacks": ["say_hello"]},
    {"action": "wait", "frames": 6},
    {"action": "screenshot", "file": "after.png"}
  ]
}
JSON
    resolve="$vibe/submodule/esp-mosaico-utils/mosaico-tools/tools/gsp-sim/fetch_gspc.py"
    cd "$app"
    gsp="$PWD/managed_components/espressif__esp-gsp"
    python "$gsp/tools/sim_bridge/run.py" --project "$PWD/components/app_hello/host" \
        --component-dir "$gsp" --build-dir "$PWD/build-sim" \
        --gspc "$(python "$resolve" --pinned)" --host "$(python "$resolve" --sim --pinned)" \
        --headless --input-mode api-exclusive --scenario "$run/input.json" --report-dir "$run/report"
    if cmp -s "$run/report/before.png" "$run/report/after.png"; then
        echo "点击前后画面没有变化" >&2
        exit 1
    fi
fi
