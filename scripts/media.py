"""Rebuild local-only media. No application binary is executed or copied."""

import hashlib
import json
import struct
import subprocess
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "artifacts/media"
REFERENCE = ROOT / "irisfws/6bea7bca88d3.irisfw"
DIGEST = "a05f0aefdc515f9f7987d6c418fe07eabb3efd708d794fa61c940d3c2662e2b4"
COUNTS = [95, 91, 72, 199, 90]
# Baseline resource budgets from the original 320 px / Q7 build, including alignment.
MAX_PACK = 8_445_760
MAX_FRAME = 20_693
WEB_FILTER = "unsharp=5:5:0.20:5:5:0"


def original():
    if not REFERENCE.is_file():
        raise SystemExit(f"请将个人参考包放在 {REFERENCE}")
    if hashlib.sha256(REFERENCE.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("Unexpected reference file")
    with ZipFile(REFERENCE) as package:
        for c in json.loads(package.read("manifest.json"))["components"]:
            data = package.read(c["file"])
            if len(data) != c["size"] or hashlib.sha256(data).hexdigest() != c["sha256"]:
                raise ValueError("Invalid image")
        data = package.read("xmas_vid.bin")
    if struct.unpack_from("<4sII", data) != (b"DIVX", 5, sum(COUNTS)):
        raise ValueError("Unexpected index")
    for i, count in enumerate(COUNTS):
        start, n, w, h, fps, loop = struct.unpack_from("<IIHHHH", data, 16 + i * 16)
        if (start, n, w, h, fps, loop) != (sum(COUNTS[:i]), count, 384, 384, 18, int(i in (2, 4))):
            raise ValueError("Unexpected segment")
        frames = []
        for j in range(start, start + n):
            p, size = struct.unpack_from("<II", data, 96 + j * 8)
            frame = data[p : p + size]
            if not (frame.startswith(b"\xff\xd8") and frame.endswith(b"\xff\xd9")):
                raise ValueError("Truncated JPEG")
            frames.append(frame)
        yield frames


def ffmpeg(frames, *args):
    return subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "mjpeg",
            "-framerate",
            "18",
            "-i",
            "pipe:0",
            "-an",
            *args,
        ],
        input=b"".join(frames),
        check=True,
        stdout=subprocess.PIPE,
    ).stdout


def device_pack(clips):
    # Fixed-size little endian index shared with device/video.c, DMA-aligned JPEG payloads.
    offsets = []
    buf = bytearray(4480)
    for clip in clips:
        for frame in clip:
            offsets.append((len(buf), len(frame)))
            buf.extend(frame)
            buf.extend(bytes(-len(buf) % 16))
    struct.pack_into("<4sI", buf, 0, b"SNW1", len(offsets))
    for i, entry in enumerate(offsets):
        struct.pack_into("<II", buf, 8 + i * 8, *entry)
    return buf


def encode_device(frames, *, baseline=False):
    # Limit sharpening to luma. Adaptive Huffman tables recover space without
    # increasing the RGB565 buffers, JPEG dimensions or decoder work per pixel.
    vf = "scale=320:320:flags=lanczos"
    if not baseline:
        vf += ",unsharp=5:5:0.10:5:5:0"
    seq = ffmpeg(
        frames, "-vf", vf, "-pix_fmt", "yuvj420p", "-threads", "1",
        "-huffman", "default" if baseline else "optimal",
        "-q:v", "7", "-c:v", "mjpeg", "-f", "mjpeg", "pipe:1",
    )
    split = seq.split(b"\xff\xd9")
    if split.pop() or len(split) != len(frames) or not all(f.startswith(b"\xff\xd8") for f in split):
        raise ValueError("Frame conversion failed")
    return [frame + b"\xff\xd9" for frame in split]


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    clips = list(original())
    (OUT / "cold.jpg").write_bytes(clips[1][0])
    for i, frames in enumerate(clips):
        (OUT / f"{i}.jpg").write_bytes(frames[[20, 67, 30, 122, 61][i]])
        ffmpeg(
            frames,
            "-vf",
            WEB_FILTER,
            "-c:v",
            "libx264",
            "-preset",
            "slow",
            "-refs",
            "3",
            "-crf",
            "16",
            "-pix_fmt",
            "yuv420p",
            "-movflags",
            "+faststart",
            OUT / f"{i}.mp4",
        )
    ffmpeg(
        sum(clips, []),
        "-vf",
        WEB_FILTER,
        "-c:v",
        "libx264",
        "-crf",
        "18",
        "-pix_fmt",
        "yuv420p",
        "-movflags",
        "+faststart",
        OUT / "preview.mp4",
    )
    converted = [encode_device(frames) for frames in clips]
    buf = device_pack(converted)
    peak = max(len(f) for scene in converted for f in scene)
    if len(buf) > MAX_PACK or peak > MAX_FRAME:
        raise SystemExit("JPEG size exceeds playback budget")
    print(f"{sum(COUNTS)} frames, 320px Q7, {len(buf):,} bytes, peak {peak:,}")
    (OUT / "snow.bin").write_bytes(buf)


if __name__ == "__main__":
    build()
