import struct, math, ctypes, ctypes.wintypes as wt
from ue import UE
ue=UE()
pl=int(open("player.txt").read(),16)
pc=ue.p.u64(pl+0x258); cam=ue.p.u64(pc+0x2b8)
pov=cam+0x1ae0+0x10
loc=struct.unpack("<3f",ue.p.read(pov,12)); rot=struct.unpack("<3f",ue.p.read(pov+12,12)); fov=ue.p.f32(pov+24)
print("cam loc",loc,"rot",rot,"fov",fov)
u32=ctypes.windll.user32
hwnd=u32.FindWindowW(None,"HumanitZ  ") or 0
import subprocess
hwnd=int(subprocess.check_output(["powershell","-NoProfile","-c","(Get-Process HumanitZ-Win64-Shipping).MainWindowHandle"],text=True))
r=wt.RECT(); u32.GetClientRect(hwnd,ctypes.byref(r)); W,H=r.right,r.bottom; print("client",W,H)
def w2s(p):
    pi,yw,_=[math.radians(a) for a in rot]
    f=(math.cos(pi)*math.cos(yw), math.cos(pi)*math.sin(yw), math.sin(pi))
    rt=(-math.sin(yw), math.cos(yw), 0)
    up=(-math.sin(pi)*math.cos(yw), -math.sin(pi)*math.sin(yw), math.cos(pi))
    d=[p[i]-loc[i] for i in range(3)]
    x=sum(d[i]*rt[i] for i in range(3)); y=sum(d[i]*up[i] for i in range(3)); z=sum(d[i]*f[i] for i in range(3))
    if z<1: return None
    k=(W/2)/math.tan(math.radians(fov)/2)
    return (W/2 + x*k/z, H/2 - y*k/z)
proot=ue.p.u64(pl+0x130); ploc=struct.unpack("<3f",ue.p.read(proot+0x11c,12))
print("player on screen:", w2s(ploc))
