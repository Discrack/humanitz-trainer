from ue import UE
ue=UE()
pl=[o for o in ue.objects() if ue.obj_name(ue.cls(o))=="BP_CharacterBase_C" and not ue.obj_name(o).startswith("Default__")]
if not pl: raise SystemExit("player not found (masih di menu?)")
pl=pl[0]; ac=ue.p.u64(pl+0x5f8)
print("health=%.1f stamina=%.1f hunger=%.1f thirst=%.1f infection=%.1f battery=%.1f softlim=%.0f" % tuple(
  [ue.p.f32(ac+o) for o in (0xb8,0xbc,0xc0,0xe8,0xec,0x1f0)]+[ue.p.f32(pl+0x1560)]))
