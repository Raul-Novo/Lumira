# SPDX-License-Identifier: MIT
"""Build a disposable GPT/FAT32 ESP image using only Python 3.13 stdlib.

This is a host image packer, not a kernel filesystem driver. It supports only
the fixed tree below, 512-byte clusters, and fresh images beneath build/.
"""

import argparse
import hashlib
from pathlib import Path
import struct
import uuid
import zlib

ROOT = Path(__file__).resolve().parents[1]
SECTOR = 512
SECTORS = 196608  # 96 MiB.
FAULT_MODES = ("ud2", "bp", "pf", "df", "ro", "nx", "unmap", "guard-low", "guard-high")
ESP_START = 2048
ESP_END = SECTORS - 34
MAX_WALLPAPER_BYTES = 12 + 4096 * 4096 * 3
MAX_NATIVE_IMAGE_BYTES = 16 * 1024 * 1024
RESOLUTIONS = ("1024x768", "1600x900")
DESKTOP_SCALES = (0, 100, 125, 150, 175, 200)


def directory_entry(short_name, cluster, size=0, directory=False):
    if len(short_name) != 11:
        raise ValueError("FAT short names require exactly 11 bytes")
    entry = bytearray(32)
    entry[:11] = short_name
    entry[11] = 0x10 if directory else 0x20
    struct.pack_into("<H", entry, 20, cluster >> 16)
    struct.pack_into("<HI", entry, 26, cluster & 0xffff, size)
    return bytes(entry)


