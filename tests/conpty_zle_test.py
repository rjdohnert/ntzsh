import ctypes
import ctypes.wintypes as wt
import sys
import threading
import time

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x00020016
EXTENDED_STARTUPINFO_PRESENT = 0x00080000
STARTF_USESTDHANDLES = 0x00000100
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
WAIT_OBJECT_0 = 0x00000000


class COORD(ctypes.Structure):
    _fields_ = [("X", wt.SHORT), ("Y", wt.SHORT)]


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [
        ("cb", wt.DWORD),
        ("lpReserved", wt.LPWSTR),
        ("lpDesktop", wt.LPWSTR),
        ("lpTitle", wt.LPWSTR),
        ("dwX", wt.DWORD),
        ("dwY", wt.DWORD),
        ("dwXSize", wt.DWORD),
        ("dwYSize", wt.DWORD),
        ("dwXCountChars", wt.DWORD),
        ("dwYCountChars", wt.DWORD),
        ("dwFillAttribute", wt.DWORD),
        ("dwFlags", wt.DWORD),
        ("wShowWindow", wt.WORD),
        ("cbReserved2", wt.WORD),
        ("lpReserved2", ctypes.POINTER(wt.BYTE)),
        ("hStdInput", wt.HANDLE),
        ("hStdOutput", wt.HANDLE),
        ("hStdError", wt.HANDLE),
    ]


class STARTUPINFOEXW(ctypes.Structure):
    _fields_ = [
        ("StartupInfo", STARTUPINFOW),
        ("lpAttributeList", ctypes.c_void_p),
    ]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [
        ("hProcess", wt.HANDLE),
        ("hThread", wt.HANDLE),
        ("dwProcessId", wt.DWORD),
        ("dwThreadId", wt.DWORD),
    ]


kernel32.CreatePipe.argtypes = [
    ctypes.POINTER(wt.HANDLE),
    ctypes.POINTER(wt.HANDLE),
    ctypes.c_void_p,
    wt.DWORD,
]
kernel32.CreatePipe.restype = wt.BOOL

kernel32.CreatePseudoConsole.argtypes = [
    COORD,
    wt.HANDLE,
    wt.HANDLE,
    wt.DWORD,
    ctypes.POINTER(ctypes.c_void_p),
]
kernel32.CreatePseudoConsole.restype = ctypes.c_long

kernel32.ResizePseudoConsole.argtypes = [ctypes.c_void_p, COORD]
kernel32.ResizePseudoConsole.restype = ctypes.c_long

kernel32.ClosePseudoConsole.argtypes = [ctypes.c_void_p]
kernel32.ClosePseudoConsole.restype = None

kernel32.InitializeProcThreadAttributeList.argtypes = [
    ctypes.c_void_p,
    wt.DWORD,
    wt.DWORD,
    ctypes.POINTER(ctypes.c_size_t),
]
kernel32.InitializeProcThreadAttributeList.restype = wt.BOOL

kernel32.UpdateProcThreadAttribute.argtypes = [
    ctypes.c_void_p,
    wt.DWORD,
    ctypes.c_size_t,
    ctypes.c_void_p,
    ctypes.c_size_t,
    ctypes.c_void_p,
    ctypes.c_void_p,
]
kernel32.UpdateProcThreadAttribute.restype = wt.BOOL

kernel32.DeleteProcThreadAttributeList.argtypes = [ctypes.c_void_p]
kernel32.DeleteProcThreadAttributeList.restype = None

kernel32.CreateProcessW.argtypes = [
    wt.LPCWSTR,
    wt.LPWSTR,
    ctypes.c_void_p,
    ctypes.c_void_p,
    wt.BOOL,
    wt.DWORD,
    ctypes.c_void_p,
    wt.LPCWSTR,
    ctypes.POINTER(STARTUPINFOEXW),
    ctypes.POINTER(PROCESS_INFORMATION),
]
kernel32.CreateProcessW.restype = wt.BOOL

