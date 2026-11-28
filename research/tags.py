import struct
from ue import UE
ue=UE()
pl=int(open("player.txt").read(),16); ac=ue.p.u64(pl+0x5f8)
def tags(addr):
    out=[]
    for sub in (0,0x10):
        d=ue.p.u64(addr+sub); n=ue.p.i32(addr+sub+8)
        out.append([ue.name_at(d+i*8) for i in range(max(0,min(n,64)))])
    return out
for nm,base,off in (("ATTR.PlayerStates",ac,0x310),("ATTR.ActiveAttributes",ac,0x330),("ATTR.BodyCondition",ac,0x3d8),("ATTR.OldStates",ac,0x450),("ATTR.AttributeBuffsInUse",ac,0x2e8),("CHAR.StatusContainer",pl,0x10f8)):
    t,p=tags(base+off); print(f"{nm:<26} tags={t}\n{'':<26} parents={p}")
