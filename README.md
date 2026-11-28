# HumanitZ Trainer

Single-player trainer for HumanitZ (UE 4.27). **Offline / single-player only**: the internal DLL disables every
feature as soon as the world has a network driver (multiplayer session).

## Layout

| Folder | What |
|---|---|
| `dll/` | Internal DLL (`HZInternal.dll`): DX11 `Present` hook + Dear ImGui menu, ESP, cheats. `HZInject.exe` loads it (and unloads a running copy first). |
| `trainer/` | Original external trainer (C# WinForms, reads/writes game memory). |
| `research/` | Python helpers used to find classes, offsets and Blueprint logic (`ue.py` reflection reader, `kismet.py` bytecode disassembler). |

## Building

### Internal DLL
Requirements: Visual Studio 2026 with *Desktop development with C++* and vcpkg.

```bat
cd dll
vcpkg install --triplet x64-windows-static
build.bat
```

Output: `dll\bin\HZInternal.dll` and `dll\bin\HZInject.exe`. Start the game, load a save, run `HZInject.exe`.
In game: the menu shows with the Esc menu, `Insert` toggles it, `End` unloads (restoring every changed value).
Settings are kept in `%LOCALAPPDATA%\HZInternal\settings.ini`.

### External trainer
```powershell
cd trainer
& C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /optimize /platform:x64 /target:winexe `
  /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /out:HumanitZ_Trainer.exe Trainer.cs
```
(The original build also embedded the game's icon with `/win32icon` and `/resource`; that icon is not in the repo.)

## Notes
- Offsets that are not reflected (component transforms, bone arrays, `ProcessEvent` slot) are for this game build;
  everything else is resolved through UE reflection at runtime.
