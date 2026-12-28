#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# The QM editing logic is adapted from miloszfalinski/zx300-audiobooks
# tools/qm_rename.py (GPL-3.0); see third_party/zx300-audiobooks.
"""Pure patch functions for the ZX300 Audiobooks and battery add-ons.

Everything here operates on bytes already read from the target player.  Sony
files are never stored in this repository.  The module is intentionally
dependency-free so the installer and unit tests can import it on Windows,
macOS and Linux.
"""

from __future__ import annotations

import hashlib
from pathlib import Path

from apply_stock_battery_patch import apply_battery_resources

ROOT = Path(__file__).resolve().parents[1]
AUDIOBOOK_LIB_DIR = ROOT / "resources" / "audiobook-resume"
STOCK_QM_MAGIC = bytes.fromhex("3cb86418caef9c95cd211cbf60a1bddd")

# Stock Walkman One 3.02 player and the known states of the two variants
# present in the reference firmware (vendor app and .mod app).
APP_VARIANTS = {
    "f515": {
        "stock": "f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124",
        "battery": "0007ff47f0957575a1385e7a348d96bfe210798275aa9e68bce5a849ff106b6d",
        "audiobook": "cc0ba07741004b779f4f2113fba9cf17970005b075712f38c395352092e1b2e9",
        "both": "ca81b3a1c15bc095d15d6186e62d5d3b694a11e4f1e4824805b0d3fa6ce29d09",
    },
    "40863": {
        "stock": "40863ae94dc956f6c078005efdf4853a274ab5d219686a67d0acbf890a5b8b76",
        "battery": "ee57ed14c19d89ca2b13d23ca3f6e6be847fa4c919432954d6e62928bda2b404",
        "audiobook": "5a2dfeeeb9c3b1e9e30d56a0242fb708cb1e03104a2d74300262a79f1c7dce1d",
        "both": "f516beb59af53a1db7924c43cbdd493460dec17282a80652d13eaaaba49ce924",
    },
}

_STATE_FEATURES = {
    "stock": frozenset(),
    "battery": frozenset({"battery"}),
    "audiobook": frozenset({"audiobook"}),
    "both": frozenset({"battery", "audiobook"}),
}
APP_HASH_STATE = {
    digest: (variant, _STATE_FEATURES[split])
    for variant, states in APP_VARIANTS.items()
    for split, digest in states.items()
}

# Earlier releases embedded an older battery QML. Keep accepting those app
# hashes so the installer can replace the embedded resources in place.
LEGACY_APP_HASH_STATE = {
    "e180986655966b11d5e352e3fd20f7f96a851e3dcecc9dd37201c4e4dd62b675": ("f515", frozenset({"battery"})),
    "c173fce0652aab0d8338674b7b8d49a695ea3b641006be6d30f66466f6fbb4e9": ("f515", frozenset({"battery", "audiobook"})),
    "d7bfdb29633af14419b83d7a2cf3fa9de9d6bc8347239aed9a9a34ae79cffd5f": ("40863", frozenset({"battery"})),
    "5d452be02f016578a6266220c303fb5483dd48ef3eea8894be6a2d9f99e9741a": ("40863", frozenset({"battery", "audiobook"})),
}
APP_HASH_STATE.update(LEGACY_APP_HASH_STATE)

APP_FEATURE_OFFSET = 0x7E3F1
APP_FEATURE_STOCK = 0x20
APP_FEATURE_PATCHED = 0x30
APP_GATE_OFFSET = 0x1DE9C4
APP_GATE_STOCK = bytes.fromhex("80b56f46")
APP_GATE_PATCHED = bytes.fromhex("01207047")

LIB_INITIAL_OFFSET = 0x60F0

