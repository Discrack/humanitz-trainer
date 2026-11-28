// HumanitZ single-player trainer (external, UE4.27 reflection based).
// Build: csc /platform:x64 /target:winexe /out:HumanitZ_Trainer.exe Trainer.cs
// Optional: HumanitZ_Trainer.exe --on 1,2,3   (pre-enable cheats by row number, 1-10)
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Media;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

static class Native
{
    [DllImport("kernel32.dll")] public static extern IntPtr OpenProcess(int access, bool inherit, int pid);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll")] public static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr read);
    [DllImport("kernel32.dll")] public static extern bool WriteProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr written);
    [DllImport("kernel32.dll")] public static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr addr, out MBI info, IntPtr len);
    [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr hwnd, int id, int mods, int vk);
    [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr hwnd, int id);
    [DllImport("user32.dll")] public static extern short GetAsyncKeyState(int vk);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hwnd, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
    [DllImport("user32.dll")] public static extern bool ScreenToClient(IntPtr hwnd, ref POINT p);

    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }

    [StructLayout(LayoutKind.Sequential)]
    public struct MBI
    {
        public ulong BaseAddress, AllocationBase;
        public uint AllocationProtect, _a1;
        public ulong RegionSize;
        public uint State, Protect, Type, _a2;
    }
}

class Mem
{
    public IntPtr H;
    public long Base;
    public int Size;
    public int Pid;

    public static Mem Open(string exeName)
    {
        Process[] ps = Process.GetProcessesByName(exeName);
        if (ps.Length == 0) return null;
        Process p = ps[0];
        Mem m = new Mem();
        m.Pid = p.Id;
        m.H = Native.OpenProcess(0x0010 | 0x0020 | 0x0008 | 0x0400, false, p.Id);
        if (m.H == IntPtr.Zero) return null;
        try
        {
            m.Base = p.MainModule.BaseAddress.ToInt64();
            m.Size = p.MainModule.ModuleMemorySize;
        }
        catch { Native.CloseHandle(m.H); return null; }
        return m;
    }

    public bool Alive()
    {
        try { return !Process.GetProcessById(Pid).HasExited; } catch { return false; }
    }

    public void Close() { if (H != IntPtr.Zero) Native.CloseHandle(H); H = IntPtr.Zero; }

    public byte[] Read(long addr, int n)
    {
        byte[] b = new byte[n];
        IntPtr got;
        if (addr == 0 || !Native.ReadProcessMemory(H, new IntPtr(addr), b, new IntPtr(n), out got) || got.ToInt64() != n) return null;
        return b;
    }
    public long U64(long a) { byte[] b = Read(a, 8); return b == null ? 0 : BitConverter.ToInt64(b, 0); }
    public int I32(long a) { byte[] b = Read(a, 4); return b == null ? 0 : BitConverter.ToInt32(b, 0); }
    public float F32(long a) { byte[] b = Read(a, 4); return b == null ? 0f : BitConverter.ToSingle(b, 0); }
    public void Write(long a, byte[] b) { IntPtr w; if (a != 0) Native.WriteProcessMemory(H, new IntPtr(a), b, new IntPtr(b.Length), out w); }
    public void WF32(long a, float v) { Write(a, BitConverter.GetBytes(v)); }
    public void WI32(long a, int v) { Write(a, BitConverter.GetBytes(v)); }
}

// Minimal UE 4.27 reflection: FNamePool + FUObjectArray + FProperty chains.
class UE
{
    const int O_CLASS = 0x10, O_NAME = 0x18, S_SUPER = 0x40, S_CHILDPROPS = 0x50;
    const int F_CLASS = 0x08, F_NEXT = 0x20, F_NAME = 0x28, P_OFFSET = 0x4C;

    public Mem M;
    long gnames, gobjects;
    Dictionary<int, string> names = new Dictionary<int, string>();

    public UE(Mem m) { M = m; }

    static int IndexOf(byte[] hay, byte[] needle, int start)
    {
        for (int i = start; i <= hay.Length - needle.Length; i++)
        {
            if (hay[i] != needle[0]) continue;
            int j = 1;
            while (j < needle.Length && hay[i + j] == needle[j]) j++;
            if (j == needle.Length) return i;
        }
        return -1;
    }

    public bool Init(Action<string> status)
    {
        status("Reading game module...");
        byte[] img = new byte[M.Size];
        for (int off = 0; off < M.Size; off += 0x100000)
        {
            int n = Math.Min(0x100000, M.Size - off);
            byte[] b = M.Read(M.Base + off, n);
            if (b != null) Buffer.BlockCopy(b, 0, img, off, n);
        }

        status("Locating GNames...");
        long block0 = FindNameBlock0();
        if (block0 == 0) return false;
        byte[] ptr = BitConverter.GetBytes(block0);
        for (int i = IndexOf(img, ptr, 0); i != -1; i = IndexOf(img, ptr, i + 1))
            if (i % 8 == 0) { gnames = M.Base + i - 0x10; break; }
        if (gnames == 0) return false;

        status("Locating GObjects...");
        for (int off = 0; off + 0x38 < img.Length; off += 8)
        {
            long objs = BitConverter.ToInt64(img, off + 0x10);
            int mx = BitConverter.ToInt32(img, off + 0x20), num = BitConverter.ToInt32(img, off + 0x24);
            int mxc = BitConverter.ToInt32(img, off + 0x28), nc = BitConverter.ToInt32(img, off + 0x2C);
            if (objs < 0x10000 || objs > 0x7FFFFFFFFFFF || mx <= 0x10000 || mx > 0x2000000 || num <= 0 || num > mx) continue;
            if (nc != (num + 0xFFFF) / 0x10000 || mxc != (mx + 0xFFFF) / 0x10000) continue;
            long obj0 = M.U64(M.U64(objs));
            if (obj0 != 0 && ObjName(obj0) == "/Script/CoreUObject") { gobjects = M.Base + off; break; }
        }
        return gobjects != 0;
    }

    long FindNameBlock0()
    {
        byte[] tail = Encoding.ASCII.GetBytes("None");
        byte[] next = Encoding.ASCII.GetBytes("\x03" + "ByteProperty");
        long addr = 0;
        Native.MBI mbi;
        while (addr < 0x7FFFFFFFFFFF && Native.VirtualQueryEx(M.H, new IntPtr(addr), out mbi, new IntPtr(Marshal.SizeOf(typeof(Native.MBI)))) != IntPtr.Zero)
        {
            bool ok = mbi.State == 0x1000 && mbi.Type == 0x20000 && (mbi.Protect & 0x04) != 0 && (mbi.Protect & 0x100) == 0;
            if (ok && mbi.RegionSize <= 0x4000000)
            {
                byte[] b = M.Read((long)mbi.BaseAddress, (int)mbi.RegionSize);
                if (b != null)
                    for (int i = IndexOf(b, tail, 2); i != -1; i = IndexOf(b, tail, i + 1))
                    {
                        int start = i - 2;
                        if (start % 8 != 0 || b[i - 1] != 0x01 || b[start] > 0x3F || i + 5 + next.Length > b.Length) continue;
                        bool match = b[i + 4] <= 0x3F;
                        for (int k = 0; match && k < next.Length; k++) match = b[i + 5 + k] == next[k];
                        if (match) return (long)mbi.BaseAddress + start;
                    }
            }
            addr = (long)(mbi.BaseAddress + mbi.RegionSize);
        }
        return 0;
    }

    public string FName(int idx)
    {
        string s;
        if (names.TryGetValue(idx, out s)) return s;
        long bp = M.U64(gnames + 0x10 + (idx >> 16) * 8);
        long e = bp + (idx & 0xFFFF) * 2;
        byte[] h = M.Read(e, 2);
        if (h == null) return "";
        int hdr = BitConverter.ToUInt16(h, 0), len = hdr >> 6;
        bool wide = (hdr & 1) != 0;
        byte[] raw = M.Read(e + 2, len * (wide ? 2 : 1));
        s = raw == null ? "" : (wide ? Encoding.Unicode.GetString(raw) : Encoding.GetEncoding(28591).GetString(raw));
        names[idx] = s;
        return s;
    }

    // Reverse lookup: walks every FNamePool block to find the ComparisonIndex of a name (-1 if absent).
    public int FindName(string wanted)
    {
        int curBlock = M.I32(gnames + 0x8), curCursor = M.I32(gnames + 0xC);
        for (int blk = 0; blk <= curBlock; blk++)
        {
            int size = blk == curBlock ? curCursor : 0x20000;
            byte[] b = M.Read(M.U64(gnames + 0x10 + blk * 8), size);
            if (b == null) continue;
            for (int off = 0; off + 2 <= size; )
            {
                int hdr = BitConverter.ToUInt16(b, off), len = hdr >> 6;
                bool wide = (hdr & 1) != 0;
                int bytes = len * (wide ? 2 : 1);
                if (len == 0 || off + 2 + bytes > size) break;
                if (!wide && len == wanted.Length && Encoding.ASCII.GetString(b, off + 2, len) == wanted)
                    return (blk << 16) | (off >> 1);
                off += (2 + bytes + 1) & ~1;
            }
        }
        return -1;
    }

    public string ObjName(long o) { return FName(M.I32(o + O_NAME)); }

    // FName with its number suffix ("Foo_5" is stored as "Foo" + Number 6), matching how UE prints names.
    public string FullName(long fnameAddr)
    {
        string b = FName(M.I32(fnameAddr));
        int num = M.I32(fnameAddr + 4);
        return num > 0 ? b + "_" + (num - 1) : b;
    }
    public long Super(long s) { return M.U64(s + S_SUPER); }

    public bool Inherits(long cls, long baseCls)
    {
        for (int d = 0; cls != 0 && d < 64; d++, cls = Super(cls)) if (cls == baseCls) return true;
        return false;
    }

    public List<long> Objects()
    {
        List<long> r = new List<long>();
        long objs = M.U64(gobjects + 0x10);
        int n = M.I32(gobjects + 0x24);
        for (int c = 0; c * 0x10000 < n; c++)
        {
            int cnt = Math.Min(0x10000, n - c * 0x10000);
            byte[] raw = M.Read(M.U64(objs + c * 8), cnt * 0x18);
            if (raw == null) continue;
            for (int i = 0; i < cnt; i++)
            {
                long o = BitConverter.ToInt64(raw, i * 0x18);
                if (o != 0) r.Add(o);
            }
        }
        return r;
    }

    // Finds UClass objects by name (one pass over GObjects).
    public Dictionary<string, long> FindClasses(IEnumerable<string> wanted)
    {
        HashSet<string> want = new HashSet<string>(wanted);
        Dictionary<string, long> found = new Dictionary<string, long>();
        foreach (long o in Objects())
        {
            byte[] hdr = M.Read(o, 0x20);
            if (hdr == null) continue;
            string n = FName(BitConverter.ToInt32(hdr, O_NAME));
            if (!want.Contains(n) || found.ContainsKey(n)) continue;
            string cn = ObjName(BitConverter.ToInt64(hdr, O_CLASS));
            if (cn == "Class" || cn == "BlueprintGeneratedClass" || cn == "WidgetBlueprintGeneratedClass") found[n] = o;
            if (found.Count == want.Count) break;
        }
        return found;
    }

    public long FindInstance(long cls)
    {
        foreach (long o in Objects())
            if (M.U64(o + O_CLASS) == cls && !ObjName(o).StartsWith("Default__")) return o;
        return 0;
    }

    public List<long> FindInstances(long cls)
    {
        List<long> r = new List<long>();
        foreach (long o in Objects())
            if (M.U64(o + O_CLASS) == cls && !ObjName(o).StartsWith("Default__")) r.Add(o);
        return r;
    }

    // First live object whose class derives from baseCls and declares the given property.
    public long FindInstanceInheriting(long baseCls, string prop)
    {
        Dictionary<long, bool> ok = new Dictionary<long, bool>();
        foreach (long o in Objects())
        {
            long cls = M.U64(o + O_CLASS);
            bool good;
            if (!ok.TryGetValue(cls, out good))
            {
                good = cls != baseCls && Inherits(cls, baseCls);
                if (good) try { Off(cls, prop); } catch { good = false; }
                ok[cls] = good;
            }
            if (good && !ObjName(o).StartsWith("Default__")) return o;
        }
        return 0;
    }

