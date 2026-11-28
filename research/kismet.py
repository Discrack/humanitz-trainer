"""Minimal UE4.27 Kismet bytecode disassembler (enough to read Blueprint logic as expression trees)."""
import struct, sys
from ue import UE

ue = UE()
FUNCS = {}
FIELD_NAMES = {}


def load_names():
    for o in ue.objects():
        cn = ue.obj_name(ue.cls(o))
        if cn == "Function":
            FUNCS[o] = ue.obj_name(o)


def field_name(ptr):
    if ptr in FIELD_NAMES:
        return FIELD_NAMES[ptr]
    n = ue.name_at(ptr + 0x28) if ptr else "null"
    FIELD_NAMES[ptr] = n
    return n


def obj_name(ptr):
    if not ptr:
        return "None"
    return FUNCS.get(ptr) or ue.obj_name(ptr)


class Dis:
    def __init__(self, sc):
        self.sc, self.i = sc, 0

    def u8(self): v = self.sc[self.i]; self.i += 1; return v
    def u16(self): v = struct.unpack_from("<H", self.sc, self.i)[0]; self.i += 2; return v
    def u32(self): v = struct.unpack_from("<I", self.sc, self.i)[0]; self.i += 4; return v
    def i32(self): v = struct.unpack_from("<i", self.sc, self.i)[0]; self.i += 4; return v
    def f32(self): v = struct.unpack_from("<f", self.sc, self.i)[0]; self.i += 4; return v
    def u64(self): v = struct.unpack_from("<Q", self.sc, self.i)[0]; self.i += 8; return v
    def sname(self): idx, _, num = struct.unpack_from("<III", self.sc, self.i); self.i += 12; return ue.fname(idx)

    def params(self):
        out = []
        while self.sc[self.i] != 0x16:
            out.append(self.expr())
        self.i += 1
        return out

    def expr(self):
        op = self.u8()
        if op in (0x00, 0x01, 0x02, 0x48, 0x6C): return {0: "L:", 1: "", 2: "D:", 0x48: "Out:", 0x6C: "Sp:"}[op] + field_name(self.u64())
        if op == 0x04: return f"return {self.expr()}"
        if op == 0x06: return f"goto {self.u32()}"
        if op == 0x07: t = self.u32(); return f"if not ({self.expr()}) goto {t}"
        if op == 0x09: self.u16(); self.u8(); return f"assert {self.expr()}"
        if op == 0x0B: return "nop"
        if op == 0x0F: self.u64(); d = self.expr(); s = self.expr(); return f"{d} = {s}"
        if op in (0x14, 0x5F, 0x60, 0x43, 0x44): d = self.expr(); s = self.expr(); return f"{d} = {s}"
        if op == 0x64: p = self.u64(); return f"frame.{field_name(p)} = {self.expr()}"
        if op == 0x12: return f"[class] {obj_name(self.u64())}"
        if op == 0x13: c = self.u64(); return f"MetaCast<{obj_name(c)}>({self.expr()})"
        if op == 0x15: return "EndParmValue"
        if op == 0x16: return ")"
        if op == 0x17: return "self"
        if op == 0x18: self.u32(); return self.expr()
        if op in (0x19, 0x1A, 0x51):
            ctx = self.expr()
            if op == 0x51: return f"iface({ctx})"
            self.u32(); self.u64()
            return f"{ctx}.{self.expr()}"
        if op in (0x1B, 0x45): n = self.sname(); return f"{n}({', '.join(self.params())})"
        if op in (0x1C, 0x46, 0x68): f = self.u64(); return f"{obj_name(f)}({', '.join(self.params())})"
        if op == 0x1D: return str(self.i32())
        if op == 0x1E: return f"{self.f32():g}"
        if op == 0x1F:
            j = self.sc.index(b"\0", self.i); s = self.sc[self.i:j].decode("latin-1"); self.i = j + 1; return repr(s)
        if op == 0x20: return f"obj:{obj_name(self.u64())}"
        if op == 0x21: return f"'{self.sname()}'"
        if op in (0x22, 0x23): v = struct.unpack_from("<3f", self.sc, self.i); self.i += 12; return f"vec{v}"
        if op == 0x24: return f"byte {self.u8()}"
        if op == 0x25: return "0"
        if op == 0x26: return "1"
        if op == 0x27: return "true"
        if op == 0x28: return "false"
        if op == 0x29:
            kind = self.u8()
            if kind == 0: return "text''"
            if kind in (1, 2):  # localized / invariant
                parts = [self.expr() for _ in range(3 if kind == 1 else 1)]; return f"text{parts}"
            if kind == 3: return f"text<{self.expr()}>"
            if kind == 4: self.u64(); self.expr(); return "text<table>"
            return f"text?{kind}"
        if op == 0x2A: return "nullptr"
        if op == 0x2B: self.i += 40; return "transform"
        if op == 0x2C: return str(self.u8())
        if op == 0x2D: return "nullIface"
        if op == 0x2E: c = self.u64(); return f"Cast<{obj_name(c)}>({self.expr()})"
        if op == 0x2F:
            st = self.u64(); self.i32(); items = []
            while self.sc[self.i] != 0x30: items.append(self.expr())
            self.i += 1; return f"{obj_name(st)}{{{', '.join(items)}}}"
        if op == 0x31:
            a = self.expr(); items = []
            while self.sc[self.i] != 0x32: items.append(self.expr())
            self.i += 1; return f"{a} = [{', '.join(items)}]"
        if op == 0x33: return f"prop:{field_name(self.u64())}"
        if op == 0x34:
            j = self.i
            while self.sc[j:j + 2] != b"\0\0": j += 2
            s = self.sc[self.i:j].decode("utf-16-le"); self.i = j + 2; return repr(s)
        if op in (0x35, 0x36): return str(self.u64())
        if op == 0x38: self.u8(); return self.expr()
        if op in (0x39, 0x3B):   # EX_SetSet / EX_SetMap: target, count, items until EX_EndSet / EX_EndMap
            a = self.expr(); self.i32(); end = op + 1; items = []
            while self.sc[self.i] != end: items.append(self.expr())
            self.i += 1; return f"{a} = {{{', '.join(items)}}}"
        if op in (0x3D, 0x3F):   # EX_SetConst / EX_MapConst: inner prop(s), count, items until end marker
            self.u64()
            if op == 0x3F: self.u64()
            self.i32(); end = op + 1; items = []
            while self.sc[self.i] != end: items.append(self.expr())
            self.i += 1; return f"const{{{', '.join(items)}}}"
        if op == 0x42: p = self.u64(); return f"{self.expr()}.{field_name(p)}"
        if op == 0x4C: return f"push {self.u32()}"
        if op == 0x4D: return "pop"
        if op == 0x4E: return f"goto* {self.expr()}"
        if op == 0x4F: return f"if not ({self.expr()}) pop"
        if op == 0x52: c = self.u64(); return f"ToIface<{obj_name(c)}>({self.expr()})"
        if op == 0x53: return "END"
        if op in (0x54, 0x55): c = self.u64(); return f"IfaceCast<{obj_name(c)}>({self.expr()})"
        if op in (0x5A, 0x5E): return "trace"
        if op == 0x5B: return f"skip {self.u32()}"
        if op in (0x5C, 0x62): d = self.expr(); s = self.expr(); return f"{d} += {s}"
        if op == 0x5D: return f"clear {self.expr()}"
        if op == 0x61: n = self.sname(); d = self.expr(); o = self.expr(); return f"bind {d} = {o}.{n}"
        if op == 0x63: d = self.expr(); return f"broadcast {d}({', '.join(self.params())})"
        if op == 0x65:
            self.u64(); self.i32(); items = []
            while self.sc[self.i] != 0x66: items.append(self.expr())
            self.i += 1; return f"[{', '.join(items)}]"
        if op == 0x69:
            n = self.u16(); self.u32(); idx = self.expr(); cases = []
            for _ in range(n):
                k = self.expr(); self.u32(); v = self.expr(); cases.append(f"{k}:{v}")
            d = self.expr(); return f"switch({idx}){{{'; '.join(cases)}; default:{d}}}"
        if op == 0x6B: a = self.expr(); b = self.expr(); return f"{a}[{b}]"
        raise ValueError(f"unknown opcode {op:#x} at {self.i - 1}")


def disassemble(func_name, owner_class=None, start=0, count=None):
    load_names()
    fs = [o for o, n in FUNCS.items() if n == func_name and (owner_class is None or ue.obj_name(ue.p.u64(o + 0x20)) == owner_class)]
    for f in fs:
        for name, t, off, sz, ff in ue.props(f):
            FIELD_NAMES[ff] = name
        n = ue.p.i32(f + 0x68)
        sc = ue.p.read(ue.p.u64(f + 0x60), n)
        print(f"===== {ue.obj_name(ue.p.u64(f + 0x20))}.{func_name} ({n} bytes)")
        d = Dis(sc)
        d.i = start   # a jump target / event entry point starts a clean statement
        shown = 0
        while d.i < len(sc) and (count is None or shown < count):
            shown += 1
            at = d.i
            try:
                print(f"{at:6d}: {d.expr()}")
            except Exception as e:
                print(f"{at:6d}: <{e}>"); break


if __name__ == "__main__":
    # python kismet.py <Func> [OwnerClass] [start offset] [statement count]
    disassemble(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None,
                int(sys.argv[3]) if len(sys.argv) > 3 else 0, int(sys.argv[4]) if len(sys.argv) > 4 else None)
