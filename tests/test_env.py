import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from local_env import read_env, valid_wifi


class Environment(unittest.TestCase):
    def test_selection_and_quotes(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / ".env"
            path.write_text('export WIFI_PASSWORD="hello # world"\nGLM_API_KEY=mock-key # comment\n')
            self.assertEqual(read_env(path)["WIFI_PASSWORD"], "hello # world")
            self.assertEqual(read_env(path, prefixes=("GLM_",)), {"GLM_API_KEY": "mock-key"})
            for malformed in ["GLM_API_KEY=1\nGLM_API_KEY=2", 'GLM_API_KEY="', "broken line"]:
                path.write_text(malformed)
                with self.assertRaises(ValueError):
                    read_env(path)

    def test_vibe_wifi_bounds(self):
        self.assertTrue(valid_wifi({"WIFI_SSID": "open"}))
        self.assertFalse(valid_wifi({"WIFI_SSID": "雪" * 11}))
        for password, ok in [("short", False), ("a" * 8, True), ("a" * 64, True), ("g" * 64, False)]:
            self.assertEqual(valid_wifi({"WIFI_SSID": "test", "WIFI_PASSWORD": password}), ok)
