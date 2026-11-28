"""Watch the player's building component while the user places a structure and points at it.
Logs build-mode state, the actor being built/hovered, and that actor's resource/progress fields as they change."""
import time, re
from ue import UE

ue = UE()
pl = int(open("player.txt").read(), 16)
cb = [o for o in ue.objects() if ue.obj_name(ue.cls(o)) == "C-Building_C" and ue.p.u64(o + 0x20) == pl][0]
props = {n: (off, t) for _, n, t, off, sz, f in ue.all_props(ue.cls(cb))}
kw = re.compile(r"resource|build|finish|progress|require|amount|stage|complete|need|place|frame|health|state|upgrade|item", re.I)

def val(o, off, t, f=None):
    if t == "FloatProperty": return round(ue.p.f32(o + off), 2)
    if t == "IntProperty": return ue.p.i32(o + off)
    if t in ("BoolProperty", "ByteProperty", "EnumProperty"): return ue.p.read(o + off, 1)[0]
    if t == "ObjectProperty":
        q = ue.p.u64(o + off); return ue.obj_name(ue.cls(q)) if q else None
    if t in ("ArrayProperty",): return f"num={ue.p.i32(o + off + 8)}"
    if t == "NameProperty": return ue.name_at(o + off)
    return None

seen_actor_fields = {}
last = {}
end = time.time() + 300
while time.time() < end:
    snap = {k: val(cb, *props[k]) for k in ("bIsInBuildMode", "bPlacementEnabled", "BuildActor", "HitActor", "LastBuildID", "AllowPlacement")}
    if snap != last:
        print(time.strftime("%X"), "C-Building", snap, flush=True); last = snap
    for key in ("BuildActor", "HitActor"):
        a = ue.p.u64(cb + props[key][0])
        if not a: continue
        fields = {}
        for owner, n, t, off, sz, f in ue.all_props(ue.cls(a)):
            if owner in ("Object", "Actor") or not kw.search(n): continue
            v = val(a, off, t)
            if v is not None: fields[f"{owner}.{n}"] = v
        prev = seen_actor_fields.get(a)
        if prev is None:
            print(time.strftime("%X"), f"[{key}] {ue.obj_name(ue.cls(a))} @ {a:#x}", flush=True)
            for k, v in fields.items(): print("     ", k, "=", v, flush=True)
        else:
            for k, v in fields.items():
                if prev.get(k) != v: print(time.strftime("%X"), f"[{key}] {k}: {prev.get(k)} -> {v}", flush=True)
        seen_actor_fields[a] = fields
    time.sleep(0.3)
