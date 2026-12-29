// SPDX-License-Identifier: MIT
// Minimal no_std client for the player-bridge Unix socket.
// Reads one command from stdin, sends it, and prints the reply.
#![no_std]
#![no_main]

use core::ffi::{c_int, c_void};
use core::panic::PanicInfo;

const SOCKET_PATH: &[u8] = b"/tmp/zx300-walkman-player.sock";

#[panic_handler]
fn panic(_: &PanicInfo) -> ! {
    unsafe { _exit(9) }
}

#[repr(C)]
struct SockAddrUn {
    family: u16,
    path: [u8; 108],
}

extern "C" {
    fn socket(domain: c_int, kind: c_int, protocol: c_int) -> c_int;
    fn connect(fd: c_int, addr: *const c_void, len: u32) -> c_int;
    fn send(fd: c_int, buf: *const c_void, len: usize, flags: c_int) -> isize;
    fn recv(fd: c_int, buf: *mut c_void, len: usize, flags: c_int) -> isize;
    fn read(fd: c_int, buf: *mut u8, len: usize) -> isize;
    fn write(fd: c_int, buf: *const u8, len: usize) -> isize;
    fn close(fd: c_int) -> c_int;
    fn _exit(code: c_int) -> !;
}

fn write_all(fd: c_int, mut data: &[u8]) {
    while !data.is_empty() {
        let n = unsafe { write(fd, data.as_ptr(), data.len()) };
        if n <= 0 {
            return;
        }
        data = &data[n as usize..];
    }
}

fn fail(fd: c_int, msg: &[u8]) -> ! {
    unsafe {
        if fd >= 0 {
            close(fd);
        }
        write_all(1, msg);
        _exit(1)
    }
}

#[no_mangle]
pub extern "C" fn _start() -> ! {
    let mut cmd = [0u8; 256];
    let mut used = 0usize;
    while used < cmd.len() - 1 {
        let n = unsafe { read(0, cmd.as_mut_ptr().add(used), cmd.len() - 1 - used) };
        if n <= 0 {
            break;
        }
        used += n as usize;
        if cmd[..used].contains(&b'\n') {
            break;
        }
    }
    if used == 0 {
        fail(-1, b"ERR no_command\n");
    }
    if !cmd[..used].contains(&b'\n') {
        if used >= cmd.len() - 1 {
            fail(-1, b"ERR command_too_long\n");
        }
        cmd[used] = b'\n';
        used += 1;
    }

    let fd = unsafe { socket(1, 1, 0) };
    if fd < 0 {
        fail(-1, b"ERR socket\n");
    }
    let mut addr = SockAddrUn {
        family: 1,
        path: [0u8; 108],
    };
    addr.path[..SOCKET_PATH.len()].copy_from_slice(SOCKET_PATH);
    if unsafe { connect(fd, &addr as *const _ as *const c_void, 110) } != 0 {
        fail(fd, b"ERR connect\n");
    }

    let mut off = 0usize;
    while off < used {
        let n = unsafe { send(fd, cmd.as_ptr().add(off) as *const c_void, used - off, 0) };
        if n <= 0 {
            fail(fd, b"ERR send\n");
        }
        off += n as usize;
    }

    let mut buf = [0u8; 1024];
    loop {
        let n = unsafe { recv(fd, buf.as_mut_ptr() as *mut c_void, buf.len(), 0) };
        if n < 0 {
            fail(fd, b"ERR recv\n");
        }
        if n == 0 {
            break;
        }
        write_all(1, &buf[..n as usize]);
    }
    unsafe {
        close(fd);
        _exit(0)
    }
}
