# Local-library search and OOM diagnostics (experiment)

> Status: experimental, 2026-12-28.  This is a ZX300A adaptation of the
> WM1A study, not a finished production feature.  No Sony binary was changed;
> the search UI is injected through the existing Remix QML probe.  The Sony
> native All Songs / player counterpart is described in
> [NATIVE_SEARCH_DELETE.md](NATIVE_SEARCH_DELETE.md).

## Local-library search

The local music page has a `全库搜索` button.  It opens the existing search page
in `本地` mode and searches the generated index.  A successful result can be
opened with the normal local-playback path.

- Index: `/contents/.remix-diag/local-library.json`
- Host generator: `python tools/remix_local_index.py <MTPDB.dat> <output.json>`
- Device generator: `/system/vendor/rockbox-zx300/network/remix-local-index`
- Input: `/db/MTPDB.dat`, pulled from the player for the host generator.
- Current reference library: 7,102 `object_type=2, media_type=1, group_id=1`
  entries; index size 2,278,421 bytes.

The host index remains useful for development.  The native delete script now
runs the device-side generator after a delete and the search overlay reloads
the file; this removes the original limitation that the index could only be
rebuilt on the host.  Index generation is still not run on every boot or for
every external media change, and cover lookups for index entries are not
populated.  First load of the 2.3 MB JSON took about 10 seconds on the current
reference device; this is a known prototype limitation, not a final loading
strategy.

The QML uses `JSON.parse` rather than a large QML array literal, following the
WM1A measurement that a 3,418-entry QML literal took about 22 s.  Only the
existing `QML_XHR_ALLOW_FILE_READ=1` file-read path is used.

## OOM / track-switch diagnostics

`tools/remix_oom_diag.sh` is a standalone root-ADB logger.  It writes one CSV
row every two seconds to `/contents/.remix-diag/oom.csv`, tracks memory and
FD/thread counts for the Remix/Sony processes, detects the currently open
audio file through MediaStore/player/probe descriptors, and marks a track
change as `SW`.  It also preserves `/proc/last_kmsg` in
`/contents/.remix-diag/last_kmsg.txt`.

It does not install a boot service and does not modify playback.  It is
intentionally a manual experiment; start it with `busybox sh` after pushing it
to `/data/local/tmp`.  Stop it by killing the shell process.

On the 2026-12-28 trial, 20 `next` requests produced 14 logged file switches
across 10 distinct tracks.  `HgrmMediaPlayerApp` RSS stayed in the observed
155-164 MB band (first 162,660 KB, last 162,760 KB); no monotonic growth was
seen, and no OOM occurred.  This is a baseline only: it does not prove there is
no longer-running leak.

## Delete-current now has a native entry

The WM1A-style order was validated with a temporary copy and then wired to the
Sony native player:

- A temporary `RemixDeleteTest/test.flac` was added and scanned; MTPDB gained
  one row.
- After the temporary row was removed, a Sony `sony-db-scan 12` pass removed
  the row and restored the count to 7,102.
- A temporary local queue was played, switched to a different track, and only
  then was the temporary file deleted; the queue stayed on the other track.
- The native player's Option menu now has a confirmation-gated `删除` item
  (appended at runtime); selecting it opens the confirmation sheet.  Its
  service script uses MediaStore descriptors, sends WMPORT next, verifies
  the current file changed, unlinks, rescans, and rebuilds the search index.
  The native search button on `AllTrackList` calls the stock
  `touchListAt(index,title)` playback path.

This is still an experiment.  Single-track queues stop with `FAIL no_next`
instead of using a fallback; queue re-anchoring after deletion and repair of an
already-invalid native queue remain unresolved.  During development a real
track was accidentally removed by a direct test request, recovered from the
raw exFAT card into its original path, verified as a decodable FLAC, and the
library was rescanned.  The detailed recovery record is in the local WORKLOG;
the public docs do not include the track identity.

## Related files

- `resources/sony-cloud/NativeCloud.qml` — NetEase local search mode.
- `resources/astrapod/SonyNativeSearch.qml` — Sony native All Songs search.
- `resources/astrapod/SonyNativeDelete.qml` — Sony native player delete UI.
- `tools/native-cloud/remix_delete_current.sh` — native delete worker.
- `tools/native-cloud/remix_local_index.c` — device-side index generator.
- `tools/remix_local_index.py` — host-side MTPDB index generator.
- `tools/remix_oom_diag.sh` — standalone OOM/track-switch logger.
