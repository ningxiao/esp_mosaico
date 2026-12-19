"""Offline host tests for firmware wire formats and request/response handling."""

from io import BytesIO
from pathlib import Path
import subprocess
import tempfile
import wave

HERE = Path(__file__).resolve().parent
SDK = HERE.parent
PROJECTS = SDK.parent.parent / "projects"


def main():
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / "test"
        cmd = [
            "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-I", str(HERE), "-I", str(SDK / "include"), "-I", str(SDK),
            str(SDK / "ms_wire.c"), "-o", str(exe),
        ]
        subprocess.run([*cmd, str(HERE / "wire_test.c")], check=True)
        with wave.open(BytesIO(subprocess.check_output([exe]))) as wav:
            assert wav.getparams()[:4] == (1, 2, 16000, 15 * 16000)
        print("PASS ms_direct: key format, action bounds and mono WAV header", flush=True)

        cjson = next(PROJECTS.glob("*/managed_components/espressif__cjson/cJSON/cJSON.c"), None)
        if not cjson:
            print("SKIP ms_direct JSON integration: run ESP-IDF reconfigure to cache cJSON")
            return
        subprocess.run([
            *cmd, "-I", str(cjson.parent), str(cjson),
            str(SDK / "ms_client.c"), str(HERE / "client_test.c"),
        ], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main()
