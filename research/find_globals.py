"""Locate FNamePool (GNames) and FUObjectArray (GObjects) in the running game."""
import struct, json, sys, re
from mem import Proc

p = Proc()
print(f"pid={p.pid} base={p.base:#x} size={p.size:#x}")
img = p.module_image()

# --- GNames: first name block starts with "None" then "ByteProperty" entries
sig = re.compile(rb"[\x00-\x3f]\x01None[\x00-\x3f]\x03ByteProperty")
block0 = None
for base, size in p.regions(private_only=True):
    if size > 0x4000000:
        continue
    b = p.read(base, size)
    m = sig.search(b) if b else None
    if m and m.start() % 8 == 0:
        i = m.start()
        block0 = base + i
        print(f"name block0 @ {block0:#x}")
        break
if not block0:
    sys.exit("name block not found")

ptr = struct.pack("<Q", block0)
gnames = None
i = img.find(ptr)
while i != -1:
    if i % 8 == 0:
        gnames = p.base + i - 0x10  # FNamePool: Lock(8) CurrentBlock(4) CurrentByteCursor(4) Blocks[]
        print(f"GNames (FNamePool) @ {gnames:#x}  (rva {i - 0x10:#x})")
        break
    i = img.find(ptr, i + 1)

def fname(idx):
    blk, off = idx >> 16, (idx & 0xFFFF) * 2
    bp = p.u64(gnames + 0x10 + blk * 8)
    hdr = struct.unpack("<H", p.read(bp + off, 2))[0]
    ln = hdr >> 6
    raw = p.read(bp + off + 2, ln * (2 if hdr & 1 else 1))
    return raw.decode("utf-16-le" if hdr & 1 else "latin-1")

# --- GObjects: FUObjectArray { ObjFirstGC, ObjLastNonGC, MaxObjsNotGC, bOpenForDisregard, ObjObjects{Objects**, Prealloc*, Max, Num, MaxChunks, NumChunks} }
gobjects = None
for off in range(0, len(img) - 0x40, 8):
    objs, pre, mx, num, mxc, nc = struct.unpack_from("<QQiiii", img, off + 0x10)
    if not (0x10000 < objs < 0x7FFFFFFFFFFF) or not (0x10000 < mx <= 0x2000000) or not (0 < num <= mx):
        continue
    if nc != (num + 0xFFFF) // 0x10000 or mxc != (mx + 0xFFFF) // 0x10000:
        continue
    chunk0 = p.u64(objs)
    obj0 = p.u64(chunk0) if chunk0 else 0
    if not obj0:
        continue
    try:
        if fname(p.u32(obj0 + 0x18)) == "/Script/CoreUObject":
            gobjects = p.base + off
            print(f"GObjects (FUObjectArray) @ {gobjects:#x}  (rva {off:#x}) num={num}")
            break
    except Exception:
        pass

json.dump({"base": p.base, "gnames_rva": gnames - p.base, "gobjects_rva": gobjects - p.base if gobjects else None},
          open("globals.json", "w"), indent=1)
