// SPDX-License-Identifier: MIT
// Delete one local track row from Sony's MTPDB without running the full
// transparent database rebuild.  The path is resolved through the object_body
// directory tree, then the row is removed in one short transaction.
//
// Input: /contents/ZX300-Remix/dbdel.path (one media path)
// Usage: remix-dbdel
#![no_std]
#![no_main]

use core::ffi::c_void;
use core::panic::PanicInfo;

#[panic_handler]
fn panic(_: &PanicInfo) -> ! {
    loop {}
}

const INPUT_PATH: &[u8] = b"/contents/ZX300-Remix/dbdel.path\0";

const SQL_ROOT: &[u8] =
    b"SELECT object_id FROM object_body WHERE parent_id=0 AND title=? LIMIT 1\0";
const SQL_DIR: &[u8] =
    b"SELECT object_id FROM object_body WHERE parent_id=? AND object_type=1 AND title=? LIMIT 1\0";
const SQL_TRACK: &[u8] =
    b"SELECT object_id FROM object_body WHERE parent_id=? AND object_type=2 AND filename=? LIMIT 1\0";
const SQL_TYPE: &[u8] = b"SELECT object_type FROM object_body WHERE object_id=?\0";
const SQL_DEL_TAG: &[u8] = b"DELETE FROM tagging WHERE object_id=?\0";
const SQL_DEL_BODY: &[u8] = b"DELETE FROM object_body WHERE object_id=?\0";
const SQL_IMAGE_IDS: &[u8] =
    b"SELECT othumb_id, mthumb_id FROM object_body WHERE object_id=?\0";
const SQL_DEL_IMAGE: &[u8] =
    b"DELETE FROM images WHERE id=? AND NOT EXISTS (SELECT 1 FROM object_body o WHERE o.othumb_id=? OR o.mthumb_id=?)\0";

const SQLITE_ROW: i32 = 100;
const SQLITE_DONE: i32 = 101;

extern "C" {
    fn open(path: *const u8, flags: i32, mode: i32) -> i32;
    fn read(fd: i32, buf: *mut u8, count: usize) -> isize;
    fn close(fd: i32) -> i32;
    fn write(fd: i32, buf: *const u8, count: usize) -> isize;
    fn _exit(code: i32) -> !;
}

#[link(name = "sqlite3")]
extern "C" {
    fn sqlite3_open(filename: *const u8, db: *mut *mut c_void) -> i32;
    fn sqlite3_close(db: *mut c_void) -> i32;
    fn sqlite3_prepare_v2(
        db: *mut c_void,
        sql: *const u8,
        nbyte: i32,
        stmt: *mut *mut c_void,
        tail: *mut *mut u8,
    ) -> i32;
    fn sqlite3_step(stmt: *mut c_void) -> i32;
    fn sqlite3_finalize(stmt: *mut c_void) -> i32;
    fn sqlite3_bind_text(
        stmt: *mut c_void,
        idx: i32,
        text: *const u8,
        n: i32,
        destructor: *mut c_void,
    ) -> i32;
    fn sqlite3_bind_int64(stmt: *mut c_void, idx: i32, value: i64) -> i32;
    fn sqlite3_column_int64(stmt: *mut c_void, col: i32) -> i64;
    fn sqlite3_exec(
        db: *mut c_void,
        sql: *const u8,
        cb: *mut c_void,
        arg: *mut c_void,
        err: *mut *mut u8,
    ) -> i32;
    fn sqlite3_changes(db: *mut c_void) -> i32;
    fn sqlite3_busy_timeout(db: *mut c_void, ms: i32) -> i32;
}

fn write_all(fd: i32, mut p: &[u8]) {
    while !p.is_empty() {
        let n = unsafe { write(fd, p.as_ptr(), p.len()) };
        if n <= 0 {
            return;
        }
        p = &p[n as usize..];
    }
}

fn fail(msg: &[u8], code: i32) -> ! {
    write_all(2, msg);
    write_all(2, b"\n");
    unsafe { _exit(code) }
}

fn read_input(buf: *mut u8, cap: usize) -> usize {
    let fd = unsafe { open(INPUT_PATH.as_ptr(), 0, 0) };
    if fd < 0 {
        return 0;
    }
    let mut n = 0usize;
    while n < cap {
        let r = unsafe { read(fd, buf.add(n), cap - n) };
        if r <= 0 {
            break;
        }
        n += r as usize;
    }
    unsafe { close(fd) };
    n
}

