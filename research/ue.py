"""UE4.27 reflection reader on top of mem.Proc."""
import struct, json
from mem import Proc

# UE4.27 layouts
O_CLASS, O_NAME, O_OUTER = 0x10, 0x18, 0x20
S_SUPER, S_CHILDPROPS, S_PROPSIZE = 0x40, 0x50, 0x58
F_CLASS, F_NEXT, F_NAME = 0x08, 0x20, 0x28
P_ARRAYDIM, P_ELEMSIZE, P_OFFSET = 0x38, 0x3C, 0x4C
BOOL_FIELDMASK = 0x7B  # FBoolProperty: FieldSize, ByteOffset, ByteMask, FieldMask @0x78..


class UE:
    def __init__(self):
        self.p = Proc()
        g = json.load(open("globals.json"))
        self.gnames = self.p.base + g["gnames_rva"]
        self.gobjects = self.p.base + g["gobjects_rva"]
        self._nc = {}
        self._blocks = {}

    def fname(self, idx):
        if idx in self._nc:
            return self._nc[idx]
        blk, off = idx >> 16, (idx & 0xFFFF) * 2
        bp = self._blocks.get(blk) or self._blocks.setdefault(blk, self.p.u64(self.gnames + 0x10 + blk * 8))
        raw = self.p.read(bp + off, 2)
        if not raw:
            return "?"
        hdr = struct.unpack("<H", raw)[0]
        ln = hdr >> 6
        wide = hdr & 1
        s = self.p.read(bp + off + 2, ln * (2 if wide else 1)) or b""
        s = s.decode("utf-16-le" if wide else "latin-1", "replace")
        self._nc[idx] = s
        return s

    def name_at(self, addr):
        raw = self.p.read(addr, 8)
        if not raw:
            return "?"
        idx, num = struct.unpack("<II", raw)
        n = self.fname(idx)
        return f"{n}_{num - 1}" if num else n

    def num_objects(self):
        return self.p.i32(self.gobjects + 0x10 + 0x14)

    def objects(self):
        objs = self.p.u64(self.gobjects + 0x10)
        n = self.num_objects()
        for c in range((n + 0xFFFF) // 0x10000):
            chunk = self.p.u64(objs + c * 8)
            cnt = min(0x10000, n - c * 0x10000)
            raw = self.p.read(chunk, cnt * 0x18) or b""
            for i in range(len(raw) // 0x18):
                o = struct.unpack_from("<Q", raw, i * 0x18)[0]
                if o:
                    yield o

    def obj_name(self, o):
        return self.name_at(o + O_NAME)

    def cls(self, o):
        return self.p.u64(o + O_CLASS)

    def full_name(self, o):
        parts, cur = [], o
        while cur:
            parts.append(self.obj_name(cur))
            cur = self.p.u64(cur + O_OUTER)
        return self.obj_name(self.cls(o)) + " " + ".".join(reversed(parts))

    def super_of(self, s):
        return self.p.u64(s + S_SUPER)

    def inherits(self, cls, name):
        while cls:
            if self.obj_name(cls) == name:
                return True
            cls = self.super_of(cls)
        return False

    def props(self, s):
        """Yield (name, type, offset, size) for FProperties directly on struct s."""
        f = self.p.u64(s + S_CHILDPROPS)
        while f:
            fc = self.p.u64(f + F_CLASS)
            t = self.fname(self.p.u32(fc)) if fc else "?"
            yield (self.name_at(f + F_NAME), t, self.p.i32(f + P_OFFSET), self.p.i32(f + P_ELEMSIZE), f)
            f = self.p.u64(f + F_NEXT)

    def all_props(self, s):
        chain = []
        while s:
            chain.append(s)
            s = self.super_of(s)
        for st in reversed(chain):
            for pr in self.props(st):
                yield (self.obj_name(st),) + pr
