"""Read project-local values as data, never as shell code. Diagnostics never print values."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read_env(path, *, prefixes=None):
    if not path.exists():
        return {}
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 65536:
        raise ValueError("本地配置文件不可用")
    result = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.removeprefix("export ").partition("=")
        key, value = key.strip(), value.strip()
        if not sep or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", key):
            raise ValueError("本地配置格式错误")
        if prefixes and not key.startswith(prefixes):
            continue
        if key in result:
            raise ValueError("本地配置存在重复字段")
        if value[:1] in ("'", '"'):
            end = value.rfind(value[0])
            tail = value[end + 1 :].strip()
            if end < 1 or (tail and not tail.startswith("#")):
                raise ValueError("本地配置引号不匹配")
            value = value[1:end]
        else:
            value = re.split(r"\s+#", value, maxsplit=1)[0]
        result[key] = value
    return result


def valid_wifi(values):
    ssid = values.get("WIFI_SSID", "")
    password = values.get("WIFI_PASSWORD", "")
    return (
        1 <= len(ssid.encode()) <= 32
        and "\0" not in ssid
        and (password == "" or bool(re.fullmatch(r"[ -~]{8,63}|[A-Fa-f0-9]{64}", password)))
    )


def diagnose():
    path = ROOT / ".env"
    try:
        values = read_env(path)
    except (OSError, ValueError):
        raise SystemExit("无法解析 .env，请检查格式及权限。") from None
    if not values:
        print("未配置 .env，可使用离线模拟器")
        return
    if path.stat().st_mode & 0o077:
        raise SystemExit("建议将 .env 权限限定为当前用户可读写（chmod 600 .env）。")
    valid = True
    if values.get("WIFI_SSID") or values.get("WIFI_PASSWORD"):
        valid = valid_wifi(values)
        print("Wi-Fi 格式符合设备约定，未尝试连接" if valid else "Wi-Fi 格式无效")
    else:
        print("未配置本地 Wi-Fi")
    key = values.get("GLM_API_KEY", "")
    if key and not re.fullmatch("[!-~]{1,256}", key):
        print("智谱密钥格式无效")
        valid = False
    else:
        print("智谱密钥已配置" if key else "未配置智谱密钥")
    print("真实 API 可在界面中开启" if key and values.get("AI_LIVE") == "1" else "仅离线模式")
    if not valid:
        raise SystemExit(1)


if __name__ == "__main__":
    diagnose()
