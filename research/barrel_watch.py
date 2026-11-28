"""A/B test for Perfect Accuracy: 45 s baseline (trainer off), then launch trainer with accuracy on and keep sampling.
Samples the barrel spread (what the bullets actually use) every 10 ms and reports the max per phase."""
import time, subprocess, os
from ue import UE

ue = UE()
pl = int(open("player.txt").read(), 16)
TRAINER = os.path.abspath(os.path.join("..", "trainer", "HumanitZ_Trainer.exe"))
start = time.time()
phase, launched = "OFF", False
stats = {"OFF": [0, 0.0], "ON": [0, 0.0]}  # nonzero samples, max
while time.time() - start < 150:
    if not launched and time.time() - start > 45:
        subprocess.Popen([TRAINER, "--on", "6,13"])
        launched, phase = True, "ON"
        print(f"{time.strftime('%X')} trainer launched (accuracy ON)", flush=True)
    w = ue.p.u64(pl + 0x670)
    b = ue.p.u64(w + 0x230) if w else 0
    s = ue.p.f32(b + 0x468) if b else None
    if s:
        st = stats[phase]
        st[0] += 1
        if s > st[1]:
            st[1] = s
            print(f"{time.strftime('%X')} [{phase}] barrel spread new max {s:.4f}  (SpreadBase={ue.p.f32(w+0x4d4):.4f} Mult={ue.p.f32(w+0x4d0):.4f})", flush=True)
    time.sleep(0.01)
print("RESULT", {k: {"nonzero_samples": v[0], "max_spread": round(v[1], 4)} for k, v in stats.items()}, flush=True)
