"""Log float/int fields that change on weapon, character, controller and crosshair widget while the user aims+fires."""
import time, re
from ue import UE
ue=UE()
pl=int(open("player.txt").read(),16)
pc=ue.p.u64(pl+0x258)
skip=re.compile(r"time|delta|location|loc$|rot|velocity|camera|zoom|tilt|angle|mouse|sens|weight|tick|anim|alpha|blend|elapsed|timer|ammo|stamina|health|hunger|thirst|battery|temp",re.I)
def fields(obj):
    out={}
    if not obj: return out
    for owner,name,t,off,sz,f in ue.all_props(ue.cls(obj)):
        if owner in("Object","Actor","Pawn","Character","Controller","PlayerController","UserWidget","Widget","Visual") or skip.search(name): continue
        if t in("FloatProperty","IntProperty"): out[name]=(off,t)
    return out
def val(obj,off,t): return ue.p.f32(obj+off) if t=="FloatProperty" else ue.p.i32(obj+off)
end=time.time()+180; tracked={}
while time.time()<end:
    w=ue.p.u64(pl+0x670); xh=ue.p.u64(pl+0xa08)
    for tag,obj in (("W",w),("C",pl),("PC",pc),("XH",xh)):
        key=(tag,obj)
        if key not in tracked:
            fl=fields(obj); tracked[key]={n:(o,t,val(obj,o,t)) for n,(o,t) in fl.items()}
            print("track",tag,ue.obj_name(ue.cls(obj)) if obj else None,len(fl),flush=True)
        st=tracked[key]
        for n,(o,t,v) in list(st.items()):
            nv=val(obj,o,t)
            if nv!=v and not (isinstance(nv,float) and abs(nv-v)<1e-4):
                print(f"{time.strftime('%X')} {tag} {n} @{o:#x}: {v:.3f} -> {nv:.3f}",flush=True); st[n]=(o,t,nv)
    time.sleep(0.05)