unsafe fn lookup(
    db: *mut c_void,
    sql: &[u8],
    parent: Option<i64>,
    text: Option<&[u8]>,
) -> Option<i64> {
    let mut st: *mut c_void = core::ptr::null_mut();
    if sqlite3_prepare_v2(db, sql.as_ptr(), -1, &mut st, core::ptr::null_mut()) != 0 {
        return None;
    }
    let mut idx = 1i32;
    if let Some(p) = parent {
        if sqlite3_bind_int64(st, idx, p) != 0 {
            sqlite3_finalize(st);
            return None;
        }
        idx += 1;
    }
    if let Some(t) = text {
        if sqlite3_bind_text(st, idx, t.as_ptr(), t.len() as i32, (-1isize) as *mut c_void) != 0 {
            sqlite3_finalize(st);
            return None;
        }
    }
    let rc = sqlite3_step(st);
    let result = if rc == SQLITE_ROW {
        Some(sqlite3_column_int64(st, 0))
    } else {
        None
    };
    sqlite3_finalize(st);
    result
}

fn rollback_close(db: *mut c_void) {
    unsafe {
        sqlite3_exec(db, b"ROLLBACK\0".as_ptr(), core::ptr::null_mut(), core::ptr::null_mut(), core::ptr::null_mut());
        sqlite3_close(db);
    }
}

unsafe fn delete_image_if_orphan(db: *mut c_void, image: i64) -> bool {
    if image <= 0 {
        return true;
    }
    let mut st: *mut c_void = core::ptr::null_mut();
    if sqlite3_prepare_v2(db, SQL_DEL_IMAGE.as_ptr(), -1, &mut st, core::ptr::null_mut()) != 0 {
        return false;
    }
    sqlite3_bind_int64(st, 1, image);
    sqlite3_bind_int64(st, 2, image);
    sqlite3_bind_int64(st, 3, image);
    let ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    ok
}

