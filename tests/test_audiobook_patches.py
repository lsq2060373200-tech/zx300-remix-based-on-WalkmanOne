"""Unit tests for the pure Audiobooks / battery patch helpers.

These tests use synthetic data only.  Sony's player and translation files are
never part of the test suite or the repository.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import audiobook_patches as patches  # noqa: E402


def make_qm(texts):
    message = b""
    for text in texts:
        encoded = text.encode("utf-16-be")
        message += b"\x03" + len(encoded).to_bytes(4, "big") + encoded + b"\x01"
    return (
        patches.STOCK_QM_MAGIC
        + b"\x69"
        + len(message).to_bytes(4, "big")
        + message
    )


class QmPatchTests(unittest.TestCase):
    def test_english_label_is_patched_with_space_padding(self):
        source = make_qm(["Language Study"])
        patched, changed, already = patches.patch_qm(
            source, "HgrmMediaPlayerApp_en_US.qm"
        )
        self.assertEqual(changed, 1)
        self.assertFalse(already)
        self.assertEqual(len(patched), len(source))
        self.assertIn("Audiobooks".encode("utf-16-be"), patched)
        self.assertNotIn("Language Study".encode("utf-16-be"), patched)

    def test_chinese_label_is_patched(self):
        source = make_qm(["语言学习"])
        patched, changed, already = patches.patch_qm(
            source, "HgrmMediaPlayerApp_zh_CN.qm"
        )
        self.assertEqual(changed, 1)
        self.assertFalse(already)
        self.assertIn("有声读物".encode("utf-16-be"), patched)
        self.assertNotIn("语言学习".encode("utf-16-be"), patched)

    def test_patch_is_idempotent(self):
        source = make_qm(["Language Study"])
        patched, _, _ = patches.patch_qm(source, "HgrmMediaPlayerApp_en_US.qm")
        second, changed, already = patches.patch_qm(
            patched, "HgrmMediaPlayerApp_en_US.qm"
        )
        self.assertEqual(second, patched)
        self.assertEqual(changed, 0)
        self.assertTrue(already)

    def test_unknown_language_is_rejected(self):
        with self.assertRaises(ValueError):
            patches.patch_qm(make_qm(["Language Study"]), "HgrmMediaPlayerApp_fr_FR.qm")


class SmallPatchTests(unittest.TestCase):
    def test_lib_initial_byte_is_set_once(self):
        data = bytes(0x60F0) + b"\x00" + b"\x00" * 16
        patched, actions = patches.patch_lib_initial(data)
        self.assertEqual(actions, ["libInitialObject"])
        self.assertEqual(patched[0x60F0], 1)
        self.assertEqual(patches.patch_lib_initial(patched)[1], [])

    def test_capability_entry_is_added_once(self):
        data = (
            b"<devices><filesystem>\n"
            b"      <path>\n"
            b"        <sound>\\MUSIC\\</sound>\n"
            b"      </path>\n"
            b"</filesystem></devices>\n"
        )
        patched, actions = patches.patch_capability(data)
        self.assertEqual(actions, ["capability"])
        self.assertIn(b"<learning>\\LEARNING\\</learning>", patched)
        self.assertEqual(patches.patch_capability(patched)[1], [])

    def test_capability_path_layout_is_checked(self):
        with self.assertRaises(ValueError):
            patches.patch_capability(b"<devices><filesystem></filesystem></devices>")


if __name__ == "__main__":
    unittest.main()
