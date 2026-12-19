"""Exercise a copy of the Mac launcher with a fake interpreter, never a device."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


LAUNCHER = Path(__file__).resolve().parents[1] / "导入智谱.command"


class SessionLauncherTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.cwd = Path(folder.name)
        root = self.cwd / "圣诞 剧场"
        root.mkdir()
        self.launcher = Path(shutil.copy2(LAUNCHER, root))
        self.runner = root / "scripts/session_run.py"
        self.runner.parent.mkdir()
        self.runner.touch()
        self.interpreter = root / ".tools/iris/bin/python"
        self.interpreter.parent.mkdir(parents=True)
        self.interpreter.write_text("""#!/bin/sh
test "$#" = 2 && test "$1" = scripts/session_run.py && test "$2" = --import-key || exit 20
test -f "$1" && test -f '导入智谱.command' || exit 21
test -z "$GLM_API_KEY$WIFI_SSID$WIFI_PASSWORD$PYTHONPATH$PYTHONHOME" || exit 22
if read -r line; then exit 23; fi
echo '模拟导入' >> calls
if test -f occupied; then echo '已有会话密钥' >&2; exit 7; fi
echo '已加密导入本次会话'
""")
        self.interpreter.chmod(0o755)

    def launch(self, *args):
        result = subprocess.run(
            [str(self.launcher), *args], cwd=self.cwd, input="fixture-only\n",
            text=True, capture_output=True, timeout=5,
            env={name: "fixture-only" for name in
                 ("GLM_API_KEY", "WIFI_SSID", "WIFI_PASSWORD", "PYTHONPATH", "PYTHONHOME")})
        self.assertNotIn("fixture-only", result.stdout + result.stderr)
        return result

    def test_executable_from_another_directory(self):
        self.assertTrue(LAUNCHER.stat().st_mode & 0o100)
        result = self.launch()
        self.assertEqual(result.returncode, 0)
        self.assertIn("已加密导入", result.stdout)
        self.assertEqual((self.launcher.parent / "calls").read_text(), "模拟导入\n")

    def test_preserves_existing_refusal_without_retry(self):
        (self.launcher.parent / "occupied").touch()
        result = self.launch()
        self.assertEqual(result.returncode, 7)
        self.assertIn("已有会话密钥", result.stderr)
        self.assertEqual((self.launcher.parent / "calls").read_text(), "模拟导入\n")

    def test_rejects_arguments_and_missing_tools(self):
        self.assertNotEqual(self.launch("--device-id", "fixture-only").returncode, 0)
        self.runner.unlink()
        self.assertIn("找不到项目的调试工具", self.launch().stderr)
        self.runner.touch()
        self.interpreter.chmod(0o644)
        self.assertNotEqual(self.launch().returncode, 0)
        self.assertFalse((self.launcher.parent / "calls").exists())
