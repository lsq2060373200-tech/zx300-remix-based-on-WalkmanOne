# Sony native local search and delete-current (experiment)

Status: experimental, 2026-12-29.  This is the Sony-native counterpart of the
NetEase local-library work.  It is injected through the existing QML probe;
no Sony binary or stock QML resource is edited, and no first-install package
is rebuilt by this experiment.

## Native local search

A black, icon-only search button (48x48, white magnifier) sits at the top-right
of the native `AllTrackList` list area.  Its position is adapted to the ZX300
page geometry (the native title area is 88px; the button center is near
x368/y124), not copied literally from the WM1A 480x854 layout.

Tapping it opens an in-page SearchView over the list area below the native
`所有歌曲` title.  The native screen, title and navigation stay in place; this
is not a separate page or a new route.  The view follows the WM1A record 4.1 /
4.3 layout:

- back arrow at the left;
- large search box with search/clear icons;
- info line `曲库中 N 首，找到 M 首`;
- 85px result rows: title 26px/312px, format 80px at right (high-resolution
  gold), duration below it, artist on the second line, `#333333` divider;
- selecting a result calls the real `AllTrackList.touchListAt(index, title)`.

The ZX300 adaptation uses the stock `ImePanelPopup.qml` as the input panel,
not the record's direct `InputContextProxyHelper` path.  On this device the
direct-helper / reparented experimental variants repeatedly froze the Qt UI
and triggered watchdog resets; that path was removed.  `ImePanelPopup` is
reused, closed through `Qt.inputMethod.commit()` +
`closeInputContextPlugin()`, and reloaded on reopen with `onImeTypeChanged()`.
Destroying it while closing is also avoided.  The popup's own field is used
for typing; its OK runs the query, then results are shown in the in-page view.
This tradeoff keeps the page layout but does not mirror the record's live
type-to-filter while the native input panel is open.

Index: `/contents/.remix-diag/local-library.json`.  The device-side generator
is `/system/vendor/rockbox-zx300/network/remix-local-index`; the host generator
is `python tools/remix_local_index.py <MTPDB.dat> <out.json>`.  The index order
is the MTPDB all-songs SQL order (`initial, sort_str, object_id`).  The current
library is 7,099 tracks: the user deleted three NetEase local files themselves;
the index was regenerated from that DB after confirming it was not a native
delete.

## Native delete-current

The `删除` entry is appended at runtime to the stock `OptionMenu` opened by
the player's bottom-right Option button.  This follows the WM1A record
3.4(1): the row is added to the menu model with index `-7777`, in the player
context only, and the menu is closed before the confirmation sheet opens.
Unlike the record's QRC patch, this build injects QML and does not edit the
stock `OptionMenu.qml`; the row uses `type:"true"` so its click emits
`menuChange` into the injected component instead of the native `selected()`
path.  The component then calls the menu's `accepted()` and opens its own
confirmation overlay.  The old floating delete button on the player page was
removed.  The menu-item click was verified by emitting `menuChange(-7777)`;
it opened the confirmation without sending a delete request or removing a
file.

The row uses the native 66x88 icon column and a 66x88 white trash-can asset
(`ic_trash.png`), so it matches the existing OptionMenu items, which all carry
native icons.  After appending the row the component re-runs the menu's
`setWidth()` (with retries) so the new row gets the same icon/text column
widths.  A screenshot of the native menu confirmed the row sits with the other
items at the same height and with a matching icon; no visual overlap was
observed.  The search/back/trash icons are deployed under
`/contents/.remix-diag/ui/`.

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
- `resources/native-icons/ic_trash.png`, `ic_search.png`, `ic_search_dark.png`,
  `ic_back.png` (deployed to `/contents/.remix-diag/ui/`)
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
filtered `Alcest` to 6 results, closed the keyboard after the query, and
reopened it with the keyboard visible.  The black search button is styled to
match the native page.  The player Option menu contains a ninth row, `删除`,
with index `-7777`; its `menuChange` opens the confirmation state.

The delete script was exercised during development; it can remove the real
current file, so it must only be run after explicit user confirmation.  A
track removed during a direct test was recovered from the raw exFAT SD card
(data was contiguous; the deleted directory entry still held first-cluster
and size), verified as a decodable 25,604,758-byte FLAC (226.506667 s), and
restored to its original path.  The library was then rescanned.  See the local
WORKLOG for the detailed recovery record; no personal track name is included
in this document.
