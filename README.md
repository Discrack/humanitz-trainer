# HumanitZ Trainer

Single-player trainer for HumanitZ (UE 4.27): an in-game ImGui menu (internal DLL) with ESP, aimbot, survival and
world cheats. **Offline / single-player only** — every feature switches itself off as soon as you join a
multiplayer session.

---

## Quick start

### 1. Requirements (one time)
- Windows 10/11, HumanitZ on Steam.
- [Visual Studio 2026 Community](https://visualstudio.microsoft.com/) with the **Desktop development with C++**
  workload (MSVC + Windows SDK + *vcpkg package manager* are enough).

### 2. Build (one time)
Open **x64 Native Tools Command Prompt for VS** (Start menu → Visual Studio) — `vcpkg` is only on the PATH there —
and go to the repo folder (keep the path short, e.g. `C:\hz`, or the vcpkg build can fail on long paths):

```bat
cd dll
vcpkg install --triplet x64-windows-static
build.bat
```

`vcpkg` downloads Dear ImGui and MinHook from their official GitHub repos. When it prints `BUILD_OK` you have:

```
dll\bin\HZInternal.dll   the trainer
dll\bin\HZInject.exe     the loader
```

Keep both files in the same folder. `build.bat` expects Visual Studio in its default location
(`C:\Program Files\Microsoft Visual Studio\18\Community`); edit the `vcvars64.bat` line if yours is elsewhere.

### 3. Use it
1. Start HumanitZ and **load a single-player save** (be in the world, not the main menu).
2. Run `dll\bin\HZInject.exe`. It prints `Injected.`
3. Press **Esc** in game — the trainer menu opens next to the game's pause menu.
   **Insert** opens it while playing, **End** unloads the trainer and restores every value it changed.
4. Running `HZInject.exe` again replaces a loaded copy with the new build (no need to press End first).

Your choices are saved to `%LOCALAPPDATA%\HZInternal\settings.ini` and come back the next time you inject.
Logs: `%LOCALAPPDATA%\HZInternal\log.txt`.

### Menu tabs

| Tab | Features |
|---|---|
| **Player** | God mode, infinite stamina, no hunger, no thirst (all pinned at 100), no status effects (bleeding, infection, cold, tired, weight), infinite flashlight battery, speed hack (x0.1–50), high jump, fly (Space up / LCtrl down), instant movement |
| **Combat** | Infinite ammo + no reload + full auto (every gun, ≥10 shots/s), weapon durability, perfect accuracy (no spread / recoil / camera shake), invisible to zombies & hostiles |
| **Items & World** | Skill points, XP multiplier, item durability, items never run out, free trade, vehicle fuel & no damage, **free vehicle repair** (fills HP, fuel and every part of cars within 5 m, also fits missing parts), clear fog, freeze time of day, set season |
| **ESP & Aim** | Head-dot ESP with distance and colour-coded health, aimbot (hold right click, skips enemies behind walls), enemies-near panel, off-screen arrows, radar, "behind you" warning, PUBG-style compass with enemy pips |
| **Loot & Vehicles** | Loot ESP with search (`ammo, rifle, bandage`), ground items and container contents, vehicle ESP (type, HP, fuel), trader ESP |

### Hotkeys (numpad, only while the game window is focused)

| Key | Feature | Ctrl + key | Feature |
|---|---|---|---|
| Num 1 | God mode | Ctrl+Num 1 | Skill points |
| Num 2 | Infinite stamina | Ctrl+Num 2 | Clear fog |
| Num 3 | No hunger | Ctrl+Num 3 | Item durability |
| Num 4 | No thirst | Ctrl+Num 5 | Items never run out |
| Num 6 | Infinite ammo + no reload + full auto | Ctrl+Num 6 | Freeze time |
| Num 7 | Weapon durability | Ctrl+Num 7 | XP multiplier |
| Num 8 | Flashlight battery | Ctrl+Num 8 | Vehicle fuel & no damage |
| Num 0 | Speed hack | Ctrl+Num 9 | Free vehicle repair (5 m) |
| Num . | Aimbot | Ctrl+Num 0 | ESP |
| Num + | High jump | Ctrl+Num + | Fly |
| Num / | No status effects | Ctrl+Num - | Free trade |
| Num * | Perfect accuracy | Ctrl+Num / | Apply season |
| Num - | Instant movement | Ctrl+Num . | Invisible |

### Troubleshooting
- **`HumanitZ is not running`** — start the game first.
- **Menu says "Waiting for a loaded save..."** — load into the world; the trainer attaches by itself.
- **"Multiplayer session detected"** — intended: nothing works online.
- **`Loaded copy is too old to unload itself`** — press **End** in game once, then run `HZInject.exe` again.
- After a game update some features may stop working until offsets are refreshed (see `log.txt`).

---

## Project layout

| Folder | What |
|---|---|
| `dll/` | Internal DLL: DX11 `Present` hook + Dear ImGui, UE reflection, features, loot ESP; `injector/` is `HZInject.exe`. |
| `trainer/` | Original external trainer (C# WinForms, reads/writes game memory from outside). |
| `research/` | Python helpers used to find classes, offsets and Blueprint logic (`ue.py` reflection reader, `kismet.py` bytecode disassembler). |

### External trainer (optional, older)
```powershell
cd trainer
& C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /optimize /platform:x64 /target:winexe `
  /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /out:HumanitZ_Trainer.exe Trainer.cs
```
Don't run it together with the DLL — both use the same numpad hotkeys.

## Notes
- Offsets that are not reflected (component transforms, bone arrays, the `ProcessEvent` vtable slot) are for this
  game build; everything else is resolved through UE reflection at runtime.
- No game files are modified; the DLL only lives in the game's memory until you press End or close the game.
