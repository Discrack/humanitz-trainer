"""List live UserWidget instances whose class name looks like a pause / escape / main menu, with their visibility."""
import re
from ue import UE
ue = UE()
objs = ue.objects()
uw = [o for o in objs if ue.obj_name(o) == "UserWidget" and ue.obj_name(ue.cls(o)) == "Class"][0]
vis_off = {n: off for _, n, t, off, sz, f in ue.all_props(uw)}["Visibility"]
kw = re.compile(r"pause|escape|esc|ingame.?menu|gamemenu|options|mainmenu", re.I)
seen = {}
for o in objs:
    c = ue.cls(o)
    if c in seen: ok = seen[c]
    else:
        ok = seen[c] = ue.obj_name(ue.cls(c)) == "WidgetBlueprintGeneratedClass" and bool(kw.search(ue.obj_name(c)))
    if ok and not ue.obj_name(o).startswith("Default__"):
        print(f"{o:#x} {ue.obj_name(c):40} vis={ue.p.read(o + vis_off, 1)[0]}")