    public long Field(long cls, string prop)
    {
        for (long s = cls; s != 0; s = Super(s))
            for (long f = M.U64(s + S_CHILDPROPS); f != 0; f = M.U64(f + F_NEXT))
                if (string.Equals(FullName(f + F_NAME), prop, StringComparison.OrdinalIgnoreCase))
                    return f;
        throw new Exception("Field not found: " + prop);
    }

    public int Off(long cls, string prop) { return M.I32(Field(cls, prop) + P_OFFSET); }

    // UFunction declared directly on a class (UStruct::Children chain, UField::Next @ 0x28).
    public long FindFunction(long cls, string name)
    {
        for (long f = M.U64(cls + 0x48); f != 0; f = M.U64(f + 0x28))
            if (ObjName(f) == name) return f;
        return 0;
    }

    // FBoolProperty may be a bitfield: returns the byte address offset and the bit mask to test.
    public int BoolOff(long cls, string prop, out byte mask)
    {
        long f = Field(cls, prop);
        byte[] b = M.Read(f + 0x78, 4); // FieldSize, ByteOffset, ByteMask, FieldMask
        mask = b[3];
        return M.I32(f + P_OFFSET) + b[1];
    }

    // Offsets of all ObjectProperty fields on a class chain (used to find the character from the controller).
    public List<int> ObjectPropOffsets(long cls)
    {
        List<int> r = new List<int>();
        for (long s = cls; s != 0; s = Super(s))
            for (long f = M.U64(s + S_CHILDPROPS); f != 0; f = M.U64(f + F_NEXT))
            {
                long fc = M.U64(f + F_CLASS);
                if (fc != 0 && FName(M.I32(fc)) == "ObjectProperty") r.Add(M.I32(f + P_OFFSET));
            }
        return r;
    }
}

class Game
{
    public Mem M;
    public UE U;
    long clsPC, clsChar, clsWeapon, clsZeek, clsZombieBP;
    long pc, character;
    DateTime lastScan = DateTime.MinValue;
    List<int> pcObjOffsets;

    public int pcPawn, chAttr, chWeapon, chAmmo, chMove, chSoftLim, chHardLim, mvWalk, mvJump, chFallDmg, chSpread, mvAccel, mvBrake, mvRotRate;
    public int pcProg, pgSkillPoints, pgCatPoints, pgXp;
    public int chInv, invSlots, invQuick, chCraft, craftSlots;
    const int SLOT_STRIDE = 0x40, SLOT_NAME = 0x08, SLOT_AMOUNT = 0x10, SLOT_DUR = 0x20;   // S_Slots
    const int CRAFT_STRIDE = 0x18, CRAFT_REMAINING = 0x10;                                // S_CraftingResultItem

    // ---- Inventory ----
    public List<long> InventorySlots(long ch)
    {
        List<long> r = new List<long>();
        long inv = M.U64(ch + chInv);
        if (inv == 0) return r;
        foreach (int arrOff in new[] { invSlots, invQuick })
        {
            long d = M.U64(inv + arrOff);
            int n = M.I32(inv + arrOff + 8);
            for (int i = 0; d != 0 && i < n && i < 256; i++) r.Add(d + i * SLOT_STRIDE);
        }
        return r;
    }

    public void RepairInventory(long ch)
    {
        foreach (long s in InventorySlots(ch))
        {
            float d = M.F32(s + SLOT_DUR);
            if (d > 0f && d < 100f) M.WF32(s + SLOT_DUR, 100f);
        }
    }

    // Restores any stack that shrank while holding the same item (crafting materials, consumables, ammo boxes).
    public void KeepItemCounts(long ch, Dictionary<long, int[]> snap)
    {
        foreach (long s in InventorySlots(ch))
        {
            int name = M.I32(s + SLOT_NAME), amount = M.I32(s + SLOT_AMOUNT);
            int[] prev;
            if (snap.TryGetValue(s, out prev) && prev[0] == name && amount > 0 && amount < prev[1])
                M.WI32(s + SLOT_AMOUNT, prev[1]);
            else snap[s] = new[] { name, amount };
        }
    }

    public void FinishCrafting(long ch)
    {
        long cr = M.U64(ch + chCraft);
        long d = cr != 0 ? M.U64(cr + craftSlots) : 0;
        int n = cr != 0 ? M.I32(cr + craftSlots + 8) : 0;
        for (int i = 0; d != 0 && i < n && i < 64; i++)
            if (M.F32(d + i * CRAFT_STRIDE + CRAFT_REMAINING) > 0.05f) M.WF32(d + i * CRAFT_STRIDE + CRAFT_REMAINING, 0.05f);
    }

    // ---- XP ----
    float xpLast = -1;
    public void MultiplyXp(float mult)
    {
        long prog = pc != 0 ? M.U64(pc + pcProg) : 0;
        if (prog == 0) return;
        float cur = M.F32(prog + pgXp);
        if (xpLast >= 0 && cur > xpLast && mult != 1f)
        {
            cur = xpLast + (cur - xpLast) * mult;
            M.WF32(prog + pgXp, cur);
        }
        xpLast = cur; // a drop means a level-up reset: just follow it
    }
    public void ResetXpTracking() { xpLast = -1; }

    // ---- Lazily loaded world classes (sky, vehicles) ----
    long clsSky, clsCar, sky;
    int skyTime, skyDateCtlSeason = -1, carFuel, carFuelMax, carHealth, carHealthMax;
    DateTime lastWorldResolve = DateTime.MinValue;

    void ResolveWorldClasses()
    {
        if (clsSky != 0 && clsCar != 0) return;
        if ((DateTime.Now - lastWorldResolve).TotalSeconds < 10) return;
        lastWorldResolve = DateTime.Now;
        Dictionary<string, long> c = U.FindClasses(new[] { "Ultra_Dynamic_Sky_C", "BP_CarMaster_C" });
        long v;
        if (clsSky == 0 && c.TryGetValue("Ultra_Dynamic_Sky_C", out v))
        {
            skyTime = U.Off(v, "Time of Day");
            try { skyDateCtlSeason = U.Off(v, "Date Controls UDW Season"); } catch { skyDateCtlSeason = -1; }
            clsSky = v;
        }
        if (clsCar == 0 && c.TryGetValue("BP_CarMaster_C", out v))
        {
            carFuel = U.Off(v, "CurrentFuel"); carFuelMax = U.Off(v, "MaxFuel");
            carHealth = U.Off(v, "HealthCurrent"); carHealthMax = U.Off(v, "HealthMax");
            clsCar = v;
        }
    }

    // Holds the sky's time of day (0-2400) at the given value (worker thread).
    public void HoldTimeOfDay(float hhmm)
    {
        ResolveWorldClasses();
        if (clsSky == 0) return;
        if (sky == 0 || M.U64(sky + 0x10) != clsSky) sky = U.FindInstance(clsSky);
        if (sky != 0 && Math.Abs(M.F32(sky + skyTime) - hhmm) > 0.5f) M.WF32(sky + skyTime, hhmm);
    }

    // Refuels and repairs the vehicle being driven (the controller's pawn while in a car).
    public void MaintainVehicle()
    {
        ResolveWorldClasses();
        long car = pc != 0 ? M.U64(pc + pcPawn) : 0;
        if (clsCar == 0 || car == 0 || !U.Inherits(M.U64(car + 0x10), clsCar)) return;
        float fmax = M.F32(car + carFuelMax), hmax = M.F32(car + carHealthMax);
        if (fmax > 0 && M.F32(car + carFuel) < fmax) M.WF32(car + carFuel, fmax);
        if (hmax > 0 && M.F32(car + carHealth) < hmax) M.WF32(car + carHealth, hmax);
    }

