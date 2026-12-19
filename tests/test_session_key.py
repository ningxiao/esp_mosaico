"""Offline Iris RPC fixtures. No board, service, or project credentials."""

import base64
import contextlib
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from scripts import session_key as tool

try:
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
except ImportError:
    ec = None

BOARD = "0123456789abcdef" * 2
BOOT = 2**63 + 4321
SESSION = 98765
FAKE = "fixture.test-only-key_E8+/"
ELF = b"offline-test-firmware"
HAS_CRYPTO = unittest.skipUnless(ec, "USB integration tests require the Iris cryptography package")


class SessionKeyTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.config = root / ".env"
        self.config.write_text(f"GLM_API_KEY={FAKE}\nWIFI_PASSWORD=unrelated-fixture\n")
        self.config.chmod(0o600)
        (root / "build").mkdir()
        (root / "build/christmas_ai.elf").write_bytes(ELF)
        self.device = dict(
            device_id=BOARD, stale=False, state="idle", busy_reasons=[],
            transport=1, endpoint="usb:location=fake", firmware_mode="normal",
            project_name="christmas_ai", firmware_sha256=hashlib.sha256(ELF).hexdigest(),
            lifecycle_state=2, crash_count=0, crash_recovery_pending=False,
            crash_loop_triggered=False, boot_id=BOOT, boot_id_text=str(BOOT), session_id=SESSION,
        )
        self.methods = []
        self.state = b"0"
        self.ack = b"OK"
        self.change_session = False
        self.bad_challenge = False
        for hook in (patch.object(tool, "ROOT", root), patch.object(tool, "PROJECT", root),
                     patch.object(subprocess, "run", side_effect=self.fake_iris)):
            hook.start()
            self.addCleanup(hook.stop)

    def fake_iris(self, args, **kwargs):
        self.assertEqual(args[:3], [str(tool.PYTHON), "mosaico.py", "iris"])
        self.assertEqual(args[args.index("--device-id") + 1], BOARD)
        self.assertEqual(args[args.index("--project") + 1], str(tool.PROJECT))
        self.assertEqual(kwargs["cwd"], tool.TOOLS / "vibe")
        self.assertNotIn("GLM_API_KEY", kwargs["env"])
        for text in (FAKE, FAKE.encode().hex(), "unrelated-fixture"):
            self.assertNotIn(text, " ".join(args))
        self.assertNotIn("--payload", args)
        reply = dict(command=args[3], ok=True, device_id=BOARD)
        if args[3] == "device-status":
            self.assertIn("--inventory", args)
            reply.update(boot_id=BOOT, device=self.device)
        else:
            self.assertEqual(args[3:5], ["rpc", "0x4d53"])
            method = int(args[5])
            self.methods.append(method)
            if method == 3:
                payload = self.state
            elif method == 1:
                self.private = ec.generate_private_key(ec.SECP256R1())
                public = self.private.public_key().public_bytes(Encoding.X962, PublicFormat.UncompressedPoint)
                self.hello = b"MS-GLM-USB-1" + bytes.fromhex(BOARD) + struct.pack("<QI", BOOT, SESSION) + public
                payload = self.hello if not self.bad_challenge else b"!" + self.hello[1:]
                if self.change_session:
                    self.device["session_id"] += 1
            else:
                self.assertEqual(method, 2)
                packet = bytes.fromhex(args[args.index("--payload-hex") + 1])
                self.assertEqual(len(packet), 65 + 12 + len(FAKE) + 16)
                host = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), packet[:65])
                secret = self.private.exchange(ec.ECDH(), host)
                aad = self.hello + packet[:65]
                # The device computes the single-block Concat KDF with its SHA-256 provider.
                key = hashlib.sha256(struct.pack(">I", 1) + secret + aad).digest()
                self.assertEqual(AESGCM(key).decrypt(packet[65:77], packet[77:], aad), FAKE.encode())
                self.state = b"1"
                payload = self.ack
            reply.update(status="succeeded", response={
                "operation": {"device_id": BOARD, "status": "succeeded"},
                "payload_base64": base64.b64encode(payload).decode(), "response_bytes": len(payload),
            })
        return subprocess.CompletedProcess(args, 0, json.dumps(reply).encode())

    def invoke(self, action="--import-key", board=BOARD):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            rc = tool.main(["--device-id", board, action])
        self.assertNotIn(FAKE, output.getvalue())
        return rc, output.getvalue()

    def test_status_never_reads_credentials_or_writes(self):
        with patch.object(tool, "read_env") as read:
            self.assertEqual(self.invoke("--status")[0], 0)
            self.state = b"1"
            self.assertEqual(self.invoke("--status")[0], 0)
            self.assertNotEqual(self.invoke()[0], 0)
            read.assert_not_called()
        self.assertEqual(self.methods, [3, 3, 3])

    def test_wrong_target_or_busy_rejected_before_rpc(self):
        self.assertNotEqual(self.invoke(board="invalid")[0], 0)
        for field, bad in dict(transport=2, endpoint="tcp:fixture", device_id="0"*32,
                               stale=True, state="busy", busy_reasons=["ota"], firmware_mode="recovery",
                               firmware_sha256="0"*64, project_name="other", lifecycle_state=4,
                               boot_id_text="0", session_id=0, crash_count=1).items():
            with self.subTest(field=field), patch.dict(self.device, {field: bad}):
                self.assertNotEqual(self.invoke()[0], 0)
        self.assertFalse(self.methods)

    def test_reject_unsafe_config(self):
        self.config.chmod(0o644)
        with self.assertRaises(tool.Refused):
            tool.read_key()
        self.config.chmod(0o600)
        for bad in ("", "x"*257, "bad key", "密钥", "first\nGLM_API_KEY=second"):
            self.config.write_text("GLM_API_KEY=" + bad)
            with self.assertRaises((tool.Refused, ValueError)):
                tool.read_key()

    def test_cli_failure_prints_no_payload_or_diagnostics(self):
        with patch.object(subprocess, "run", side_effect=ValueError(FAKE)):
            self.assertNotEqual(self.invoke()[0], 0)
        with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 1, FAKE, FAKE)):
            self.assertNotEqual(self.invoke()[0], 0)

    @HAS_CRYPTO
    def test_round_trip_and_no_overwrite(self):
        self.assertEqual(self.invoke()[0], 0)
        self.assertNotEqual(self.invoke()[0], 0)
        self.assertEqual(self.methods, [3, 1, 2, 3, 3])

    @HAS_CRYPTO
    def test_bad_challenge_and_reconnect(self):
        self.bad_challenge = True
        with patch.object(tool, "read_env") as read:
            self.assertNotEqual(self.invoke()[0], 0)
            read.assert_not_called()
        self.bad_challenge = False
        self.change_session = True
        self.assertNotEqual(self.invoke()[0], 0)
        self.assertNotIn(2, self.methods)

    @HAS_CRYPTO
    def test_unconfirmed_response_never_retries(self):
        self.ack = b"?"
        result, message = self.invoke()
        self.assertNotEqual(result, 0)
        self.assertIn("--status", message)
        self.assertEqual(self.methods, [3, 1, 2])
        self.assertEqual(self.invoke("--status")[0], 0)
