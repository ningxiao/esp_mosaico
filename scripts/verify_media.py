"""Offline integrity checks for existing simulator clips and ESP-S31 JPEG frames."""

from fractions import Fraction
import json
import struct
import subprocess
import sys

from media import COUNTS, MAX_FRAME, MAX_PACK, OUT

FPS = 18
# Mirror the SNW1 reader in projects/christmas_ai/main/video.c.
DATA_START, MAX_JPEG, MAX_IMAGE = 4480, 128 * 1024, 9 * 1024 * 1024


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def probe(source, *, jpeg=False):
    flags = ["-f", "mjpeg", "-framerate", str(FPS), "-i", "pipe:0"] if jpeg else [str(source)]
    result = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-protocol_whitelist",
            "pipe" if jpeg else "file",
            "-count_frames",
            "-show_entries",
            "stream=codec_name,avg_frame_rate,time_base,duration_ts,nb_frames,nb_read_frames"
            ":frame=pts,width,height,pix_fmt",
            "-of",
            "json",
            *flags,
        ],
        input=source if jpeg else None,
        capture_output=True,
        check=True,
        timeout=45,
    )
    require(
        not result.stderr.strip(), f"ffprobe 解码异常：{result.stderr.decode(errors='replace')[:300]}"
    )
    metadata = json.loads(result.stdout)
    require(len(metadata["streams"]) == 1, "需要单个无声视频轨道")
    return metadata["streams"][0], metadata["frames"]


def check_mp4(path, expected, side=384, fps=FPS):
    stream, frames = probe(path)
    period = Fraction(stream["time_base"])
    require(
        stream["codec_name"] == "h264" and Fraction(stream["avg_frame_rate"]) == fps,
        f"{path.name} 编码或帧率不匹配",
    )
    require(
        int(stream["nb_frames"]) == int(stream["nb_read_frames"]) == len(frames) == expected
        and period * stream["duration_ts"] == Fraction(expected, fps),
        f"{path.name} 帧数或时长不匹配",
    )
    for i, frame in enumerate(frames):
        require(
            frame["width"] == frame["height"] == side
            and frame["pix_fmt"] in ("yuv420p", "yuvj420p")
            and frame["pts"] * period == Fraction(i, fps),
            f"{path.name} 第 {i} 帧尺寸、色度或时间戳错误",
        )
    print(f"{path.name}  H.264  {side}×{side}  {fps} fps  {expected} 帧  {expected / fps:.3f} s")


def check_snow(image):
    require(DATA_START <= len(image) <= min(MAX_IMAGE, MAX_PACK), "动画分区文件尺寸错误")
    require(struct.unpack_from("<4sI", image) == (b"SNW1", sum(COUNTS)), "SNW1 头或帧数错误")
    require(not any(image[8 + 8 * sum(COUNTS) : DATA_START]), "帧表保留区域不为空")
    next_pos = DATA_START
    payload = bytearray()
    largest = 0
    for i in range(sum(COUNTS)):
        pos, size = struct.unpack_from("<II", image, 8 + 8 * i)
        require(
            pos == next_pos and pos % 16 == 0 and 128 <= size <= min(MAX_JPEG, MAX_FRAME) and pos + size <= len(image),
            f"第 {i} 帧索引越界、未对齐或重叠",
        )
        frame = image[pos : pos + size]
        require(
            frame.startswith(b"\xff\xd8")
            and frame.endswith(b"\xff\xd9")
            and b"\xff\xc0\x00\x11\x08" in frame
            and b"\xff\xda" in frame,
            f"第 {i} 帧并非 8 位基线 JPEG",
        )
        next_pos = (pos + size + 15) & ~15
        require(not any(image[pos + size : next_pos]), f"第 {i} 帧对齐填充错误")
        largest = max(size, largest)
        payload.extend(frame)
    require(next_pos == len(image), "末帧后数据不符")
    stream, frames = probe(payload, jpeg=True)
    require(
        stream["codec_name"] == "mjpeg" and len(frames) == int(stream["nb_read_frames"]) == sum(COUNTS),
        "JPEG 解码帧数不匹配",
    )
    side = frames[0]["width"]
    require(side == 320, "设备端 JPEG 未保持 320×320")
    require(
        all(
            f["width"] == f["height"] == side and f["pix_fmt"] in ("yuvj420p", "yuv420p")
            for f in frames
        ),
        "JPEG 帧尺寸或色度不一致",
    )
    print(
        f"snow.bin  SNW1  {side}×{side}  {len(frames)} 帧  最大帧 {largest:,} B  "
        f"{len(image):,} B / {MAX_IMAGE:,} B"
    )


def main():
    for i, count in enumerate(COUNTS):
        check_mp4(OUT / f"{i}.mp4", count)
    check_mp4(OUT / "preview.mp4", sum(COUNTS))
    check_mp4(OUT / "5.mp4", 240, 320, 30)
    check_mp4(OUT / "dim.mp4", 240, 320, 30)
    require((OUT / "jiangnan.rgb565").stat().st_size == 204800, "灯会原画尺寸错误")
    with (OUT / "snow.bin").open("rb") as f:
        check_snow(f.read(MAX_IMAGE + 1))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, ZeroDivisionError, subprocess.SubprocessError) as exc:
        sys.exit(f"素材校验失败：{exc}")
