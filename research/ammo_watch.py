"""Wait for a ranged weapon in hand, then log every changing int field on weapon + character while the user shoots."""
import time, struct
from ue import UE
ue=UE()
pl=int(open("player.txt").read(),16)
def ints(obj, cls):
    out={}
    for owner,name,t,off,sz,f in ue.all_props(cls):
        if t=="IntProperty": out[name]=(off, ue.p.i32(obj+off))
    return out
end=time.time()+240; w=0
while time.time()<end:
    w=ue.p.u64(pl+0x670)
    if w and "Melee" not in ue.obj_name(ue.super_of(ue.cls(w))) and "Melee" not in ue.obj_name(ue.cls(w)):
        break
    time.sleep(1)
else:
    raise SystemExit("no ranged weapon equipped within 4 min")
wc=ue.cls(w); print("RANGED:", ue.obj_name(wc), "parent", ue.obj_name(ue.super_of(wc)), flush=True)
base_w=ints(w,wc); base_c=ints(pl,ue.cls(pl))
print("weapon ints:", {k:v[1] for k,v in base_w.items()}, flush=True)
end=time.time()+90
while time.time()<end:
    for tag,obj,base in (("W",w,base_w),("C",pl,base_c)):
        for n,(off,v) in base.items():
            nv=ue.p.i32(obj+off)
            if nv!=v:
                print(f"{time.strftime('%X')} {tag} {n} @{off:#x}: {v} -> {nv}", flush=True); base[n]=(off,nv)
    time.sleep(0.2)
