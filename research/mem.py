"""External memory helpers + UE4.27 reflection reader for HumanitZ research."""
import ctypes, ctypes.wintypes as wt, struct, subprocess, re

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
PROCESS_ALL = 0x0010 | 0x0020 | 0x0008 | 0x0400

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_uint64), ("AllocationBase", ctypes.c_uint64),
                ("AllocationProtect", wt.DWORD), ("__a1", wt.DWORD), ("RegionSize", ctypes.c_uint64),
                ("State", wt.DWORD), ("Protect", wt.DWORD), ("Type", wt.DWORD), ("__a2", wt.DWORD)]

k32.VirtualQueryEx.argtypes = [wt.HANDLE, ctypes.c_uint64, ctypes.POINTER(MBI), ctypes.c_size_t]
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_uint64, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.WriteProcessMemory.argtypes = [wt.HANDLE, ctypes.c_uint64, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.OpenProcess.restype = wt.HANDLE

EXE = "HumanitZ-Win64-Shipping"

def find_pid():
    out = subprocess.check_output(["powershell", "-NoProfile", "-c", f"(Get-Process {EXE}).Id"], text=True)
    return int(out.strip())

def module_base(pid):
    out = subprocess.check_output(["powershell", "-NoProfile", "-c",
        f"$m=(Get-Process -Id {pid}).MainModule; \"$($m.BaseAddress.ToInt64()) $($m.ModuleMemorySize)\""], text=True)
    a, b = out.split()
    return int(a), int(b)

class Proc:
    def __init__(self):
        self.pid = find_pid()
        self.h = k32.OpenProcess(PROCESS_ALL, False, self.pid)
        self.base, self.size = module_base(self.pid)

    def read(self, addr, n):
        buf = ctypes.create_string_buffer(n)
        got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(self.h, addr, buf, n, ctypes.byref(got)):
            return None
        return buf.raw[:got.value]

    def write(self, addr, data):
        got = ctypes.c_size_t()
        return bool(k32.WriteProcessMemory(self.h, addr, data, len(data), ctypes.byref(got)))

    def u64(self, a):
        b = self.read(a, 8); return struct.unpack("<Q", b)[0] if b and len(b) == 8 else 0
    def u32(self, a):
        b = self.read(a, 4); return struct.unpack("<I", b)[0] if b and len(b) == 4 else 0
    def i32(self, a):
        b = self.read(a, 4); return struct.unpack("<i", b)[0] if b and len(b) == 4 else 0
    def f32(self, a):
        b = self.read(a, 4); return struct.unpack("<f", b)[0] if b and len(b) == 4 else None

    def regions(self, private_only=False):
        addr, mbi = 0, MBI()
        while addr < 0x7FFFFFFFFFFF:
            if not k32.VirtualQueryEx(self.h, addr, ctypes.byref(mbi), ctypes.sizeof(mbi)):
                break
            if mbi.State == 0x1000 and mbi.Protect & 0xEE and not mbi.Protect & 0x100:
                if not private_only or mbi.Type == 0x20000:
                    yield mbi.BaseAddress, mbi.RegionSize
            addr = mbi.BaseAddress + mbi.RegionSize

    def module_image(self):
        out = bytearray()
        step = 0x100000
        for off in range(0, self.size, step):
            n = min(step, self.size - off)
            b = self.read(self.base + off, n)
            out += b if b and len(b) == n else b"\0" * n
        return bytes(out)
