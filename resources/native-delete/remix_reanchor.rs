#![no_std]
#![no_main]

use core::panic::PanicInfo;

#[panic_handler]
fn panic(_: &PanicInfo) -> ! {
    loop {}
}

extern "C" {
    fn open(path: *const u8, flags: i32, mode: i32) -> i32;
    fn read(fd: i32, buf: *mut u8, count: usize) -> isize;
    fn write(fd: i32, buf: *const u8, count: usize) -> isize;
    fn close(fd: i32) -> i32;
    fn _exit(code: i32) -> !;
}

const PATHFILE: &[u8] = b"/contents/ZX300-Remix/reanchor.path\0";
const JSON: &[u8] = b"/contents/ZX300-Remix/library.json\0";
const O_RDONLY: i32 = 0;
static mut BUF: [u8; 4 * 1024 * 1024] = [0; 4 * 1024 * 1024];

fn write_all(mut fd: i32, mut p: &[u8]) {
    while !p.is_empty() {
        let r = unsafe { write(fd, p.as_ptr(), p.len()) };
        if r <= 0 {
            return;
        }
        p = &p[r as usize..];
    }
}

fn read_file(path: &[u8], buf: *mut u8, cap: usize) -> usize {
    let fd = unsafe { open(path.as_ptr(), O_RDONLY, 0) };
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

fn has_at(b: &[u8], i: usize, pat: &[u8]) -> bool {
    i + pat.len() <= b.len() && &b[i..i + pat.len()] == pat
}

fn write_num(mut n: usize) {
    let mut num = [0u8; 20];
    let mut q = num.len();
    if n == 0 {
        q -= 1;
        num[q] = b'0';
    } else {
        while n > 0 {
            q -= 1;
            num[q] = b'0' + (n % 10) as u8;
            n /= 10;
        }
    }
    write_all(1, &num[q..]);
}

#[no_mangle]
pub extern "C" fn _start() -> ! {
    unsafe {
        let mut target = [0u8; 512];
        let mut n = read_file(PATHFILE, target.as_mut_ptr(), target.len());
        while n > 0 && (target[n - 1] == b'\n' || target[n - 1] == b'\r') {
            n -= 1;
        }
        let target = &target[..n];
        if target.is_empty() {
            write_all(1, b"NONE\n");
            _exit(1);
        }

        // Target either starts with '/' (a media path) or is '@N' (All Songs index).
        let mut by_index = false;
        let mut want_idx = 0usize;
        if target[0] == b'@' {
            by_index = true;
            if target.len() == 1 {
                write_all(1, b"NONE\n");
                _exit(1);
            }
            let mut j = 1usize;
            while j < target.len() {
                let c = target[j];
                if c < b'0' || c > b'9' {
                    write_all(1, b"NONE\n");
                    _exit(1);
                }
                want_idx = want_idx * 10 + (c - b'0') as usize;
                j += 1;
            }
        }

        let buf = &mut BUF[..];
        let total = read_file(JSON, buf.as_mut_ptr(), buf.len());
        if total == 0 {
            write_all(1, b"NONE\n");
            _exit(1);
        }

        let mut name = [0u8; 512];
        let mut name_len = 0usize;
        let mut have_name = false;
        let mut path = [0u8; 1024];
        let mut path_len = 0usize;
        let mut idx = 0usize;
        let mut i = 0usize;
        while i < total {
            if has_at(&buf[..total], i, b",\"name\":\"") {
                i += 9;
                name_len = 0;
                while i < total {
                    let c = buf[i];
                    if c == b'"' {
                        i += 1;
                        break;
                    }
                    if c == b'\\' && i + 1 < total {
                        i += 1;
                        let e = buf[i];
                        let d = match e {
                            b'n' => b'\n',
                            b'r' => b'\r',
                            b't' => b'\t',
                            b'"' => b'"',
                            b'\\' => b'\\',
                            b'/' => b'/',
                            _ => e,
                        };
                        if name_len < name.len() {
                            name[name_len] = d;
                            name_len += 1;
                        }
                        i += 1;
                    } else {
                        if name_len < name.len() {
                            name[name_len] = c;
                            name_len += 1;
                        }
                        i += 1;
                    }
                }
                have_name = true;
                continue;
            }
            if has_at(&buf[..total], i, b",\"localPath\":\"") {
                i += 14;
                path_len = 0;
                while i < total {
                    let c = buf[i];
                    if c == b'"' {
                        break;
                    }
                    if c == b'\\' && i + 1 < total {
                        i += 1;
                        let e = buf[i];
                        let d = match e {
                            b'n' => b'\n',
                            b'r' => b'\r',
                            b't' => b'\t',
                            b'"' => b'"',
                            b'\\' => b'\\',
                            b'/' => b'/',
                            _ => e,
                        };
                        if path_len < path.len() {
                            path[path_len] = d;
                            path_len += 1;
                        }
                        i += 1;
                    } else {
                        if path_len < path.len() {
                            path[path_len] = c;
                            path_len += 1;
                        }
                        i += 1;
                    }
                }
                let matched = if by_index {
                    idx == want_idx
                } else {
                    path_len == target.len() && &path[..path_len] == target
                };
                if matched && have_name {
                    write_num(idx);
                    write_all(1, b"\t");
                    write_all(1, &name[..name_len]);
                    write_all(1, b"\t");
                    write_all(1, &path[..path_len]);
                    write_all(1, b"\n");
                    _exit(0);
                }
                idx += 1;
                have_name = false;
                continue;
            }
            i += 1;
        }
        write_all(1, b"NONE\n");
        _exit(1);
    }
}
