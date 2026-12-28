#![no_std]
#![no_main]

use core::panic::PanicInfo;

#[panic_handler]
fn panic(_: &PanicInfo) -> ! {
    loop {}
}

extern "C" {
    fn socket(domain: i32, ty: i32, protocol: i32) -> i32;
    fn setsockopt(fd: i32, level: i32, optname: i32, optval: *const u8, optlen: u32) -> i32;
    fn bind(fd: i32, addr: *const u8, len: u32) -> i32;
    fn listen(fd: i32, backlog: i32) -> i32;
    fn accept(fd: i32, addr: *mut u8, len: *mut u32) -> i32;
    fn read(fd: i32, buf: *mut u8, count: usize) -> isize;
    fn write(fd: i32, buf: *const u8, count: usize) -> isize;
    fn open(path: *const u8, flags: i32, mode: i32) -> i32;
    fn close(fd: i32) -> i32;
    fn mkdir(path: *const u8, mode: u32) -> i32;
    fn rmdir(path: *const u8) -> i32;
    fn fork() -> i32;
    fn execl(path: *const u8, arg0: *const u8, ...) -> i32;
    fn signal(sig: i32, handler: usize) -> usize;
    fn usleep(usec: u32) -> i32;
    fn getpid() -> i32;
    fn _exit(code: i32) -> !;
}

const O_RDONLY: i32 = 0;
const O_WRONLY: i32 = 1;
const O_CREAT: i32 = 64;
const O_TRUNC: i32 = 512;

const GATE: &[u8] = b"/contents/ZX300-Remix/delete-enabled\0";
const SCANMARK: &[u8] = b"/db/MTPDB.dat.scanning1\0";
const LOCK: &[u8] = b"/contents/ZX300-Remix/.delete.lock\0";
const DELSTAT: &[u8] = b"/contents/ZX300-Remix/delstat\0";
const PIDFILE: &[u8] = b"/tmp/zx300-remix-httpd.pid\0";
const WORKER: &[u8] = b"/system/vendor/rockbox-zx300/network/remix-delete-worker.sh\0";
const REQ: &[u8] = b"/contents/ZX300-Remix/auto_next_req\0";
const ACK: &[u8] = b"/contents/ZX300-Remix/auto_next_ack\0";

#[repr(C)]
struct SockAddr {
    family: u16,
    port: u16,
    addr: u32,
    zero: [u8; 8],
}

fn write_all(fd: i32, mut buf: &[u8]) {
    while !buf.is_empty() {
        let n = unsafe { write(fd, buf.as_ptr(), buf.len()) };
        if n <= 0 {
            return;
        }
        buf = &buf[n as usize..];
    }
}

fn write_file(path: &[u8], body: &[u8]) {
    let fd = unsafe { open(path.as_ptr(), O_WRONLY | O_CREAT | O_TRUNC, 0o644) };
    if fd >= 0 {
        write_all(fd, body);
        unsafe { close(fd) };
    }
}

fn respond(fd: i32, body: &[u8]) {
    write_all(fd, b"HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: ");
    let mut num = [0u8; 20];
    let mut n = body.len();
    let mut i = num.len();
    if n == 0 {
        i -= 1;
        num[i] = b'0';
    } else {
        while n > 0 {
            i -= 1;
            num[i] = b'0' + (n % 10) as u8;
            n /= 10;
        }
    }
    write_all(fd, &num[i..]);
    write_all(fd, b"\r\nConnection: close\r\n\r\n");
    write_all(fd, body);
}

