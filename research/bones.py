import struct, math
from ue import UE
ue=UE()
def qrot(q,v):
    x,y,z,w=q; vx,vy,vz=v
    # v' = v + 2w(q×v) + 2 q×(q×v)
    cx=y*vz-z*vy; cy=z*vx-x*vz; cz=x*vy-y*vx
    cx2=y*cz-z*cy; cy2=z*cx-x*cz; cz2=x*cy-y*cx
    return (vx+2*(w*cx+cx2), vy+2*(w*cy+cy2), vz+2*(w*cz+cz2))
def head_index(sm):
    p=ue.p.u64(sm+0x1d0); n=ue.p.i32(sm+0x1d8)
    for i in range(n):
        if ue.name_at(p+i*12).lower()=="head": return i
    return -1
def bone_world(mc, idx, buf):
    arr=ue.p.u64(mc+(0x4b0 if buf==0 else 0x4c0))
    b=ue.p.read(arr+idx*48,48); c=ue.p.read(mc+0x1c0,48)
    bt=struct.unpack_from("<3f",b,16)
    cq=struct.unpack_from("<4f",c,0); ct=struct.unpack_from("<3f",c,16); cs=struct.unpack_from("<3f",c,32)
    v=qrot(cq,(bt[0]*cs[0],bt[1]*cs[1],bt[2]*cs[2]))
    return tuple(v[i]+ct[i] for i in range(3))
if __name__=="__main__":
    pl=int(open("player.txt").read(),16); pc=ue.p.u64(pl+0x258)
    lvl=ue.p.u64(pc+0x20); arr=ue.p.u64(lvl+0x98); n=ue.p.i32(lvl+0xa0)
    raw=ue.p.read(arr,n*8); shown=0
    for i in range(n):
        a=struct.unpack_from("<Q",raw,i*8)[0]
        if not a or not ue.inherits(ue.cls(a),"ZeekPawn") or ue.p.read(a+0x2d5,1)[0]&1: continue
        root=struct.unpack("<3f",ue.p.read(ue.p.u64(a+0x130)+0x11c,12))
        for moff in (0x2a8,0x548):
            mc=ue.p.u64(a+moff); sm=ue.p.u64(mc+0x480) if mc else 0
            if not sm: continue
            hi=head_index(sm)
            h0=bone_world(mc,hi,0); h1=bone_world(mc,hi,1)
            print(f"{ue.obj_name(ue.cls(a)):<32} mesh@{moff:#x} {ue.obj_name(sm):<22} head#{hi} dz0={h0[2]-root[2]:7.1f} dxy0={math.dist(h0[:2],root[:2]):6.1f}  dz1={h1[2]-root[2]:7.1f}")
        shown+=1
        if shown>=8: break
