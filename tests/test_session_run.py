"""Only use fake USB ownership and local OTA records."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from scripts import session_run as runner

BOARD = "12" * 16


class InstalledTargetTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.daily = root / ".tools/daily/projects/christmas_ai"
        self.debug = root / ".tools/session/projects/christmas_ai"
        self.receipt = root / "artifacts/hardware/session/app-install.json"
        self.receipt.parent.mkdir(parents=True)
        for project in (self.daily, self.debug):
            (project / "build").mkdir(parents=True)
            (project / "build/christmas_ai.elf").write_bytes(project.parents[1].name.encode())
        values = patch.multiple(runner.key, ROOT=root, TOOLS=root / ".tools", PROJECT=self.debug)
        values.start()
        self.addCleanup(values.stop)

    def record(self, content, *, device=BOARD, healthy=True, expected=None):
        digest = hashlib.sha256(content).hexdigest()
        op = dict(device_id=device, status="succeeded", result=dict(
            healthy=healthy, validation=dict(actual=digest, expected=expected or digest)))
        self.receipt.write_text(json.dumps(dict(ok=True, device_id=BOARD, operation=dict(operation=op))))

    def test_only_use_the_verified_installation(self):
        for content, project in ((b"daily", self.daily), (b"session", self.debug)):
            self.record(content)
            self.assertEqual(runner.installed_target(self.receipt), (BOARD, project))
        for fields in (dict(device="ab" * 16), dict(healthy=False), dict(expected="other")):
            self.record(b"daily", **fields)
            with self.assertRaises(runner.key.Refused):
                runner.installed_target(self.receipt)

    def test_rejects_wrong_or_missing_elf_before_connecting(self):
        self.record(b"unknown")
        with patch.object(runner, "connected") as connect, patch.object(runner.os, "umask"), \
                patch.object(runner.sys, "stderr"):
            self.assertEqual(runner.main(["--import-key"]), 1)
            self.record(b"daily")
            (self.daily / "build/christmas_ai.elf").unlink()
            self.assertEqual(runner.main(["--import-key"]), 1)
            connect.assert_not_called()

    def test_reconnected_installation_requires_paired_live_evidence(self):
        digest = hashlib.sha256(b"daily").hexdigest()
        image = dict(project_name="christmas_ai", elf_sha256=digest)
        op = dict(device_id=BOARD, operation_id="ota-1", action="firmware.ota",
                  status="outcome_unknown", progress=dict(stage="reconnecting", writer_boot_id=11),
                  params=dict(image=image, validation_mode="elf_sha256"))
        status = dict(device_id=BOARD, boot_id=12, firmware_mode="normal", lifecycle_state=2,
                      crash_count=0, crash_recovery_pending=False, crash_loop_triggered=False,
                      project_name="christmas_ai", firmware_sha256=digest)
        event = dict(device_id=BOARD, boot_id=12, event_name="healthy", crash_count=0)
        proof = dict(device_id=BOARD, operation_id="ota-1", outcome="observed_success", replayed=False,
                     evidence=dict(status=status, healthy_event=event))
        query = dict(command="operation-status", ok=True, operation=op)
        check = dict(command="operation-reconcile", ok=True, reconciliation=proof)
        receipt = dict(operation_status=query, operation_reconcile=check)
        self.receipt.write_text(json.dumps(receipt))
        self.assertEqual(runner.installed_target(self.receipt), (BOARD, self.daily))
        for data in (query, check, dict(operation_status=query), dict(operation_reconcile=check)):
            self.receipt.write_text(json.dumps(data))
            with self.assertRaises(runner.key.Refused):
                runner.installed_target(self.receipt)
        for obj, field, value in (
            (query, "ok", False), (check, "ok", False), (op, "status", "failed"),
            (op, "action", "firmware.system_update"), (proof, "operation_id", "ota-2"),
            (proof, "outcome", "outcome_unknown"), (proof, "replayed", True),
            (event, "device_id", "ab"*16), (event, "event_name", "restart"),
            (event, "boot_id", 13), (op["progress"], "writer_boot_id", 12),
            (status, "firmware_mode", "recovery"), (status, "crash_count", 1),
            (image, "elf_sha256", "wrong"), (status, "firmware_sha256", "wrong"),
        ):
            with self.subTest(field=field), patch.dict(obj, {field: value}):
                self.receipt.write_text(json.dumps(receipt))
                with self.assertRaises(runner.key.Refused):
                    runner.installed_target(self.receipt)
        (self.daily / "build/christmas_ai.elf").write_bytes(b"other")
        self.receipt.write_text(json.dumps(receipt))
        with self.assertRaises(runner.key.Refused):
            runner.installed_target(self.receipt)

    def test_project_applies_to_both_usb_and_session_then_resets(self):
        self.record(b"daily")
        projects = []
        with patch.object(runner, "connected") as connect, patch.object(runner.os, "umask"), \
                patch.object(runner.key, "main", side_effect=lambda args: projects.append(runner.key.PROJECT) or 0):
            connect.return_value.__enter__.side_effect = lambda: projects.append(runner.key.PROJECT)
            self.assertEqual(runner.main(["--import-key"]), 0)
            connect.assert_called_once_with(BOARD)
            self.assertEqual(runner.key.PROJECT, self.debug)
            self.assertEqual(runner.main(["--device-id", "ab" * 16, "--status"]), 0)
            connect.assert_called_with("ab" * 16)
        self.assertEqual(projects, [self.daily, self.daily, self.debug, self.debug])


class USBConnectionTests(unittest.TestCase):

    def test_does_not_take_over(self):
        other = dict(device_ids=[BOARD], session=dict(project_path="/some/other/project"))
        with patch.object(runner, "cli", return_value=dict(gateways=[other])), \
                patch.object(runner.subprocess, "Popen") as launch:
            with self.assertRaises(runner.key.Refused), runner.connected(BOARD):
                self.fail()
            launch.assert_not_called()

    def test_usb_only_and_only_release_own_client(self):
        device = dict(device_id=BOARD, transport=1, endpoint="usb:fake", connected=True, busy_reasons=[])
        def cli(env, command, *args):
            return dict(gateways=[]) if command == "status" else dict(ok=True, devices=[device])
        with patch.object(runner, "cli", side_effect=cli), patch.object(runner.time, "sleep"), \
                patch.object(runner.key, "iris") as probe, patch.object(runner.subprocess, "Popen") as launch:
            with runner.connected(BOARD):
                pass
            launch.assert_not_called()
            device.update(transport=2, endpoint="tcp:fake")
            with self.assertRaises(runner.key.Refused), runner.connected(BOARD):
                self.fail()
            launch.assert_not_called()
            device.update(transport=1, endpoint="usb:fake", connected=False)
            launch.return_value.poll.return_value = None
            with self.assertRaises(runner.key.Refused), runner.connected(BOARD):
                raise runner.key.Refused()
            probe.assert_called_once()
            launch.return_value.send_signal.assert_called_once_with(runner.signal.SIGINT)
