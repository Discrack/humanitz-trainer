"""Dump every game-specific class/struct (non-engine) with property offsets to sdk.txt."""
from ue import UE

ue = UE()
print("objects:", ue.num_objects())
ENGINE_PKGS = ("/Script/Core", "/Script/Engine", "/Script/UMG", "/Script/Slate", "/Script/Niagara",
               "/Script/Chaos", "/Script/Movie", "/Script/Online", "/Script/Media", "/Script/Anim",
               "/Script/Audio", "/Script/Landscape", "/Script/AI", "/Script/Gameplay", "/Script/Physics",
               "/Script/Input", "/Script/Foliage", "/Script/Metasound", "/Script/Sound", "/Script/Mov")
out = open("sdk.txt", "w", encoding="utf-8")
n = 0
for o in ue.objects():
    cn = ue.obj_name(ue.cls(o))
    if cn not in ("Class", "BlueprintGeneratedClass", "ScriptStruct", "UserDefinedStruct", "WidgetBlueprintGeneratedClass"):
        continue
    fn = ue.full_name(o)
    path = fn.split(" ", 1)[1]
    if path.startswith(ENGINE_PKGS):
        continue
    sup = ue.super_of(o)
    out.write(f"\n{fn} : {ue.obj_name(sup) if sup else '-'}  size={ue.p.i32(o + 0x58):#x}\n")
    for name, t, off, sz, _ in ue.props(o):
        out.write(f"    {off:#06x} {sz:#05x} {t:<20} {name}\n")
    n += 1
print("dumped", n)
