import os
import sys
import ctypes
from ctypes import wintypes
from core.logger import get_logger

logger = get_logger("startup")

MAX_PATH = 260


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [
        ("dwSize", wintypes.DWORD),
        ("cntUsage", wintypes.DWORD),
        ("th32ProcessID", wintypes.DWORD),
        ("th32DefaultHeapID", ctypes.POINTER(wintypes.ULONG)),
        ("th32ModuleID", wintypes.DWORD),
        ("cntThreads", wintypes.DWORD),
        ("th32ParentProcessID", wintypes.DWORD),
        ("pcPriClassBase", wintypes.LONG),
        ("dwFlags", wintypes.DWORD),
        ("szExeFile", wintypes.WCHAR * MAX_PATH),
    ]


def get_running_process_names() -> set[str]:
    """Take a single Windows process snapshot and return all lowercase executable names."""
    if sys.platform != "win32":
        return set()

    TH32CS_SNAPPROCESS = 0x00000002
    kernel32 = ctypes.windll.kernel32
    hProcessSnap = kernel32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if hProcessSnap in (-1, 0):
        return set()

    names: set[str] = set()
    try:
        pe32 = PROCESSENTRY32W()
        pe32.dwSize = ctypes.sizeof(PROCESSENTRY32W)
        if not kernel32.Process32FirstW(hProcessSnap, ctypes.byref(pe32)):
            return names
        while True:
            names.add(pe32.szExeFile.lower())
            if not kernel32.Process32NextW(hProcessSnap, ctypes.byref(pe32)):
                break
    finally:
        kernel32.CloseHandle(hProcessSnap)
    return names


def is_process_running(process_name: str) -> bool:
    """Check if a process is running by exact executable name (case-insensitive)."""
    if not process_name:
        return False
    target_name = os.path.basename(process_name).lower()
    return target_name in get_running_process_names()


def set_windows_startup(enabled: bool, silent: bool = False):
    """Register or unregister this program in HKEY_CURRENT_USER Run registry path."""
    if sys.platform != "win32":
        return
    import winreg

    key_path = r"Software\Microsoft\Windows\CurrentVersion\Run"
    app_name = "MercyKPS"

    exe_path = os.path.abspath(sys.executable)
    args = " --silent" if silent else ""
    if exe_path.lower().endswith(("python.exe", "pythonw.exe")):
        main_py = os.path.abspath(sys.argv[0])
        cmd = f'"{exe_path}" "{main_py}"{args}'
    else:
        cmd = f'"{exe_path}"{args}'

    try:
        key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path, 0, winreg.KEY_SET_VALUE)
        if enabled:
            winreg.SetValueEx(key, app_name, 0, winreg.REG_SZ, cmd)
        else:
            try:
                winreg.DeleteValue(key, app_name)
            except FileNotFoundError:
                pass
        winreg.CloseKey(key)
        logger.info("Updated Windows startup registry (enabled=%s, silent=%s)", enabled, silent)
    except Exception as e:
        logger.error("Failed to set startup registry: %s", e)
