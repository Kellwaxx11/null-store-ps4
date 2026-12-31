"""Exercise the release version check using a small PKG directory fixture."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import package
from verify_package import verify_store_version


class PackageVersion(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        (self.root / 'sce_sys').mkdir()

    def fixture(self, **args):
        with patch.object(package, 'ROOT', self.root):
            package.sfo(**args)
        sfo = (self.root / 'sce_sys/param.sfo').read_bytes()
        header = bytearray(96)
        header[:4] = b'\x7fCNT'
        struct.pack_into('>I4xI', header, 16, 2, 32)
        struct.pack_into('>I12xII', header, 64, 0x1000, len(header), len(sfo))
        path = self.root / 'store.pkg'
        path.write_bytes(header + sfo)
        return path

    def test_release_metadata(self):
        verify_store_version(self.fixture())
        with self.assertRaisesRegex(RuntimeError, 'APP_VER'):
            verify_store_version(self.fixture(app_version='00.00'))
        with self.assertRaisesRegex(RuntimeError, 'TITLE_ID'):
            verify_store_version(self.fixture(title_id='NULL00002'))

    def test_missing_or_damaged_metadata(self):
        path = self.fixture()
        data = path.read_bytes()
        for invalid in (data[:31], data[:70], data[:-1], data[:64] + bytes(32)):
            path.write_bytes(invalid)
            with self.assertRaises(RuntimeError):
                verify_store_version(path)
