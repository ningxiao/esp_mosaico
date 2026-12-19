"""Compare the same source art under both encoding profiles, entirely offline."""
import re
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from media import COUNTS, OUT, device_pack, encode_device, ffmpeg, original

BEFORE = OUT.parent / "quality" / "before"
PREVIEW = OUT.parent / "lvgl" / "quality.png"
SAMPLES = [20, 67, 30, 122, 61]


def run(*args, data=None):
    return subprocess.run(
        ["ffmpeg", "-nostdin", "-v", "error", "-y", *args],
        input=data, stdout=subprocess.PIPE, check=True,
    ).stdout


def compare(clips, old, new, work):
    # Only the uncompressed Lanczos downscale of the source is used as reference.
    ref = work / "source.mjpg"
    ref.write_bytes(b"".join(sum(clips, [])))
    scores = []
    for frames in [old, new]:
        stat = work / "ssim.txt"
        run("-f", "mjpeg", "-framerate", "18", "-i", "pipe:0",
            "-f", "mjpeg", "-framerate", "18", "-i", ref, "-filter_complex",
            f"[1:v]scale=320:320:flags=lanczos,format=yuvj420p[r];[0:v][r]ssim=stats_file={stat}",
            "-f", "null", "-", data=b"".join(frames))
        values = [float(x) for x in re.findall(r" Y:([0-9.]+)", stat.read_text())]
        if len(values) != sum(COUNTS):
            raise ValueError("Incomplete SSIM scores")
        scores.append(values)
    start = 0
    for i, count in enumerate(COUNTS):
        a, b = (sum(row[start:start+count]) / count for row in scores)
        print(f"{i+1}  Y-SSIM  {a:.6f} -> {b:.6f}")
        start += count
    print("All  Y-SSIM ", " -> ".join(f"{sum(v) / len(v):.6f}" for v in scores))


def main(art):
    BEFORE.mkdir(parents=True, exist_ok=True)
    PREVIEW.parent.mkdir(parents=True, exist_ok=True)
    clips = list(original())
    prior = [encode_device(frames, baseline=True) for frames in clips]
    (BEFORE / "snow.bin").write_bytes(device_pack(prior))
    old = sum(prior, [])
    raw = (OUT / "snow.bin").read_bytes()
    new = []
    for i, previous in enumerate(old):
        pos, size = struct.unpack_from("<II", raw, 8 + 8*i)
        if size > len(previous):
            raise ValueError(f"Frame {i} reads more bytes than before")
        new.append(raw[pos:pos+size])
    with TemporaryDirectory(dir=BEFORE) as tmp:
        compare(clips, old, new, Path(tmp).relative_to(Path.cwd()))
    run("-i", art, "-vf", "scale=320:320:flags=lanczos", "-pix_fmt", "rgb565le",
        "-f", "rawvideo", BEFORE / "jiangnan.rgb565")
    # Show selected decoded frames side-by-side with the same 1.5x display scaling.
    # Do not include the LVGL controls or lamp, so neither obscures the source.
    pairs = []
    start = 0
    for n, offset in zip(COUNTS, SAMPLES):
        pairs.extend([old[start + offset], new[start + offset]])
        start += n
    pixels = ffmpeg(pairs, "-pix_fmt", "rgb565le", "-f", "rawvideo", "pipe:1")
    pixels += b"".join((folder / "jiangnan.rgb565").read_bytes() for folder in (BEFORE, OUT))
    if len(pixels) != 12 * 320 * 320 * 2:
        raise ValueError("Incomplete comparison image")
    run("-f", "rawvideo", "-pix_fmt", "rgb565le", "-s", "320x320", "-i", "pipe:0",
        "-vf", "scale=480:480:flags=neighbor,format=rgb24,tile=2x6:padding=3:color=0x142525",
        "-frames:v", "1", PREVIEW, data=pixels)
    print("Left = before, right = after ·", PREVIEW)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
