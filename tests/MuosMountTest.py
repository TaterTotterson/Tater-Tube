#!/usr/bin/env python3
"""Check NAS path boundaries and credentials without touching a network share."""

import importlib.util
from pathlib import Path
import tempfile
import unittest
import sys
import socket
import struct
import contextlib
import hashlib
import io
import json
from unittest.mock import patch, Mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'packaging/muos'))
SPEC = importlib.util.spec_from_file_location('muos_mount', ROOT / 'packaging/muos/retro-mount.py')
MOUNT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MOUNT)
from nas_dns import ipv4_answers, read_name


class MuosMountTest(unittest.TestCase):
    def test_reopens_mounted_smb_session_after_wake(self):
        for wake, should_reopen in [('100', False), ('200', True)]:
            with self.subTest(wake=wake), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                run, target = root / 'run', root / 'retronas'
                run.mkdir(); target.mkdir()
                state = {'host': 'nas.local', 'share': 'retronas', 'target': str(target),
                         'login': hashlib.sha256(b'guest\0\0').hexdigest(),
                         'cache_policy': 'managed-roms-v2', 'wake_generation': '100', 'pid': 42}
                (run / 'retronas-mount.json').write_text(json.dumps(state))
                original_exists = Path.exists
                exists = lambda path: True if str(path) == '/dev/fuse' else original_exists(path)
                result = Mock(returncode=0, stdout=b'obscured\n', stderr=b'')
                child = Mock(pid=99); child.poll.return_value = None
                with patch.object(MOUNT, 'RUN_ROOT', run), \
                        patch.object(MOUNT, 'validate_target', return_value=target), \
                        patch.object(MOUNT, 'wake_generation', return_value=wake), \
                        patch.object(MOUNT, 'owned_process', return_value=True), \
                        patch.object(MOUNT, 'unmount') as unmount, \
                        patch.object(MOUNT.os.path, 'ismount', return_value=True), \
                        patch.object(MOUNT.shutil, 'which', return_value='/fake-rclone'), \
                        patch.object(MOUNT.os, 'access', return_value=True), \
                        patch.object(MOUNT, 'resolve_host', return_value='10.0.0.1'), \
                        patch.object(MOUNT.subprocess, 'run', return_value=result), \
                        patch.object(MOUNT.subprocess, 'Popen', return_value=child) as start, \
                        patch.object(Path, 'exists', exists), contextlib.redirect_stdout(io.StringIO()):
                    MOUNT.main(['retro-mount', 'mount', 'nas.local', 'retronas', str(target), '-'])
                    self.assertEqual(unmount.called, should_reopen)
                    self.assertEqual(start.called, should_reopen)
                    if should_reopen:
                        saved = json.loads((run / 'retronas-mount.json').read_text())
                        self.assertEqual(saved['wake_generation'], wake)
                        self.assertEqual(saved['pid'], 99)

    def test_sleep_wake_changes_the_mount_identity(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            self.assertEqual(MOUNT.wake_generation(run), '')
            (run / 'input_resume').write_text('146\n')
            self.assertEqual(MOUNT.wake_generation(run), '146')
            (run / 'input_resume').write_text('300\n')
            self.assertNotEqual(MOUNT.wake_generation(run), '146')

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
