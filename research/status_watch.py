"""Log every change to the player's status while the user gets bitten: gameplay-tag containers (explicit and parent
tags) on the character and attribute component, plus sickness/infection/bite related fields. Runs for N seconds."""
import re, sys, time
from ue import UE
ue = UE()
objs = ue.objects()
pc = [o for o in objs if ue.obj_name(ue.cls(o)) == "BP_HmzPlayerController_C" and not ue.obj_name(o).startswith("Default__")][0]
pp = {n: off for _, n, t, off, sz, f in ue.all_props(ue.cls(pc))}
kw = re.compile(r"infect|bite|bitten|wound|sick|cold|flu|ill|disease|bleed|injur|hypo|poison|fever|virus|immun|status|condition|nause|fract|broken|health", re.I)

def fields(obj):
    out = []
    for owner, n, t, off, sz, f in ue.all_props(ue.cls(obj)):
        if owner in ("Object", "Actor", "Pawn", "Character", "ActorComponent"): continue
        if t == "StructProperty" and sz == 0x20: out.append((n, off, "tags"))
        elif t == "StructProperty" and sz == 8 and kw.search(n): out.append((n, off, "tag"))
        elif kw.search(n) and t in ("FloatProperty", "IntProperty", "BoolProperty", "ByteProperty"): out.append((n, off, t))
    return out

def snap(obj, fl):
    s = {}
    for n, off, t in fl:
        if t == "tags":
            for sub, lab in ((0, ""), (0x10, " (parents)")):
                d, c = ue.p.u64(obj + off + sub), ue.p.i32(obj + off + sub + 8)
                s[n + lab] = tuple(ue.name_at(d + i * 8) for i in range(c)) if 0 <= c < 64 else ("?",)
        elif t == "tag": s[n] = ue.name_at(obj + off)
        elif t == "FloatProperty": s[n] = round(ue.p.f32(obj + off), 2)
        elif t == "IntProperty": s[n] = ue.p.i32(obj + off)
        else: s[n] = ue.p.read(obj + off, 1)[0]
    return s

end = time.time() + float(sys.argv[1] if len(sys.argv) > 1 else 300)
last, cur_ch = {}, 0
print("watching...", flush=True)
while time.time() < end:
    ch = ue.p.u64(pc + pp["Pawn"])
    if ch != cur_ch:
        cp = {n: off for _, n, t, off, sz, f in ue.all_props(ue.cls(ch))}
        attr = ue.p.u64(ch + cp["BP_AttributeComponent"])
        cf, af, cur_ch, last = fields(ch), fields(attr), ch, {}
    s = {("CHAR", k): v for k, v in snap(ch, cf).items()}
    s.update({("ATTR", k): v for k, v in snap(attr, af).items()})
    for k, v in s.items():
        if k in last and last[k] != v and not (k[1] in ("health", "Health") ):
            print(time.strftime("%X"), f"{k[0]}.{k[1]}: {last[k]} -> {v}", flush=True)
    last = s
    time.sleep(0.1)