    // ---- One hit kill: drop nearby live hostiles to 1 HP so any hit is lethal ----
    public void WeakenHostiles(float[] me, float range)
    {
        foreach (Target t in Targets)
        {
            if (t.Kind == KHuman || !IsHostileAlive(t)) continue; // human AI health is not a plain field
            float[] p = Loc(t.Actor);
            if (p == null || me == null) continue;
            float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2];
            if (dx * dx + dy * dy + dz * dz > range * range) continue;
            int off = t.Kind == KZombie ? (U.Inherits(M.U64(t.Actor + 0x10), clsZombieBP) ? zHealth : -1)
                    : t.Kind == KPredator ? prHealth : dgHealth;
            if (off >= 0 && M.F32(t.Actor + off) > 1f) M.WF32(t.Actor + off, 1f);
        }
    }

    // ---- Season (game state + Ultra Dynamic Weather + level script) ----
    // UDS_Season: 0 Spring, 1 Summer, 2 Autumn, 3 Winter.
    long clsGameState, clsUdw, clsLevelScript, clsTradeUi;
    int gsSeason, udwSeason, lsSeasons, trDiscount, trValueMult;
    int[] udwSnowOffs; // Rain/Snow + snow coverage fields (0 = no snow, 1 = full snow)
    DateTime lastSeasonResolve = DateTime.MinValue;

    void ResolveSeasonClasses()
    {
        if (clsGameState != 0 && clsUdw != 0 && clsLevelScript != 0) return;
        if ((DateTime.Now - lastSeasonResolve).TotalSeconds < 5) return;
        lastSeasonResolve = DateTime.Now;
        Dictionary<string, long> c = U.FindClasses(new[] { "BP_GameStateBase_C", "Ultra_Dynamic_Weather_C", "LevelScriptActor" });
        long v;
        if (clsGameState == 0 && c.TryGetValue("BP_GameStateBase_C", out v)) { gsSeason = U.Off(v, "Season"); clsGameState = v; }
        if (clsUdw == 0 && c.TryGetValue("Ultra_Dynamic_Weather_C", out v))
        {
            udwSeason = U.Off(v, "Season");
            List<int> o = new List<int>();
            foreach (string n in new[] { "Rain / Snow", "Current Rain / Snow", "Global Rain / Snow", "New Rain / Snow",
                                          "Current Snow Percentage", "Global Snow Percentage",
                                          "Material Snow Coverage", "Current Material Snow Coverage", "Global Material Snow Coverage" })
                try { o.Add(U.Off(v, n)); } catch { }
            udwSnowOffs = o.ToArray();
            clsUdw = v;
        }
        // The map's level script (class name is per map) keeps its own "Seasons" counter.
        if (clsLevelScript == 0 && c.TryGetValue("LevelScriptActor", out v))
        {
            long ls = U.FindInstanceInheriting(v, "Seasons");
            if (ls != 0) { clsLevelScript = M.U64(ls + 0x10); lsSeasons = U.Off(clsLevelScript, "Seasons"); }
        }
    }

    public void ApplySeason(int season)
    {
        ResolveSeasonClasses();
        long gs = clsGameState != 0 ? U.FindInstance(clsGameState) : 0;
        long udw = clsUdw != 0 ? U.FindInstance(clsUdw) : 0;
        long ls = clsLevelScript != 0 ? U.FindInstance(clsLevelScript) : 0;
        byte s = (byte)season;
        if (gs != 0) M.Write(gs + gsSeason, new[] { s });
        if (ls != 0) M.WI32(ls + lsSeasons, season);
        // Stop the sky's calendar from pushing its own season back onto the weather at the next day change.
        ResolveWorldClasses();
        if (clsSky != 0 && skyDateCtlSeason >= 0)
        {
            if (sky == 0 || M.U64(sky + 0x10) != clsSky) sky = U.FindInstance(clsSky);
            if (sky != 0) M.Write(sky + skyDateCtlSeason, new byte[] { 0 });
        }
        if (udw != 0)
        {
            M.Write(udw + udwSeason, new[] { s });
            float snow = season == 3 ? 1f : 0f; // winter brings snow; other seasons melt it immediately
            foreach (int off in udwSnowOffs) M.WF32(udw + off, snow);
        }
    }

    // ---- Free trade ----
    // UI_HMZQuest_C.CalculateFreeTrade only enables the trade button when something is both given AND taken,
    // and when PlayerValue >= TraderValue (each taken item costs at least 1). The server side does no value check.
    // Two same-size patches swap a local-variable FField pointer in that bytecode so the button only needs
    // "something taken"; prices are also zeroed / the player's goods inflated as a fallback.
    long[] tradeUis = new long[0];
    DateTime lastTradeScan = DateTime.MinValue, lastTradeResolve = DateTime.MinValue;
    int trPlayerCost;
    long tradeFunc;
    List<long[]> tradePatches; // {address of pointer in script, original pointer, patched pointer}

    void ResolveTrade()
    {
        if (clsTradeUi != 0 || (DateTime.Now - lastTradeResolve).TotalSeconds < 5) return;
        lastTradeResolve = DateTime.Now;
        long v;
        if (!U.FindClasses(new[] { "UI_HMZQuest_C" }).TryGetValue("UI_HMZQuest_C", out v)) return;
        trDiscount = U.Off(v, "Trade_Discount");
        trValueMult = U.Off(v, "Trade Value Multiplier");
        trPlayerCost = U.Off(v, "Trade_PlayerCost");
        tradeFunc = U.FindFunction(v, "CalculateFreeTrade");
        clsTradeUi = v;
        tradePatches = BuildTradePatches();
    }

    List<long[]> BuildTradePatches()
    {
        List<long[]> r = new List<long[]>();
        if (tradeFunc == 0) return r;
        long both, ge, takeOnly;
        try
        {
            both = U.Field(tradeFunc, "CallFunc_BooleanAND_ReturnValue");               // give && take
            ge = U.Field(tradeFunc, "CallFunc_GreaterEqual_IntInt_ReturnValue");        // PlayerValue >= TraderValue
            takeOnly = U.Field(tradeFunc, "CallFunc_Array_IsValidIndex_ReturnValue_5"); // take not empty
        }
        catch { return r; }
        long script = M.U64(tradeFunc + 0x60);
        int n = M.I32(tradeFunc + 0x68);
        byte[] sc = script != 0 && n > 0 && n < 1000000 ? M.Read(script, n) : null;
        if (sc == null) return r;
        for (int i = 0; i + 10 <= sc.Length; i++)
        {
            long p = BitConverter.ToInt64(sc, i + 1);
            // EX_JumpIfNot(0x07) <u32 target> EX_LocalVariable(0x00) <both>
            if (p == both && sc[i] == 0x00 && i >= 5 && sc[i - 5] == 0x07) r.Add(new[] { script + i + 1, both, takeOnly });
            // ...SetIsEnabled( EX_LocalVariable(0x00) <ge> EX_EndFunctionParms(0x16) )
            if (p == ge && sc[i] == 0x00 && sc[i + 9] == 0x16) r.Add(new[] { script + i + 1, ge, takeOnly });
        }
        return r.Count == 2 ? r : new List<long[]>(); // only patch when both sites match exactly
    }

    public bool FreeTradePatched { get { return tradePatches != null && tradePatches.Count == 2; } }

    public void SetTradePatch(bool on)
    {
        if (tradePatches == null) return;
        foreach (long[] p in tradePatches)
        {
            long want = on ? p[2] : p[1];
            if (M.U64(p[0]) != want) M.Write(p[0], BitConverter.GetBytes(want));
        }
    }

    public void ApplyFreeTrade()
    {
        ResolveTrade();
        if (clsTradeUi == 0) return;
        SetTradePatch(true);
        if ((DateTime.Now - lastTradeScan).TotalSeconds > 1) { tradeUis = U.FindInstances(clsTradeUi).ToArray(); lastTradeScan = DateTime.Now; }
        foreach (long w in tradeUis)
        {
            if (M.U64(w + 0x10) != clsTradeUi) continue;
            if (M.F32(w + trDiscount) != 0f) M.WF32(w + trDiscount, 0f);
            if (M.F32(w + trValueMult) != 0f) M.WF32(w + trValueMult, 0f);
            if (M.F32(w + trPlayerCost) < 100000f) M.WF32(w + trPlayerCost, 100000f);
        }
    }

    // ---- Invisibility: native AI perception radius (ZeekPawn / NativeAnimal / NativeHumanNPC) ----
    long clsNativeAnimal, clsNativeHuman;
    int zRadius = -1, zLose, anRadius, anLose, hnRadius, hnLose, chSprintNoise, chJogNoise;
    class SightSave { public long Cls; public int RadiusOff, LoseOff; public float Radius, Lose; }
    Dictionary<long, SightSave> sightOrig = new Dictionary<long, SightSave>(); // actor -> original perception
    float[] noiseOrig;

    bool PerceptionOffsets(Target t, out int radius, out int lose)
    {
        radius = lose = -1;
        if (t.Kind == KZombie) { radius = zRadius; lose = zLose; }
        else if (t.Kind == KPredator && clsNativeAnimal != 0) { radius = anRadius; lose = anLose; }
        else if (t.Kind == KHuman && clsNativeHuman != 0) { radius = hnRadius; lose = hnLose; }
        return radius >= 0;
    }

    public void BlindHostiles(long ch)
    {
        if (zRadius < 0) { zRadius = U.Off(clsZeek, "PerceptionRadius"); zLose = U.Off(clsZeek, "PerceptionLoseRadius"); }
        foreach (Target t in Targets)
        {
            int r, l;
            if (!PerceptionOffsets(t, out r, out l)) continue;
            float cur = M.F32(t.Actor + r);
            if (cur <= 0f) continue;
            lock (sightOrig)
                if (!sightOrig.ContainsKey(t.Actor))
                    sightOrig[t.Actor] = new SightSave { Cls = M.U64(t.Actor + 0x10), RadiusOff = r, LoseOff = l, Radius = cur, Lose = M.F32(t.Actor + l) };
            M.WF32(t.Actor + r, 0f);
            M.WF32(t.Actor + l, 0f);
        }
        if (noiseOrig == null) noiseOrig = new[] { M.F32(ch + chSprintNoise), M.F32(ch + chJogNoise) };
        if (M.F32(ch + chSprintNoise) != 0f) M.WF32(ch + chSprintNoise, 0f);
        if (M.F32(ch + chJogNoise) != 0f) M.WF32(ch + chJogNoise, 0f);
    }

    public void RestoreSight(long ch)
    {
        lock (sightOrig)
        {
            foreach (KeyValuePair<long, SightSave> kv in sightOrig)
            {
                SightSave o = kv.Value;
                if (M.U64(kv.Key + 0x10) != o.Cls) continue; // actor gone / memory reused
                M.WF32(kv.Key + o.RadiusOff, o.Radius);
                M.WF32(kv.Key + o.LoseOff, o.Lose);
            }
            sightOrig.Clear();
        }
        if (noiseOrig != null && ch != 0) { M.WF32(ch + chSprintNoise, noiseOrig[0]); M.WF32(ch + chJogNoise, noiseOrig[1]); }
        noiseOrig = null;
    }

    // ---- Wallbang: firearm bullets spawn from their class default object (no pooling) ----
    long clsEBBullet;
    int buMinPen, buMaxPen, buPenNorm, buTrace;
    // ECC_GameTraceChannel12: zombie / human capsules block it, every building wall, prop and the player ignore it
    // (read from the components' collision response tables), so a bullet traced on it simply never sees walls.
    const byte WallbangTraceChannel = 25;
    Dictionary<long, float[]> bulletOrig = new Dictionary<long, float[]>(); // CDO -> {min, max, norm}
    DateTime lastBulletScan = DateTime.MinValue;
    const float WallbangPenetration = 100000f;

    public void ApplyWallbang()
    {
        if (clsEBBullet == 0)
        {
            long v;
            if (!U.FindClasses(new[] { "EBBullet" }).TryGetValue("EBBullet", out v)) return;
            buMinPen = U.Off(v, "MinPenetration"); buMaxPen = U.Off(v, "MaxPenetration"); buPenNorm = U.Off(v, "PenetrationNormalization");
            buTrace = U.Off(v, "TraceChannel");
            clsEBBullet = v;
        }
        if ((DateTime.Now - lastBulletScan).TotalSeconds < 10) return; // new bullet classes load with new weapons
        lastBulletScan = DateTime.Now;
        foreach (long o in U.Objects())
        {
            long cls = M.U64(o + 0x10);
            if (cls == clsEBBullet || !U.Inherits(cls, clsEBBullet) || !U.ObjName(o).StartsWith("Default__")) continue;
            float max = M.F32(o + buMaxPen);
            // Firearm rounds only: arrows/bolts have 0 penetration and stick into targets by design.
            if (!bulletOrig.ContainsKey(o) && max > 0f && max < WallbangPenetration)
                bulletOrig[o] = new[] { M.F32(o + buMinPen), max, M.F32(o + buPenNorm), M.Read(o + buTrace, 1)[0] };
            if (!bulletOrig.ContainsKey(o)) continue;
            M.WF32(o + buMinPen, WallbangPenetration);
            M.WF32(o + buMaxPen, WallbangPenetration);
            M.WF32(o + buPenNorm, 0f); // no deflection on exit
            M.Write(o + buTrace, new[] { WallbangTraceChannel });
            PatchBulletDoOnce(cls, true);
        }
    }

    // The bullet's OnImpact handler is a DoOnce: the first thing hit (the wall) closes the gate, so a zombie behind it
    // never gets Damage(). Flip the gate's "IsClosed = true" (EX_LetBool, EX_True 0x27) to false (EX_False 0x28).
    List<long> doOncePatches = new List<long>();
    HashSet<long> doOnceScanned = new HashSet<long>();

    void PatchBulletDoOnce(long bulletCls, bool open)
    {
        if (open && !doOnceScanned.Contains(bulletCls))
        {
            doOnceScanned.Add(bulletCls);
            for (long f = M.U64(bulletCls + 0x48); f != 0; f = M.U64(f + 0x28))
            {
                if (!U.ObjName(f).StartsWith("ExecuteUbergraph")) continue;
                long closed;
                try { closed = U.Field(f, "Temp_bool_IsClosed_Variable"); } catch { continue; }
                long script = M.U64(f + 0x60);
                int n = M.I32(f + 0x68);
                byte[] sc = script != 0 && n > 0 && n < 1000000 ? M.Read(script, n) : null;
                if (sc == null) continue;
                // EX_LetBool(0x14) EX_LocalVariable(0x00) <IsClosed> EX_True(0x27)
                for (int i = 0; i + 11 <= sc.Length; i++)
                    if (sc[i] == 0x14 && sc[i + 1] == 0x00 && BitConverter.ToInt64(sc, i + 2) == closed && (sc[i + 10] == 0x27 || sc[i + 10] == 0x28))
                        doOncePatches.Add(script + i + 10);
            }
        }
        foreach (long a in doOncePatches)
        {
            byte want = open ? (byte)0x28 : (byte)0x27;
            byte[] cur = M.Read(a, 1);
            if (cur != null && cur[0] != want && (cur[0] == 0x27 || cur[0] == 0x28)) M.Write(a, new[] { want });
        }
    }

    public void RestoreBullets()
    {
        PatchBulletDoOnce(0, false);
        foreach (KeyValuePair<long, float[]> kv in bulletOrig)
        {
            M.WF32(kv.Key + buMinPen, kv.Value[0]);
            M.WF32(kv.Key + buMaxPen, kv.Value[1]);
            M.WF32(kv.Key + buPenNorm, kv.Value[2]);
            M.Write(kv.Key + buTrace, new[] { (byte)kv.Value[3] });
        }
        bulletOrig.Clear();
        lastBulletScan = DateTime.MinValue;
    }

    // ---- Fly ----
    public int mvMode, mvMaxFly, mvVelocity, mvBrakeFly;
    public const byte MOVE_Falling = 3, MOVE_Flying = 5;

    // ---- Teleport ----
    // Casts the cursor ray through the camera onto the horizontal plane at the player's height.
    public float[] CursorGroundPoint(int sx, int sy, int w, int h, float planeZ)
    {
        byte[] b = M.Read(M.U64(pc + pcCam) + camPov, 28);
        if (b == null || w <= 0) return null;
        double cx = BitConverter.ToSingle(b, 0), cy = BitConverter.ToSingle(b, 4), cz = BitConverter.ToSingle(b, 8);
        double pi = BitConverter.ToSingle(b, 12) * Math.PI / 180, yw = BitConverter.ToSingle(b, 16) * Math.PI / 180;
        double k = (w / 2.0) / Math.Tan(BitConverter.ToSingle(b, 24) * Math.PI / 360);
        double xs = (sx - w / 2.0) / k, ys = (h / 2.0 - sy) / k;
        double dx = Math.Cos(pi) * Math.Cos(yw) - Math.Sin(yw) * xs - Math.Sin(pi) * Math.Cos(yw) * ys;
        double dy = Math.Cos(pi) * Math.Sin(yw) + Math.Cos(yw) * xs - Math.Sin(pi) * Math.Sin(yw) * ys;
        double dz = Math.Sin(pi) + Math.Cos(pi) * ys;
        if (dz >= -1e-4) return null; // looking at/above the horizon
        double t = (planeZ - cz) / dz;
        return new[] { (float)(cx + dx * t), (float)(cy + dy * t), planeZ };
    }

    public void TeleportTo(long ch, float[] dest)
    {
        long root = M.U64(ch + acRoot);
        if (root == 0) return;
        byte[] v = new byte[12];
        Buffer.BlockCopy(BitConverter.GetBytes(dest[0]), 0, v, 0, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(dest[1]), 0, v, 4, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(dest[2]), 0, v, 8, 4);
        M.Write(root + scLoc, v);
        M.Write(root + SC_COMPTOWORLD + 0x10, v); // ComponentToWorld translation
    }

    // Unspent skill points live in two places: a total, and per-category entries of
    // TArray<Struct_SkillCategoryPoints {Category byte, Points int @+4, Experience int @+8}>.
    public void SetSkillPoints(int value)
    {
        long prog = pc != 0 ? M.U64(pc + pcProg) : 0;
        if (prog == 0) return;
        if (M.I32(prog + pgSkillPoints) != value) M.WI32(prog + pgSkillPoints, value);
        long data = M.U64(prog + pgCatPoints);
        int n = M.I32(prog + pgCatPoints + 8);
        for (int i = 0; data != 0 && i < n && i < 16; i++)
            if (M.I32(data + i * 0xC + 4) != value) M.WI32(data + i * 0xC + 4, value);
    }
    public int aHealth, aStamina, aHunger, aThirst, aInfection, aMax, aMaxStamina, aBattery, aInfMeter;
    public int aBodyCond, aPlayerStates, aActiveAttrs, aBodyTemp, chBodyTemp, aHypo, aBleedDrain, aIgnoreBleed, aInjured, aExtraDrain;
    public byte mIgnoreBleed, mInjured, mExtraDrain;
    public HashSet<int> BadTags;
    public int TagTempNormal = -1;
    public int wAmmoMax, wAmmo, wDur, wMaxDur, wBarrel, wSpreadBase, wSpreadMult, brSpread;
    public int acRoot, scLoc, pcCam, camPov, zDead, zHealth;
    public byte zDeadMask;
    public long PC { get { return pc; } }

    public bool Attach(Action<string> status)
    {
        M = Mem.Open("HumanitZ-Win64-Shipping");
        if (M == null) return false;
        U = new UE(M);
        if (!U.Init(status)) { status("Failed to read game structures"); M.Close(); return false; }
        status("Resolving game classes...");
        Dictionary<string, long> c = U.FindClasses(new[] {
            "BP_HmzPlayerController_C", "BP_CharacterBase_C", "BP_WeaponBase_C", "BP_AttributeComponent_C",
            "Controller", "Character", "CharacterMovementComponent",
            "ZeekPawn", "BP_PawnZombie_C", "Actor", "SceneComponent", "PlayerController", "PlayerCameraManager", "EBBarrel",
            "SkinnedMeshComponent", "ProgressionComponent_C", "Inventory_Component_C", "BPC_Crafting_C" });
        if (c.Count < 18) { status("Missing game classes (" + c.Count + "/18)"); M.Close(); return false; }
        pgXp = U.Off(c["ProgressionComponent_C"], "XP_Current");
        chInv = U.Off(c["BP_CharacterBase_C"], "Inventory_Component");
        invSlots = U.Off(c["Inventory_Component_C"], "inventory");
        invQuick = U.Off(c["Inventory_Component_C"], "quickslots");
        chCraft = U.Off(c["BP_CharacterBase_C"], "BPC_Crafting");
        chSprintNoise = U.Off(c["BP_CharacterBase_C"], "SprintingNoise");
        chJogNoise = U.Off(c["BP_CharacterBase_C"], "JoggingNoise");
        craftSlots = U.Off(c["BPC_Crafting_C"], "CraftingSlots");
        pcProg = U.Off(c["BP_HmzPlayerController_C"], "ProgressionComponent");
        pgSkillPoints = U.Off(c["ProgressionComponent_C"], "SkillPoints");
        pgCatPoints = U.Off(c["ProgressionComponent_C"], "SkillPoints_New");
        skSkeletalMesh = U.Off(c["SkinnedMeshComponent"], "SkeletalMesh");
        wBarrel = U.Off(c["BP_WeaponBase_C"], "EBBarrel");
        wSpreadBase = U.Off(c["BP_WeaponBase_C"], "SpreadBase");
        wSpreadMult = U.Off(c["BP_WeaponBase_C"], "SpreadMultiplier");
        brSpread = U.Off(c["EBBarrel"], "Spread");
        clsZeek = c["ZeekPawn"]; clsZombieBP = c["BP_PawnZombie_C"];
        acRoot = U.Off(c["Actor"], "RootComponent");
        scLoc = U.Off(c["SceneComponent"], "RelativeLocation");
        pcCam = U.Off(c["PlayerController"], "PlayerCameraManager");
        camPov = U.Off(c["PlayerCameraManager"], "CameraCachePrivate") + 0x10; // FCameraCacheEntry.POV
        zDead = U.BoolOff(clsZeek, "bZeekDead", out zDeadMask);
        zHealth = U.Off(clsZombieBP, "health");
        clsPC = c["BP_HmzPlayerController_C"]; clsChar = c["BP_CharacterBase_C"]; clsWeapon = c["BP_WeaponBase_C"];
        long attr = c["BP_AttributeComponent_C"];

        pcPawn = U.Off(c["Controller"], "Pawn");
        chMove = U.Off(c["Character"], "CharacterMovement");
        mvWalk = U.Off(c["CharacterMovementComponent"], "MaxWalkSpeed");
        mvJump = U.Off(c["CharacterMovementComponent"], "JumpZVelocity");
        mvAccel = U.Off(c["CharacterMovementComponent"], "MaxAcceleration");
        mvBrake = U.Off(c["CharacterMovementComponent"], "BrakingDecelerationWalking");
        mvRotRate = U.Off(c["CharacterMovementComponent"], "RotationRate");
        mvMode = U.Off(c["CharacterMovementComponent"], "MovementMode");
        mvMaxFly = U.Off(c["CharacterMovementComponent"], "MaxFlySpeed");
        mvBrakeFly = U.Off(c["CharacterMovementComponent"], "BrakingDecelerationFlying");
        mvVelocity = U.Off(c["CharacterMovementComponent"], "Velocity");
        chFallDmg = U.Off(clsChar, "FallDamage_Enabled");
        chSpread = U.Off(clsChar, "CurrentSpacing");
        chAttr = U.Off(clsChar, "BP_AttributeComponent");
        chWeapon = U.Off(clsChar, "EquippedWeapon");
        chAmmo = U.Off(clsChar, "AmmoCurrent");
        chSoftLim = U.Off(clsChar, "EncumneredSoftLimit");
        chHardLim = U.Off(clsChar, "EncumberedHardLimit");
        aHealth = U.Off(attr, "health"); aStamina = U.Off(attr, "Stamina"); aHunger = U.Off(attr, "Hunger");
        aThirst = U.Off(attr, "Thirst"); aInfection = U.Off(attr, "infection"); aMax = U.Off(attr, "MaxAttributeValue");
        aMaxStamina = U.Off(attr, "MaxStamina"); aBattery = U.Off(attr, "Battery");
        aInfMeter = U.Off(attr, "InfectionMeter");

        // Immunity: condition tags, body temperature tag and bleed/injury state.
        aBodyCond = U.Off(attr, "BodyCondition");
        aPlayerStates = U.Off(attr, "PlayerStates");
        aActiveAttrs = U.Off(attr, "ActiveAttributes");
        aBodyTemp = U.Off(attr, "BodyTempStatus");
        chBodyTemp = U.Off(clsChar, "BodyTempStatus");
        aHypo = U.Off(attr, "HypoProgress");
        aBleedDrain = U.Off(attr, "BleedDrainValue");
        aIgnoreBleed = U.BoolOff(attr, "IgnoreBleed?", out mIgnoreBleed);
        aInjured = U.BoolOff(attr, "IsInjured", out mInjured);
        aExtraDrain = U.BoolOff(attr, "ExtraHealthDrain", out mExtraDrain);
        BadTags = new HashSet<int>();
        foreach (string t in new[] { "Attributes.Health.Bleeding", "Attributes.Health.CommonCold", "Attributes.Health.Hypo",
                                     "Attributes.Infection", "Attributes.InfectionBuildup" })
        {
            int i = U.FindName(t);
            if (i >= 0) BadTags.Add(i);
        }
        TagTempNormal = U.FindName("Attributes.Temperature.Normal");
        wAmmoMax = U.Off(clsWeapon, "AmmoMax"); wAmmo = U.Off(clsWeapon, "AmmoCurrent");
        wDur = U.Off(clsWeapon, "CurrentDurability"); wMaxDur = U.Off(clsWeapon, "MaxDurability");
        pcObjOffsets = U.ObjectPropOffsets(clsPC);
        return true;
    }

    bool IsChar(long o) { return o != 0 && U.Inherits(M.U64(o + 0x10), clsChar); }

    // Resolves the local player character; returns 0 while loading / in menus.
    public long Character()
    {
        if (pc == 0 || M.U64(pc + 0x10) != clsPC)
        {
            pc = 0; character = 0;
            if ((DateTime.Now - lastScan).TotalSeconds < 3) return 0;
            lastScan = DateTime.Now;
            pc = U.FindInstance(clsPC);
            if (pc == 0) return 0;
        }
        long pawn = M.U64(pc + pcPawn);
        if (IsChar(pawn)) return character = pawn;
        if (IsChar(character)) return character; // e.g. driving: pawn is the vehicle
        foreach (int off in pcObjOffsets)
        {
            long o = M.U64(pc + off);
            if (IsChar(o)) return character = o;
        }
        return 0;
    }

    public long Attr(long ch) { return M.U64(ch + chAttr); }

    // Removes matching tags from an FGameplayTagContainer's GameplayTags array in place (no reallocation).
    public void RemoveTags(long container, HashSet<int> bad)
    {
        long data = M.U64(container);
        int n = M.I32(container + 8);
        if (data == 0 || n <= 0 || n > 256) return;
        byte[] raw = M.Read(data, n * 8);
        if (raw == null) return;
        byte[] kept = new byte[raw.Length];
        int k = 0;
        for (int i = 0; i < n; i++)
            if (!bad.Contains(BitConverter.ToInt32(raw, i * 8))) Buffer.BlockCopy(raw, i * 8, kept, 8 * k++, 8);
        if (k == n) return;
        if (k > 0) { byte[] w = new byte[k * 8]; Buffer.BlockCopy(kept, 0, w, 0, w.Length); M.Write(data, w); }
        M.WI32(container + 8, k);
    }

    public void SetBit(long addr, byte mask, bool on)
    {
        byte[] b = M.Read(addr, 1);
        if (b == null) return;
        byte v = on ? (byte)(b[0] | mask) : (byte)(b[0] & ~mask);
        if (v != b[0]) M.Write(addr, new[] { v });
    }

    public bool GetBit(long addr, byte mask) { byte[] b = M.Read(addr, 1); return b != null && (b[0] & mask) != 0; }

    public void SetTag(long addr, int nameIndex)
    {
        if (nameIndex >= 0 && M.I32(addr) != nameIndex) { M.WI32(addr, nameIndex); M.WI32(addr + 4, 0); }
    }

    // ---- Hostile targets (aimbot) ----
    // Blueprint classes only exist once loaded (e.g. no wolf class until a wolf spawns), so these are
    // resolved lazily and retried; a missing class just disables that target kind.
    public const int KZombie = 0, KPredator = 1, KDog = 2, KHuman = 3;
    static readonly float[] HeadZ = { 60f, 25f, 25f, 60f };
    long clsPredator, clsGDog, clsGDogCompanion, clsKaiHuman;
    int prDead, prHealth, dgDead, dgHealth, dgHostile, huHostile, huAlive, huFriendly;
    byte prDeadMask, dgDeadMask, dgHostileMask, huHostileMask, huAliveMask, huFriendlyMask;
    DateTime lastHostileResolve = DateTime.MinValue;

    public struct Target { public long Actor; public int Kind; public int MeshOff; }

    // ---- Head bone tracking ----
    // USceneComponent::ComponentToWorld, USkinnedMeshComponent::ComponentSpaceTransformsArray[0] and
    // USkeletalMesh RefSkeleton bone-info array are not reflected; offsets verified for this UE4.27 build.
    const int SC_COMPTOWORLD = 0x1C0, SK_SPACEBASES = 0x4B0, SM_BONEINFO = 0x1D0, BONEINFO_STRIDE = 12;
    int skSkeletalMesh;
    Dictionary<long, int> meshOffCache = new Dictionary<long, int>();   // class -> mesh component offset (worker only)
    Dictionary<long, int> aimBoneCache = new Dictionary<long, int>();   // SkeletalMesh -> bone index (shared, locked)

    int MeshOffset(long cls)
    {
        int off;
        if (meshOffCache.TryGetValue(cls, out off)) return off;
        off = -1;
        foreach (string n in new[] { "ZeekMesh", "Mesh" })
            try { off = U.Off(cls, n); break; } catch { }
        meshOffCache[cls] = off;
        return off;
    }

    // Picks the best aim bone of a skeletal mesh by name (worker thread: needs FName lookups).
    void CacheAimBone(long sm)
    {
        lock (aimBoneCache) if (aimBoneCache.ContainsKey(sm)) return;
        long p = M.U64(sm + SM_BONEINFO);
        int n = M.I32(sm + SM_BONEINFO + 8), best = -1, bestRank = 99;
        for (int i = 0; p != 0 && i < n && i < 1000; i++)
        {
            string b = FNameAt(p + i * BONEINFO_STRIDE).ToLowerInvariant();
            int rank = b == "head" ? 0 : b.EndsWith("_head") || b.EndsWith(" head") ? 1 : b.Contains("head") ? 2
                     : b.Contains("neck") ? 3 : b.Contains("spine_03") || b.Contains("spine3") ? 4 : b.Contains("spine") ? 5 : 99;
            if (rank < bestRank) { bestRank = rank; best = i; }
        }
        lock (aimBoneCache) aimBoneCache[sm] = best;
    }

    string FNameAt(long addr) { return U.FName(M.I32(addr)); }

    // World position of the target's aim bone, or null when unavailable (aim thread: memory reads only).
    public float[] AimBoneWorld(Target t)
    {
        if (t.MeshOff < 0) return null;
        long mc = M.U64(t.Actor + t.MeshOff);
        long sm = mc != 0 ? M.U64(mc + skSkeletalMesh) : 0;
        if (sm == 0) return null;
        int bone;
        lock (aimBoneCache) if (!aimBoneCache.TryGetValue(sm, out bone)) return null;
        if (bone < 0) return null;
        long arr = M.U64(mc + SK_SPACEBASES);
        if (arr == 0 || M.I32(mc + SK_SPACEBASES + 8) <= bone) return null;
        byte[] b = M.Read(arr + bone * 48, 48), c = M.Read(mc + SC_COMPTOWORLD, 48);
        if (b == null || c == null) return null;
        double bx = BitConverter.ToSingle(b, 16) * BitConverter.ToSingle(c, 32);
        double by = BitConverter.ToSingle(b, 20) * BitConverter.ToSingle(c, 36);
        double bz = BitConverter.ToSingle(b, 24) * BitConverter.ToSingle(c, 40);
        double qx = BitConverter.ToSingle(c, 0), qy = BitConverter.ToSingle(c, 4), qz = BitConverter.ToSingle(c, 8), qw = BitConverter.ToSingle(c, 12);
        // v' = v + 2w(q×v) + 2 q×(q×v)
        double cx = qy * bz - qz * by, cy = qz * bx - qx * bz, cz = qx * by - qy * bx;
        double cx2 = qy * cz - qz * cy, cy2 = qz * cx - qx * cz, cz2 = qx * cy - qy * cx;
        return new[] {
            (float)(bx + 2 * (qw * cx + cx2) + BitConverter.ToSingle(c, 16)),
            (float)(by + 2 * (qw * cy + cy2) + BitConverter.ToSingle(c, 20)),
            (float)(bz + 2 * (qw * cz + cz2) + BitConverter.ToSingle(c, 24)) };
    }
    public volatile Target[] Targets = new Target[0];

    void ResolveHostileClasses()
    {
        if (clsPredator != 0 && clsGDog != 0 && clsGDogCompanion != 0 && clsKaiHuman != 0) return;
        if ((DateTime.Now - lastHostileResolve).TotalSeconds < 10) return;
        lastHostileResolve = DateTime.Now;
        Dictionary<string, long> c = U.FindClasses(new[] {
            "NativeAnimal", "BP_PredatorMaster_C", "BP_GDog_C", "BP_GDog_Companion_C", "NativeHumanNPC", "BP_KaiHumanAI_Base_C" });
        long v;
        if (clsNativeAnimal == 0 && c.TryGetValue("NativeAnimal", out v))
        {
            anRadius = U.Off(v, "PerceptionRadius"); anLose = U.Off(v, "PerceptionLoseRadius"); clsNativeAnimal = v;
        }
        if (clsNativeHuman == 0 && c.TryGetValue("NativeHumanNPC", out v))
        {
            hnRadius = U.Off(v, "PerceptionRadius"); hnLose = U.Off(v, "PerceptionLoseRadius"); clsNativeHuman = v;
        }
        if (clsPredator == 0 && c.TryGetValue("BP_PredatorMaster_C", out v) && c.ContainsKey("NativeAnimal"))
        {
            prDead = U.BoolOff(c["NativeAnimal"], "bAnimalDead", out prDeadMask);
            prHealth = U.Off(v, "health");
            clsPredator = v;
        }
        if (clsGDog == 0 && c.TryGetValue("BP_GDog_C", out v))
        {
            dgDead = U.BoolOff(v, "Dead", out dgDeadMask);
            dgHealth = U.Off(v, "health");
            dgHostile = U.BoolOff(v, "Hostile?", out dgHostileMask);
            clsGDog = v;
        }
        if (clsGDogCompanion == 0 && c.TryGetValue("BP_GDog_Companion_C", out v)) clsGDogCompanion = v;
        if (clsKaiHuman == 0 && c.TryGetValue("BP_KaiHumanAI_Base_C", out v) && c.ContainsKey("NativeHumanNPC"))
        {
            huHostile = U.BoolOff(c["NativeHumanNPC"], "bHostileNPC", out huHostileMask);
            huAlive = U.BoolOff(v, "IsAlive", out huAliveMask);
            huFriendly = U.BoolOff(v, "PlayerFriendly", out huFriendlyMask);
            clsKaiHuman = v;
        }
        targetClassCache.Clear(); // re-classify now that more classes are known
    }

    Dictionary<long, int> targetClassCache = new Dictionary<long, int>();

    int Classify(long cls)
    {
        int k;
        if (targetClassCache.TryGetValue(cls, out k)) return k;
        if (U.Inherits(cls, clsZeek)) k = KZombie;
        else if (clsPredator != 0 && U.Inherits(cls, clsPredator)) k = KPredator;
        else if (clsGDog != 0 && U.Inherits(cls, clsGDog) && !(clsGDogCompanion != 0 && U.Inherits(cls, clsGDogCompanion))) k = KDog;
        else if (clsKaiHuman != 0 && U.Inherits(cls, clsKaiHuman)) k = KHuman;
        else k = -1;
        targetClassCache[cls] = k;
        return k;
    }

    // Rebuilds the candidate list from the persistent level's actor array (ULevel::Actors @ 0x98).
    public void RefreshTargets()
    {
        ResolveHostileClasses();
        long level = pc != 0 ? M.U64(pc + 0x20) : 0;
        long arr = M.U64(level + 0x98);
        int n = M.I32(level + 0xA0);
        if (arr == 0 || n <= 0 || n > 500000) { Targets = new Target[0]; return; }
        byte[] raw = M.Read(arr, n * 8);
        if (raw == null) return;
        List<Target> t = new List<Target>();
        for (int i = 0; i < n; i++)
        {
            long a = BitConverter.ToInt64(raw, i * 8);
            if (a == 0) continue;
            long cls = M.U64(a + 0x10);
            int k = Classify(cls);
            if (k < 0) continue;
            Target tg = new Target { Actor = a, Kind = k, MeshOff = MeshOffset(cls) };
            if (tg.MeshOff >= 0)
            {
                long mc = M.U64(a + tg.MeshOff);
                long sm = mc != 0 ? M.U64(mc + skSkeletalMesh) : 0;
                if (sm != 0) CacheAimBone(sm);
            }
            t.Add(tg);
        }
        Targets = t.ToArray();
    }

    // Alive and hostile right now (dogs and humans can be friendly; predators and zombies always hostile).
    public bool IsHostileAlive(Target t)
    {
        long a = t.Actor;
        if (M.U64(a + 0x10) == 0) return false;
        switch (t.Kind)
        {
            case KZombie:
                if (GetBit(a + zDead, zDeadMask)) return false;
                return !U.Inherits(M.U64(a + 0x10), clsZombieBP) || M.F32(a + zHealth) > 0f;
            case KPredator:
                return !GetBit(a + prDead, prDeadMask) && M.F32(a + prHealth) > 0f;
            case KDog:
                return GetBit(a + dgHostile, dgHostileMask) && !GetBit(a + dgDead, dgDeadMask) && M.F32(a + dgHealth) > 0f;
            case KHuman:
                return GetBit(a + huAlive, huAliveMask) && GetBit(a + huHostile, huHostileMask) && !GetBit(a + huFriendly, huFriendlyMask);
        }
        return false;
    }

    public static float AimHeight(int kind) { return HeadZ[kind]; }

    // Head (or fallback) world point of a live hostile within range, else null.
    public float[] HeadPoint(Target t, float[] me, float range)
    {
        if (!IsHostileAlive(t)) return null;
        float[] p = Loc(t.Actor);
        if (p == null || me == null) return null;
        float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2];
        if (dx * dx + dy * dy + dz * dz > range * range) return null;
        float[] head = AimBoneWorld(t);
        if (head != null && Math.Abs(head[0] - p[0]) + Math.Abs(head[1] - p[1]) + Math.Abs(head[2] - p[2]) < 500f) return head;
        p[2] += HeadZ[t.Kind];
        return p;
    }

    public float[] Loc(long actor)
    {
        byte[] b = M.Read(M.U64(actor + acRoot) + scLoc, 12);
        return b == null ? null : new[] { BitConverter.ToSingle(b, 0), BitConverter.ToSingle(b, 4), BitConverter.ToSingle(b, 8) };
    }

    // Projects a world point to client-area pixels using the cached camera POV.
    public bool WorldToScreen(float[] p, int w, int h, out float sx, out float sy)
    {
        return WorldToScreen(ReadCamera(), p, w, h, out sx, out sy);
    }

    // Camera POV {Location, Rotation, FOV}; read once per frame when projecting many points.
    public byte[] ReadCamera() { return pc != 0 ? M.Read(M.U64(pc + pcCam) + camPov, 28) : null; }

    public static bool WorldToScreen(byte[] b, float[] p, int w, int h, out float sx, out float sy)
    {
        sx = sy = 0;
        if (b == null) return false;
        double cx = BitConverter.ToSingle(b, 0), cy = BitConverter.ToSingle(b, 4), cz = BitConverter.ToSingle(b, 8);
        double pi = BitConverter.ToSingle(b, 12) * Math.PI / 180, yw = BitConverter.ToSingle(b, 16) * Math.PI / 180;
        double fov = BitConverter.ToSingle(b, 24);
        if (fov < 5 || fov > 170) return false;
        double dx = p[0] - cx, dy = p[1] - cy, dz = p[2] - cz;
        double fx = Math.Cos(pi) * Math.Cos(yw), fy = Math.Cos(pi) * Math.Sin(yw), fz = Math.Sin(pi);
        double rx = -Math.Sin(yw), ry = Math.Cos(yw);
        double ux = -Math.Sin(pi) * Math.Cos(yw), uy = -Math.Sin(pi) * Math.Sin(yw), uz = Math.Cos(pi);
        double z = dx * fx + dy * fy + dz * fz;
        if (z < 1) return false;
        double k = (w / 2.0) / Math.Tan(fov * Math.PI / 360);
        sx = (float)(w / 2.0 + (dx * rx + dy * ry) * k / z);
        sy = (float)(h / 2.0 - (dx * ux + dy * uy + dz * uz) * k / z);
        return sx >= 0 && sy >= 0 && sx < w && sy < h;
    }

    public bool IsWeapon(long w) { return w != 0 && U.Inherits(M.U64(w + 0x10), clsWeapon); }

    public long Weapon(long ch)
    {
        long w = M.U64(ch + chWeapon);
        return IsWeapon(w) ? w : 0;
    }
}

