#!/bin/bash
# Finder starts in the user's home directory. Always use this checkout and
# the pinned Iris interpreter, with the same checks as make session-key.
umask 077
unset CDPATH PYTHONHOME PYTHONPATH GLM_API_KEY WIFI_SSID WIFI_PASSWORD
status=1
if (( $# )); then
    printf '%s\n' '请直接双击「导入智谱」。此入口不接收参数，请勿粘贴密钥。' >&2
elif ! cd -- "$(/usr/bin/dirname "$0")" || [[ ! -x .tools/iris/bin/python || ! -f scripts/session_run.py ]]; then
    printf '%s\n' '找不到项目的调试工具。请在已完成环境配置的工程目录中双击「导入智谱」。' >&2
else
    printf '%s\n' '正在通过 USB 核对已安装的版本并加密导入本次会话，请保持连接。此处无需输入密钥或 PIN。'
    .tools/iris/bin/python scripts/session_run.py --import-key </dev/null
    status=$?
fi
if [[ -t 0 ]]; then
    printf '\n按回车键结束。'
    IFS= read -rs
    printf '\n'
fi
exit "$status"