fn serve(fd: i32) {
    // Request line is small; read until the first newline (the socket is
    // blocking, so read(2) may return the line in chunks).
    let mut buf = [0u8; 2048];
    let mut n = 0usize;
    loop {
        if n >= buf.len() {
            break;
        }
        let r = unsafe { read(fd, buf.as_mut_ptr().add(n), buf.len() - n) };
        if r <= 0 {
            break;
        }
        n += r as usize;
        let mut found = false;
        for b in &buf[..n] {
            if *b == b'\n' {
                found = true;
                break;
            }
        }
        if found {
            break;
        }
    }
    if n == 0 {
        return;
    }

    let mut sp = 0usize;
    while sp < n && buf[sp] != b' ' {
        sp += 1;
    }
    if sp >= n {
        respond(fd, b"FAIL bad_request");
        return;
    }
    let p0 = sp + 1;
    let mut p1 = p0;
    while p1 < n && buf[p1] != b' ' && buf[p1] != b'\r' && buf[p1] != b'\n' {
        p1 += 1;
    }
    let mut path = &buf[p0..p1];
    let mut q = 0usize;
    while q < path.len() {
        if path[q] == b'?' {
            path = &path[..q];
            break;
        }
        q += 1;
    }

    if path == b"/ping" {
        respond(fd, b"PONG");
    } else if path == b"/delstat" {
        let mut b = [0u8; 256];
        let f = unsafe { open(DELSTAT.as_ptr(), O_RDONLY, 0) };
        if f >= 0 {
            let r = unsafe { read(f, b.as_mut_ptr(), b.len()) };
            unsafe { close(f) };
            if r > 0 {
                respond(fd, &b[..r as usize]);
                return;
            }
        }
        respond(fd, b"IDLE");
    } else if path == b"/nextreq" {
        let mut b = [0u8; 1024];
        let f = unsafe { open(REQ.as_ptr(), O_RDONLY, 0) };
        if f >= 0 {
            let r = unsafe { read(f, b.as_mut_ptr(), b.len()) };
            unsafe { close(f) };
            if r > 0 {
                respond(fd, &b[..r as usize]);
                return;
            }
        }
        respond(fd, b"NONE");
    } else if path == b"/ack" {
        write_file(ACK, b"ACK\n");
        respond(fd, b"OK");
    } else if path == b"/del" {
        let g = unsafe { open(GATE.as_ptr(), O_RDONLY, 0) };
        if g < 0 {
            respond(fd, b"FAIL not_ready");
            return;
        }
        unsafe { close(g) };
        let s = unsafe { open(SCANMARK.as_ptr(), O_RDONLY, 0) };
        if s >= 0 {
            unsafe { close(s) };
            respond(fd, b"FAIL scanner_busy");
            return;
        }
        if unsafe { mkdir(LOCK.as_ptr(), 0o755) } != 0 {
            respond(fd, b"FAIL busy");
            return;
        }
        write_file(DELSTAT, b"RUNNING\n");
        let p = unsafe { fork() };
        if p == 0 {
            unsafe {
                close(fd);
                execl(WORKER.as_ptr(), WORKER.as_ptr(), core::ptr::null::<u8>());
                _exit(127);
            }
        } else if p < 0 {
            unsafe { rmdir(LOCK.as_ptr()) };
            respond(fd, b"FAIL fork");
        } else {
            respond(fd, b"QUEUED");
        }
    } else {
        respond(fd, b"FAIL not_found");
    }
}

#[no_mangle]
pub extern "C" fn _start() -> ! {
    unsafe {
        signal(13, 1); // SIGPIPE -> SIG_IGN
        let fd = socket(2, 1, 0);
        if fd < 0 {
            _exit(1);
        }
        let one: i32 = 1;
        setsockopt(fd, 1, 2, &one as *const i32 as *const u8, 4); // SO_REUSEADDR
        let addr = SockAddr {
            family: 2,
            port: 8765u16.to_be(),
            addr: u32::from_ne_bytes([127, 0, 0, 1]),
            zero: [0; 8],
        };
        if bind(fd, &addr as *const SockAddr as *const u8, 16) != 0 {
            _exit(2);
        }
        if listen(fd, 4) != 0 {
            _exit(3);
        }
        let mut pb = [0u8; 20];
        let mut pid = getpid() as usize;
        let mut i = pb.len();
        if pid == 0 {
            i -= 1;
            pb[i] = b'0';
        } else {
            while pid > 0 {
                i -= 1;
                pb[i] = b'0' + (pid % 10) as u8;
                pid /= 10;
            }
        }
        write_file(PIDFILE, &pb[i..]);
        loop {
            let c = accept(fd, core::ptr::null_mut(), core::ptr::null_mut());
            if c < 0 {
                usleep(100000);
                continue;
            }
            serve(c);
            close(c);
        }
    }
}