class Cheat
{
    public string Name, Key;
    public int Vk, Mods;
    public bool On;
    public Action<Game, long> Tick;
    public Action<Game, long> Off;
    public Label State;
    public Control Setting; // optional value input; locked while the cheat is on
    public Func<Game, long, bool> Action; // set for one-shot rows instead of a toggle
}

// Transparent, click-through, always-on-top window laid over the game's client area; draws one dot per head.
// Works in windowed / borderless mode (an exclusive-fullscreen game draws over every other window).
class EspOverlay : Form
{
    public struct Dot { public float X, Y; public int Kind; }
    public Dot[] Dots = new Dot[0];
    static readonly Brush[] KindBrush = {
        new SolidBrush(Color.FromArgb(255, 60, 60)),   // zombie
        new SolidBrush(Color.FromArgb(255, 150, 30)),  // predator / zombie dog
        new SolidBrush(Color.FromArgb(255, 230, 40)),  // hostile dog
        new SolidBrush(Color.FromArgb(200, 80, 255)),  // hostile human
    };
    static readonly Pen Outline = new Pen(Color.Black, 1f);
    public const int DotRadius = 4;

    public EspOverlay()
    {
        FormBorderStyle = FormBorderStyle.None;
        ShowInTaskbar = false;
        TopMost = true;
        StartPosition = FormStartPosition.Manual;
        BackColor = Color.Magenta;
        TransparencyKey = Color.Magenta; // magenta pixels are see-through; dots use no antialiasing to avoid fringes
        DoubleBuffered = true;
    }