kernel32.ReadFile.argtypes = [
    wt.HANDLE,
    ctypes.c_void_p,
    wt.DWORD,
    ctypes.POINTER(wt.DWORD),
    ctypes.c_void_p,
]
kernel32.ReadFile.restype = wt.BOOL

kernel32.WriteFile.argtypes = [
    wt.HANDLE,
    ctypes.c_void_p,
    wt.DWORD,
    ctypes.POINTER(wt.DWORD),
    ctypes.c_void_p,
]
kernel32.WriteFile.restype = wt.BOOL


class ConPtySession:
    def __init__(self, exe_path, cols=80, rows=25):
        self.in_read = wt.HANDLE()
        self.in_write = wt.HANDLE()
        self.out_read = wt.HANDLE()
        self.out_write = wt.HANDLE()
        self.hpcon = ctypes.c_void_p()
        self.attr_list = None
        self.pi = PROCESS_INFORMATION()
        self.output_chunks = []
        self.lock = threading.Lock()
        self.stop_event = threading.Event()

        if not kernel32.CreatePipe(ctypes.byref(self.in_read), ctypes.byref(self.in_write), None, 0):
            raise OSError("CreatePipe(in) failed")
        if not kernel32.CreatePipe(ctypes.byref(self.out_read), ctypes.byref(self.out_write), None, 0):
            raise OSError("CreatePipe(out) failed")

        hr = kernel32.CreatePseudoConsole(
            COORD(cols, rows), self.in_read, self.out_write, 0, ctypes.byref(self.hpcon)
        )
        if hr != 0:
            raise OSError(f"CreatePseudoConsole failed: 0x{hr & 0xFFFFFFFF:08x}")

        # Close child-side pipe ends after CreatePseudoConsole duplicates them
        kernel32.CloseHandle(self.in_read)
        kernel32.CloseHandle(self.out_write)
        self.in_read = None
        self.out_write = None

        attr_size = ctypes.c_size_t(0)
        kernel32.InitializeProcThreadAttributeList(None, 1, 0, ctypes.byref(attr_size))
        self.attr_list = ctypes.create_string_buffer(attr_size.value)
        if not kernel32.InitializeProcThreadAttributeList(self.attr_list, 1, 0, ctypes.byref(attr_size)):
            raise OSError("InitializeProcThreadAttributeList failed")

        if not kernel32.UpdateProcThreadAttribute(
            self.attr_list,
            0,
            PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            self.hpcon,
            ctypes.sizeof(ctypes.c_void_p),
            None,
            None,
        ):
            raise OSError("UpdateProcThreadAttribute failed")

        si = STARTUPINFOEXW()
        si.StartupInfo.cb = ctypes.sizeof(STARTUPINFOEXW)
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES
        si.lpAttributeList = ctypes.cast(self.attr_list, ctypes.c_void_p)

        cmd = ctypes.create_unicode_buffer(f'"{exe_path}"')
        if not kernel32.CreateProcessW(
            None,
            cmd,
            None,
            None,
            False,
            EXTENDED_STARTUPINFO_PRESENT,
            None,
            None,
            ctypes.byref(si),
            ctypes.byref(self.pi),
        ):
            raise OSError(f"CreateProcessW failed: {ctypes.get_last_error()}")

        self.reader = threading.Thread(target=self._read_loop, daemon=True)
        self.reader.start()

    def _read_loop(self):
        buf = ctypes.create_string_buffer(4096)
        nread = wt.DWORD(0)
        while not self.stop_event.is_set():
            ok = kernel32.ReadFile(self.out_read, buf, len(buf), ctypes.byref(nread), None)
            if not ok or nread.value == 0:
                break
            with self.lock:
                self.output_chunks.append(buf.raw[: nread.value].decode("utf-8", errors="replace"))

    def read_all(self):
        with self.lock:
            return "".join(self.output_chunks)

    def clear_output(self):
        with self.lock:
            self.output_chunks.clear()

    def send(self, text):
        data = text.encode("utf-8")
        written = wt.DWORD(0)
        if not kernel32.WriteFile(self.in_write, data, len(data), ctypes.byref(written), None):
            raise OSError("WriteFile failed")

    def wait_for(self, needle, timeout=5.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            cur = self.read_all()
            if needle in cur:
                return cur
            time.sleep(0.03)
        raise TimeoutError(f"Timed out waiting for {needle!r}; got tail: {self.read_all()[-400:]!r}")

    def resize(self, cols, rows):
        hr = kernel32.ResizePseudoConsole(self.hpcon, COORD(cols, rows))
        if hr != 0:
            raise OSError(f"ResizePseudoConsole failed: 0x{hr & 0xFFFFFFFF:08x}")

    def close(self, timeout=3.0):
        self.stop_event.set()
        if self.pi.hProcess:
            res = kernel32.WaitForSingleObject(self.pi.hProcess, int(timeout * 1000))
            if res != WAIT_OBJECT_0:
                kernel32.TerminateProcess(self.pi.hProcess, 1)
                kernel32.WaitForSingleObject(self.pi.hProcess, 1000)
            kernel32.CloseHandle(self.pi.hProcess)
            kernel32.CloseHandle(self.pi.hThread)
        if self.hpcon:
            kernel32.ClosePseudoConsole(self.hpcon)
        if self.attr_list is not None:
            kernel32.DeleteProcThreadAttributeList(self.attr_list)
        if self.in_write:
            kernel32.CloseHandle(self.in_write)
        if self.out_read:
            kernel32.CloseHandle(self.out_read)


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else r".\bin\zsh.exe"
    pty = ConPtySession(exe, cols=80, rows=25)
    try:
        # 1. Wait for interactive prompt
        pty.wait_for("%", timeout=6.0)

        # 2. Basic prompt command execution
        pty.clear_output()
        pty.send("echo CONPTY_OK\r")
        pty.wait_for("CONPTY_OK", timeout=5.0)

        # 2b. Autosuggest ghost text disappears when deleting command with Backspace
        pty.clear_output()
        pty.send("ec")
        pty.wait_for("CONPTY_OK", timeout=5.0)
        pty.send("\x08")
        time.sleep(0.1)
        pty.clear_output()
        pty.send("\x08")
        bs_out = pty.wait_for("\x1b[?25h", timeout=5.0)
        assert "CONPTY_OK" not in bs_out, f"Ghost text persisted after deleting command: {bs_out!r}"

        # 3. Tab completion menu + cycling + clean cancel
        pty.clear_output()
        pty.send("cd \t")
        menu_out = pty.wait_for("--", timeout=5.0)
        assert "\x1b[?25l" in menu_out or "--" in menu_out, "Expected menu output"
        pty.send("\t")
        time.sleep(0.1)
        pty.send("\x1b")  # Esc cancels menu cleanly
        time.sleep(0.15)
        pty.send("\x15")  # Ctrl+U clears line
        pty.clear_output()
        pty.send("echo MENU_CLEAN\r")
        pty.wait_for("MENU_CLEAN", timeout=5.0)

        # 4. Resize ConPTY and verify prompt/execution remains healthy
        pty.resize(100, 30)
        pty.clear_output()
        pty.send("echo RESIZE_OK\r")
        pty.wait_for("RESIZE_OK", timeout=5.0)

        # 5. Clean exit
        pty.send("exit\r")
        res = kernel32.WaitForSingleObject(pty.pi.hProcess, 3000)
        if res != WAIT_OBJECT_0:
            raise AssertionError("zsh.exe did not exit cleanly on exit command")
        code = wt.DWORD(1)
        kernel32.GetExitCodeProcess(pty.pi.hProcess, ctypes.byref(code))
        if code.value != 0:
            raise AssertionError(f"Expected exit code 0, got {code.value}")
        print("conpty zle test: 4 interactive UI scenarios passed")
    finally:
        pty.close()


if __name__ == "__main__":
    main()
