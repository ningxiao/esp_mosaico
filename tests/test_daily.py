"""Exercise personal-use checks with synthetic IDF builds and no local credentials."""

import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import check_daily as daily
from check_layout import IMAGES, PARTITIONS

PERSONAL = b"MS-GLM-USB-1\0ms_direct/glm/pw1"
SYMBOLS = b"ms_session_usb_register\0ms_vault_save\0ms_vault_load\0ms_vault_clear"


def table():
    entries = b"".join(
        struct.pack("<HBBII16sI", 0x50AA, kind, subtype, offset, size, name, 0)
        for name, (kind, subtype, offset, size) in PARTITIONS.items()
    )
    digest = hashlib.md5(entries, usedforsecurity=False).digest()
    return (entries + b"\xeb\xeb" + b"\xff" * 14 + digest).ljust(4096, b"\xff")


class DailyTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.build = Path(tmp.name)
        self.package = self.build / "daily.irisfw"
        self.elf = self.build / "christmas_ai.elf"
        self.bin = self.build / "christmas_ai.bin"
        self.sdk = self.build / "sdkconfig"
        self.generated = self.build / "config/sdkconfig.json"
        self.generated.parent.mkdir()
        self.config = dict(daily.CONFIG, APP_PROJECT_VER="0.1.0")
        self.write_config()
        # Replace only the private-value source. Run the real release and layout checks.
        values = patch.object(daily.release_check, "private_values", return_value={b"synthetic-test-secret"})
        values.start()
        self.addCleanup(values.stop)

    def write_config(self):
        self.generated.write_text(json.dumps(self.config))
        self.sdk.write_text("\n".join(
            f"# CONFIG_{k} is not set" if v is False else f"CONFIG_{k}={'y' if v is True else json.dumps(v)}"
            for k, v in self.config.items()
        ) + "\n")

    def bundle(self, *, payload=b"", symbols=b"", project=b"christmas_ai", partitions=None):
        elf = b"\x7fELF\0iris_ota_support_start\0esp_iris_boot_probe\0" + symbols
        self.elf.write_bytes(elf)
        app = bytearray(288)
        app[0], app[23] = 0xE9, 1
        app[32:36] = b"\x32\x54\xcd\xab"
        app[48:53] = b"0.1.0"
        app[80:112] = project.ljust(32, b"\0")
        app[176:208] = hashlib.sha256(elf).digest()
        app.extend(payload)
        app.extend(hashlib.sha256(app).digest())
        self.bin.write_bytes(app)
        files = {"partition-table.bin": partitions or table(), "ota_0.bin": app, "snow.bin": b"SNW1demo"}
        parts = [
            dict(file=name, kind=IMAGES[name][0], target_offset=IMAGES[name][1],
                 size=len(blob), sha256=hashlib.sha256(blob).hexdigest())
            for name, blob in files.items()
        ]
        manifest = dict(schema="esp-iris-system-update/0.2", release="0.1.0",
                        target=dict(chip_id=32, flash_size=0x1000000),
                        components=parts, target_layout_sha256=parts[0]["sha256"])
        with ZipFile(self.package, "w") as z:
            z.writestr("manifest.json", json.dumps(manifest))
            for name, data in files.items():
                z.writestr(name, data)

    def reject(self, usb=False):
        with self.assertRaises(daily.Blocked) as caught:
            daily.check(self.package, usb_session=usb)
        self.assertNotIn("synthetic-test-secret", str(caught.exception))

    def test_explicit_edition_required(self):
        self.bundle()
        daily.check(self.package)
        self.reject(True)
        self.bundle(payload=b"MS-GLM-USB-1", symbols=b"ms_session_usb_register")
        self.reject(True)
        self.bundle(payload=PERSONAL, symbols=SYMBOLS)
        daily.check(self.package, usb_session=True)
        self.reject()
        for payload in (b"", b"MS-GLM-USB-1"):
            self.bundle(payload=payload, symbols=b"" if payload else b"ms_session_usb_register")
            self.reject()
            self.reject(True)

    def test_no_diagnostics_or_secrets_in_either_edition(self):
        for usb in (False, True):
            for marker in (b"theatre_perf", b"slow scene=", "性能\0".encode(), b"synthetic-test-secret"):
                with self.subTest(usb=usb, marker=marker):
                    self.bundle(payload=marker + (PERSONAL if usb else b""),
                                symbols=SYMBOLS if usb else b"")
                    self.reject(usb)
        for symbol in (b"esp_key_mgr_deploy_key_in_random_mode", b"meter_refresh", b"video_last_metrics", b"g_iris_tcp_transport_ops"):
            self.bundle(symbols=symbol)
            self.reject()

    def test_app_update_inputs_must_match_bundle(self):
        for file in (self.bin, self.elf):
            with self.subTest(file=file.name):
                self.bundle()
                file.write_bytes(file.read_bytes() + b"stale")
                self.reject()
        self.bundle(project=b"other")
        self.reject()
        self.bundle(partitions=bytes(4096))
        self.reject()

    def test_inconsistent_or_unsafe_build_configuration(self):
        self.bundle()
        self.generated.write_text(json.dumps(dict(self.config, ESP_IRIS_TRANSPORT_TCP=True)))
        self.reject()
        self.write_config()
        self.sdk.write_text(self.sdk.read_text() + "CONFIG_ESP_IRIS_TRANSPORT_TCP=y\n")
        self.reject()
        for key in ("ESP_IRIS_TRANSPORT_USB", "ESP_IRIS_TRANSPORT_TCP", "ESP_IRIS_OTA"):
            with self.subTest(key=key):
                self.config[key] = not daily.CONFIG[key]
                self.write_config()
                self.reject()
                self.config[key] = daily.CONFIG[key]


if __name__ == "__main__":
    unittest.main()