    protected override bool ShowWithoutActivation { get { return true; } }

    protected override CreateParams CreateParams
    {
        get
        {
            CreateParams cp = base.CreateParams;
            cp.ExStyle |= 0x80000 /*LAYERED*/ | 0x20 /*TRANSPARENT: click-through*/ | 0x80 /*TOOLWINDOW*/ | 0x8000000 /*NOACTIVATE*/;
            return cp;
        }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        foreach (Dot d in Dots)
        {
            Rectangle r = new Rectangle((int)d.X - DotRadius, (int)d.Y - DotRadius, DotRadius * 2, DotRadius * 2);
            e.Graphics.FillEllipse(KindBrush[d.Kind], r);
            e.Graphics.DrawEllipse(Outline, r);
        }
    }
}

class TrainerForm : Form
{
    static readonly Color Bg = Color.FromArgb(24, 26, 31), Panel2 = Color.FromArgb(34, 37, 44),
        Accent = Color.FromArgb(255, 170, 40), OnC = Color.FromArgb(80, 220, 120), OffC = Color.FromArgb(120, 125, 135);

    volatile Game game;
    List<Cheat> cheats = new List<Cheat>();
    Cheat aimCheat, accCheat, jumpCheat, espCheat, flyCheat, invisCheat;
    volatile int pendingSeason = -1;
    const float FlyVerticalSpeed = 800f;
    EspOverlay esp;
    System.Windows.Forms.Timer espTimer;
    const float EspMaxDist = 10000f; // 100 m

