"""Count live zombies around the player (cross-check for the internal DLL's ESP / enemies-near panel)."""
import struct, math
from ue import UE
ue = UE()
objs = ue.objects()
def cls_named(n): return [o for o in objs if ue.obj_name(o) == n and ue.obj_name(ue.cls(o)) in ("Class", "BlueprintGeneratedClass")][0]
zeek, pcc = cls_named("ZeekPawn"), cls_named("BP_HmzPlayerController_C")
pc = [o for o in objs if ue.cls(o) == pcc and not ue.obj_name(o).startswith("Default__")][0]
pawn = ue.p.u64(pc + 0x250)
props = {n: off for _, n, t, off, sz, f in ue.all_props(ue.cls(pc))}
pawn = ue.p.u64(pc + props["Pawn"])
def loc(a): return struct.unpack("<3f", ue.p.read(ue.p.u64(a + 0x130) + 0x11C, 12))
me = loc(pawn)
lvl = ue.p.u64(pc + 0x20); arr, n = ue.p.u64(lvl + 0x98), ue.p.i32(lvl + 0xA0)
ptrs = struct.unpack(f"<{n}Q", ue.p.read(arr, n * 8))
d = []
for a in ptrs:
    if not a: continue
    c = ue.p.u64(a + 0x10); s = c
    while s and s != zeek: s = ue.p.u64(s + 0x40)
    if s: d.append(math.dist(me, loc(a)) / 100)
d.sort(); print("zombies in level:", len(d), "nearest (m):", [round(x, 1) for x in d[:8]])
