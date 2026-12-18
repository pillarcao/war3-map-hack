#!/usr/bin/env python3
"""locate_offsets.py - external memory scanner for Warcraft III (Windows, CPython 3.8+).

No third-party packages. Run in an elevated (Administrator) x86 or x64 Python while
war3.exe is running. Example:
    python tools/locate_offsets.py modules
    python tools/locate_offsets.py scan --aob "8B 81 70 09 00 00"
    python tools/locate_offsets.py read --rva 0x3A1563 --len 16
    python tools/locate_offsets.py dump --rva 0x3A1563 --len 0x200 --out game_text.bin
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import os
import re
import sys

if os.name != "nt":
    sys.exit("This script uses the Windows process API. Run it on the Windows machine with war3.exe.")

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)
k32.OpenProcess.restype = wt.HANDLE
k32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.ReadProcessMemory.restype = wt.BOOL
k32.CloseHandle.argtypes = [wt.HANDLE]
k32.GetModuleFileNameExW.argtypes = [wt.HANDLE, wt.HMODULE, wt.LPWSTR, wt.DWORD]
k32.GetModuleFileNameExW.restype = wt.DWORD
k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.CreateToolhelp32Snapshot.argtypes = [wt.DWORD, wt.DWORD]
k32.Process32FirstW.restype = wt.BOOL
k32.Process32FirstW.argtypes = [wt.HANDLE, ctypes.c_void_p]
k32.Process32NextW.restype = wt.BOOL
k32.Process32NextW.argtypes = [wt.HANDLE, ctypes.c_void_p]
psapi.GetModuleInformation.restype = wt.BOOL
psapi.GetModuleInformation.argtypes = [wt.HANDLE, wt.HMODULE, ctypes.c_void_p, wt.DWORD]
psapi.EnumProcessModules.restype = wt.BOOL
psapi.EnumProcessModules.argtypes = [wt.HANDLE, ctypes.POINTER(wt.HMODULE), wt.DWORD, ctypes.POINTER(wt.DWORD)]

PROCESS_VM_READ = 0x0010
PROCESS_QUERY_INFORMATION = 0x0400
TH32CS_SNAPPROCESS = 0x00000002


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [
        ("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
        ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wt.DWORD),
        ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
        ("pcPriClassBase", ctypes.c_long), ("dwFlags", wt.DWORD),
        ("szExeFile", wt.WCHAR * 260),
    ]


class MODULEINFO(ctypes.Structure):
    _fields_ = [("lpBaseOfDll", ctypes.c_void_p), ("SizeOfImage", wt.DWORD), ("EntryPoint", ctypes.c_void_p)]


def find_pid(exe_name="war3.exe"):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if snap == wt.HANDLE(-1).value:
        raise OSError("CreateToolhelp32Snapshot failed: %d" % ctypes.get_last_error())
    pe = PROCESSENTRY32W()
    pe.dwSize = ctypes.sizeof(PROCESSENTRY32W)
    try:
        if k32.Process32FirstW(snap, ctypes.byref(pe)):
            while True:
                if pe.szExeFile.lower() == exe_name.lower():
                    return pe.th32ProcessID
                if not k32.Process32NextW(snap, ctypes.byref(pe)):
                    break
    finally:
        k32.CloseHandle(snap)
    raise LookupError("%s is not running" % exe_name)


def open_target(exe_name="war3.exe"):
    pid = find_pid(exe_name)
    h = k32.OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, False, pid)
    if not h:
        raise OSError("OpenProcess(%d) failed: %d (run elevated)" % (pid, ctypes.get_last_error()))
    return h, pid


def list_modules(h):
    arr = (wt.HMODULE * 2048)()
    needed = wt.DWORD(0)
    fn = getattr(psapi, "EnumProcessModulesEx", None)
    if fn:
        fn.argtypes = [wt.HANDLE, ctypes.POINTER(wt.HMODULE), wt.DWORD, ctypes.POINTER(wt.DWORD), wt.DWORD]
        ok = fn(h, arr, ctypes.sizeof(arr), ctypes.byref(needed), 0x03)  # LIST_MODULES_ALL
    else:
        ok = psapi.EnumProcessModules(h, arr, ctypes.sizeof(arr), ctypes.byref(needed))
    if not ok:
        raise OSError("EnumProcessModules failed: %d" % ctypes.get_last_error())
    n = min(needed.value // ctypes.sizeof(wt.HMODULE), len(arr))
    out = []
    buf = ctypes.create_unicode_buffer(32768)
    for i in range(n):
        if k32.GetModuleFileNameExW(h, arr[i], buf, len(buf)):
            base = ctypes.c_void_p()
            mi = MODULEINFO()
            if psapi.GetModuleInformation(h, arr[i], ctypes.byref(mi), ctypes.sizeof(mi)):
                out.append((os.path.basename(buf.value), int(mi.lpBaseOfDll or 0), int(mi.SizeOfImage), buf.value))
    return out


def read_mem(h, addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t(0)
    if not k32.ReadProcessMemory(h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)):
        raise OSError("ReadProcessMemory(0x%X, 0x%X) failed: %d" % (addr, n, ctypes.get_last_error()))
    return buf.raw[:got.value]


def scan(h, base, size, pattern, chunk=0x100000):
    hits = []
    overlap = len(pattern) - 1
    off = 0
    while off < size:
        want = min(chunk + overlap, size - off)
        try:
            data = read_mem(h, base + off, want)
        except OSError:
            off += chunk
            continue
        start = 0
        while True:
            i = data.find(pattern, start)
            if i < 0:
                break
            rva = off + i
            if not hits or hits[-1] != rva:
                hits.append(rva)
            start = i + 1
        off += chunk
    return hits


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["modules", "scan", "read", "dump"])
    ap.add_argument("--process", default="war3.exe")
    ap.add_argument("--module", default="Game.dll")
    ap.add_argument("--aob", help='hex bytes, e.g. "8B 81 70 09 00 00"')
    ap.add_argument("--rva", type=lambda s: int(s, 0), default=0)
    ap.add_argument("--len", dest="length", type=lambda s: int(s, 0), default=16)
    ap.add_argument("--out", default="dump.bin")
    args = ap.parse_args()

    h, pid = open_target(args.process)
    try:
        mods = list_modules(h)
        if args.cmd == "modules":
            print("pid", pid)
            for name, base, size, path in mods:
                print("%-20s base=0x%08X size=0x%X %s" % (name, base, size, path))
            return
        target = next((m for m in mods if m[0].lower() == args.module.lower()), None)
        if not target:
            raise LookupError("%s not loaded in pid %d" % (args.module, pid))
        name, base, size, path = target
        print("target pid=%d module=%s base=0x%08X size=0x%X" % (pid, name, base, size))
        if args.cmd == "scan":
            if not args.aob:
                raise SystemExit("--aob is required")
            pat = bytes(int(x, 16) for x in re.findall(r"[0-9A-Fa-f]{2}", args.aob))
            if not pat:
                raise SystemExit("empty AOB")
            hits = scan(h, base, size, pat)
            print("pattern %s  hits=%d" % (pat.hex(), len(hits)))
            for rva in hits:
                print("  RVA=0x%X  VA=0x%08X" % (rva, base + rva))
        elif args.cmd == "read":
            data = read_mem(h, base + args.rva, args.length)
            print(data.hex(" "))
        elif args.cmd == "dump":
            data = read_mem(h, base + args.rva, args.length)
            with open(args.out, "wb") as f:
                f.write(data)
            print("wrote %d bytes to %s" % (len(data), args.out))
    finally:
        k32.CloseHandle(h)


if __name__ == "__main__":
    main()
