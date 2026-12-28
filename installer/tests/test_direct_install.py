from pathlib import Path
import hashlib
import io
import json
import sys
import tarfile
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'installer'))
from first_install import direct
from first_install.layout import WAMPY

H = 'a' * 64
W = 'b' * 64


class DirectScripts(unittest.TestCase):
    def manifest(self):
        return {'files': {
            'system/vendor/rockbox-zx300/launcher': {'mode': 0o755, 'size': 3, 'sha256': H},
            'data/wifi-zx300/compat.ko': {'mode': 0o644, 'size': 3, 'sha256': H},
            WAMPY: {'mode': 0o755, 'size': 3, 'sha256': W},
        }}

    def test_install_script_has_boot_last_and_no_wampy_path(self):
        s = direct.script('/contents/stage', '/contents/backup', self.manifest(),
                          '/dev/block/mmcblk0p8', 'd' * 64, 8192, 'e' * 64,
                          'f' * 64, '0x21000008')
        self.assertIn("sed 's|^command: HgrmMediaPlayerApp$|"
                      "command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh|'", s)
        self.assertIn('BOOT_NEW_SIZE=8192', s)
        self.assertIn('test ! -e /system/vendor/unknown321', s)
        self.assertNotIn('/payload/' + WAMPY, s)
        self.assertIn('dd if="$STAGE/boot-new.img" of="$BOOTDEV"', s)
        self.assertLess(s.index('dd if="$STAGE/boot-new.img"'),
                        s.index('$B touch "$STATE/complete"'))

    def test_rollback_script_restores_original_boot_before_cleanup(self):
        s = direct._rollback_script('/contents/backup', '/dev/block/mmcblk0p8',
                                    'e' * 64, 'd' * 64, 8192)
        self.assertIn('dd if="$BACKUP/boot-before.img" of="$BOOTDEV"', s)
        self.assertLess(s.index('dd if="$BACKUP/boot-before.img"'),
                        s.index('rm -rf /data/rockbox-zx300'))
        self.assertNotIn('rm -rf ' + direct.STATE + ' ', s)

    def test_stage_tar_excludes_wampy_and_records_hashes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bundle = root / 'bundle.zip'
            files = ['system/vendor/rockbox-zx300/launcher',
                     'data/wifi-zx300/compat.ko', WAMPY]
            with zipfile.ZipFile(bundle, 'w') as z:
                for n in files:
                    z.writestr('payload/' + n, b'new')
            out = root / 'stage.tar.gz'
            direct._stage_tar(bundle, self.manifest(), {'tag': 'x'}, out)
            with tarfile.open(out) as tar:
                names = tar.getnames()
                sums = tar.extractfile('payload.sha256').read().decode()
            self.assertNotIn('payload/' + WAMPY, names)
            self.assertIn('payload/system/vendor/rockbox-zx300/launcher', names)
            self.assertIn('payload/data/wifi-zx300/compat.ko', names)
            self.assertIn(H + '  payload/system/vendor/rockbox-zx300/launcher', sums)
            self.assertNotIn(WAMPY, sums)


if __name__ == '__main__':
    unittest.main()
