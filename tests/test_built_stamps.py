"""The built stamps: after an update, the game is built again (RecompLauncher's done file is per version)."""
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import make_release
import oni_build


class BuiltStampTests(unittest.TestCase):
    def test_release_manifest_versions_done(self):
        # The shipped manifest waits for game/built_<version>.ini, which the build writes: after an update the file is
        # missing and RecompLauncher builds the game again. The repository's keeps built_from.ini.
        manifest = (ROOT / 'recomplauncher.json').read_bytes()
        shipped = json.loads(make_release.release_manifest(manifest, '9.8.7'))
        self.assertEqual(shipped['prepare']['done'], ['{install}/game/built_9.8.7.ini'])
        with self.assertRaises(make_release.ReleaseError):
            make_release.release_manifest(manifest.replace(b'built_from.ini', b'other.ini'), '9.8.7')

    def test_built_stamps(self):
        # A build writes built_from.ini (the launcher) and built_<version>.ini (RecompLauncher's done), and removes an
        # older version's file.
        with tempfile.TemporaryDirectory() as game:
            Path(game, 'built_0.0.1.ini').write_text('version = 0.0.1\n', encoding='utf-8')
            oni_build.Build.write_built_from(SimpleNamespace(game=game))
            self.assertEqual(sorted(os.listdir(game)), sorted(['built_from.ini', oni_build.built_stamp_name()]))
            self.assertRegex(oni_build.built_stamp_name(), r'^built_[\w.\-]+\.ini$')


if __name__ == '__main__':
    unittest.main()
