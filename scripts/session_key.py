"""Send one GLM key to an empty debug session over a trusted local USB link.

The caller holds the official Iris client. Never pass a plaintext key to the
CLI, persist a challenge, retry an import, or echo subprocess diagnostics.
"""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys

if __package__:
    from .local_env import read_env
else:
    from local_env import read_env

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / ".tools"
PROJECT = TOOLS / "session/projects/christmas_ai"
PYTHON = TOOLS / "iris/bin/python"
PROTOCOL = b"MS-GLM-USB-1"
SERVICE = "0x4d53"


class Refused(Exception):
    """Only fixed, non-sensitive messages may be displayed."""


def iris(board, command, *args):
    env = os.environ.copy()
    for key in ("GLM_API_KEY", "WIFI_PASSWORD", "WIFI_SSID"):
        env.pop(key, None)
    env["ESP_IRIS_PYTHON"] = str(PYTHON)
    env["MOSAICO_VIBE"] = str(TOOLS / "vibe")
    result = subprocess.run(
        [str(PYTHON), "mosaico.py", "iris", command, *args, "--project", str(PROJECT),
         "--device-id", board, "--json"],
        cwd=TOOLS / "vibe", env=env, timeout=25, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
    )
    if result.returncode:
        raise Refused("官方 Iris 调用失败，请检查调试会话、主机连接和固件。")
    reply = json.loads(result.stdout)
    if reply["ok"] is not True or reply["command"] != command or reply["device_id"] != board:
        raise Refused("官方 Iris 响应与指定主机不匹配。")
    return reply


def identity(board, digest):
    reply = iris(board, "device-status", "--inventory")
    d = reply["device"]
    if not (d["device_id"] == board and d["stale"] is False
            and d["state"] == "idle" and d["busy_reasons"] == []
            and d["transport"] == 1 and d["endpoint"].startswith("usb:")
            and d["firmware_mode"] == "normal" and d["project_name"] == "christmas_ai"
            and d["firmware_sha256"] == digest and d["lifecycle_state"] == 2
            and d["crash_count"] == 0 and d["crash_recovery_pending"] is False
            and d["crash_loop_triggered"] is False
            and str(reply["boot_id"]) == d["boot_id_text"] == str(d["boot_id"])
            and 0 < d["boot_id"] < 2**64 and 0 < d["session_id"] < 2**32):
        raise Refused("需要空闲、健康且与本地固件一致的 USB 主机。")
    return PROTOCOL + bytes.fromhex(board) + struct.pack("<QI", d["boot_id"], d["session_id"])


def rpc(board, method, packet=None):
    args = ["--payload-hex", packet.hex()] if packet is not None else []
    reply = iris(board, "rpc", SERVICE, str(method), "--deadline-ms", "8000", *args)
    data = reply["response"]
    operation = data["operation"]
    if (reply["status"] != "succeeded" or operation["status"] != "succeeded"
            or operation["device_id"] != board or data.get("idempotent_reuse")):
        raise Refused("调试请求未获有效确认。")
    result = base64.b64decode(data["payload_base64"], validate=True)
    if len(result) != data["response_bytes"]:
        raise Refused("调试响应长度异常。")
    return result


def read_key():
    path = ROOT / ".env"
    info = path.lstat()
    if (not stat.S_ISREG(info.st_mode) or stat.S_IMODE(info.st_mode) != 0o600
            or info.st_uid != os.getuid()):
        raise Refused("请确认本机 .env 归当前用户所有，且权限为 600。")
    value = read_env(path, prefixes=("GLM_API_KEY",)).get("GLM_API_KEY", "")
    if not re.fullmatch(r"[!-~]{1,256}", value):
        raise Refused("本地智谱密钥缺失或格式无效。")
    return value.encode("ascii")


def encrypt(hello, prefix):
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    from cryptography.hazmat.primitives.kdf.concatkdf import ConcatKDFHash

    if len(hello) != len(prefix) + 65 or not hello.startswith(prefix + b"\x04"):
        raise Refused("设备挑战与当前 USB 会话不匹配。")
    curve = ec.SECP256R1()
    peer = ec.EllipticCurvePublicKey.from_encoded_point(curve, hello[-65:])
    private = ec.generate_private_key(curve)
    public = private.public_key().public_bytes(
        serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
    context = hello + public
    kdf = ConcatKDFHash(algorithm=hashes.SHA256(), length=32, otherinfo=context)
    key = kdf.derive(private.exchange(ec.ECDH(), peer))
    nonce = os.urandom(12)
    return public + nonce + AESGCM(key).encrypt(nonce, read_key(), context)


def run(board, importing):
    if not re.fullmatch("[0-9a-f]{32}", board):
        raise Refused("请提供完整的 32 位十六进制设备标识。")
    elf = PROJECT / "build/christmas_ai.elf"
    digest = hashlib.sha256(elf.read_bytes()).hexdigest()
    prefix = identity(board, digest)
    state = rpc(board, 3)
    if state not in (b"0", b"1"):
        raise Refused("无法确认会话状态。")
    if not importing:
        return "当前会话已设置密钥。" if state == b"1" else "当前会话尚未设置密钥。个人版锁定时也显示此状态。"
    if state == b"1":
        raise Refused("已有会话密钥。若需替换，请先在设备上清除。")
    packet = encrypt(rpc(board, 1), prefix)
    if identity(board, digest) != prefix:
        raise Refused("连接或启动标识已变化，已取消导入。")
    try:
        if (rpc(board, 2, packet) != b"OK" or identity(board, digest) != prefix
                or rpc(board, 3) != b"1"):
            raise Refused()
    except Exception:
        raise Refused("导入结果未确认，未重试。请用 --status 单独查询。") from None
    if PROJECT == TOOLS / "daily/projects/christmas_ai":
        return ("已加密导入本次会话，尚未保存。如需保存，请在主机上点「设置 → 设置口令并保存」，"
                "两次输入相同的四位数字 PIN 并点「保存」。重启后请在「解锁智谱」中解锁。"
                "PIN 只在主机上输入。智谱鉴权需在设备上首次使用时验证。")
    return "已加密导入本次会话，重启即清除。智谱鉴权需在设备上首次使用时验证。"


def main(argv=None):
    parser = argparse.ArgumentParser(description="个人自用版和调试版的 USB 会话密钥管理", allow_abbrev=False)
    parser.add_argument("--device-id", required=True)
    actions = parser.add_mutually_exclusive_group(required=True)
    actions.add_argument("--status", action="store_true", help="只查询当前会话是否有可用密钥")
    actions.add_argument("--import-key", action="store_true", help="从本地配置加密导入空会话")
    args = parser.parse_args(argv)
    try:
        print(run(args.device_id.lower(), args.import_key))
        return 0
    except Refused as error:
        print(error, file=sys.stderr)
    except ImportError:
        print("请使用项目的 Iris Python 环境运行导入工具。", file=sys.stderr)
    except Exception:
        # Untrusted configuration and tool responses may appear in exception text.
        print("无法验证调试环境、主机响应或本地配置，请检查后重试。", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