    void UpdateEsp()
    {
        Game g = game;
        long ch = lastChar;
        IntPtr hwnd = gameHwnd;
        Native.RECT rc;
        bool show = espCheat.On && g != null && ch != 0 && hwnd != IntPtr.Zero
                    && Native.GetForegroundWindow() == hwnd && Native.GetClientRect(hwnd, out rc) && rc.Right > 0;
        if (!show)
        {
            if (esp != null && esp.Visible) esp.Hide();
            return;
        }
        Native.GetClientRect(hwnd, out rc);
        Native.POINT origin = new Native.POINT();
        Native.ClientToScreen(hwnd, ref origin);
        if (esp == null) esp = new EspOverlay();
        Rectangle bounds = new Rectangle(origin.X, origin.Y, rc.Right, rc.Bottom);
        if (esp.Bounds != bounds) esp.Bounds = bounds;

        List<EspOverlay.Dot> dots = new List<EspOverlay.Dot>();
        try
        {
            byte[] cam = g.ReadCamera();
            float[] me = g.Loc(ch);
            foreach (Game.Target t in g.Targets)
            {
                float[] head = g.HeadPoint(t, me, EspMaxDist);
                float sx, sy;
                if (head != null && Game.WorldToScreen(cam, head, rc.Right, rc.Bottom, out sx, out sy))
                    dots.Add(new EspOverlay.Dot { X = sx, Y = sy, Kind = t.Kind });
            }
        }
        catch { }
        esp.Dots = dots.ToArray();
        if (!esp.Visible) esp.Show();
        esp.Invalidate();
    }
    Dictionary<long, float[]> spreadOrig = new Dictionary<long, float[]>(); // weapon -> {SpreadBase, SpreadMultiplier}
    long lastChar;
    IntPtr gameHwnd;
    DateTime lastZombieScan = DateTime.MinValue;
    Label status;
    volatile bool running = true;
    float speedLast, speedBase;
    volatile float speedMult = 2f;
    float jumpLast, jumpBase;
    object[] bleedOrig; // {BleedDrainValue, IgnoreBleed?} before Immunity
    volatile int skillValue = 50;
    volatile float timeHour = 12f, xpMult = 5f;
    Dictionary<long, int[]> itemSnap = new Dictionary<long, int[]>(); // slot -> {item name, amount}
    DateTime noFallUntil = DateTime.MinValue;
    bool noFallActive;
    float[] moveOrig;  // {MaxAcceleration, BrakingDecelerationWalking, RotationRate.Yaw} before Instant Movement
    const float InstantAccel = 200000f, InstantYawRate = 100000f;
    int fallOrig = -1;
    volatile float jumpMult = 3f;
    float softOrig = -1, hardOrig = -1;

