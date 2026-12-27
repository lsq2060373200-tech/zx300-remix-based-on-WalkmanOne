# Audiobook resume libraries (GPL-3.0)

These are the two ARM libraries installed by
`tools/install_optional_features.py` for the per-track Audiobooks resume
add-on:

| File | SHA-256 | Role |
| --- | --- | --- |
| `libScreenshotShared.so` | `36a180482c83c69eac169129fc0105bc1644966919fcb27a7d8bf6b1d846ae94` | loader that keeps Sony's screenshot library working and loads the module |
| `libaudiobookresume.so` | `8293d16e7c9d9041997e973d0b18f1905a46c3c1598adc934c469f418f6183fa` | per-track resume module |

They were compiled from the upstream GPL-3.0 source snapshot in
`third_party/zx300-audiobooks` with the target's Qt 5.3.2 headers and the
Walkman One libraries (`libQt5Core.so.5`, `libcxxrt.so.1`, ARM hard-float),
using Zig 0.14.1 through the project's ARM wrapper. The loader is
`-O2 -fPIC -fvisibility=hidden`; the module adds
`-std=gnu++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics
-fno-unwind-tables -fno-asynchronous-unwind-tables -DQT_NO_DEBUG`; both are
stripped. Upstream `check_elf.py` passes for both ARM hard-float libraries
against the target Qt/libc/libcxxrt symbol set. The loader is 205,872 bytes
and the module is 20,652 bytes after stripping.

`libScreenshotOrigin.so` is **not** shipped: it is the target player's own
`libScreenshotShared.so` with only its recorded SONAME changed from
`ScreenshotShared` to `ScreenshotOrigin`. The installer derives it on the
host from the device's stock library and verifies the result before writing.

No Sony binary is stored in this directory. The upstream project and license
are at <https://github.com/miloszfalinski/zx300-audiobooks>; see
`third_party/zx300-audiobooks/UPSTREAM.md` and its `LICENSE` (GPL-3.0).
