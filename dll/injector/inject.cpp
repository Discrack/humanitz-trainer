// HZInject: loads HZInternal.dll (next to this exe) into the running HumanitZ process, unloading a running copy first.
// The DLL is copied to a unique temp name first, so it can be rebuilt while an older copy is loaded.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>

static DWORD FindProcess(const wchar_t* name)
{
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{ sizeof e };
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, name) == 0) { pid = e.th32ProcessID; break; }
    CloseHandle(snap);
    return pid;
}

// Finds a loaded HZInternal copy; returns its base and the path of the file it was loaded from.
static BYTE* LoadedCopy(DWORD pid, std::wstring& path)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    MODULEENTRY32W m{ sizeof m };
    BYTE* base = nullptr;
    for (BOOL ok = Module32FirstW(snap, &m); ok; ok = Module32NextW(snap, &m))
        if (_wcsnicmp(m.szModule, L"HZInternal", 10) == 0) { base = m.modBaseAddr; path = m.szExePath; break; }
    CloseHandle(snap);
    return base;
}

// Asks the loaded copy to unload itself (it restores the game first, like pressing End) and waits for it to go.
static bool UnloadOld(HANDLE p, DWORD pid)
{
    std::wstring path;
    BYTE* remote = LoadedCopy(pid, path);
    if (!remote) return true;
    HMODULE local = LoadLibraryExW(path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    FARPROC fn = local ? GetProcAddress(local, "RequestUnload") : nullptr;
    if (!fn) { if (local) FreeLibrary(local); printf("Loaded copy is too old to unload itself: press End in game first.\n"); return false; }
    auto entry = (LPTHREAD_START_ROUTINE)(remote + ((BYTE*)fn - (BYTE*)local));
    FreeLibrary(local);
    HANDLE t = CreateRemoteThread(p, nullptr, 0, entry, nullptr, 0, nullptr);
    if (!t) return false;
    WaitForSingleObject(t, 5000);
    CloseHandle(t);
    printf("Unloading the running copy...\n");
    for (int i = 0; i < 100; i++)   // up to 10 s: it unloads on the next rendered frame
    {
        Sleep(100);
        if (!LoadedCopy(pid, path)) return true;
    }
    printf("Old copy did not unload (is the game minimised?)\n");
    return false;
}

static int Fail(const char* msg)
{
    printf("%s (error %lu)\n", msg, GetLastError());
    return 1;
}

int wmain()
{
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring src(self);
    src = src.substr(0, src.find_last_of(L'\\') + 1) + L"HZInternal.dll";
    if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) return Fail("HZInternal.dll not found next to HZInject.exe");

    DWORD pid = FindProcess(L"HumanitZ-Win64-Shipping.exe");
    if (!pid) return Fail("HumanitZ is not running");
    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!p) return Fail("OpenProcess failed");
    if (!UnloadOld(p, pid)) return 1;

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wchar_t dll[MAX_PATH];
    swprintf_s(dll, L"%sHZInternal_%llu.dll", tmp, GetTickCount64());
    if (!CopyFileW(src.c_str(), dll, FALSE)) return Fail("copy to temp failed");

    size_t bytes = (wcslen(dll) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem || !WriteProcessMemory(p, mem, dll, bytes, nullptr)) return Fail("write failed");
    auto loadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HANDLE t = CreateRemoteThread(p, nullptr, 0, loadLib, mem, 0, nullptr);
    if (!t) return Fail("CreateRemoteThread failed");
    WaitForSingleObject(t, 10000);
    DWORD code = 0;
    GetExitCodeThread(t, &code);
    VirtualFreeEx(p, mem, 0, MEM_RELEASE);
    CloseHandle(t);
    CloseHandle(p);
    if (!code) return Fail("LoadLibrary failed inside the game");
    printf("Injected. Press Insert in game to open the menu.\n");
    return 0;
}
