"""Offline leak/manifest gate, complementary to mosaico.py project validate.

Accept an Iris update or an Ideas release containing a single Iris update.
Never extract members, evaluate .env, echo user inputs or upload a package.
"""

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import stat
import struct
import sys
import zipfile

if __package__:
    from .local_env import read_env
else:
    from local_env import read_env

ROOT = Path(__file__).resolve().parents[1]
MIB = 1024 * 1024
# Only nonpersonal options safe to compile into an application.
PUBLIC = {
    "GLM_CHAT_MODEL",
    "GLM_REASONING_MODEL",
    "GLM_ASR_MODEL",
    "GLM_TTS_MODEL",
    "GLM_TTS_VOICE",
    "GLM_REALTIME_MODEL",
    "AI_LIVE",
    "APP_ENV",
    "LOG_LEVEL",
}
LOCAL_MEDIA = (
    "snow.bin",
    "cold.jpg",
    "preview.mp4",
    *(f"{n}.{ext}" for n in range(5) for ext in ("jpg", "mp4")),
    *(f"start{n}.jpg" for n in range(5)),  # Swipe previews generated from the reference clips.
)
SENSITIVE = re.compile(
    # TLS libraries contain standalone, NUL-terminated PEM format markers.
    rb"-----BEGIN [A-Z ]*PRIVATE KEY-----(?!\x00)|Bearer [a-zA-Z0-9._~-]{16,}"
    rb"|(?:GLM_API_KEY|WIFI_PASSWORD|WIFI_SSID)[ \t]*=[ \t]*[^\x00\s]+",
    re.I,
)


class Blocked(Exception):
    """Only static diagnostic text may be included."""


def require(valid, reason="清单结构、大小或 SHA-256 校验失败"):
    if not valid:
        raise Blocked(reason)


def private_values(path):
    return {value.encode() for key, value in read_env(path).items() if key not in PUBLIC and value}


def unique_pairs(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), "清单中有重复字段")
    return result


def descriptors(tree):
    if isinstance(tree, dict):
        if "path" in tree:
            yield tree
        else:
            for child in tree.values():
                yield from descriptors(child)
    elif isinstance(tree, list):
        for child in tree:
            yield from descriptors(child)


