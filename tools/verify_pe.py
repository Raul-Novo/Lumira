# SPDX-License-Identifier: MIT
"""Validate Lúmira's fixed-address PE32+ boot contract."""

import argparse
import json
from pathlib import Path
import struct


def verify(data: bytes) -> dict:
    """Raise ValueError on malformed or unsupported images; return metadata."""
    def read(fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(data):
            raise ValueError("Truncated PE structure")
        return struct.unpack_from(fmt, data, offset)

    if data[:2] != b"MZ":
        raise ValueError("Missing DOS signature")
    pe, = read("<I", 0x3c)
    if pe % 8 or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("Invalid PE signature/alignment")
    machine, count, _, _, _, opt_size, flags = read("<HHIIIHH", pe + 4)
    opt = pe + 24
    magic, = read("<H", opt)
    entry, = read("<I", opt + 16)
    base, = read("<Q", opt + 24)
    alignment, file_alignment = read("<II", opt + 32)
    image_size, headers = read("<II", opt + 56)
    subsystem, dll_flags = read("<HH", opt + 68)
    directories, = read("<I", opt + 108)
    if (machine != 0x8664 or magic != 0x20b or opt_size < 240
            or subsystem != 1 or base != 0xffffffff80000000
            or alignment != 4096 or file_alignment != 512
            or not flags & 1 or not flags & 2 or dll_flags & 0x40
            or directories < 16
            or not 0 < count <= 16
            or not 0 < headers <= min(image_size, len(data), 4096)):
        raise ValueError("PE violates the fixed x64 native boot contract")
    for index in (1, 5, 9, 12, 13, 14):
        if read("<II", opt + 112 + index * 8) != (0, 0):
            raise ValueError("Unexpected PE runtime directory")
    sections = []
    last_end = headers
    executable_entry = False
    requests = None
    for index in range(count):
        offset = opt + opt_size + index * 40
        name, virtual_size, rva, raw_size, raw = read("<8sIIII", offset)
        characteristics, = read("<I", offset + 36)
        name = name.rstrip(b"\0").decode("ascii")
        if (rva % alignment or rva < last_end
                or rva + virtual_size > image_size
                or raw + raw_size > len(data) or raw % file_alignment
                or characteristics & 0xa0000000 == 0xa0000000):
            raise ValueError("Invalid section extent or writable code")
        if (name in (".rdata", ".pdata")
                and characteristics & 0xe0000000 != 0x40000000):
            raise ValueError("Constant/unwind data must be read-only and NX")
        last_end = rva + virtual_size
        if rva <= entry < last_end and characteristics & 0x20000000:
            executable_entry = True
        if name == ".lmreq":
            if not characteristics & 0x80000000:
                raise ValueError("Requests must be writable")
            requests = data[raw:raw + min(raw_size, virtual_size)]
        sections.append({"name": name, "rva": rva, "size": virtual_size,
                         "characteristics": hex(characteristics)})
    if not executable_entry or requests is None:
        raise ValueError("Missing executable entry or Limine requests")
    start = struct.pack("<4Q", 0xf6b8f4b39de7d1ae, 0xfab91a6940fcb9cf,
                        0x785c6ed015d3e316, 0x181e920a7852b9d9)
    end = struct.pack("<2Q", 0xadc0e0531bb10d03, 0x9572709f31764c62)
    revision = struct.pack("<3Q", 0xf9562b2d5c95a6c8, 0x6a7b384944536bdc, 6)
    if (not requests.startswith(start) or requests.count(start) != 1
            or requests.count(end) != 1 or requests.find(end) % 8
            or revision not in requests[32:requests.find(end)]):
        raise ValueError("Invalid Limine delimiter/revision placement")
    if not read("<II", opt + 112 + 3 * 8)[1]:
        raise ValueError("Missing C unwind metadata")
    return {"format": "PE32+", "machine": "AMD64", "base": hex(base),
            "entry_rva": hex(entry), "imports": [], "relocations": "fixed",
            "sections": sections}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    report = verify(args.image.read_bytes())
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        text = json.dumps(report, indent=2) + "\n"
        args.report.write_text(text, encoding="utf-8")
    print(f"PE verified: {args.image}; entry={report['entry_rva']}; imports=0")


if __name__ == "__main__":
    main()
