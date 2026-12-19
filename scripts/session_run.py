"""Manage the installed personal or debug build over a trusted USB link."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time

if __package__:
    from . import session_key as key
else:
    import session_key as key


def reconciled_identity(query, check):
    # Iris keeps the original timeout. Bind its image to the later, live
    # acceptance of the same operation, device and new boot.
    op = query["operation"]
    proof = check["reconciliation"]
    if not (query["command"] == "operation-status" and query["ok"] is True
            and check["command"] == "operation-reconcile" and check["ok"] is True
            and op["action"] == "firmware.ota" and op["status"] == "outcome_unknown"
            and op["progress"]["stage"] == "reconnecting"
            and op["params"]["validation_mode"] == "elf_sha256"
            and op["operation_id"] and op["operation_id"] == proof["operation_id"]
            and proof["outcome"] == "observed_success" and proof["replayed"] is False):
        raise key.Refused("未找到同一次安装的成功补验记录。")

    image = op["params"]["image"]
    status = proof["evidence"]["status"]
    event = proof["evidence"]["healthy_event"]
    writer = op["progress"]["writer_boot_id"]
    boot = status["boot_id"]
    if not (op["device_id"] == proof["device_id"] == status["device_id"] == event["device_id"]
            and event["event_name"] == "healthy" and event["boot_id"] == boot
            and 0 < writer < 2**64 and 0 < boot < 2**64 and boot != writer
            and status["firmware_mode"] == "normal" and status["lifecycle_state"] == 2
            and status["crash_count"] == event["crash_count"] == 0
            and status["crash_recovery_pending"] is False and status["crash_loop_triggered"] is False
            and status["project_name"] == image["project_name"] == "christmas_ai"
            and status["firmware_sha256"] == image["elf_sha256"]):
        raise key.Refused("安装补验的主机、启动状态或固件不匹配。")
    return op["device_id"], image["elf_sha256"]


def receipt_identity(receipt):
    if "operation_status" in receipt or "operation_reconcile" in receipt:
        return reconciled_identity(receipt["operation_status"], receipt["operation_reconcile"])
    record = receipt["operation"]["operation"]
    result = record["result"]
    digest = result["validation"]["actual"]
    if not (receipt["ok"] is True and record["status"] == "succeeded"
            and record["device_id"] == receipt["device_id"] and result["healthy"] is True
            and digest == result["validation"]["expected"]):
        raise key.Refused("安装记录未通过校验，请核对设备和构建。")
    return record["device_id"], digest


def installed_target(path):
    try:
        board, digest = receipt_identity(json.loads(path.read_bytes()))
    except (KeyError, TypeError, ValueError):
        raise key.Refused("安装记录格式不完整，请核对原始回执。") from None
    # Never trust a project path from the receipt or select a preview build.
    for project in (key.TOOLS / "daily/projects/christmas_ai", key.PROJECT):
        elf = project / "build/christmas_ai.elf"
        if elf.is_file() and hashlib.sha256(elf.read_bytes()).hexdigest() == digest:
            return board, project
    raise key.Refused("安装记录与本机自用版和调试版均不匹配，请核对构建。")


def cli(env, *args):
    reply = subprocess.run([str(key.PYTHON), "mosaico.py", "iris", *args, "--json"],
                           cwd=key.TOOLS / "vibe", env=env, timeout=25, check=True,
                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
    return json.loads(reply.stdout)


@contextmanager
def connected(board):
    if not re.fullmatch("[0-9a-f]{32}", board):
        raise key.Refused("设备标识无效。")
    env = os.environ.copy()
    for name in ("GLM_API_KEY", "WIFI_SSID", "WIFI_PASSWORD"):
        env.pop(name, None)
    env.update(ESP_IRIS_PYTHON=str(key.PYTHON), MOSAICO_VIBE=str(key.TOOLS / "vibe"))
    for owner in cli(env, "status", "--all")["gateways"]:
        if board in owner["device_ids"] and (
                Path(owner["session"]["project_path"]).resolve() != key.PROJECT.resolve()
                or not owner["reachable"] or owner.get("closing")):
            raise key.Refused("目标主机已有其他调试任务，未接管连接。")
    args = ["--project", str(key.PROJECT)]
    listing = cli(env, "list", "--details", *args)
    match = [d for d in listing["devices"] if d["device_id"] == board]
    if not listing["ok"] or len(match) > 1 or (match and match[0]["busy_reasons"]):
        raise key.Refused("指定主机未发现或正在忙，请检查 USB 连接。")
    # A newly created Gateway may know only USB endpoints before the first
    # handshake. 'run' must still select by the pinned ID, never by position.
    if not match and not any(e["present"] and e["endpoint"].startswith("usb:")
                             and not e["ownership"] and not e["busy_reasons"]
                             for e in listing["endpoints"]):
        raise key.Refused("请连接支持会话导入的 USB 主机。")
    if match and (match[0]["transport"] != 1 or not match[0]["endpoint"].startswith("usb:")):
        raise key.Refused("会话导入仅限直连 USB。")
    if match and match[0]["connected"]:
        yield
        return
    client = subprocess.Popen(
        [str(key.PYTHON), "mosaico.py", "iris", "run", *args, "--device-id", board],
        cwd=key.TOOLS / "vibe", env=env, start_new_session=True, stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        # Only wait/retry the read-only connection probe. Never replay a write.
        end = time.monotonic() + 22
        while client.poll() is None and time.monotonic() < end:
            time.sleep(0.6)
            try:
                key.iris(board, "device-status", "--inventory")
                break
            except key.Refused:
                continue
        else:
            raise key.Refused("官方 USB 调试连接未就绪。")
        yield
    finally:
        if client.poll() is None:
            client.send_signal(signal.SIGINT)
            client.wait(timeout=15)


def main(argv=None):
    parser = argparse.ArgumentParser(description="连接自用版或调试版并管理当前会话", allow_abbrev=False)
    parser.add_argument("--device-id", help="明确指定原调试版 USB 主机，默认沿用本机已验证的安装记录")
    which = parser.add_mutually_exclusive_group(required=True)
    which.add_argument("--status", action="store_true")
    which.add_argument("--import-key", action="store_true")
    args = parser.parse_args(argv)
    os.umask(0o077)
    original_project = key.PROJECT
    try:
        board = args.device_id
        if board is None:
            board, key.PROJECT = installed_target(key.ROOT / "artifacts/hardware/session/app-install.json")
        with connected(board):
            return key.main(["--device-id", board, "--import-key" if args.import_key else "--status"])
    except key.Refused as error:
        print(error, file=sys.stderr)
    except Exception:
        print("请核实本机构建、安装记录和 USB 连接。", file=sys.stderr)
    finally:
        key.PROJECT = original_project
    return 1


if __name__ == "__main__":
    sys.exit(main())
