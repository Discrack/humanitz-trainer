// In-process access to UE4.27 reflection data (FNamePool, FUObjectArray, UStruct/FProperty chains).
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace ue
{
using addr = uintptr_t;

// Memory access guarded by SEH: a stale pointer returns zeroes instead of crashing the game.
bool Read(addr a, void* out, size_t n);
bool Write(addr a, const void* in, size_t n);
template <class T> T R(addr a) { T v{}; Read(a, &v, sizeof(T)); return v; }
template <class T> bool W(addr a, T v) { return Write(a, &v, sizeof(T)); }
inline addr P(addr a) { return R<addr>(a); }

extern addr GNames, GObjects;

bool Init();                         // locate GNames / GObjects
std::string FName(int idx);
std::string FullName(addr fname);    // with number suffix ("Foo_5" is stored as "Foo" + Number 6)
inline addr Cls(addr o) { return P(o + 0x10); }
inline addr Outer(addr o) { return P(o + 0x20); }
inline std::string ObjName(addr o) { return FName(R<int>(o + 0x18)); }
inline addr Super(addr s) { return P(s + 0x40); }
bool Inherits(addr cls, addr base);

template <class F> void ForEachObject(F f)
{
    addr objs = P(GObjects + 0x10);
    int n = R<int>(GObjects + 0x24);
    for (int c = 0; c * 0x10000 < n; c++)
    {
        addr chunk = P(objs + c * 8);
        if (!chunk) continue;
        int cnt = min(0x10000, n - c * 0x10000);
        for (int i = 0; i < cnt; i++)
        {
            addr o = P(chunk + i * 0x18);
            if (o && !f(o)) return;
        }
    }
}

std::unordered_map<std::string, addr> FindClasses(const std::vector<std::string>& names);
addr FindInstance(addr cls);
std::vector<addr> FindInstances(addr cls);
addr FindInstanceInheriting(addr baseCls, const char* prop);   // first live object of a subclass declaring prop
addr FindFunction(addr cls, const char* name);                 // UFunction declared directly on cls
addr FindObject(const char* name, addr cls, const char* className = nullptr);   // by name, and class pointer or class name
int FindName(const char* name);                                // reverse FName lookup, -1 if absent
addr Field(addr cls, const char* prop);              // FProperty*, 0 if absent
int Off(addr cls, const char* prop);                 // -1 if absent
int BoolOff(addr cls, const char* prop, uint8_t& mask);
std::vector<int> ObjectPropOffsets(addr cls);
}
