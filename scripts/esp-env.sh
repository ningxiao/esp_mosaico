#!/usr/bin/env bash
# Source in bash or zsh. Do not load application credentials in an SDK shell.
if [ -n "${ZSH_VERSION:-}" ]; then
    _ms_source=${(%):-%x}
else
    _ms_source=${BASH_SOURCE[0]}
fi
_ms_tools="$(cd "$(dirname "$_ms_source")/.." && pwd -P)/.tools"
export IDF_PATH="$_ms_tools/esp-idf"
export IDF_TOOLS_PATH="$_ms_tools/espressif"
export MOSAICO_VIBE="$_ms_tools/vibe"
export ESP_IRIS_PYTHON="$_ms_tools/iris/bin/python"
export XDG_CACHE_HOME="$_ms_tools/cache"
export GSP_TOOLS_CACHE_DIR="$XDG_CACHE_HOME/gsp"
export IDF_COMPONENT_CACHE_PATH="$XDG_CACHE_HOME/components"

_ms_activate() {
    local interpreter
    if [ "$(git -C "$IDF_PATH" rev-parse HEAD)" != "7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe" ] ||
       [ "$(git -C "$MOSAICO_VIBE" rev-parse HEAD)" != "9c647e224a7afd3c61de50a2c947eb2331ea1395" ] ||
       [ ! -x "$ESP_IRIS_PYTHON" ]; then
        echo "ESP 工具链未就绪，请运行 bash scripts/setup-esp.sh" >&2
        return 1
    fi
    # uv's python3.12 may itself be a symlink. Resolve it before venv discovery.
    interpreter="$(python3.12 -c 'import os,sys;print(os.path.realpath(sys.executable))')" || return 1
    export PATH="$(dirname "$interpreter"):$PATH"
    unset IDF_PYTHON_ENV_PATH
    . "$IDF_PATH/export.sh" || return 1
    [ -n "${IDF_PYTHON_ENV_PATH:-}" ] && [ -x "$IDF_PYTHON_ENV_PATH/bin/python" ] &&
        command -v idf.py >/dev/null && command -v riscv32-esp-elf-gcc >/dev/null
}
_ms_activate || return 1
unset _ms_tools _ms_source
unset -f _ms_activate
