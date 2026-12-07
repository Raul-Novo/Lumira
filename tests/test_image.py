# SPDX-License-Identifier: MIT
"""Independent readback of a freshly built GPT/FAT32 image."""

from pathlib import Path
import argparse
import hashlib
import struct
import sys
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
KERNEL = ROOT / "build/bin/msvc/Debug/lumira.exe"
USER_PROBE = KERNEL.with_name("native-probe.exe")
sys.path.insert(0, str(ROOT / "tools"))
from make_image import make_image  # noqa: E402
from verify_pe import verify  # noqa: E402


class ImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.kernel = KERNEL
        cls.output = ROOT / "build/temp/tests/image.img"
        make_image(cls.kernel, cls.output, smoke=True, user_probe=USER_PROBE)
        cls.data = cls.output.read_bytes()

    def test_gpt_primary_and_backup(self):
        data = self.data
        self.assertEqual(data[510:512], b"\x55\xaa")
        for lba in (1, len(data) // 512 - 1):
            header = bytearray(data[lba * 512:lba * 512 + 92])
            self.assertEqual(header[:8], b"EFI PART")
            crc, = struct.unpack_from("<I", header, 16)
            struct.pack_into("<I", header, 16, 0)
            self.assertEqual(crc, zlib.crc32(header))
            table, count, size, crc = struct.unpack_from("<QIII", header, 72)
            table_data = data[table * 512:table * 512 + count * size]
            self.assertEqual(crc, zlib.crc32(table_data))

    def fat_reader(self, data):
        start, = struct.unpack_from("<Q", data, 2 * 512 + 32)
        partition = start * 512
        reserved, = struct.unpack_from("<H", data, partition + 14)
        fat_size, = struct.unpack_from("<I", data, partition + 36)
        root, = struct.unpack_from("<I", data, partition + 44)
        fat = partition + reserved * 512
        data_start = fat + 2 * fat_size * 512
        self.assertEqual(data[fat:fat + fat_size * 512],
                         data[fat + fat_size * 512:fat + 2 * fat_size * 512])

        def chain(cluster):
            result = bytearray()
            seen = set()
            while cluster < 0x0ffffff8:
                self.assertNotIn(cluster, seen)
                self.assertGreaterEqual(cluster, 2)
                seen.add(cluster)
                offset = data_start + (cluster - 2) * 512
                result += data[offset:offset + 512]
                cluster, = struct.unpack_from("<I", data, fat + cluster * 4)
            return bytes(result)

        def directory(cluster):
            content = chain(cluster)
            entries = {}
            long_parts = {}
            for offset in range(0, len(content), 32):
                entry = content[offset:offset + 32]
                if not entry[0]:
                    break
                if entry[11] == 15:
                    units = entry[1:11] + entry[14:26] + entry[28:32]
                    long_parts[entry[0] & 0x1f] = units.decode("utf-16le")
                    continue
                name = entry[:8].decode().rstrip()
                extension = entry[8:11].decode().rstrip()
                if extension:
                    name += "." + extension
                if long_parts:
                    full_name = "".join(
                        long_parts[i] for i in sorted(long_parts)
                    )
                    name = full_name.split("\0")[0]
                    long_parts.clear()
                high, = struct.unpack_from("<H", entry, 20)
                low, size = struct.unpack_from("<HI", entry, 26)
                entries[name] = (high << 16 | low, size)
            return entries

        return directory(root), chain, directory

    def test_fat_file_contents_and_lfn(self):
        entries, chain, directory = self.fat_reader(self.data)
        cluster, size = entries["LUMIRA.EXE"]
        self.assertEqual(chain(cluster)[:size], self.kernel.read_bytes())
        cluster, size = entries["FONTOFL.TXT"]
        font_license = ROOT / "assets/fonts/inter/LICENSE.txt"
        self.assertEqual(chain(cluster)[:size], font_license.read_bytes())
        cluster, size = entries["limine.conf"]
        config = chain(cluster)[:size]
        self.assertEqual(
            [line for line in config.decode("utf-8").splitlines()
             if line.startswith("/")],
            ["/Lúmira"],
        )
        self.assertIn(b"cmdline: smoke", config)
        cluster, size = entries["USERPROB.EXE"]
        probe = USER_PROBE.read_bytes()
        self.assertEqual(chain(cluster)[:size], probe)
        digest = hashlib.blake2b(probe).hexdigest().encode("ascii")
        self.assertIn(b"module_path: boot():/USERPROB.EXE#" + digest, config)
        self.assertIn(b"module_string: lumira-user-probe-v1", config)
        self.assertNotIn("CLOCKSVC.EXE", entries)
        self.assertNotIn("CLOCKCLI.EXE", entries)
        boot = directory(directory(entries["EFI"][0])["BOOT"][0])
        cluster, size = boot["BOOTX64.EFI"]
        loader = (ROOT / "build/firmware/BOOTX64.EFI").read_bytes()
        self.assertEqual(chain(cluster)[:size], loader)

    def test_clock_processes_in_normal_image(self):
        service = self.kernel.with_name("clock-service.exe")
        client = self.kernel.with_name("clock-client.exe")
        output = self.output.with_name("clock-image.img")
        make_image(self.kernel, output, clock_service=service, clock_client=client)
        entries, chain, _ = self.fat_reader(output.read_bytes())
        self.assertNotIn("USERPROB.EXE", entries)
        cluster, size = entries["limine.conf"]
        config = chain(cluster)[:size]
        for application, name, tag in (
            (service, "CLOCKSVC.EXE", b"lumira-clock-service-v1"),
            (client, "CLOCKCLI.EXE", b"lumira-clock-client-v1"),
        ):
            cluster, size = entries[name]
            binary = application.read_bytes()
            self.assertEqual(chain(cluster)[:size], binary)
            digest = hashlib.blake2b(binary).hexdigest().encode("ascii")
            self.assertIn(b"module_path: boot():/" + name.encode("ascii") + b"#" + digest, config)
            self.assertIn(b"module_string: " + tag, config)

    def test_clock_client_requires_service(self):
        with self.assertRaisesRegex(ValueError, "requires an installed clock service"):
            make_image(self.kernel, self.output.with_name("invalid-clock.img"),
                       clock_client=self.kernel.with_name("clock-client.exe"))

    def test_pe_rejects_corruption(self):
        data = self.kernel.read_bytes()
        self.assertEqual(verify(data)["format"], "PE32+")
        for corrupted in (b"", data[:100], b"NO" + data[2:]):
            with self.assertRaises(ValueError):
                verify(corrupted)
        modified = bytearray(data)
        pe, = struct.unpack_from("<I", data, 0x3c)
        struct.pack_into("<II", modified, pe + 24 + 120, 4096, 20)
        with self.assertRaises(ValueError):
            verify(modified)

    def test_output_guard(self):
        with self.assertRaises(ValueError):
            make_image(self.kernel, ROOT / "unsafe.img")

    def test_pe_rejects_headers_outside_runtime_contract(self):
        data = self.kernel.read_bytes()
        pe, = struct.unpack_from("<I", data, 0x3c)
        for offset, fmt, value in ((pe + 6, "<H", 17),
                                   (pe + 24 + 60, "<I", 8192)):
            with self.subTest(offset=offset):
                modified = bytearray(data)
                struct.pack_into(fmt, modified, offset, value)
                with self.assertRaises(ValueError):
                    verify(modified)

    def test_pe_rejects_writable_or_executable_constants(self):
        data = self.kernel.read_bytes()
        pe, = struct.unpack_from("<I", data, 0x3c)
        count, = struct.unpack_from("<H", data, pe + 6)
        opt_size, = struct.unpack_from("<H", data, pe + 20)
        checked = set()
        for index in range(count):
            offset = pe + 24 + opt_size + index * 40
            name = data[offset:offset + 8].rstrip(b"\0")
            if name not in (b".rdata", b".pdata"):
                continue
            checked.add(name)
            flags, = struct.unpack_from("<I", data, offset + 36)
            for permission in (0x80000000, 0x20000000):
                with self.subTest(section=name, permission=permission):
                    modified = bytearray(data)
                    struct.pack_into("<I", modified, offset + 36,
                                     flags | permission)
                    with self.assertRaisesRegex(ValueError, "read-only"):
                        verify(modified)
        self.assertEqual(checked, {b".rdata", b".pdata"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--kernel", type=Path, default=KERNEL)
    parser.add_argument("--user-probe", type=Path)
    args = parser.parse_args()
    KERNEL = args.kernel
    USER_PROBE = args.user_probe or KERNEL.with_name("native-probe.exe")
    unittest.main(argv=[sys.argv[0]], verbosity=2)
