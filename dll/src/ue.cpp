#include "ue.h"
#include <cstring>
#include <unordered_set>

namespace ue
{
addr GNames = 0, GObjects = 0;
static std::unordered_map<int, std::string> g_names;

static bool Plausible(addr a, size_t n) { return a >= 0x10000 && a + n <= 0x7FFFFFFFFFFF && a + n > a; }

bool Read(addr a, void* out, size_t n)
{
    if (Plausible(a, n))
    {
        __try { memcpy(out, (const void*)a, n); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    memset(out, 0, n);
    return false;
}

bool Write(addr a, const void* in, size_t n)
{
    if (!Plausible(a, n)) return false;
    __try { memcpy((void*)a, in, n); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

std::string FName(int idx)
{
    auto it = g_names.find(idx);
    if (it != g_names.end()) return it->second;
    addr block = P(GNames + 0x10 + (size_t)(idx >> 16) * 8);
    if (!block) return "";
    addr e = block + (size_t)(idx & 0xFFFF) * 2;
    uint16_t hdr = R<uint16_t>(e);
    int len = hdr >> 6;
    std::string s;
    if (len > 0 && len < 1024)
    {
        if (hdr & 1)
        {
            std::wstring w(len, 0);
            Read(e + 2, w.data(), len * 2);
            for (wchar_t c : w) s.push_back(c < 128 ? (char)c : '?');
        }
        else
        {
            s.resize(len);
            Read(e + 2, s.data(), len);
        }
    }
    g_names[idx] = s;
    return s;
}

std::string FullName(addr fname)
{
    std::string b = FName(R<int>(fname));
    int num = R<int>(fname + 4);
    return num > 0 ? b + "_" + std::to_string(num - 1) : b;
}

bool Inherits(addr cls, addr base)
{
    for (int d = 0; cls && d < 64; d++, cls = Super(cls))
        if (cls == base) return true;
    return false;
}

// ---- Init: GNames / GObjects ----
static bool ValidGObjects(addr go)
{
    addr objs = P(go + 0x10);
    int mx = R<int>(go + 0x20), num = R<int>(go + 0x24), mxc = R<int>(go + 0x28), nc = R<int>(go + 0x2C);
    if (objs < 0x10000 || mx <= 0x10000 || mx > 0x2000000 || num <= 0 || num > mx) return false;
    if (nc != (num + 0xFFFF) / 0x10000 || mxc != (mx + 0xFFFF) / 0x10000) return false;
    addr obj0 = P(P(objs));
    return obj0 && ObjName(obj0) == "/Script/CoreUObject";
}

// Entry 0 of FNamePool block 0 is "None", directly followed by "ByteProperty".
static addr FindNameBlock0()
{
    MEMORY_BASIC_INFORMATION mbi;
    std::vector<uint8_t> buf;
    for (addr a = 0x10000; a < 0x7FFFFFFFFFFF && VirtualQuery((void*)a, &mbi, sizeof mbi); a = (addr)mbi.BaseAddress + mbi.RegionSize)
    {
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE || mbi.Protect != PAGE_READWRITE || mbi.RegionSize > 0x4000000) continue;
        buf.resize(mbi.RegionSize);
        if (!Read((addr)mbi.BaseAddress, buf.data(), buf.size())) continue;
        for (size_t i = 0; i + 24 < buf.size(); i += 8)
            if (buf[i] <= 0x3F && buf[i + 1] == 0x01 && memcmp(&buf[i + 2], "None", 4) == 0 && buf[i + 6] <= 0x3F &&
                buf[i + 7] == 0x03 && memcmp(&buf[i + 8], "ByteProperty", 12) == 0)
                return (addr)mbi.BaseAddress + i;
    }
    return 0;
}

bool Init()
{
    addr base = (addr)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    size_t size = nt->OptionalHeader.SizeOfImage;

    // Fast path: offsets found earlier for this build; validated before use.
    GNames = base + 0x4d28340;
    g_names.clear();
    if (FName(0) != "None") { GNames = 0; g_names.clear(); }
    GObjects = ValidGObjects(base + 0x4d64690) ? base + 0x4d64690 : 0;
    if (GNames && GObjects) return true;

    // Slow path (game updated): scan like the external trainer does.
    std::vector<uint8_t> img(size);
    for (size_t off = 0; off < size; off += 0x1000) Read(base + off, &img[off], min((size_t)0x1000, size - off));
    if (!GNames)
    {
        addr b0 = FindNameBlock0();
        if (!b0) return false;
        for (size_t i = 0; i + 8 <= size; i += 8)
            if (*(addr*)&img[i] == b0) { GNames = base + i - 0x10; break; }
        g_names.clear();
        if (!GNames) return false;
    }
    if (!GObjects)
        for (size_t off = 0; off + 0x38 < size; off += 8)
            if (ValidGObjects(base + off)) { GObjects = base + off; break; }
    return GObjects != 0;
}

std::unordered_map<std::string, addr> FindClasses(const std::vector<std::string>& names)
{
    std::unordered_set<std::string> want(names.begin(), names.end());
    std::unordered_map<std::string, addr> found;
    ForEachObject([&](addr o) {
        std::string n = ObjName(o);
        if (!want.count(n) || found.count(n)) return true;
        std::string cn = ObjName(Cls(o));
        if (cn == "Class" || cn == "BlueprintGeneratedClass" || cn == "WidgetBlueprintGeneratedClass") found[n] = o;
        return found.size() < want.size();
    });
    return found;
}

addr FindInstance(addr cls)
{
    addr r = 0;
    ForEachObject([&](addr o) {
        if (Cls(o) == cls && ObjName(o).rfind("Default__", 0) != 0) { r = o; return false; }
        return true;
    });
    return r;
}

std::vector<addr> FindInstances(addr cls)
{
    std::vector<addr> r;
    ForEachObject([&](addr o) {
        if (Cls(o) == cls && ObjName(o).rfind("Default__", 0) != 0) r.push_back(o);
        return true;
    });
    return r;
}

addr FindInstanceInheriting(addr baseCls, const char* prop)
{
    std::unordered_map<addr, bool> ok;
    addr r = 0;
    ForEachObject([&](addr o) {
        addr cls = Cls(o);
        auto it = ok.find(cls);
        bool good = it != ok.end() ? it->second : (ok[cls] = cls != baseCls && Inherits(cls, baseCls) && Field(cls, prop) != 0);
        if (good && ObjName(o).rfind("Default__", 0) != 0) { r = o; return false; }
        return true;
    });
    return r;
}

addr FindObject(const char* name, addr cls, const char* className)
{
    addr r = 0;
    ForEachObject([&](addr o) {
        if (ObjName(o) != name) return true;
        if (cls && Cls(o) != cls) return true;
        if (className && ObjName(Cls(o)) != className) return true;
        r = o;
        return false;
    });
    return r;
}

addr FindFunction(addr cls, const char* name)
{
    for (addr f = P(cls + 0x48); f; f = P(f + 0x28))   // UStruct::Children, UField::Next
        if (ObjName(f) == name) return f;
    return 0;
}

int FindName(const char* wanted)
{
    size_t wl = strlen(wanted);
    int curBlock = R<int>(GNames + 0x8), curCursor = R<int>(GNames + 0xC);
    std::vector<uint8_t> b;
    for (int blk = 0; blk <= curBlock; blk++)
    {
        int size = blk == curBlock ? curCursor : 0x20000;
        b.resize(size);
        if (!Read(P(GNames + 0x10 + (addr)blk * 8), b.data(), size)) continue;
        for (int off = 0; off + 2 <= size;)
        {
            int hdr = *(uint16_t*)&b[off], len = hdr >> 6;
            bool wide = hdr & 1;
            int bytes = len * (wide ? 2 : 1);
            if (len == 0 || off + 2 + bytes > size) break;
            if (!wide && (size_t)len == wl && memcmp(&b[off + 2], wanted, wl) == 0) return (blk << 16) | (off >> 1);
            off += (2 + bytes + 1) & ~1;
        }
    }
    return -1;
}

addr Field(addr cls, const char* prop)
{
    for (addr s = cls; s; s = Super(s))
        for (addr f = P(s + 0x50); f; f = P(f + 0x20))
            if (_stricmp(FullName(f + 0x28).c_str(), prop) == 0) return f;
    return 0;
}

int Off(addr cls, const char* prop)
{
    addr f = Field(cls, prop);
    return f ? R<int>(f + 0x4C) : -1;
}

int BoolOff(addr cls, const char* prop, uint8_t& mask)
{
    addr f = Field(cls, prop);
    if (!f) { mask = 0; return -1; }
    uint8_t b[4];
    Read(f + 0x78, b, 4);   // FieldSize, ByteOffset, ByteMask, FieldMask
    mask = b[3];
    return R<int>(f + 0x4C) + b[1];
}

std::vector<int> ObjectPropOffsets(addr cls)
{
    std::vector<int> r;
    for (addr s = cls; s; s = Super(s))
        for (addr f = P(s + 0x50); f; f = P(f + 0x20))
        {
            addr fc = P(f + 0x08);
            if (fc && FName(R<int>(fc)) == "ObjectProperty") r.push_back(R<int>(f + 0x4C));
        }
    return r;
}
}
