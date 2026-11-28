"""Catch live EBBullet actors as they are fired and log their penetration settings and flight path."""
import struct, time
from ue import UE

ue = UE()
pl = int(open("player.txt").read(), 16)
pc = ue.p.u64(pl + 0x258)
eb = [o for o in ue.objects() if ue.obj_name(o) == "EBBullet" and ue.obj_name(ue.cls(o)) == "Class"][0]
props = {n: (off, t) for _, n, t, off, sz, f in ue.all_props(eb)}
want = ["MinPenetration", "MaxPenetration", "PenetrationNormalization", "TraceChannel", "MaterialResponseMap",
        "MaterialDensityControlsPenetrationDepth", "Retrace", "RetraceOnAnotherChannel", "RetraceChannel",
        "AllowComponentCollisions", "TraceComplex", "CollisionMargin", "MuzzleVelocityMin", "MuzzleVelocityMax"]
cls_ok = {}
known = set()
tracked = {}
end = time.time() + 240
print("watching... fire at a wall", flush=True)
while time.time() < end:
    lvl = ue.p.u64(pc + 0x20)
    arr, n = ue.p.u64(lvl + 0x98), ue.p.i32(lvl + 0xA0)
    raw = ue.p.read(arr, n * 8) if arr and 0 < n < 500000 else b""
    cur = set(struct.unpack_from(f"<{len(raw) // 8}Q", raw)) if raw else set()
    for a in cur - known:
        if not a: continue
        c = ue.p.u64(a + 0x10)
        if c not in cls_ok:
            s, ok = c, False
            while s:
                if s == eb: ok = True; break
                s = ue.p.u64(s + 0x40)
            cls_ok[c] = ok
        if cls_ok[c]:
            vals = {}
            for k in want:
                off, t = props[k]
                if t == "FloatProperty": vals[k] = round(ue.p.f32(a + off), 2)
                elif t == "ObjectProperty": q = ue.p.u64(a + off); vals[k] = ue.obj_name(q) if q else None
                else: vals[k] = ue.p.read(a + off, 1)[0]
            print(time.strftime("%X"), "NEW BULLET", ue.obj_name(c), vals, flush=True)
            tracked[a] = time.time()
    known = cur
    for a, t0 in list(tracked.items()):
        root = ue.p.u64(a + 0x130)
        if not root or time.time() - t0 > 1.5:
            del tracked[a]; continue
        loc = struct.unpack("<3f", ue.p.read(root + 0x11C, 12))
        vel = struct.unpack("<3f", ue.p.read(a + props["Velocity"][0], 12)) if "Velocity" in props else (0, 0, 0)
        print(f"   {a:#x} t+{time.time() - t0:.3f}s loc=({loc[0]:.0f},{loc[1]:.0f},{loc[2]:.0f}) speed={(sum(v * v for v in vel)) ** .5:.0f}", flush=True)
    time.sleep(0.01)
