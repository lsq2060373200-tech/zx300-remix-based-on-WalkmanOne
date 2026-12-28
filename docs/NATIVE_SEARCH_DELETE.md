# Sony native local search and delete-current (experiment)

Status: experimental, 2026-12-28.  This is the Sony-native counterpart of the
NetEase local-library work.  It is injected through the existing QML probe;
no Sony binary or stock QML resource is edited, and no first-install package
is rebuilt by this experiment.

## Native local search

A small `搜索` button is placed on the native `AllTrackList` page.  It opens
an injected overlay with the stock `ImePanelPopup.qml` (the native Pinyin /
English input panel) and searches the generated index.  Selecting a result
calls the real `AllTrackList.touchListAt(index, title)` signal, so Sony's own
player creates the queue; this is not a cloud queue.

- Index: `/contents/.remix-diag/local-library.json`
- Device-side generator: `/system/vendor/rockbox-zx300/network/remix-local-index`
- Host generator remains `python tools/remix_local_index.py <MTPDB.dat> <out.json>`.
- The index order is the SQL order used by the MTPDB all-songs query
  (`initial, sort_str, object_id`).  It must match the native All Songs order
  for `touchListAt` to select the intended track.
- The native overlay closes the input panel through
  `InputContextProxyHelper.closeInputContextPlugin()` after a query, so the
  keyboard does not remain over the result list.

The index is rebuilt after a native delete by the same delete script.  The
overlay calls `reloadIndex()` after a successful delete.  The current index
generator is a small dynamically-linked SQLite helper; it loads
`/system/lib/libsqlite3.so` at runtime and does not add a link dependency to
the launcher.

## Native delete-current

A `删除` button is added to the native `MusicPlayer` page.  It is visible only
while that page is active.  Tapping it shows a confirmation sheet; only the
confirm action sends a service request.

The queued operation is intentionally outside the QML event loop:

1. `/system/vendor/rockbox-zx300/network/remix-delete-current.sh` finds the
   current audio file from MediaStore's open descriptors.
2. It refuses to run while `/db/MTPDB.dat.scanning1` exists.
3. It sends the stock WMPORT `KEY_NEXTSONG` (163) through the WMPORT input
   device and waits for MediaStore to open a different audio file.
4. Only after that verification does it unlink the old file.
5. It runs the stock `sony-db-scan 12`, then `remix-local-index` to rebuild
   the search index.
6. State is written to `/contents/.remix-diag/delete-status`; the native
   confirmation sheet polls that file.

If the queue has no next track, the script stops with `FAIL no_next` and does
not delete.  **Queue re-anchoring / single-track fallback is not implemented
yet.**  It also does not repair a queue that already contains an invalid
entry.  The script's success criterion is only that MediaStore moved and the
old path was removed; the stock player's subsequent queue behavior still
needs a separate validation.

The service action is `sony-delete-current` and requires
`{"confirm":true}`.  It is handled before the normal cloud-active gate so it
also works while the NetEase overlay is hidden.  The launcher binary must be
rebuilt after this route was added.

## Files and build

- `resources/astrapod/SonyNativeSearch.qml`
- `resources/astrapod/SonyNativeDelete.qml`
- `tools/native-cloud/remix_delete_current.sh` (LF line endings)
- `tools/native-cloud/remix_local_index.c`
- `tools/build_sony_cloud_script.py` embeds both native components.
- `tools/build_native_cloud.sh` builds `remix-local-index` alongside
  `sony-db-scan` and `sony-cloud-body.js`.

Manual deployment used for this experiment:

- `/system/vendor/rockbox-zx300/launcher` (Rust-lite)
- `/system/vendor/rockbox-zx300/sony-cloud-body.js`
- `/system/vendor/rockbox-zx300/network/remix-delete-current.sh`
- `/system/vendor/rockbox-zx300/network/remix-local-index`

The first-install package and GitHub Release are not rebuilt here.  A future
packaging change must include both new network files and the launcher/QML
pair together.

## Validation notes

The native index helper was compared semantically with the host generator:
both produced 7,102 entries with the same fields and ordering.  The native
search overlay loaded the 7,102-entry index, opened the stock input panel,
filtered `Alcest` to 6 results, and closed the keyboard after the query.

The delete script was exercised during development; it can remove the real
current file, so it must only be run after explicit user confirmation.  A
track removed during a direct test was recovered from the raw exFAT SD card
(data was contiguous; the deleted directory entry still held first-cluster
and size), verified as a decodable 25,604,758-byte FLAC (226.506667 s), and
restored to its original path.  The library was then rescanned.  See the local
WORKLOG for the detailed recovery record; no personal track name is included
in this document.
