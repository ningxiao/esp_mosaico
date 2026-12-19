"""Verify a locally built theatre image and the adjacent app-update inputs."""

import argparse
import contextlib
import hashlib
import io
import json
from pathlib import Path
import re
import sys
from zipfile import ZipFile

if __package__:
    from . import check_layout, release_check
    from .session_key import PROTOCOL
else:
    import check_layout
    import release_check
    from session_key import PROTOCOL

require = release_check.require
Blocked = release_check.Blocked

CONFIG = {
    "IDF_TARGET": "esp32s31",
    "ESPTOOLPY_FLASHMODE_QIO": True,
    "ESP_COREDUMP_ENABLE_TO_NONE": True,
    "ESP_IRIS_FIRMWARE_ROLE": 1,
    "ESP_IRIS_BOARD_ID": "esp-mosaico",
    "ESP_IRIS_PRODUCT_CONTRACT": "esp-mosaico/v2",
    "ESP_IRIS_LAYOUT_ID": "mosaico-retained-test-2m-v2",
    "ESP_IRIS_RECOVERY_ABI": 2,
    "ESP_IRIS_OTA_DEFAULT_VIA_RECOVERY": True,
    "ESP_IRIS_SYSTEM_INVENTORY": True,
    "ESP_IRIS_OTA": False,
    "ESP_IRIS_TRANSPORT_USB": True,
    "ESP_IRIS_TRANSPORT_TCP": False,
    "ESP_IRIS_TRANSPORT_USB_SERIAL_JTAG": False,
    "ESP_IRIS_TRANSPORT_UART": False,
}


def check_config(build, version):
    # A cached sdkconfig can override edited defaults. Check both the resolved
    # file and the generated IDF configuration used by this build.
    config = (build / "sdkconfig").read_text(encoding="utf-8")
    generated = json.loads((build / "config/sdkconfig.json").read_bytes(),
                           object_pairs_hook=release_check.unique_pairs)
    for key, value in {**CONFIG, "APP_PROJECT_VER": version}.items():
        setting = "y" if value is True else json.dumps(value)
        line = f"# CONFIG_{key} is not set" if value is False else f"CONFIG_{key}={setting}"
        matches = re.findall(rf"^(?:# )?CONFIG_{key}(?:=.*| is not set)$", config, re.M)
        require(matches == [line] and type(generated.get(key)) is type(value)
                and generated[key] == value, f"构建配置不符合自用要求 · {key}")


def check(package, *, usb_session=False):
    try:
        path = Path(package)
        require(path.suffix == ".irisfw", "请选择构建目录中的 .irisfw 文件")
        release_check.check(path, local=True)
        # The layout checker prints the manifest version. Keep untrusted
        # archive text out of the console, including on validation failure.
        with contextlib.redirect_stdout(io.StringIO()):
            check_layout.verify(path)
        with ZipFile(path) as z:
            app = z.read("ota_0.bin")
            version = json.loads(z.read("manifest.json"))["release"]
        build = path.parent
        require(app == (build / "christmas_ai.bin").read_bytes(), "包内应用与待写入 BIN 不一致")

        # For the pinned IDF, esp_app_desc_t starts at byte 32. The project
        # name and full ELF digest are at offsets 48 and 144 in the descriptor.
        require(app[32:36] == b"\x32\x54\xcd\xab" and app[80:112].split(b"\0")[0] == b"christmas_ai",
                "应用身份不匹配")
        require(app[23] == 1 and hashlib.sha256(app[:-32]).digest() == app[-32:], "应用镜像摘要错误")
        elf = (build / "christmas_ai.elf").read_bytes()
        require(elf.startswith(b"\x7fELF") and hashlib.sha256(elf).digest() == app[176:208],
                "应用与 ELF 不匹配")

        diagnostics = (b"theatre_perf", b"slow scene=", b"overlap_us=", "性能\0".encode(),
                       "正在测量播放帧率".encode(), "LVGL 模拟".encode())
        require(not any(marker in app for marker in diagnostics)
                and not any(symbol in elf for symbol in (b"meter_refresh", b"video_last_metrics")),
                "含剧场性能诊断或模拟入口")
        require((PROTOCOL in app) == usb_session and (b"ms_session_usb_register" in elf) == usb_session
                and (usb_session or "USB 免输入".encode() not in app), "USB 导入与所选版本不一致")
        require((b"ms_direct/glm/pw1" in app) == usb_session and
                all((name in elf) == usb_session for name in
                    (b"ms_vault_save", b"ms_vault_load", b"ms_vault_clear")),
                "设备加密存储与所选版本不一致")
        require(b"esp_key_mgr_deploy_key_in_random_mode" not in elf and b"ms_direct/glm/v1" not in app,
                "含当前芯片不支持的 Key Manager 驱动")
        require(b"iris_ota_support_start" in elf and b"esp_iris_boot_probe" in elf
                and b"g_iris_tcp_transport_ops" not in elf, "Iris 维护通道不符")
        check_config(build, version)
    except Blocked:
        raise
    except (Exception, SystemExit):
        raise Blocked("无法验证镜像布局或同目录构建文件") from None


def main():
    cli = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    cli.add_argument("package", type=Path)
    cli.add_argument("--usb-session", action="store_true", help="仅验收个人加密导入及本机保存版")
    args = cli.parse_args()
    try:
        check(args.package, usb_session=args.usb_session)
    except Blocked as error:
        print(f"BLOCKED · {error}", file=sys.stderr)
        return 1
    edition = "个人 USB 导入版" if args.usb_session else "标准手输版"
    print(f"OK · {edition}通过自用包检查，仅限本机使用，设备身份和已装资源须另行核验")
    return 0


if __name__ == "__main__":
    sys.exit(main())
