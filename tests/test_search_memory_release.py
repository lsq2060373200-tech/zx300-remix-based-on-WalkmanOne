import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class SearchMemoryReleaseTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.qml = (ROOT / "resources" / "sony-cloud" / "NativeCloud.qml").read_text(
            encoding="utf-8"
        )

    def test_release_hook_exists(self):
        self.assertIn("function releaseSearchMemory()", self.qml)
        self.assertIn("function closeApp()", self.qml)

    def test_successful_close_clears_search_state(self):
        self.assertIn("if(ok){visible=false;releaseSearchMemory();}", self.qml)

    def test_release_clears_model_history_and_input(self):
        start = self.qml.index("function releaseSearchMemory()")
        end = self.qml.index("function closeApp()", start)
        body = self.qml[start:end]
        for statement in (
            'activeSearchQuery=""',
            'listing=""',
            "rows=[]",
            "total=0",
            "history=[]",
            'composing=""',
            "candidatePage=0",
            "keyboard=false",
            "searchText.text",
            "gc()",
        ):
            self.assertIn(statement, body)


if __name__ == "__main__":
    unittest.main()
