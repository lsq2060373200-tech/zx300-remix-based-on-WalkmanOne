# Upstream snapshot

- Project: <https://github.com/miloszfalinski/zx300-audiobooks>
- License: GPL-3.0 (`LICENSE`)
- Snapshot used: the upstream `main` source tree downloaded on 2026-12-22
  (source archive SHA-256 `1f4bb93ec71d66d1f7bd6f879d6c308b0cdef07faa563d59b9404cadef6b97bb`).
- Included here: `tools/resume/` (loader/resume source, build and test
  scripts), `tools/qm_rename.py` (the QM parser this fork's pure-Python
  patch function is based on), `docs/resume-add-on.md`, `README.md` and
  `LICENSE`.  The upstream Sony-upgrade packaging assets are not used by
  this fork and are not included.

The project targets stock NW-ZX300 firmware 2.02 and its original installer
must not be flashed on Walkman One. This fork only reuses the GPL-3.0
loader/resume source and its QM editing technique for a separately backed-up
Walkman One 3.02 installation. The prebuilt loader/module in
`resources/audiobook-resume` were built from this snapshot; the corresponding
source is in this directory.