    public TrainerForm(string[] args)
    {
        Text = "HumanitZ Trainer";
        // Same HZ logo as the game, embedded as a resource (the exe file icon itself comes from /win32icon).
        try
        {
            using (System.IO.Stream ico = typeof(TrainerForm).Assembly.GetManifestResourceStream("trainer.ico"))
                if (ico != null) Icon = new Icon(ico);
        }
        catch { }
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        BackColor = Bg;
        ForeColor = Color.White;
        Font = new Font("Segoe UI", 10f);
        ClientSize = new Size(460, 560);
        StartPosition = FormStartPosition.CenterScreen;

        Label title = new Label { Text = "HUMANITZ", Font = new Font("Segoe UI", 22f, FontStyle.Bold), ForeColor = Accent, AutoSize = true, Location = new Point(20, 14) };
        Label sub = new Label { Text = "Single-player trainer", ForeColor = OffC, AutoSize = true, Location = new Point(24, 56) };
        status = new Label { Text = "Waiting for game...", ForeColor = OffC, AutoSize = false, Size = new Size(420, 22), Location = new Point(24, 80) };
        Controls.Add(title); Controls.Add(sub); Controls.Add(status);

        Add("Num 1", 0x61, "God Mode / Infinite Health", (g, ch) => { long a = g.Attr(ch); Fill(g, a, g.aHealth, g.M.F32(a + g.aMax)); }, null);
        Add("Num 2", 0x62, "Infinite Stamina", (g, ch) => { long a = g.Attr(ch); Fill(g, a, g.aStamina, g.M.F32(a + g.aMaxStamina)); }, null);
        Add("Num 3", 0x63, "No Hunger", (g, ch) => { long a = g.Attr(ch); Fill(g, a, g.aHunger, g.M.F32(a + g.aMax)); }, null);
        Add("Num 4", 0x64, "No Thirst", (g, ch) => { long a = g.Attr(ch); Fill(g, a, g.aThirst, g.M.F32(a + g.aMax)); }, null);
        Add("Num 5", 0x65, "No Infection", (g, ch) =>
        {
            long a = g.Attr(ch); if (a == 0) return;
            Fill(g, a, g.aInfection, g.M.F32(a + g.aMax));
            // "Infection Buildup" status: bites/hits raise this meter until the player turns infected.
            if (g.M.F32(a + g.aInfMeter) > 0f) g.M.WF32(a + g.aInfMeter, 0f);
        }, null);
        Add("Num 6", 0x66, "Infinite Ammo", (g, ch) =>
        {
            long w = g.Weapon(ch); if (w == 0) return;
            int mx = g.M.I32(w + g.wAmmoMax); // magazine size; 0 for melee
            if (mx <= 0) return;
            // The live magazine count is kept on the character; the weapon copy is only synced on equip/reload.
            if (g.M.I32(ch + g.chAmmo) < mx) g.M.WI32(ch + g.chAmmo, mx);
            if (g.M.I32(w + g.wAmmo) < mx) g.M.WI32(w + g.wAmmo, mx);
        }, null);
        Add("Num 7", 0x67, "No Weapon Durability Loss", (g, ch) =>
        {
            long w = g.Weapon(ch); if (w == 0) return;
            float mx = g.M.F32(w + g.wMaxDur);
            if (mx > 0 && g.M.F32(w + g.wDur) < mx) g.M.WF32(w + g.wDur, mx);
        }, null);
        Add("Num 8", 0x68, "Infinite Flashlight Battery", (g, ch) => { long a = g.Attr(ch); if (a != 0 && g.M.F32(a + g.aBattery) < 100f) g.M.WF32(a + g.aBattery, 100f); }, null);
        Add("Num 9", 0x69, "No Encumbrance", (g, ch) =>
        {
            if (softOrig < 0) { softOrig = g.M.F32(ch + g.chSoftLim); hardOrig = g.M.F32(ch + g.chHardLim); }
            g.M.WF32(ch + g.chSoftLim, 9999f); g.M.WF32(ch + g.chHardLim, 9999f);
        }, (g, ch) =>
        {
            if (softOrig >= 0) { g.M.WF32(ch + g.chSoftLim, softOrig); g.M.WF32(ch + g.chHardLim, hardOrig); }
            softOrig = hardOrig = -1;
        });
        Add("Num 0", 0x60, "Speed Hack   x", (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove); if (mv == 0) return;
            float cur = g.M.F32(mv + g.mvWalk);
            if (cur <= 0) return;
            // Game changed the speed itself (walk/sprint/crouch): take it as the new base.
            if (Math.Abs(cur - speedLast) > 0.01f) speedBase = cur;
            float target = speedBase * speedMult;
            if (Math.Abs(cur - target) > 0.01f) g.M.WF32(mv + g.mvWalk, target);
            speedLast = target;
        }, (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove);
            if (mv != 0 && speedBase > 0 && Math.Abs(g.M.F32(mv + g.mvWalk) - speedLast) < 0.01f) g.M.WF32(mv + g.mvWalk, speedBase);
            speedLast = speedBase = 0;
        });

        AddMultiplier(cheats[cheats.Count - 1], 0.1m, 50m, 2m, v => speedMult = v);

        // Aimbot runs on its own fast thread (AimLoop); this row only holds the on/off state.
        aimCheat = Add("Num .", 0x6E, "Hostile Aimbot (hold Right Click)", (g, ch) => { }, null);

        Cheat jump = Add("Num +", 0x6B, "High Jump      x", (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove); if (mv == 0) return;
            float cur = g.M.F32(mv + g.mvJump);
            if (cur <= 0) return;
            if (Math.Abs(cur - jumpLast) > 0.01f) jumpBase = cur;
            float target = jumpBase * jumpMult;
            if (Math.Abs(cur - target) > 0.01f) g.M.WF32(mv + g.mvJump, target);
            jumpLast = target;
            // Big jumps would kill on landing: suppress fall damage while active.
            if (fallOrig < 0) fallOrig = g.M.Read(ch + g.chFallDmg, 1)[0];
            g.M.Write(ch + g.chFallDmg, new byte[] { 0 });
        }, (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove);
            if (mv != 0 && jumpBase > 0 && Math.Abs(g.M.F32(mv + g.mvJump) - jumpLast) < 0.01f) g.M.WF32(mv + g.mvJump, jumpBase);
            jumpLast = jumpBase = 0;
            if (fallOrig >= 0) g.M.Write(ch + g.chFallDmg, new byte[] { (byte)fallOrig });
            fallOrig = -1;
        });
        AddMultiplier(jump, 1m, 20m, 3m, v => jumpMult = v);
        jumpCheat = jump;

        Add("Num /", 0x6F, "Immunity (Wounds, Cold, Infection)", (g, ch) =>
        {
            long a = g.Attr(ch); if (a == 0) return;
            g.RemoveTags(a + g.aBodyCond, g.BadTags);
            g.RemoveTags(a + g.aPlayerStates, g.BadTags);
            g.RemoveTags(a + g.aActiveAttrs, g.BadTags);
            g.SetTag(a + g.aBodyTemp, g.TagTempNormal);
            g.SetTag(ch + g.chBodyTemp, g.TagTempNormal);
            if (g.M.F32(a + g.aHypo) != 0f) g.M.WF32(a + g.aHypo, 0f);
            if (g.M.F32(a + g.aInfMeter) > 0f) g.M.WF32(a + g.aInfMeter, 0f);
            Fill(g, a, g.aInfection, g.M.F32(a + g.aMax));
            if (bleedOrig == null)
                bleedOrig = new object[] { g.M.F32(a + g.aBleedDrain), g.GetBit(a + g.aIgnoreBleed, g.mIgnoreBleed) };
            if (g.M.F32(a + g.aBleedDrain) != 0f) g.M.WF32(a + g.aBleedDrain, 0f);
            g.SetBit(a + g.aIgnoreBleed, g.mIgnoreBleed, true);
            g.SetBit(a + g.aInjured, g.mInjured, false);
            g.SetBit(a + g.aExtraDrain, g.mExtraDrain, false);
        }, (g, ch) =>
        {
            long a = g.Attr(ch);
            if (a != 0 && bleedOrig != null)
            {
                g.M.WF32(a + g.aBleedDrain, (float)bleedOrig[0]);
                g.SetBit(a + g.aIgnoreBleed, g.mIgnoreBleed, (bool)bleedOrig[1]);
            }
            bleedOrig = null;
        });

        // The character recomputes EBBarrel.Spread every frame as (situation) * SpreadBase * SpreadMultiplier,
        // so zeroing the two weapon factors makes bullet spread 0 without racing the game. Applied from the
        // fast AimLoop thread (ApplyAccuracy); originals are restored when switched off.
        accCheat = Add("Num *", 0x6A, "Perfect Accuracy (No Spread)", (g, ch) => { }, (g, ch) =>
        {
            lock (spreadOrig)
            {
                foreach (KeyValuePair<long, float[]> kv in spreadOrig)
                    if (g.IsWeapon(kv.Key)) // skip weapons destroyed since
                    {
                        g.M.WF32(kv.Key + g.wSpreadBase, kv.Value[0]);
                        g.M.WF32(kv.Key + g.wSpreadMult, kv.Value[1]);
                    }
                spreadOrig.Clear();
            }
        });

        // Full speed / full stop / full turn within a frame. The game may reset these on state changes,
        // so they are re-applied every tick and the originals restored when switched off.
        Add("Num -", 0x6D, "Instant Movement (no accel/braking)", (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove); if (mv == 0) return;
            if (moveOrig == null)
                moveOrig = new[] { g.M.F32(mv + g.mvAccel), g.M.F32(mv + g.mvBrake), g.M.F32(mv + g.mvRotRate + 4) };
            if (g.M.F32(mv + g.mvAccel) != InstantAccel) g.M.WF32(mv + g.mvAccel, InstantAccel);
            if (g.M.F32(mv + g.mvBrake) != InstantAccel) g.M.WF32(mv + g.mvBrake, InstantAccel);
            if (g.M.F32(mv + g.mvRotRate + 4) != InstantYawRate) g.M.WF32(mv + g.mvRotRate + 4, InstantYawRate);
        }, (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove);
            if (mv != 0 && moveOrig != null)
            {
                g.M.WF32(mv + g.mvAccel, moveOrig[0]);
                g.M.WF32(mv + g.mvBrake, moveOrig[1]);
                g.M.WF32(mv + g.mvRotRate + 4, moveOrig[2]);
            }
            moveOrig = null;
        });

        // Holds unspent skill points at the chosen value (spending refills it); value locked while on.
        Cheat skill = Add("C+Num1", 0x61, "Skill Points   =", (g, ch) => g.SetSkillPoints(skillValue), null, 0x2 /*MOD_CONTROL*/);
        AddMultiplier(skill, 0m, 999m, 50m, v => skillValue = (int)v, 0, 1m);

        const int CTRL = 0x2; // MOD_CONTROL
        Add("C+Num3", 0x63, "Infinite Item Durability", (g, ch) => g.RepairInventory(ch), null, CTRL);
        Add("C+Num5", 0x65, "Items Never Run Out", (g, ch) => g.KeepItemCounts(ch, itemSnap), (g, ch) => itemSnap.Clear(), CTRL);
        Cheat time = Add("C+Num6", 0x66, "Freeze Time at Hour", (g, ch) => g.HoldTimeOfDay(timeHour * 100f), null, CTRL);
        AddMultiplier(time, 0m, 23.5m, 12m, v => timeHour = v, 1, 0.5m);
        Cheat xp = Add("C+Num7", 0x67, "XP Multiplier    x", (g, ch) => g.MultiplyXp(xpMult), (g, ch) => g.ResetXpTracking(), CTRL);
        AddMultiplier(xp, 1m, 100m, 5m, v => xpMult = v, 0, 1m);
        Add("C+Num8", 0x68, "Vehicle: Infinite Fuel & No Damage", (g, ch) => g.MaintainVehicle(), null, CTRL);
        Cheat tp = Add("C+Num9", 0x69, "Teleport to Cursor", null, null, CTRL);
        tp.Action = (g, ch) =>
        {
            Native.POINT pt;
            Native.RECT rc;
            if (gameHwnd == IntPtr.Zero || !Native.GetCursorPos(out pt) || !Native.ScreenToClient(gameHwnd, ref pt)) return false;
            Native.GetClientRect(gameHwnd, out rc);
            float[] me = g.Loc(ch);
            float[] dest = me == null ? null : g.CursorGroundPoint(pt.X, pt.Y, rc.Right, rc.Bottom, me[2]);
            if (dest == null || Dist(dest, me) > 20000f) return false; // off-ground or > 200 m: refuse
            dest[2] += 150f; // drop in from just above; fall damage suppressed briefly
            noFallUntil = DateTime.Now.AddSeconds(3);
            g.TeleportTo(ch, dest);
            return true;
        };
        tp.State.Text = "USE";

        // Head-dot ESP: drawn by a UI timer onto a click-through overlay (see UpdateEsp).
        espCheat = Add("C+Num0", 0x60, "ESP (head dots)", (g, ch) => { }, null, CTRL);
        espTimer = new System.Windows.Forms.Timer { Interval = 33 };
        espTimer.Tick += delegate { UpdateEsp(); };
        espTimer.Start();

        // Fly: forced into the engine's flying mode from the fast AimLoop thread; Space rises, Left Ctrl descends.
        flyCheat = Add("C+Num+", 0x6B, "Fly Hack (Space up / LCtrl down)", (g, ch) => { }, (g, ch) =>
        {
            long mv = g.M.U64(ch + g.chMove);
            if (mv != 0) g.M.Write(mv + g.mvMode, new[] { Game.MOVE_Falling }); // drop back to normal movement
            noFallUntil = DateTime.Now.AddSeconds(6);
        }, CTRL);

        Add("C+Num-", 0x6D, "Free Trade (take without giving)", (g, ch) => g.ApplyFreeTrade(), (g, ch) => g.SetTradePatch(false), CTRL);

        Cheat season = Add("C+Num/", 0x6F, "Set Season", null, null, CTRL);
        ComboBox seasonBox = new ComboBox
        {
            DropDownStyle = ComboBoxStyle.DropDownList, Location = new Point(175, 5), Size = new Size(100, 24),
            BackColor = Bg, ForeColor = Accent, FlatStyle = FlatStyle.Flat, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold)
        };
        seasonBox.Items.AddRange(new object[] { "Spring", "Summer", "Autumn", "Winter" });
        seasonBox.SelectedIndex = 1;
        season.State.Parent.Controls.Add(seasonBox);
        season.Action = (g, ch) => { pendingSeason = seasonBox.SelectedIndex; return true; }; // applied by the worker
        season.State.Text = "USE";

        invisCheat = Add("C+Num.", 0x6E, "Invisible to Zombies/Hostiles", (g, ch) => g.BlindHostiles(ch), (g, ch) => g.RestoreSight(ch), CTRL);

        int footY = 112 + RowsPerColumn * 39 + 4;
        Label foot = new Label { Text = "Hotkeys work while in game. Single-player / offline only.", ForeColor = OffC, AutoSize = false, Size = new Size(420, 40), Location = new Point(24, footY), Font = new Font("Segoe UI", 8.5f) };
        Controls.Add(foot);
        ClientSize = new Size(cheats.Count > RowsPerColumn ? 900 : 460, footY + 40);

        for (int i = 0; i + 1 < args.Length; i++)
            if (args[i] == "--on")
                foreach (string s in args[i + 1].Split(','))
                {
                    int n;
                    if (int.TryParse(s, out n) && n >= 1 && n <= cheats.Count) SetOn(n - 1, true, false);
                }

        Thread t = new Thread(Worker) { IsBackground = true };
        t.Start();
        Thread at = new Thread(AimLoop) { IsBackground = true };
        at.Start();
    }

    const float AimMaxDist = 4000f;   // 40 m

    // While the aimbot is on and right mouse is held with a gun, keeps the OS cursor on the nearest live hostile.
    void AimLoop()
    {
        Game.Target target = new Game.Target();
        while (running)
        {
            Game g = game;
            long ch = lastChar;
            IntPtr hwnd = gameHwnd;
            if (accCheat.On && g != null && ch != 0)
                try { ApplyAccuracy(g, ch); } catch { }
            if (flyCheat.On && g != null && ch != 0)
                try { ApplyFly(g, ch, hwnd); } catch { }
            bool rmb = (Native.GetAsyncKeyState(0x02) & 0x8000) != 0;
            if (!aimCheat.On || g == null || ch == 0 || !rmb || hwnd == IntPtr.Zero || Native.GetForegroundWindow() != hwnd)
            {
                target.Actor = 0;
                Thread.Sleep(aimCheat.On || accCheat.On || flyCheat.On ? 5 : 50);
                continue;
            }
            try
            {
                long w = g.Weapon(ch);
                float[] me = g.Loc(ch);
                Native.RECT rc;
                Native.GetClientRect(hwnd, out rc);
                int cw = rc.Right, chh = rc.Bottom;
                if (w == 0 || g.M.I32(w + g.wAmmoMax) <= 0 || me == null || cw <= 0) { target.Actor = 0; Thread.Sleep(20); continue; }

                float sx = 0, sy = 0;
                if (target.Actor != 0 && !AimPoint(g, target, me, cw, chh, out sx, out sy)) target.Actor = 0;
                if (target.Actor == 0)
                {
                    float best = float.MaxValue;
                    foreach (Game.Target t in g.Targets)
                    {
                        float x, y;
                        float[] p = g.Loc(t.Actor);
                        if (p == null) continue;
                        float d = Dist(p, me);
                        if (d < best && AimPoint(g, t, me, cw, chh, out x, out y)) { best = d; target = t; sx = x; sy = y; }
                    }
                }
                if (target.Actor != 0)
                {
                    Native.POINT pt = new Native.POINT { X = (int)sx, Y = (int)sy };
                    Native.ClientToScreen(hwnd, ref pt);
                    Native.SetCursorPos(pt.X, pt.Y);
                }
            }
            catch { target.Actor = 0; }
            Thread.Sleep(5);
        }
    }

    void ApplyFly(Game g, long ch, IntPtr hwnd)
    {
        long mv = g.M.U64(ch + g.chMove);
        if (mv == 0 || !flyCheat.On) return;
        if (g.M.Read(mv + g.mvMode, 1)[0] != Game.MOVE_Flying) g.M.Write(mv + g.mvMode, new[] { Game.MOVE_Flying });
        // Horizontal fly speed follows the (possibly speed-hacked) walk speed; brake hard so hovering is stable.
        float fly = Math.Max(g.M.F32(mv + g.mvWalk) * 1.5f, 600f);
        if (Math.Abs(g.M.F32(mv + g.mvMaxFly) - fly) > 1f) g.M.WF32(mv + g.mvMaxFly, fly);
        if (g.M.F32(mv + g.mvBrakeFly) < 4000f) g.M.WF32(mv + g.mvBrakeFly, 4000f);
        bool focused = hwnd != IntPtr.Zero && Native.GetForegroundWindow() == hwnd;
        bool up = focused && (Native.GetAsyncKeyState(0x20) & 0x8000) != 0;   // Space
        bool down = focused && (Native.GetAsyncKeyState(0xA2) & 0x8000) != 0; // Left Ctrl
        g.M.WF32(mv + g.mvVelocity + 8, up ? FlyVerticalSpeed : down ? -FlyVerticalSpeed : 0f);
    }

    void ApplyAccuracy(Game g, long ch)
    {
        if (g.M.F32(ch + g.chSpread) > 0f) g.M.WF32(ch + g.chSpread, 0f); // crosshair bloom (visual)
        long w = g.Weapon(ch);
        if (w == 0) return;
        lock (spreadOrig)
        {
            if (!accCheat.On) return; // switched off (and restored) meanwhile
            if (!spreadOrig.ContainsKey(w))
                spreadOrig[w] = new[] { g.M.F32(w + g.wSpreadBase), g.M.F32(w + g.wSpreadMult) };
            if (g.M.F32(w + g.wSpreadBase) != 0f) g.M.WF32(w + g.wSpreadBase, 0f);
            if (g.M.F32(w + g.wSpreadMult) != 0f) g.M.WF32(w + g.wSpreadMult, 0f);
        }
        long barrel = g.M.U64(w + g.wBarrel);
        if (barrel != 0 && g.M.F32(barrel + g.brSpread) != 0f) g.M.WF32(barrel + g.brSpread, 0f);
    }

    static float Dist(float[] a, float[] b)
    {
        float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return (float)Math.Sqrt(dx * dx + dy * dy + dz * dz);
    }

    static bool AimPoint(Game g, Game.Target t, float[] me, int w, int h, out float sx, out float sy)
    {
        sx = sy = 0;
        if (!g.IsHostileAlive(t)) return false;
        float[] p = g.Loc(t.Actor);
        if (p == null || Dist(p, me) > AimMaxDist) return false;
        // Real head bone (handles crawling / hunched poses); fixed height above the capsule only as fallback.
        float[] head = g.AimBoneWorld(t);
        if (head != null && Dist(head, p) < 300f) p = head;
        else p[2] += Game.AimHeight(t.Kind);
        return g.WorldToScreen(p, w, h, out sx, out sy);
    }

    void AddMultiplier(Cheat c, decimal min, decimal max, decimal value, Action<float> set, int decimals = 1, decimal step = 0.5m)
    {
        NumericUpDown n = new NumericUpDown
        {
            Minimum = min, Maximum = max, DecimalPlaces = decimals, Increment = step, Value = value,
            Location = new Point(205, 5), Size = new Size(70, 24),
            BackColor = Bg, ForeColor = Accent, BorderStyle = BorderStyle.FixedSingle, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold)
        };
        n.ValueChanged += delegate { set((float)n.Value); };
        c.State.Parent.Controls.Add(n);
        c.Setting = n;
    }

    static void Fill(Game g, long a, int off, float max)
    {
        if (a == 0 || max <= 0) return;
        if (g.M.F32(a + off) < max) g.M.WF32(a + off, max);
    }

    const int RowsPerColumn = 15; // numpad cheats on the left, Ctrl+numpad cheats on the right

    Cheat Add(string key, int vk, string name, Action<Game, long> tick, Action<Game, long> off, int mods = 0)
    {
        int col = cheats.Count / RowsPerColumn, y = 112 + (cheats.Count % RowsPerColumn) * 39;
        Panel row = new Panel { BackColor = Panel2, Location = new Point(20 + col * 440, y), Size = new Size(420, 34), Cursor = Cursors.Hand };
        Label k = new Label { Text = key, ForeColor = Accent, Font = new Font("Consolas", 10f, FontStyle.Bold), Location = new Point(10, 8), AutoSize = true };
        Label n = new Label { Text = name, Location = new Point(80, 7), AutoSize = true };
        Label s = new Label { Text = "OFF", ForeColor = OffC, Font = new Font("Segoe UI", 9.5f, FontStyle.Bold), Location = new Point(370, 8), AutoSize = true };
        row.Controls.Add(k); row.Controls.Add(n); row.Controls.Add(s);
        Controls.Add(row);
        Cheat c = new Cheat { Key = key, Vk = vk, Mods = mods, Name = name, Tick = tick, Off = off, State = s };
        int idx = cheats.Count;
        EventHandler click = delegate { Toggle(idx); };
        row.Click += click; k.Click += click; n.Click += click; s.Click += click;
        cheats.Add(c);
        return c;
    }

    protected override void OnHandleCreated(EventArgs e)
    {
        base.OnHandleCreated(e);
        for (int i = 0; i < cheats.Count; i++) Native.RegisterHotKey(Handle, i + 1, 0x4000 /*NOREPEAT*/ | cheats[i].Mods, cheats[i].Vk);
    }

    protected override void WndProc(ref Message m)
    {
        if (m.Msg == 0x0312) Toggle(m.WParam.ToInt32() - 1);
        base.WndProc(ref m);
    }

    void Toggle(int i)
    {
        if (i < 0 || i >= cheats.Count) return;
        if (cheats[i].Action != null) { RunAction(cheats[i]); return; }
        SetOn(i, !cheats[i].On, true);
    }

    // One-shot rows (e.g. teleport): run once on the UI thread and flash the result.
    void RunAction(Cheat c)
    {
        string result = "FAIL";
        try
        {
            Game g = game;
            long ch = lastChar;
            if (g != null && ch != 0 && c.Action(g, ch)) result = "DONE";
        }
        catch { }
        c.State.Text = result;
        c.State.ForeColor = result == "DONE" ? OnC : Color.IndianRed;
        (result == "DONE" ? SystemSounds.Asterisk : SystemSounds.Hand).Play();
        System.Windows.Forms.Timer t = new System.Windows.Forms.Timer { Interval = 1200 };
        t.Tick += delegate { c.State.Text = "USE"; c.State.ForeColor = OffC; t.Dispose(); };
        t.Start();
    }

    void SetOn(int i, bool on, bool sound)
    {
        Cheat c = cheats[i];
        // Fly and High Jump fight over the same movement component: fly wins, jump is locked out while flying.
        if (on && c == jumpCheat && flyCheat != null && flyCheat.On)
        {
            if (sound) SystemSounds.Hand.Play();
            return;
        }
        if (on && c == flyCheat && jumpCheat.On) SetOn(cheats.IndexOf(jumpCheat), false, false);
        if (c == flyCheat && jumpCheat != null)
        {
            jumpCheat.State.Parent.Enabled = !on;
            jumpCheat.State.Text = on ? "LOCK" : (jumpCheat.On ? "ON" : "OFF");
        }
        lock (cheats)
        {
            c.On = on;
            if (!on && c.Off != null && game != null)
            {
                try { long ch = game.Character(); if (ch != 0) c.Off(game, ch); } catch { }
            }
        }
        if (c.Setting != null) c.Setting.Enabled = !on;
        c.State.Text = on ? "ON" : "OFF";
        c.State.ForeColor = on ? OnC : OffC;
        if (sound) (on ? SystemSounds.Asterisk : SystemSounds.Beep).Play();
    }

    // The game exited (quit, crash or killed): nothing left to restore, so just switch every row off and drop
    // the remembered originals so a fresh game session starts clean.
    void ResetAllCheats()
    {
        lock (cheats)
        {
            foreach (Cheat c in cheats) c.On = false;
            speedLast = speedBase = 0; jumpLast = jumpBase = 0; fallOrig = -1;
            softOrig = hardOrig = -1; bleedOrig = null; moveOrig = null;
            lock (spreadOrig) spreadOrig.Clear();
            itemSnap.Clear();
            noFallUntil = DateTime.MinValue; noFallActive = false;
            pendingSeason = -1;
        }
        try
        {
            BeginInvoke((Action)(() =>
            {
                foreach (Cheat c in cheats)
                {
                    if (c.Setting != null) c.Setting.Enabled = true;
                    c.State.Parent.Enabled = true;
                    c.State.Text = c.Action != null ? "USE" : "OFF";
                    c.State.ForeColor = OffC;
                }
                if (esp != null && esp.Visible) esp.Hide();
            }));
        }
        catch { }
    }

    void SetStatus(string s)
    {
        try { if (IsHandleCreated) BeginInvoke((Action)(() => status.Text = s)); } catch { }
    }

    void Worker()
    {
        while (running)
        {
            try
            {
                if (game == null || !game.M.Alive())
                {
                    if (game != null) { game.M.Close(); game = null; lastChar = 0; gameHwnd = IntPtr.Zero; ResetAllCheats(); SetStatus("Game closed — all cheats reset. Waiting for game..."); }
                    Game g = new Game();
                    if (g.Attach(SetStatus)) { game = g; SetStatus("Attached to game ✓"); }
                    else { Thread.Sleep(2000); continue; }
                }
                long ch = game.Character();
                lastChar = ch;
                int ps = pendingSeason;
                if (ps >= 0 && ch != 0) { pendingSeason = -1; game.ApplySeason(ps); }
                if (ch != 0 && DateTime.Now < noFallUntil) { game.M.Write(ch + game.chFallDmg, new byte[] { 0 }); noFallActive = true; }
                else if (ch != 0 && noFallActive && !jumpCheat.On) { game.M.Write(ch + game.chFallDmg, new byte[] { 1 }); noFallActive = false; }
                if (gameHwnd == IntPtr.Zero)
                    try { gameHwnd = Process.GetProcessById(game.M.Pid).MainWindowHandle; } catch { }
                if ((aimCheat.On || espCheat.On || invisCheat.On) && ch != 0 && (DateTime.Now - lastZombieScan).TotalMilliseconds > 500)
                {
                    game.RefreshTargets();
                    lastZombieScan = DateTime.Now;
                }
                SetStatus(ch != 0 ? "Active ✓  Player found" + (aimCheat.On ? "  •  targets: " + game.Targets.Length : "") : "Attached, waiting for player (loading/menu)...");
                if (ch != 0)
                    lock (cheats)
                        foreach (Cheat c in cheats)
                            if (c.On && c.Tick != null) c.Tick(game, ch);
            }
            catch (Exception ex) { SetStatus("Error: " + ex.Message); Thread.Sleep(1000); }
            Thread.Sleep(100);
        }
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        running = false;
        // Turn everything off under the same lock the worker ticks under, so no tick can re-apply after a restore.
        lock (cheats)
        {
            long ch = 0;
            try { if (game != null) ch = game.Character(); } catch { }
            for (int i = 0; i < cheats.Count; i++)
            {
                Native.UnregisterHotKey(Handle, i + 1);
                bool wasOn = cheats[i].On;
                cheats[i].On = false;
                if (wasOn && cheats[i].Off != null && ch != 0)
                    try { cheats[i].Off(game, ch); } catch { }
            }
            // A teleport/fly fall-damage grace window must not outlive the trainer.
            if (ch != 0 && (noFallActive || DateTime.Now < noFallUntil))
                try { game.M.Write(ch + game.chFallDmg, new byte[] { 1 }); } catch { }
        }
        base.OnFormClosing(e);
    }

    [STAThread]
    static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.Run(new TrainerForm(args));
    }
}
