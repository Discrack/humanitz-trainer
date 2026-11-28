"""Find the live UWorld via the player controller and report its networking state (NetDriver / NetMode hints)."""
from ue import UE
ue = UE()
pcs = [o for o in ue.objects() if ue.obj_name(ue.cls(o)) == "BP_HmzPlayerController_C" and not ue.obj_name(o).startswith("Default__")]
print("player controllers:", [hex(p) for p in pcs])
pc = pcs[0]
level = ue.p.u64(pc + 0x20); world = ue.p.u64(level + 0x20)
print("level", ue.obj_name(level), "world", ue.obj_name(world), ue.obj_name(ue.cls(world)))
props = {n: (off, t) for _, n, t, off, sz, f in ue.all_props(ue.cls(world))}
for k in ("NetDriver", "DemoNetDriver", "GameState", "AuthorityGameMode", "OwningGameInstance", "PersistentLevel"):
    if k in props:
        v = ue.p.u64(world + props[k][0]); print(f"  {k} @+{props[k][0]:#x} = {v:#x} {ue.obj_name(ue.cls(v)) if v else ''}")
gs = ue.p.u64(world + props["GameState"][0])
gp = {n: (off, t) for _, n, t, off, sz, f in ue.all_props(ue.cls(gs))}
pa = gp.get("PlayerArray")
if pa: print("  PlayerArray num =", ue.p.i32(gs + pa[0] + 8))
for n,(o,t) in gp.items():
    if any(s in n.lower() for s in ("multi","online","coop","host","dedicated","singl","session")): print("  GS", n, t, hex(o))
gi = ue.p.u64(world + props["OwningGameInstance"][0]); print("  GI class", ue.obj_name(ue.cls(gi)))
for _, n, t, off, sz, f in ue.all_props(ue.cls(gi)):
    if any(s in n.lower() for s in ("multi","online","coop","host","dedicated","singl","session","lan")):
        v = ue.p.read(gi+off,1)[0] if t in ("BoolProperty","ByteProperty","EnumProperty") else None
        print("  GI", n, t, hex(off), v)
