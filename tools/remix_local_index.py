#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the experimental local-library search index from Sony MTPDB.dat.

This is a host-side prototype.  The Walkman does not ship Python; pull
/db/MTPDB.dat, run this script, and push the resulting JSON to
/contents/.remix-diag/local-library.json for the current QML experiment.
"""
from __future__ import annotations

import argparse
import json
import sqlite3
from pathlib import Path

FORMATS = {4: "WAV", 5: "MP3", 6: "WMA", 7: "AAC", 14: "FLAC", 17: "DSF", 18: "DFF"}


def build(db: Path) -> dict:
    con = sqlite3.connect(db)
    con.row_factory = sqlite3.Row
    parents = {r["object_id"]: r["parent_id"] for r in con.execute("select object_id,parent_id from object_body")}
    rows = con.execute(
        """
        select o.object_id,o.title,o.filename,o.storage_no,o.album_id,o.artist_id,
               o.format,o.is_high_resolution,o.initial,o.sort_str,
               a.value as album,ar.value as artist,d.value as duration
        from object_body o
        left join albums a on a.id=o.album_id
        left join artists ar on ar.id=o.artist_id
        left join object_ext_int d on d.object_id=o.object_id and d.akey=12
        where o.object_type=2 and o.media_type=1 and o.group_id=1
        order by o.initial,o.sort_str,o.object_id
        """
    ).fetchall()
    items = []
    for r in rows:
        parts = []
        obj = r["object_id"]
        while obj:
            row = con.execute("select filename from object_body where object_id=?", (obj,)).fetchone()
            parts.append(row[0] or "")
            obj = parents.get(obj)
        parts.reverse()
        if r["storage_no"] == 1:
            prefix = "/contents/"
        elif r["storage_no"] == 2:
            prefix = "/contents_ext/"
        else:
            prefix = "/contents/"
        items.append(
            {
                "id": str(r["object_id"]),
                "name": r["title"] or "",
                "artist": r["artist"] or "",
                "album": r["album"] or "",
                "duration": int(r["duration"] or 0),
                "format": FORMATS.get(r["format"], ""),
                "source": "本机" if r["storage_no"] == 1 else "SD卡",
                "localPath": prefix + "/".join(parts[1:]),
                "local": True,
                "artLocal": True,
                "highRes": bool(r["is_high_resolution"]),
            }
        )
    con.close()
    return {"total": len(items), "items": items}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("db", type=Path, help="MTPDB.dat pulled from the player")
    ap.add_argument("output", type=Path, help="local-library.json to push to the player")
    args = ap.parse_args()
    result = build(args.db)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(result, ensure_ascii=False, separators=(",", ":")),
        encoding="utf-8",
    )
    print(f"{result['total']} tracks -> {args.output} ({args.output.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
