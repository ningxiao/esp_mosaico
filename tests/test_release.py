"""Only synthetic credentials and temporary projects are used here."""

import hashlib
import io
import json
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import release_check as gate

ROOT = Path(__file__).resolve().parents[1]

FAKE = b"synthetic-value-local-test-34826"


def descriptor(data, **fields):
    return dict(fields, size=len(data), sha256=hashlib.sha256(data).hexdigest())


def archive(manifest, files, links=()):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("manifest.json", json.dumps(manifest))
        for name, data in files.items():
            if name in links:
                name = zipfile.ZipInfo(name)
                name.external_attr = (stat.S_IFLNK | 0o777) << 16
            z.writestr(name, data)
    return out.getvalue()


def firmware(app=b"hello", name="data.bin", data=b"fixture", edit=None):
    files = {"table.bin": b"table", "app.bin": app, name: data}
    refs = [
        descriptor(content, file=key, kind=kind)
        for (key, content), kind in zip(files.items(), ("partition_table", "application", "data"))
    ]
    manifest = {
        "schema": "esp-iris-system-update/0.2",
        "components": refs,
        "target_layout_sha256": refs[0]["sha256"],
    }
    if edit:
        edit(manifest, files)
    return archive(manifest, files)


def market(bundle, attachments=None, links=(), edit=None):
    files = {"firmware/app.irisfw": bundle, "README.md": b"Christmas", **(attachments or {})}
    refs = [descriptor(content, path=key) for key, content in files.items()]
    manifest = {
        "schema": "mosaico-ideas/release/1",
        "firmware": refs[0],
        "website": {"readme": refs[1], "attachments": refs[2:]},
        "device": {},
    }
    if edit:
        edit(manifest, files)
    return archive(manifest, files, links)


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root / ".env").write_bytes(
            b'export GLM_API_KEY="' + FAKE + b'" # test\nWIFI_PASSWORD=mock passphrase\n'
            b"WIFI_SSID='mock wifi'\nGLM_CHAT_MODEL=glm-4.7-flash\nAI_LIVE=0\n"
        )

    def verify(self, data, market=False, local=False):
        path = self.root / ("release.zip" if market else "test.irisfw")
        path.write_bytes(data)
        gate.check(path, local=local, root=self.root)

    def reject(self, data, market=False, local=False):
        with self.assertRaises(gate.Blocked) as caught:
            self.verify(data, market, local)
        self.assertNotIn(FAKE.decode(), str(caught.exception))

    def test_good_manifest(self):
        fw = firmware(app=b"glm-4.7-flash")
        self.verify(fw)
        self.verify(market(fw), True)
        (self.root / ".env").unlink()
        self.verify(fw, local=True)

    def test_development_session_cannot_ship(self):
        fw = firmware(app=b"app\0MS-GLM-USB-1\0")
        self.verify(fw, local=True)
        self.reject(fw)
        self.reject(market(fw), market=True)

    def test_tls_format_marker_vs_pem(self):
        marker = b"-----BEGIN PRIVATE KEY-----"
        self.verify(firmware(app=marker + b"\0"))
        self.reject(firmware(app=marker + b"\nNOT_A_REAL_KEY\n-----END PRIVATE KEY-----"), local=True)

    def test_check_bytes_decoded_at_each_layer(self):
        for data in (
            FAKE,
            b"mock passphrase",
            b"mock wifi",
            b"Bearer tokentest123456789",
            b"WIFI_PASSWORD=no",
        ):
            fw = firmware(app=b"prefix\0" + data)
            self.reject(fw)
            self.reject(market(fw), True, local=True)
            self.reject(market(firmware(), {"notes.txt": data}), True)

    def test_local_mode_allows_only_reference_exception(self):
        for fw in (
            firmware(name="snow.bin"),
            firmware(name="xmas_vid.bin"),
            firmware(data=b"SNW1" + bytes(256)),
            firmware(data=b"DIVX\5\0\0\0index"),
        ):
            self.reject(fw)
            self.reject(market(fw), True)
            self.verify(fw, local=True)
        self.reject(firmware(name="snow.bin", data=FAKE), local=True)

    def test_reference_still_renamed(self):
        media = self.root / "artifacts/media"
        media.mkdir(parents=True)
        (media / "1.jpg").write_bytes(b"reference-still")
        self.reject(market(firmware(), {"cover.jpg": b"reference-still"}), True)
        shots = self.root / "artifacts/lvgl"
        shots.mkdir()
        for name in ("cabin.png", "theatre.mp4"):
            (shots / name).write_bytes(b"demo-" + name.encode())
            self.reject(market(firmware(), {"preview": b"demo-" + name.encode()}), True)

    def test_renamed_swipe_previews(self):
        media = self.root / "artifacts/media"
        media.mkdir(parents=True)
        for i in range(5):
            with self.subTest(scene=i):
                data = f"reference-start-{i}".encode()
                (media / f"start{i}.jpg").write_bytes(data)
                package = market(firmware(), {"images/renamed.jpg": data})
                self.reject(package, market=True)
                self.verify(package, market=True, local=True)

    def test_malformed_manifests(self):
        for edit in (
            lambda m, f: m["components"][1].update(size=4),
            lambda m, f: m["components"][2].update(sha256="f" * 64),
            lambda m, f: m.update(target_layout_sha256="0" * 64),
            lambda m, f: f.update(extra=b"extra"),
            lambda m, f: m.update(components=[]),
        ):
            self.reject(firmware(edit=edit), local=True)
        self.reject(market(firmware(), edit=lambda m, f: f.update({"README.md": b"changed"})), True)
        self.reject(b"bad zip")

    def test_files_paths_links_and_unexpected_zip(self):
        for name in (
            ".env",
            ".env.private",
            "web/file.log",
            "logs/debug.txt",
            "dev.pem",
            "../private",
            "/private",
            "readme.md",
            "bad\\path",
            "secret.zip",
        ):
            self.reject(market(firmware(), {name: b"x"}), True, local=True)
        self.reject(market(firmware(), {"data.txt": b"secret"}, links=["data.txt"]), True)
        self.reject(market(firmware(), {"data.txt": firmware()}), True)

    def test_limits(self):
        self.reject(archive({}, {str(i): b"x" for i in range(18)}))
        # Reduce the budget for testing. The ZIP itself fits, expanded data does not.
        with patch.object(gate, "MIB", 256):
            self.reject(firmware(data=bytes(10000)))

    def test_cli_does_not_echo_secrets(self):
        script = self.root / "scripts/release_check.py"
        script.parent.mkdir()
        script.write_bytes(Path(gate.__file__).read_bytes())
        (script.parent / "local_env.py").write_bytes((ROOT / "scripts/local_env.py").read_bytes())
        package = self.root / "test.irisfw"
        package.write_bytes(firmware(app=FAKE))
        cmd = [sys.executable, str(script), str(package), "--local"]
        result = subprocess.run(cmd, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"BLOCKED", result.stderr)
        self.assertNotIn(FAKE, result.stderr + result.stdout)
        package.write_bytes(firmware())
        self.assertEqual(subprocess.run(cmd, capture_output=True).returncode, 0)


if __name__ == "__main__":
    unittest.main()
