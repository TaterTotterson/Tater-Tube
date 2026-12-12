import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SOURCE = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('launch', SOURCE / 'packaging/muos/port-launch.py')
launch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(launch)


class PortsTest(unittest.TestCase):
    def test_defaults_preserve_saved_preferences(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'config.json'
            path.write_text(json.dumps({'Window': {'Width': 800}, 'CVars': {'gLowResMode': 0}}))
            launch.seed_config(path, {'Window': {'Width': 640, 'Height': 480},
                                      'CVars': {'gLowResMode': 1, 'gMSAAValue': 1}})
            value = json.loads(path.read_text())
            self.assertEqual(value['Window'], {'Width': 800, 'Height': 480})
            self.assertEqual(value['CVars'], {'gLowResMode': 0, 'gMSAAValue': 1})

    def test_dusklight_uses_private_fbdev_adapter_and_small_surface(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            port = root / 'dusklight'
            port.mkdir()
            program = port / 'dusklight.native'
            result = root / 'result.json'
            program.write_text('#!' + sys.executable + '\nimport json,os,sys\n'
                               'from pathlib import Path\nPath(os.environ["RESULT"]).write_text('
                               'json.dumps({"args":sys.argv[1:],"env":dict(os.environ)}))\n')
            program.chmod(0o755)
            subprocess.run([sys.executable, str(SOURCE / 'packaging/muos/port-launch.py'),
                            str(program), '--cvar', 'video.enableFullscreen=true'],
                           env={**os.environ, 'TATER_TUBE_PORT_USER_ROOT': str(root / 'user'),
                                'RESULT': str(result)}, check=True)
            value = json.loads(result.read_text())
            self.assertEqual(value['env']['SDL_VIDEODRIVER'], 'offscreen')
            self.assertEqual(value['env']['SDL_EGL_LIBRARY'], str(root.resolve() / 'libtater-egl-fb.so'))
            self.assertIn('video.enableFullscreen=false', value['args'])
            self.assertIn('video.lastWindowWidth=320', value['args'])
            self.assertNotIn('video.enableFullscreen=true', value['args'])


if __name__ == '__main__':
    unittest.main()