STOCK_SCREENSHOT_SHA256 = "cc0d45eb7ab733ad013f016bc957041ad20aba7dbff812b192a8ecca056cb52d"
ORIGIN_SCREENSHOT_SHA256 = "ebd1765f2a9caaebb75fe839a2fd750c4d7565c6659e7588356d643d9046018d"
LOADER_ASSET_SHA256 = "36a180482c83c69eac169129fc0105bc1644966919fcb27a7d8bf6b1d846ae94"
MODULE_ASSET_SHA256 = "8293d16e7c9d9041997e973d0b18f1905a46c3c1598adc934c469f418f6183fa"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def analyze_app(data: bytes):
    """Return (variant, features, final_sha) or raise ValueError."""
    state = APP_HASH_STATE.get(sha256(data))
    if state is None:
        raise ValueError(
            "Unsupported HgrmMediaPlayerApp SHA-256; expected stock or a known "
            "battery/audiobook combination for Walkman One 3.02"
        )
    return state[0], set(state[1]), sha256(data)


def patch_app(data: bytes, with_battery: bool = True):
    """Return (patched_bytes, actions, final_sha256).

    Supports the stock player and any partially patched state.  Existing
    battery resources are kept when with_battery=False; the flag only avoids
    adding new battery resources.
    """
    variant, features, _ = analyze_app(data)
    out = bytearray(data)
    actions = []
    if with_battery:
        changed = apply_battery_resources(out)
        features.add("battery")
        if changed:
            actions.append("battery")
    if "audiobook" not in features:
        if out[APP_FEATURE_OFFSET] == APP_FEATURE_STOCK:
            out[APP_FEATURE_OFFSET] = APP_FEATURE_PATCHED
        elif out[APP_FEATURE_OFFSET] != APP_FEATURE_PATCHED:
            raise ValueError("Unexpected app feature-table byte")
        gate = bytes(out[APP_GATE_OFFSET:APP_GATE_OFFSET + 4])
        if gate == APP_GATE_STOCK:
            out[APP_GATE_OFFSET:APP_GATE_OFFSET + 4] = APP_GATE_PATCHED
        elif gate != APP_GATE_PATCHED:
            raise ValueError("Unexpected app Language Study gate bytes")
        features.add("audiobook")
        actions.append("audiobook")
    final_name = "both" if "battery" in features else "audiobook"
    expected = APP_VARIANTS[variant][final_name]
    actual = sha256(bytes(out))
    if actual != expected:
        # --no-battery deliberately preserves an older embedded battery QML.
        legacy = LEGACY_APP_HASH_STATE.get(actual)
        if legacy and legacy[0] == variant and not with_battery:
            expected = actual
        else:
            raise ValueError(
                "Patched app hash does not match the known %s/%s result" %
                (variant, final_name)
            )
    return bytes(out), actions, expected


def patch_lib_initial(data: bytes):
    """Set LanguageLearningAvailable at 0x60f0."""
    if len(data) <= LIB_INITIAL_OFFSET:
        raise ValueError("libInitialObject.so is too short")
    out = bytearray(data)
    if out[LIB_INITIAL_OFFSET] == 1:
        return bytes(out), []
    if out[LIB_INITIAL_OFFSET] != 0:
        raise ValueError("Unexpected libInitialObject Language Learning byte")
    out[LIB_INITIAL_OFFSET] = 1
    return bytes(out), ["libInitialObject"]


def patch_capability(data: bytes):
    """Add the learning path entry to a stock capability XML."""
    if b"<learning>" in data:
        return data, []
    closing = b"      </path>"
    if data.count(closing) != 1:
        raise ValueError("Unexpected capability XML path layout")
    return data.replace(
        closing,
        b"        <learning>\\LEARNING\\</learning>\n" + closing,
        1,
    ), ["capability"]


