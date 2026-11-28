"""Dump the player's current status: every gameplay-tag container on the character / attribute component,
plus numeric fields that look like sickness, infection, bite or wound state."""
import re, struct
from ue import UE
ue = UE()
objs = ue.objects()
pcs = [o for o in objs if ue.obj_name(ue.cls(o)) == "BP_HmzPlayerController_C" and not ue.obj_name(o).startswith("Default__")]
pc = pcs[0]
pp = {n: off for _, n, t, off, sz, f in ue.all_props(ue.cls(pc))}
ch = ue.p.u64(pc + pp["Pawn"])
open("player.txt", "w").write(hex(ch))
cp = {n: (off, t) for _, n, t, off, sz, f in ue.all_props(ue.cls(ch))}
attr = ue.p.u64(ch + cp["BP_AttributeComponent"][0])
kw = re.compile(r"infect|bite|bitten|wound|sick|cold|flu|ill|disease|bleed|injur|hypo|temp|poison|fever|virus|immun|status|condition|nause|fract|broken", re.I)
for label, obj in (("CHAR", ch), ("ATTR", attr)):
    print(f"===== {label} {ue.obj_name(ue.cls(obj))}")
    for owner, n, t, off, sz, f in ue.all_props(ue.cls(obj)):
        if owner in ("Object", "Actor", "Pawn", "Character", "ActorComponent"): continue
        if t == "StructProperty" and sz == 0x20:   # FGameplayTagContainer {GameplayTags, ParentTags}
            d, cnt = ue.p.u64(obj + off), ue.p.i32(obj + off + 8)
            if 0 < cnt < 64: print(f"  TAGS {n} @{off:#x}:", [ue.name_at(d + i * 8) for i in range(cnt)])
        elif t == "StructProperty" and sz == 8 and kw.search(n):
            print(f"  TAG  {n} @{off:#x}:", ue.name_at(obj + off))
        elif kw.search(n) and t in ("FloatProperty", "IntProperty", "BoolProperty", "ByteProperty"):
            v = ue.p.f32(obj + off) if t == "FloatProperty" else ue.p.i32(obj + off) if t == "IntProperty" else ue.p.read(obj + off, 1)[0]
            print(f"  {t[:-8]:<6} {n} @{off:#x} = {v}")
