import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class PinyinOrderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads(
            (ROOT / "resources" / "sony-cloud" / "Pinyin.json").read_text(encoding="utf-8")
        )

    def test_common_readings_lead(self):
        self.assertIn(self.data["a"][0], "阿啊")
        self.assertNotEqual(self.data["a"][0], "吖")
        self.assertIn(self.data["ma"][0], "马吗妈")
        self.assertEqual(self.data["shi"][0], "是")
        self.assertEqual(self.data["yi"][0], "一")
        self.assertEqual(self.data["de"][0], "的")

    def test_table_is_not_unicode_only(self):
        # Unicode order puts 嗄/锕/吖 before 啊 on this syllable.
        self.assertLess(self.data["a"].index("啊"), self.data["a"].index("吖"))
        self.assertLess(self.data["ma"].index("吗"), self.data["ma"].index("么"))

    def test_all_syllables_and_characters_preserved(self):
        self.assertEqual(len(self.data), 418)
        self.assertEqual(sum(len(chars) for chars in self.data.values()), 27051)


if __name__ == "__main__":
    unittest.main()