#[no_mangle]
pub extern "C" fn _start() -> ! {
    let mut target = [0u8; 2048];
    let mut n = read_input(target.as_mut_ptr(), target.len());
    if n == 0 {
        fail(b"remix-dbdel: no request", 2);
    }
    while n > 0 && (target[n - 1] == b'\n' || target[n - 1] == b'\r') {
        n -= 1;
    }
    let mut split = usize::MAX;
    for j in 0..n {
        if target[j] == b'\n' {
            split = j;
            break;
        }
    }
    if split == usize::MAX || split == 0 || split + 1 >= n {
        fail(b"remix-dbdel: bad request", 2);
    }
    let mut db_len = split;
    if db_len > 0 && target[db_len - 1] == b'\r' {
        db_len -= 1;
    }
    let mut dbpath = [0u8; 512];
    if db_len == 0 || db_len + 1 > dbpath.len() {
        fail(b"remix-dbdel: bad db path", 2);
    }
    for j in 0..db_len {
        dbpath[j] = target[j];
    }
    dbpath[db_len] = 0;

    let path = &target[split + 1..n];
    let (storage, rel): (i32, &[u8]) =
        if path.starts_with(b"/contents/") {
            (1, &path[10..])
        } else if path.starts_with(b"/contents_ext/") {
            (2, &path[14..])
        } else {
            fail(b"remix-dbdel: bad path", 2);
        };
    if rel.is_empty() {
        fail(b"remix-dbdel: bad path", 2);
    }

    let mut segs = [(0usize, 0usize); 96];
    let mut nseg = 0usize;
    let mut i = 0usize;
    while i < rel.len() {
        if rel[i] == b'/' {
            fail(b"remix-dbdel: bad path", 2);
        }
        let start = i;
        while i < rel.len() && rel[i] != b'/' {
            i += 1;
        }
        let len = i - start;
        let seg = &rel[start..i];
        if seg == b"." || seg == b".." {
            fail(b"remix-dbdel: bad path", 2);
        }
        if nseg >= segs.len() {
            fail(b"remix-dbdel: bad path", 2);
        }
        segs[nseg] = (start, len);
        nseg += 1;
        if i < rel.len() {
            i += 1;
            if i == rel.len() {
                fail(b"remix-dbdel: bad path", 2);
            }
        }
    }
    if nseg < 2 {
        fail(b"remix-dbdel: bad path", 2);
    }

    let mut db: *mut c_void = core::ptr::null_mut();
    unsafe {
        if sqlite3_open(dbpath.as_ptr(), &mut db) != 0 || db.is_null() {
            fail(b"remix-dbdel: open failed", 1);
        }
        sqlite3_busy_timeout(db, 2500);
        if sqlite3_exec(db, b"PRAGMA foreign_keys=ON\0".as_ptr(), core::ptr::null_mut(), core::ptr::null_mut(), core::ptr::null_mut()) != 0 {
            sqlite3_close(db);
            fail(b"remix-dbdel: pragma failed", 1);
        }
        if sqlite3_exec(db, b"BEGIN IMMEDIATE\0".as_ptr(), core::ptr::null_mut(), core::ptr::null_mut(), core::ptr::null_mut()) != 0 {
            sqlite3_close(db);
            fail(b"remix-dbdel: begin busy", 4);
        }
    }

    let root_title: &[u8] = if storage == 1 { b"internal" } else { b"external" };
    let mut cur = match unsafe { lookup(db, SQL_ROOT, None, Some(root_title)) } {
        Some(v) => v,
        None => {
            rollback_close(db);
            fail(b"remix-dbdel: root not found", 3);
        }
    };

    for k in 0..(nseg - 1) {
        let (start, len) = segs[k];
        let seg = &rel[start..start + len];
        match unsafe { lookup(db, SQL_DIR, Some(cur), Some(seg)) } {
            Some(v) => cur = v,
            None => {
                rollback_close(db);
                fail(b"remix-dbdel: folder not found", 3);
            }
        }
    }

    let (start, len) = segs[nseg - 1];
    let fname = &rel[start..start + len];
    let oid = match unsafe { lookup(db, SQL_TRACK, Some(cur), Some(fname)) } {
        Some(v) => v,
        None => {
            rollback_close(db);
            fail(b"remix-dbdel: track not found", 3);
        }
    };

    unsafe {
        let typ = lookup(db, SQL_TYPE, Some(oid), None);
        if typ != Some(2) {
            rollback_close(db);
            fail(b"remix-dbdel: not a media object", 3);
        }

        let thumb1: i64;
        let thumb2: i64;
        let mut img_st: *mut c_void = core::ptr::null_mut();
        if sqlite3_prepare_v2(db, SQL_IMAGE_IDS.as_ptr(), -1, &mut img_st, core::ptr::null_mut()) != 0 {
            rollback_close(db);
            fail(b"remix-dbdel: image query failed", 4);
        }
        sqlite3_bind_int64(img_st, 1, oid);
        if sqlite3_step(img_st) == SQLITE_ROW {
            thumb1 = sqlite3_column_int64(img_st, 0);
            thumb2 = sqlite3_column_int64(img_st, 1);
        } else {
            sqlite3_finalize(img_st);
            rollback_close(db);
            fail(b"remix-dbdel: image query failed", 4);
        }
        sqlite3_finalize(img_st);

        let mut st: *mut c_void = core::ptr::null_mut();
        if sqlite3_prepare_v2(db, SQL_DEL_TAG.as_ptr(), -1, &mut st, core::ptr::null_mut()) != 0 {
            rollback_close(db);
            fail(b"remix-dbdel: tagging prepare failed", 4);
        }
        sqlite3_bind_int64(st, 1, oid);
        if sqlite3_step(st) != SQLITE_DONE {
            sqlite3_finalize(st);
            rollback_close(db);
            fail(b"remix-dbdel: tagging delete failed", 4);
        }
        sqlite3_finalize(st);

        if sqlite3_prepare_v2(db, SQL_DEL_BODY.as_ptr(), -1, &mut st, core::ptr::null_mut()) != 0 {
            rollback_close(db);
            fail(b"remix-dbdel: delete prepare failed", 4);
        }
        sqlite3_bind_int64(st, 1, oid);
        if sqlite3_step(st) != SQLITE_DONE || sqlite3_changes(db) != 1 {
            sqlite3_finalize(st);
            rollback_close(db);
            fail(b"remix-dbdel: delete failed", 4);
        }
        sqlite3_finalize(st);

        if !delete_image_if_orphan(db, thumb1) || (thumb2 != thumb1 && !delete_image_if_orphan(db, thumb2)) {
            rollback_close(db);
            fail(b"remix-dbdel: image cleanup failed", 4);
        }

        if sqlite3_exec(db, b"COMMIT\0".as_ptr(), core::ptr::null_mut(), core::ptr::null_mut(), core::ptr::null_mut()) != 0 {
            rollback_close(db);
            fail(b"remix-dbdel: commit failed", 4);
        }
        sqlite3_close(db);
    }

    write_all(1, b"OK\n");
    unsafe { _exit(0) }
}