def inspect_package(raw, firmware, values, excluded):
    # Two bounded levels only (market ZIP -> firmware). Block opaque archives
    # in attachments rather than recursively decompressing arbitrary files.
    limit = (32 if firmware else 100) * MIB
    entries_limit = 16 if firmware else 512
    require(0 < len(raw) <= limit, "包文件超限")
    require(not any(value in raw for value in values), "检测到本地私有配置")
    # Bound central directory allocation *before* ZipFile builds its index.
    # The project uses unencrypted, single-volume, ordinary ZIPs without ZIP64.
    end = raw.rfind(b"PK\x05\x06", max(0, len(raw) - 65557))
    require(end >= 0 and end + 22 <= len(raw), "归档尾记录无效")
    disk, start, count, total, size, offset, comment = struct.unpack_from("<4H2IH", raw, end + 4)
    require(
        disk == start == 0
        and count == total
        and 0 < count <= entries_limit
        and size <= entries_limit * 1024
        and end + 22 + comment == len(raw)
        and offset + size == end,
        "压缩包目录超限或格式不支持",
    )
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        entries = z.infolist()
        require(len(entries) == count, "压缩包条目数不一致")
        require(sum(item.file_size for item in entries) <= limit, "解压大小超限")
        seen, sizes = set(), {}
        for item in entries:
            name = item.orig_filename
            simple = name.rstrip("/").lower()
            require(
                name == item.filename
                and len(name) <= 192
                and simple not in seen
                and re.fullmatch(
                    r"[a-z0-9][a-z0-9._-]{0,63}(?:/[a-z0-9][a-z0-9._-]{0,63}){0,3}", simple
                )
                and name.isascii(),
                "禁止隐藏文件、重复条目或不安全路径",
            )
            seen.add(simple)
            kind = stat.S_IFMT(item.external_attr >> 16)
            require(
                kind in (0, stat.S_IFDIR if item.is_dir() else stat.S_IFREG)
                and not item.flag_bits & 0x41
                and item.compress_type in (0, 8),
                "禁止链接、加密或不支持的压缩格式",
            )
            if item.is_dir():
                require(not firmware and not item.file_size, "无效目录")
                continue
            require(
                not simple.endswith((".log", ".pem", ".key", ".secret", ".local", ".env", ".dmp"))
                and not re.search(
                    r"(^|/)(logs?|secrets|credentials|sdkconfig)([./]|$)|\.log\.\d+$", simple
                ),
                "禁止本地配置、日志或凭据文件",
            )
            sizes[name] = item.file_size
        require(len(sizes) <= (16 if firmware else 164), "压缩包文件数超限")
        require(0 < sizes.get("manifest.json", 0) <= (3072 if firmware else 65536))
        manifest_bytes = z.read("manifest.json")
        check_bytes(manifest_bytes, values)
        manifest = json.loads(manifest_bytes.decode("utf-8"), object_pairs_hook=unique_pairs)
        require(isinstance(manifest, dict))
        if firmware:
            require(manifest["schema"] == "esp-iris-system-update/0.2")
            files, field = manifest["components"], "file"
            require(isinstance(files, list) and 2 <= len(files) <= 8)
            kinds = [f["kind"] for f in files]
            require(
                kinds[0] == "partition_table"
                and kinds.count("partition_table") == 1
                and kinds.count("application") == 1
                and set(kinds) <= {"application", "data", "partition_table"}
            )
            require(files[0]["sha256"] == manifest["target_layout_sha256"])
        else:
            require(manifest["schema"] == "mosaico-ideas/release/1")
            files = [
                manifest["firmware"],
                *descriptors(manifest["website"]),
                *descriptors(manifest["device"]),
            ]
            field = "path"
            require(files[0][field].endswith(".irisfw"))
        declared = {f[field] for f in files}
        require(
            len(declared) == len(files) and declared == set(sizes) - {"manifest.json"},
            "压缩包存在未申报、重复或缺失的文件",
        )
        for index, descriptor in enumerate(files):
            name = descriptor[field]
            inner = not firmware and index == 0
            require(type(descriptor["size"]) is int and descriptor["size"] == sizes[name] > 0)
            require(not firmware or sizes[name] <= 16 * MIB)
            with z.open(name) as reader:
                content = reader.read(sizes[name] + 1)
            digest = hashlib.sha256(content).hexdigest()
            require(len(content) == sizes[name] and digest == descriptor["sha256"])
            if inner:
                inspect_package(content, True, values, excluded)
                continue
            check_bytes(content, values)
            require(
                not name.lower().endswith((".zip", ".irisfw", ".7z", ".rar", ".tar", ".gz"))
                and not zipfile.is_zipfile(io.BytesIO(content)),
                "禁止额外嵌套压缩包",
            )
            if excluded is not None:
                require(b"MS-GLM-USB-1" not in content, "含 USB 调试会话入口，禁止市场发布")
                require(
                    name.lower().split("/")[-1] not in ("snow.bin", "xmas_vid.bin")
                    and not content.startswith((b"SNW1", b"DIVX\x05\x00\x00\x00"))
                    and digest not in excluded,
                    "含本地参考素材，禁止市场发布",
                )


def check_bytes(content, values):
    require(
        not any(value in content for value in values) and not SENSITIVE.search(content),
        "检测到本地配置或疑似凭据",
    )


def check(package, *, local=False, root=ROOT):
    """Raise Blocked on malformed content. Do not log exceptions from parsers."""
    try:
        package = Path(package)
        firmware = package.suffix.lower() == ".irisfw"
        require(firmware or package.suffix.lower() == ".zip", "仅接受 .irisfw 或市场 ZIP")
        require(package.is_file(), "找不到输入文件")
        values = private_values(root / ".env")
        excluded = None
        if not local:
            excluded = set()
            artifacts = root / "artifacts"
            assets = [artifacts / "media" / filename for filename in LOCAL_MEDIA]
            assets.extend(artifacts.glob("*-lvgl.png"))
            assets.extend((artifacts / "lvgl").glob("*.png"))
            assets.extend((artifacts / "lvgl").glob("*.mp4"))
            assets.extend((artifacts / "lvgl").glob("*.gif"))
            for asset in assets:
                if asset.is_file():
                    with asset.open("rb") as stream:
                        digest = hashlib.sha256()
                        while chunk := stream.read(MIB):
                            digest.update(chunk)
                        excluded.add(digest.hexdigest())
        with package.open("rb") as stream:
            raw = stream.read((32 if firmware else 100) * MIB + 1)
        inspect_package(raw, firmware, values, excluded)
    except Blocked:
        raise
    except Exception:
        # ZIP names and parser errors may contain sensitive data.
        raise Blocked("无法验证文件、清单或本地配置") from None


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--local", action="store_true", help="仅本地测试，允许参考动画")
    args = cli.parse_args()
    try:
        check(args.package, local=args.local)
    except Blocked as error:
        print(f"BLOCKED · {error}", file=sys.stderr)
        return 1
    print(
        "OK · 本地检查通过，仅供测试"
        if args.local
        else "OK · 发布前泄露与清单检查通过，仍须执行官方校验"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
