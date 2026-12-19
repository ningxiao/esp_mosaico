"""Cross-check the fixed theatre layout against the checked-in partition CSV."""

import csv
import hashlib
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from check_layout import verify_table


def make_table(entries):
    # Recompute the IDF checksum even for edited layouts. A valid checksum alone
    # must never allow an unexpected change to a system reservation.
    digest = hashlib.md5(entries, usedforsecurity=False).digest()
    return (entries + b"\xeb\xeb" + b"\xff" * 14 + digest).ljust(4096, b"\xff")


class LayoutTests(unittest.TestCase):
    def setUp(self):
        kinds = {"data": 1, "app": 0}
        subtypes = {"ota": 0, "phy": 1, "nvs": 2, "coredump": 3, "ota_0": 0x10, "test": 0x20, "0x40": 0x40}
        rows = (ROOT / "projects/christmas_ai/partitions.csv").read_text().splitlines()
        entries = bytearray()
        for row in csv.reader(rows):
            if not row or row[0].startswith("#"):
                continue
            name, kind, subtype, start, size, flags = (cell.strip() for cell in row)
            self.assertEqual(flags, "")
            entries.extend(struct.pack(
                "<HBBII16sI", 0x50AA, kinds[kind], subtypes[subtype],
                int(start, 0), int(size, 0), name.encode(), 0,
            ))
        self.assertEqual(len(entries), 8 * 32)
        self.entries = bytes(entries)

    def test_all_partition_fields(self):
        verify_table(make_table(self.entries))
        for index in range(8):
            for offset in (0, 2, 3, 4, 8, 12, 28):
                with self.subTest(partition=index, field_offset=offset):
                    edited = bytearray(self.entries)
                    edited[32 * index + offset] ^= 1
                    with self.assertRaises(SystemExit):
                        verify_table(make_table(bytes(edited)))

    def test_count_checksum_and_padding(self):
        table = make_table(self.entries)
        for name, edited in {
            "missing partition": make_table(self.entries[:-32]),
            "duplicate partition": make_table(self.entries + self.entries[:32]),
            "short": table[:-1],
            "long": table + b"\xff",
            "checksum": table[:272] + bytes(16) + table[288:],
            "padding": table[:-1] + b"\x00",
        }.items():
            with self.subTest(name=name), self.assertRaises(SystemExit):
                verify_table(edited)


if __name__ == "__main__":
    unittest.main()
