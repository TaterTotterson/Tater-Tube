#!/usr/bin/env python3
"""Check partition preservation and filesystem-command boundaries without disks."""

import importlib.util
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('muos_image', ROOT / 'packaging/muos/assemble-image.py')
IMAGE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(IMAGE)


class MuosImageTest(unittest.TestCase):
    def test_direct_start_and_failure_paths_stay_in_tater(self):
        original = '#!/bin/sh\nHOTKEY start\n\t\t/opt/muos/script/system/factory.sh\n\tFRONTEND start\nLOWPOWER start\n'
        patched = IMAGE.patch_startup(original)
        self.assertTrue(patched.startswith('#!/bin/sh\nHOTKEY start\n'))
        self.assertTrue(patched.endswith('LOWPOWER start\n'))
        self.assertIn('tater-muos-start launch', patched)
        self.assertNotIn('FRONTEND start app', patched)
        self.assertIn('tater-muos-start recovery', patched)
        self.assertIn('if ! /opt/muos/script/system/factory.sh', patched)
        self.assertNotIn('FRONTEND start\n', patched)
        for text in ('FRONTEND restart\n', original + '\tFRONTEND start\n'):
            with self.assertRaises(RuntimeError):
                IMAGE.patch_startup(text)

    def test_complete_image_rejects_a_menu_only_application(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory)
            with self.assertRaisesRegex(RuntimeError, 'Missing handheld module runtimes'):
                IMAGE.validate_module_runtimes(app)
            vendor = app / 'usr/share/240mp/vendor'
            for name in ('handheld/bin/yt-dlp', 'handheld/bin/qjs', 'handheld/bin/deno', 'handheld/bin/rclone',
                         'handheld/libexec/retro-mount', 'handheld/libexec/nas_dns.py', 'moonlight-sdl/bin/moonlight',
                         'moonlight-sdl/bin/moonlight.bin', 'ports/sm64coopdx/sm64coopdx',
                         'ports/shipwright/soh.elf', 'ports/2ship2harkinian/2s2h.elf',
                         'ports/starship/starship', 'ports/spaghettikart/Spaghettify',
                         'ports/dusklight/dusklight', 'ports/launch.py', 'ports/libtater-egl-fb.so'):
                p = vendor / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.touch()
            IMAGE.validate_module_runtimes(app)

    def test_native_boot_protects_the_entire_boot_partition(self):
        table = {2: {'offset': 4096, 'bytes': 4096},
                 5: {'offset': 10240, 'bytes': 4096}}
        self.assertEqual(IMAGE.mutable_regions(table, 'native'), [(10240, 14336)])
        self.assertEqual(IMAGE.mutable_regions(table, 'tater'), [(4096, 8192), (10240, 14336)])
        with self.assertRaises(ValueError):
            IMAGE.mutable_regions(table, 'unknown')

    def test_native_payload_cannot_install_startup_hooks_or_artwork(self):
        IMAGE.validate_native_payload(['opt/muos/share/application/Tater Tube/mux_launch.sh',
                                       'opt/tater-tube/NOTICE.txt', 'etc/tater-tube-release'])
        for path in ('opt/muos/script/init/async/S98tater.sh', 'usr/bin/tater-muos-start',
                     'opt/muos/share/bootlogo/640x480/bootlogo.bmp'):
            with self.assertRaisesRegex(RuntimeError, 'unexpected change'):
                IMAGE.validate_native_payload([path])

    def test_protected_hash_detects_kernel_and_backup_table_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'image'
            original = bytes(range(256)) * 64
            path.write_bytes(original)
            mutable = [(4096, 8192), (10240, 14336)]
            expected = IMAGE.protected_digest(path, mutable)
            for offset in (4096, 8191, 10240, 14335):
                data = bytearray(original)
                data[offset] ^= 255
                path.write_bytes(data)
                self.assertEqual(expected, IMAGE.protected_digest(path, mutable))
            for offset in (0, 4095, 8192, 10239, 14336, len(original) - 1):
                data = bytearray(original)
                data[offset] ^= 255
                path.write_bytes(data)
                self.assertNotEqual(expected, IMAGE.protected_digest(path, mutable))

    def test_gpt_crc_rejects_changed_partition_entries(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'image'
            data = bytearray(32768)
            data[450] = 0xee
            data[510:512] = b'\x55\xaa'
            entries = bytearray(128 * 4)
            entries[:16] = b'\x01' * 16
            struct.pack_into('<QQ', entries, 32, 8, 15)
            entries[56:56 + 12] = 'rootfs'.encode('utf-16le')
            header = bytearray(512)
            header[:8] = b'EFI PART'
            struct.pack_into('<I', header, 12, 92)
            struct.pack_into('<QIII', header, 72, 2, 4, 128, zlib.crc32(entries))
            struct.pack_into('<I', header, 16, zlib.crc32(header[:92]))
            data[512:1024] = header
            data[1024:1536] = entries
            path.write_bytes(data)
            self.assertEqual(IMAGE.partitions(path)[1],
                             {'offset': 4096, 'bytes': 4096, 'name': 'rootfs'})
            data[1024 + 32] ^= 1
            path.write_bytes(data)
            with self.assertRaisesRegex(RuntimeError, 'entry CRC'):
                IMAGE.partitions(path)

    def test_region_copy_does_not_overwrite_adjacent_bytes(self):
        with tempfile.TemporaryDirectory() as directory:
            source, target = Path(directory) / 'source', Path(directory) / 'target'
            source.write_bytes(b'abcdefghij')
            target.write_bytes(b'0123456789')
            IMAGE.copy_region(source, target, 2, 4, 3)
            self.assertEqual(target.read_bytes(), b'012cdef789')
            with self.assertRaisesRegex(RuntimeError, 'Truncated'):
                IMAGE.copy_region(source, target, 9, 4)

    def test_filesystem_command_paths_reject_line_injection(self):
        self.assertEqual(IMAGE.quote('/Tater Tube/file'), '"/Tater Tube/file"')
        for value in ('/file\nrm /boot', '/file\r', '/file\0'):
            with self.assertRaises(ValueError):
                IMAGE.quote(value)


if __name__ == '__main__':
    unittest.main()