def long_name_entries(name, short_name):
    checksum = 0
    for byte in short_name:
        checksum = (((checksum & 1) << 7) + (checksum >> 1) + byte) & 0xff
    encoded = name.encode("utf-16le")
    units = list(struct.unpack(f"<{len(encoded) // 2}H", encoded)) + [0]
    units += [0xffff] * (-len(units) % 13)
    entries = []
    for index in range(len(units) // 13, 0, -1):
        entry = bytearray(32)
        entry[0] = index | (0x40 if index == len(units) // 13 else 0)
        entry[11] = 0x0f
        entry[13] = checksum
        chunk = units[(index - 1) * 13:index * 13]
        offsets = (1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30)
        for offset, unit in zip(offsets, chunk):
            struct.pack_into("<H", entry, offset, unit)
        entries.append(bytes(entry))
    return b"".join(entries)


def read_module(path, minimum, maximum):
    path = path.resolve()
    if not path.is_relative_to(ROOT / "build"):
        raise ValueError(f"{path.name} must be under build/")
    if not path.is_file() or not minimum <= path.stat().st_size <= maximum:
        raise ValueError(f"Unexpected module size for {path.name}")
    return path.read_bytes()


def module_config(filename, tag, content):
    digest = hashlib.blake2b(content).hexdigest()
    return (f"    module_path: boot():/{filename}#{digest}\n"
            f"    module_string: {tag}\n")


def make_image(
    kernel: Path, output: Path, smoke=False, fault=None, wallpaper=None,
    resolution="1024x768", reduced_motion=False, desktop_scale=0,
    user_probe=None, clock_service=None, clock_client=None,
):
    if resolution not in RESOLUTIONS:
        raise ValueError("Unsupported boot image resolution")
    if desktop_scale not in DESKTOP_SCALES:
        raise ValueError("Unsupported desktop scale")
    if (
        (fault is not None and (fault not in FAULT_MODES or smoke))
        or ((reduced_motion or desktop_scale) and (smoke or fault))
        or (user_probe is not None and not smoke)
    ):
        raise ValueError("Invalid or conflicting test mode")
    output = output.resolve()
    if not output.is_relative_to(ROOT / "build") or output.suffix != ".img":
        raise ValueError("Output must be a .img file under build/")
    if (wallpaper is not None or clock_service is not None) and (smoke or fault):
        raise ValueError("Boot tests use a minimal image without resources")
    if clock_client is not None and clock_service is None:
        raise ValueError("The clock client requires an installed clock service")
    if output.exists() and not output.is_file():
        raise ValueError("Output must be a regular file")
    image = bytearray(SECTORS * SECTOR)
    partition = ESP_START * SECTOR
    total = ESP_END - ESP_START + 1
    fat_sectors = (total * 4 + SECTOR - 1) // SECTOR
    clusters = total - 32 - 2 * fat_sectors
    if not 65525 <= clusters < 0x0ffffff5:
        raise ValueError("Invalid FAT32 cluster count")
    data_start = partition + (32 + 2 * fat_sectors) * SECTOR
    fat = bytearray(fat_sectors * SECTOR)
    struct.pack_into("<II", fat, 0, 0x0ffffff8, 0xffffffff)
    next_cluster = 2

    def allocate(content):
        nonlocal next_cluster
        count = max(1, (len(content) + SECTOR - 1) // SECTOR)
        first = next_cluster
        if first + count > clusters + 2:
            raise ValueError("ESP capacity exceeded")
        for current in range(first, first + count):
            following = (
                current + 1 if current + 1 < first + count else 0x0fffffff
            )
            struct.pack_into("<I", fat, current * 4, following)
        offset = data_start + (first - 2) * SECTOR
        image[offset:offset + len(content)] = content
        next_cluster += count
        return first

    root_cluster = allocate(b"")
    efi_cluster = allocate(b"")
    boot_cluster = allocate(b"")
    command = f"smoke-{fault}" if fault else ("smoke" if smoke else "")
    if reduced_motion:
        command = "reduced-motion"
    if desktop_scale:
        command = f"{command} desktop-scale={desktop_scale}".strip()
    config = ("timeout: 0\nserial: yes\n\n/Lúmira\n"
              "    protocol: limine\n    path: boot():/LUMIRA.EXE\n"
              f"    kaslr: no\n    resolution: {resolution}x32\n"
              f"    cmdline: {command}\n")
    wallpaper_data = None
    if wallpaper is not None:
        wallpaper_data = read_module(wallpaper, 12, MAX_WALLPAPER_BYTES)
        config += module_config(
            "WALLPAPR.BGR", "lumira-wallpaper-v1", wallpaper_data,
        )
    probe_data = None
    if user_probe is not None:
        probe_data = read_module(user_probe, 64, MAX_NATIVE_IMAGE_BYTES)
        config += module_config(
            "USERPROB.EXE", "lumira-user-probe-v1", probe_data,
        )
    clock_data = None
    if clock_service is not None:
        clock_data = read_module(clock_service, 64, MAX_NATIVE_IMAGE_BYTES)
        config += module_config(
            "CLOCKSVC.EXE", "lumira-clock-service-v1", clock_data,
        )
    client_data = None
    if clock_client is not None:
        client_data = read_module(clock_client, 64, MAX_NATIVE_IMAGE_BYTES)
        config += module_config(
            "CLOCKCLI.EXE", "lumira-clock-client-v1", client_data,
        )
    firmware = ROOT / "build/firmware"
    files = [
        (b"BOOTX64 EFI", (firmware / "BOOTX64.EFI").read_bytes()),
        (b"LUMIRA  EXE", kernel.read_bytes()),
        (b"LIMINE~1CON", config.encode("utf-8")),
        (b"LICENSE TXT", (firmware / "Limine.LICENSE").read_bytes()),
        (b"3RDPARTYTXT", (firmware / "Limine.3RDPARTY.md").read_bytes()),
        (b"FONTOFL TXT", (ROOT / "assets/fonts/inter/LICENSE.txt").read_bytes()),
    ]
    if wallpaper_data is not None:
        files.append((b"WALLPAPRBGR", wallpaper_data))
    if probe_data is not None:
        files.append((b"USERPROBEXE", probe_data))
    if clock_data is not None:
        files.append((b"CLOCKSVCEXE", clock_data))
    if client_data is not None:
        files.append((b"CLOCKCLIEXE", client_data))
    entries = [
        directory_entry(name, allocate(data), len(data))
        for name, data in files
    ]

    def write_directory(cluster, content):
        if len(content) >= SECTOR:
            raise ValueError("Directory exceeds one cluster")
        offset = data_start + (cluster - 2) * SECTOR
        image[offset:offset + len(content)] = content

    root_entries = (
        directory_entry(b"EFI        ", efi_cluster, directory=True)
        + entries[1] + long_name_entries("limine.conf", b"LIMINE~1CON")
        + b"".join(entries[2:])
    )
    efi_entries = (
        directory_entry(b".          ", efi_cluster, directory=True)
        + directory_entry(b"..         ", 0, directory=True)
        + directory_entry(b"BOOT       ", boot_cluster, directory=True)
    )
    boot_entries = (
        directory_entry(b".          ", boot_cluster, directory=True)
        + directory_entry(b"..         ", efi_cluster, directory=True)
        + entries[0]
    )
    write_directory(root_cluster, root_entries)
    write_directory(efi_cluster, efi_entries)
    write_directory(boot_cluster, boot_entries)
    for index in range(2):
        offset = partition + (32 + index * fat_sectors) * SECTOR
        image[offset:offset + len(fat)] = fat
    boot = bytearray(SECTOR)
    boot[:11] = b"\xeb\x58\x90LUMIRA  "
    struct.pack_into("<HBHBHHBHHHII", boot, 11, SECTOR, 1, 32, 2, 0, 0,
                     0xf8, 0, 63, 255, ESP_START, total)
    struct.pack_into("<IHHIHH", boot, 36,
                     fat_sectors, 0, 0, root_cluster, 1, 6)
    struct.pack_into("<BBBI11s8s", boot, 64, 0x80, 0, 0x29, 0x4c554d49,
                     b"LUMIRA ESP ", b"FAT32   ")
    boot[510:512] = b"\x55\xaa"
    fsinfo = bytearray(SECTOR)
    struct.pack_into("<I", fsinfo, 0, 0x41615252)
    free_clusters = clusters - (next_cluster - 2)
    struct.pack_into("<III", fsinfo, 484,
                     0x61417272, free_clusters, next_cluster)
    struct.pack_into("<I", fsinfo, 508, 0xaa550000)
    for index, content in ((0, boot), (6, boot), (1, fsinfo), (7, fsinfo)):
        offset = partition + index * SECTOR
        image[offset:offset + SECTOR] = content
    partitions = bytearray(128 * 128)
    esp_guid = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")
    partition_guid = uuid.UUID("82f9ac62-0fee-45c1-9f4e-1c8c748b11ab")
    disk_guid = uuid.UUID("198bb8fe-4669-4a93-a8d7-ab5de729e186")
    partitions[:16] = esp_guid.bytes_le
    partitions[16:32] = partition_guid.bytes_le
    struct.pack_into("<QQQ", partitions, 32, ESP_START, ESP_END, 0)
    partitions[56:76] = "Lumira ESP".encode("utf-16le")
    table_crc = zlib.crc32(partitions)
    copies = ((1, SECTORS - 1, 2), (SECTORS - 1, 1, SECTORS - 33))
    for current, backup, table in copies:
        header = bytearray(SECTOR)
        struct.pack_into("<8sIIIIQQQQ16sQIII", header, 0, b"EFI PART", 0x10000,
                         92, 0, 0, current, backup, 34, SECTORS - 34,
                         disk_guid.bytes_le,
                         table, 128, 128, table_crc)
        struct.pack_into("<I", header, 16, zlib.crc32(header[:92]))
        image[current * SECTOR:(current + 1) * SECTOR] = header
        image[table * SECTOR:table * SECTOR + len(partitions)] = partitions
    struct.pack_into("<B3sB3sII", image, 446, 0, b"\x00\x02\x00", 0xee,
                     b"\xff\xff\xff", 1, SECTORS - 1)
    image[510:512] = b"\x55\xaa"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(image)
    print(f"GPT/FAT32 UEFI image: {output} ({len(image)} bytes)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--wallpaper", type=Path)
    parser.add_argument("--user-probe", type=Path)
    parser.add_argument("--clock-service", type=Path)
    parser.add_argument("--clock-client", type=Path)
    parser.add_argument(
        "--resolution", choices=RESOLUTIONS, default=RESOLUTIONS[0],
    )
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--smoke", action="store_true")
    modes.add_argument("--fault", choices=FAULT_MODES)
    modes.add_argument("--reduced-motion", action="store_true")
    parser.add_argument("--desktop-scale", type=int, choices=DESKTOP_SCALES, default=0)
    args = parser.parse_args()
    make_image(
        args.kernel, args.output, args.smoke, args.fault, args.wallpaper,
        args.resolution, args.reduced_motion, args.desktop_scale, args.user_probe,
        args.clock_service, args.clock_client,
    )


if __name__ == "__main__":
    main()
