"""Verify the specific 16 MiB theatre layout in a locally built Iris archive."""

import hashlib
import json
import struct
import sys
from pathlib import Path
from zipfile import ZipFile

# Pin all system reservations, including shared settings and Recovery. Entries
# are in flash order as (type, subtype, offset, capacity), with no flags.
PARTITIONS = {
    b"otadata": (1, 0x00, 0x9000, 0x2000),
    b"phy_init": (1, 0x01, 0xB000, 0x1000),
    b"sysmeta": (1, 0x02, 0xC000, 0x14000),
    b"vibe_mode": (0, 0x20, 0x20000, 0x1C0000),
    b"coredump": (1, 0x03, 0x1E0000, 0x20000),
    b"nvs": (1, 0x02, 0x200000, 0x10000),
    b"main_app": (0, 0x10, 0x210000, 0x4F0000),
    b"snow": (1, 0x40, 0x700000, 0x900000),
}
IMAGES = {
    "partition-table.bin": ("partition_table", 0x8000, 0x1000),
    "ota_0.bin": ("application", *PARTITIONS[b"main_app"][2:]),
    "snow.bin": ("data", *PARTITIONS[b"snow"][2:]),
}


def require(ok):
    if not ok:
        raise SystemExit("剧场镜像布局、版本或大小不符合预期")


def verify_table(table):
    # Compare the exact IDF on-flash format, including zero flags, the fixed
    # checksum record and erased padding. SHA-256 covers the package separately.
    entries = b"".join(
        struct.pack("<HBBII16sI", 0x50AA, typ, subtype, offset, size, label, 0)
        for label, (typ, subtype, offset, size) in PARTITIONS.items()
    )
    marker = b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(entries, usedforsecurity=False).digest()
    require(table == (entries + marker).ljust(IMAGES["partition-table.bin"][2], b"\xff"))


def verify(path):
    with ZipFile(path) as z:
        meta = json.loads(z.read("manifest.json"))
        require(meta["target"] == {"chip_id": 32, "flash_size": 0x1000000})
        table = z.read("partition-table.bin")
        require(hashlib.sha256(table).hexdigest() == meta["target_layout_sha256"])
        verify_table(table)
        require(len(meta["components"]) == len(IMAGES))
        require({x["file"] for x in meta["components"]} == IMAGES.keys())
        for item in meta["components"]:
            kind, target, capacity = IMAGES[item["file"]]
            blob = z.read(item["file"])
            require((item["kind"], item["target_offset"]) == (kind, target))
            require(0 < len(blob) == item["size"] <= capacity)
            require(hashlib.sha256(blob).hexdigest() == item["sha256"])
            if kind == "application":
                # esp_app_desc_t follows the 24-byte image and 8-byte segment headers.
                require(blob[0] == 0xE9 and blob[48:80].split(b"\0")[0] == meta["release"].encode())
            print(f"{kind:17s} 0x{target:06x} {len(blob):>9,d} / {capacity:>9,d} B")
    print(f"{meta['release']} · {path.stat().st_size:,} B · 无 Recovery 镜像写入目标")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
