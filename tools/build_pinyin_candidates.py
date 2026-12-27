#!/usr/bin/env python3
"""Reorder each pinyin syllable's characters by common usage for that reading.

The source dictionary is read from resources/sony-cloud/Pinyin.json. Character
and word frequencies come from the jieba dictionary (MIT); word-context pinyin
comes from pypinyin (MIT). A character is scored for a syllable only when a
word in the corpus actually uses that character with that syllable, so a
common character with another reading does not jump to the front merely
because its total frequency is high.
"""
from __future__ import annotations

import argparse
import collections
import json
from pathlib import Path

from pypinyin import lazy_pinyin

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_DATA = ROOT / "resources" / "sony-cloud" / "Pinyin.json"


def read_jieba_dict(path: Path):
    scores = collections.defaultdict(collections.Counter)
    total = collections.Counter()
    single = collections.Counter()
    words = 0
    for line in path.read_text(encoding="utf-8", errors="ignore").splitlines():
        fields = line.split()
        if len(fields) < 2:
            continue
        word = fields[0]
        try:
            frequency = int(fields[1])
        except ValueError:
            continue
        if not word or any(not ("\u4e00" <= char <= "\u9fff") for char in word):
            continue
        # This dictionary only supplies the character stock; the syllable
        # scores use the word's contextual pronunciation.
        pinyin = lazy_pinyin(word)
        if len(pinyin) != len(word):
            continue
        if len(word) == 1:
            single[word] += frequency
        for char, syllable in zip(word, pinyin):
            syllable = syllable.replace("ü", "v").replace("u:", "v")
            total[char] += frequency
            scores[syllable][char] += frequency
        words += 1
    return scores, total, single, words


def reorder(entries, scores, total, single):
    result = {}
    moved = 0
    for syllable, chars in entries.items():
        old = {char: index for index, char in enumerate(chars)}
        key = lambda char: (
            -scores[syllable].get(char, 0),
            -total.get(char, 0),
            -single.get(char, 0),
            old[char],
        )
        ordered = "".join(sorted(chars, key=key))
        result[syllable] = ordered
        if ordered != chars:
            moved += 1
    return result, moved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, default=DEFAULT_DATA)
    parser.add_argument("--output", type=Path, default=None)
    parser.add_argument(
        "--jieba-dict",
        type=Path,
        default=Path(__import__("jieba").__file__).resolve().parent / "dict.txt",
    )
    args = parser.parse_args()
    output = args.output or args.input
    entries = json.loads(args.input.read_text(encoding="utf-8"))
    scores, total, single, words = read_jieba_dict(args.jieba_dict)
    result, moved = reorder(entries, scores, total, single)
    output.write_text(
        json.dumps(result, ensure_ascii=False, separators=(",", ":")) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"words={words} syllables={len(result)} reordered={moved} output={output}")


if __name__ == "__main__":
    main()
