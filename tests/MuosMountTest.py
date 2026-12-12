#!/usr/bin/env python3
"""Check NAS path boundaries and credentials without touching a network share."""

import importlib.util
from pathlib import Path
import tempfile
import unittest
import sys
import socket
import struct

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'packaging/muos'))
SPEC = importlib.util.spec_from_file_location('muos_mount', ROOT / 'packaging/muos/retro-mount.py')
MOUNT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MOUNT)
from nas_dns import ipv4_answers, read_name


class MuosMountTest(unittest.TestCase):
    def test_only_the_application_mount_point_is_allowed(self):
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory) / 'data'
            data.mkdir()
            target = data / 'retronas'
            self.assertEqual(MOUNT.validate_target(target, (data,)), target.resolve())
            for path in (data, data / 'other', Path(directory) / 'retronas'):
                with self.assertRaises(ValueError):
                    MOUNT.validate_target(path, (data,))
            target.symlink_to(Path(directory), target_is_directory=True)
            with self.assertRaises(ValueError):
                MOUNT.validate_target(target, (data,))

    def test_credentials_preserve_equals_and_domain(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            p = root / 'retronas.credentials'
            p.write_text('username=HOME\\tester\npassword=one=two\n')
            self.assertEqual(MOUNT.parse_credentials(str(p), (root,), root / 'run'),
                             ('tester', 'one=two', 'HOME'))
            other = root / 'other.credentials'
            other.write_text('username=other\n')
            with self.assertRaises(ValueError):
                MOUNT.parse_credentials(str(other), (root,), root / 'run')

    def test_guest_mount_does_not_need_a_credential_file(self):
        self.assertEqual(MOUNT.parse_credentials('-'), ('guest', '', ''))

    def test_rom_mount_is_read_only(self):
        args = MOUNT.mount_arguments('/rclone', Path('/target'), Path('/cache'))
        self.assertIn('--read-only', args)
        self.assertEqual(args[args.index('--vfs-cache-mode') + 1], 'off')
        self.assertNotIn('--vfs-cache-max-size', args)

    def test_compressed_mdns_answer_matches_the_requested_server(self):
        name = b'\x08retronas\x05local\0'
        query = name + struct.pack('!HH', 1, 1)
        answer = b'\xc0\x0c' + struct.pack('!HHIH', 1, 0x8001, 120, 4) + socket.inet_aton('10.4.20.190')
        packet = struct.pack('!6H', 0, 0x8400, 1, 1, 0, 0) + query + answer
        self.assertEqual(ipv4_answers(packet, 'RetroNAS.local'), ['10.4.20.190'])
        self.assertEqual(ipv4_answers(packet, 'another.local'), [])

    def test_malformed_mdns_pointer_is_rejected(self):
        with self.assertRaises(ValueError):
            read_name(b'\xc0\x00', 0)


if __name__ == '__main__':
    unittest.main()
