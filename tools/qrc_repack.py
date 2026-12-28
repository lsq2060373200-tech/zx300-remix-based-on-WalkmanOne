#!/usr/bin/env python3
"""Inspect or patch one Qt resource tree in a 32-bit little-endian ELF.

This is the slot-preserving repacker described in section 2.1 of the WM1A
record: the resource tree, name table and data area stay at their original
addresses, and only data entries are replaced in place.  It is deliberately
limited to one explicitly supplied tree so a patch can be audited.

The ZX300 app has more than one resource tree; pass the tree/name/data VAs
from the extraction report.  Example for the current app:

  python tools/qrc_repack.py inspect app --tree 0x5e0356 \\
      --names 0x5e0dc8 --data 0x5e2bfe

  python tools/qrc_repack.py replace app app.out --tree 0x5e0356 \\
      --names 0x5e0dc8 --data 0x5e2bfe \\
      --path components/menu/OptionMenu.qml --file OptionMenu.qml
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

ELF_NODE_SIZE = 14  # Qt 5 resource directory/file node


def vaddr_to_off(data, addr):
    """Map an ELF virtual address through PT_LOAD."""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("expected 32-bit little-endian ELF")
    phoff = struct.unpack_from("<I", data, 0x1C)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 0x2A)
    for i in range(phnum):
        off = phoff + i * phentsize
        p_type, p_offset, p_vaddr, _p_paddr, p_filesz, p_memsz, _flags, _align = \
            struct.unpack_from("<IIIIIIII", data, off)
        if p_type == 1 and p_vaddr <= addr < p_vaddr + max(p_filesz, p_memsz):
            return p_offset + (addr - p_vaddr)
    raise ValueError("virtual address %#x is not in a PT_LOAD segment" % addr)


def qt_hash(name):
    h = 0
    for ch in name:
        h = ((h << 4) + ord(ch)) & 0xFFFFFFFF
        h ^= (h & 0xF0000000) >> 23
        h &= 0x0FFFFFFF
    return h


class QrcTree:
    def __init__(self, data, tree_va, names_va, data_va, node_size=ELF_NODE_SIZE):
        self.data = data
        self.node_size = node_size
        self.tree_va = tree_va
        self.names_va = names_va
        self.data_va = data_va
        self.tree_off = vaddr_to_off(data, tree_va)
        self.names_off = vaddr_to_off(data, names_va)
        self.data_off = vaddr_to_off(data, data_va)
        self.nodes = {}
        self.paths = {}
        self._parse()

    def _node(self, i):
        off = self.tree_off + i * self.node_size
        if off + self.node_size > len(self.data):
            raise ValueError("node %d outside file" % i)
        name, flags = struct.unpack_from(">IH", self.data, off)
        if flags & ~0x3:
            raise ValueError("bad node flags %#x at node %d" % (flags, i))
        if flags & 2:
            count, first = struct.unpack_from(">II", self.data, off + 6)
            return {"kind": "dir", "name": name, "flags": flags,
                    "count": count, "first": first, "off": off}
        country, language, data = struct.unpack_from(">HHI", self.data, off + 6)
        return {"kind": "file", "name": name, "flags": flags,
                "country": country, "language": language, "data": data, "off": off}

    def _name(self, off):
        p = self.names_off + off
        if p + 6 > len(self.data):
            raise ValueError("name offset outside file")
        ln, h = struct.unpack_from(">HI", self.data, p)
        if not 0 < ln < 512:
            raise ValueError("invalid name length")
        raw = self.data[p + 6:p + 6 + 2 * ln]
        try:
            name = raw.decode("utf-16-be")
        except UnicodeDecodeError:
            raise ValueError("invalid UTF-16 resource name")
        if qt_hash(name) != h:
            raise ValueError("resource name hash mismatch")
        return name

    def _parse(self):
        todo = [0]
        while todo:
            i = todo.pop()
            if i in self.nodes:
                continue
            n = self._node(i)
            self.nodes[i] = n
            if n["kind"] == "dir":
                if n["count"] > 20000 or n["first"] > 200000:
                    raise ValueError("implausible directory")
                todo.extend(range(n["first"], n["first"] + n["count"]))

        def walk(i, prefix):
            n = self.nodes[i]
            name = "" if i == 0 else self._name(n["name"])
            path = prefix + "/" + name if name else prefix
            if n["kind"] == "dir":
                for child in range(n["first"], n["first"] + n["count"]):
                    walk(child, path)
            else:
                self.paths[path] = i

        walk(0, "")
        # Data offsets are unique in the stock trees; detect aliases so a
        # replacement can never accidentally patch two resources.
        file_offsets = [self.nodes[i]["data"] for i in self.paths.values()]
        if len(set(file_offsets)) != len(file_offsets):
            raise ValueError("resource tree aliases data; refusing to patch")

    def slot(self, path):
        node = self.nodes[self.paths[self.normalize(path)]]
        offsets = sorted(self.nodes[i]["data"] for i in self.paths.values())
        pos = offsets.index(node["data"])
        if pos + 1 >= len(offsets):
            raise ValueError("last data slot has no next entry; use an explicit bound")
        return offsets[pos + 1] - node["data"]

    def raw(self, path):
        path = self.normalize(path)
        node = self.nodes[self.paths[path]]
        p = self.data_off + node["data"]
        entry_len = struct.unpack_from(">I", self.data, p)[0]
        payload = self.data[p + 4:p + 4 + entry_len]
        if len(payload) != entry_len:
            raise ValueError("data entry outside file")
        if node["flags"] & 1:
            if len(payload) < 4:
                raise ValueError("short compressed entry")
            raw_len = struct.unpack_from(">I", payload, 0)[0]
            raw = zlib.decompress(payload[4:])
            if len(raw) != raw_len:
                raise ValueError("raw length mismatch")
            return raw
        return payload

    @staticmethod
    def normalize(path):
        return "/" + path.lstrip("/")

    def describe(self, suffix=""):
        rows = []
        offsets = sorted(self.nodes[i]["data"] for i in self.paths.values())
        for path, i in sorted(self.paths.items()):
            if suffix and not path.endswith(suffix):
                continue
            node = self.nodes[i]
            raw = self.raw(path)
            pos = offsets.index(node["data"])
            slot = offsets[pos + 1] - node["data"] if pos + 1 < len(offsets) else -1
            rows.append((path, node["data"], slot, node["flags"] & 1,
                         len(raw), None))
        return rows

    def replace(self, path, raw, compress=True):
        path = self.normalize(path)
        if path not in self.paths:
            raise ValueError("resource not found: " + path)
        node = self.nodes[self.paths[path]]
        slot = self.slot(path)
        if compress:
            payload = struct.pack(">I", len(raw)) + zlib.compress(raw, 9)
            flags = (node["flags"] | 1)
        else:
            payload = raw
            flags = node["flags"] & ~1
        entry = struct.pack(">I", len(payload)) + payload
        if len(entry) > slot:
            raise ValueError(
                "new entry %d bytes does not fit slot %d for %s (raw %d, compressed %d)"
                % (len(entry), slot, path, len(raw), len(entry)))
        p = self.data_off + node["data"]
        self.data[p:p + slot] = entry + b"\x00" * (slot - len(entry))
        struct.pack_into(">H", self.data, node["off"] + 4, flags)
        node["flags"] = flags
        return len(entry), slot


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=("inspect", "replace"))
    ap.add_argument("elf")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--tree", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--names", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--data", required=True, type=lambda x: int(x, 0))
    ap.add_argument("--node-size", type=int, default=ELF_NODE_SIZE)
    ap.add_argument("--path")
    ap.add_argument("--file")
    ap.add_argument("--raw", action="store_true",
                    help="store uncompressed instead of compressing")
    ap.add_argument("--suffix", default="",
                    help="inspect only paths ending with this string")
    args = ap.parse_args()

    data = bytearray(Path(args.elf).read_bytes())
    tree = QrcTree(data, args.tree, args.names, args.data, args.node_size)

    if args.action == "inspect":
        print("tree @ %#x names @ %#x data @ %#x: %d nodes, %d files" %
              (args.tree, args.names, args.data, len(tree.nodes), len(tree.paths)))
        for path, off, slot, comp, rawlen, _ in tree.describe(args.suffix):
            print("%-55s off=%#08x slot=%5d flags=%d raw=%d" %
                  (path, off, slot, comp, rawlen))
        return

    if not args.out or not args.path or not args.file:
        ap.error("replace needs OUT, --path and --file")
    if Path(args.elf).resolve() == Path(args.out).resolve():
        ap.error("refusing to overwrite the input app; write a separate output")

    before = tree.raw(args.path)
    raw = Path(args.file).read_bytes()
    n, slot = tree.replace(args.path, raw, compress=not args.raw)
    Path(args.out).write_bytes(data)
    check = QrcTree(Path(args.out).read_bytes(), args.tree, args.names, args.data, args.node_size)
    after = check.raw(args.path)
    if after != raw:
        raise SystemExit("round-trip mismatch for " + args.path)
    print("patched %s: %d raw -> %d entry bytes in %d-byte slot; round-trip OK" %
          (args.path, len(before), n, slot))


if __name__ == "__main__":
    main()