def make_origin(stock_screenshot: bytes):
    """Derive libScreenshotOrigin.so from Sony's stock loader library."""
    if sha256(stock_screenshot) != STOCK_SCREENSHOT_SHA256:
        raise ValueError("Unsupported stock libScreenshotShared.so")
    old = b"libScreenshotShared.so\0"
    new = b"libScreenshotOrigin.so\0"
    if stock_screenshot.count(old) != 1:
        raise ValueError("Stock screenshot library has an unexpected SONAME layout")
    origin = stock_screenshot.replace(old, new)
    if sha256(origin) != ORIGIN_SCREENSHOT_SHA256:
        raise ValueError("Derived libScreenshotOrigin.so hash mismatch")
    return origin


def _qm_language(filename: str):
    name = Path(filename).name
    if name.endswith("_en_US.qm"):
        return "en"
    if name.endswith("_zh_CN.qm"):
        return "zh"
    return None


def patch_qm(data: bytes, filename: str):
    """Patch all matching Qt translation entries, preserving file size.

    Returns (new_bytes, changed_count, already_patched).  The parser follows
    upstream qm_rename.py: only Translation entries are edited and any shorter
    replacement is right-padded with spaces, keeping the hashes/offsets valid.
    """
    language = _qm_language(filename)
    if language is None:
        raise ValueError("Unsupported qm filename")
    pairs = (
        [("Language Study", "Audiobooks"), ("language study", "audiobooks")]
        if language == "en"
        else [("语言学习", "有声读物")]
    )
    old_markers = [old for old, _ in pairs]
    new_markers = [new for _, new in pairs]

    d = bytearray(data)
    if bytes(d[:16]) != STOCK_QM_MAGIC:
        raise ValueError("Bad qm magic")
    blocks = {}
    i = 16
    while i < len(d):
        tag = d[i]
        length = int.from_bytes(d[i + 1:i + 5], "big")
        start = i + 5
        blocks[tag] = (start, length)
        i = start + length
    messages_tag = 0x69
    if messages_tag not in blocks:
        raise ValueError("qm has no messages block")
    start, length = blocks[messages_tag]
    end = start + length

    # Qt's QTranslator tag numbers in this messages block.  Tags 5 and 9
    # are obsolete markers without payload; 6..8 carry an 8-bit string.
    tag_end, tag_source16, tag_translation, tag_context16 = 1, 2, 3, 4
    tag_obsolete1, tag_source, tag_context, tag_comment, tag_obsolete2 = 5, 6, 7, 8, 9
    changed = 0
    old_left = False
    new_seen = False
    j = start
    while j < end:
        tag = d[j]
        j += 1
        if tag in (tag_end, tag_obsolete1, tag_obsolete2):
            continue
        if tag in (tag_translation, tag_source16, tag_context16):
            size = int.from_bytes(d[j:j + 4], "big")
            j += 4
            if size != 0xFFFFFFFF:
                raw = bytes(d[j:j + size])
                if tag == tag_translation:
                    try:
                        text = raw.decode("utf-16-be")
                    except UnicodeDecodeError as exc:
                        raise ValueError("Non UTF-16BE translation") from exc
                    new_text = text
                    for old, new in pairs:
                        new_text = new_text.replace(old, new)
                    if any(marker in new_text for marker in old_markers):
                        old_left = True
                    if any(marker in new_text for marker in new_markers):
                        new_seen = True
                    if new_text != text:
                        if len(new_text) < len(text):
                            new_text += " " * (len(text) - len(new_text))
                        encoded = new_text.encode("utf-16-be")
                        if len(encoded) != size:
                            raise ValueError("qm translation length mismatch")
                        d[j:j + size] = encoded
                        changed += 1
                j += size
        elif tag in (tag_source, tag_context, tag_comment):
            size = int.from_bytes(d[j:j + 4], "big")
            j += 4
            j += size
        else:
            raise ValueError("Unknown qm message tag")
    if old_left:
        raise ValueError("qm still contains the old label")
    if changed == 0 and not new_seen:
        raise ValueError("qm has neither the old nor the new label")
    return bytes(d), changed, changed == 0 and new_seen
