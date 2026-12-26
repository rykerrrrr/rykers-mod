"""hl2ws: run a command at below-normal priority inside a Windows job object with a per-process memory cap (RULES: 1 GB each).
run(cmd, log, mem_mb, env) -> (exit code, seconds, peak MB of the process). No window, no shell, no 'start'."""
import ctypes, ctypes.wintypes as W, subprocess, sys, threading, time, os

K = ctypes.WinDLL("kernel32")  # our own: what is said about the types here would otherwise count for every module that uses ctypes.windll.kernel32
IDLE, BELOW_NORMAL, NO_WINDOW = 0x40, 0x4000, 0x08000000
PRIORITY = IDLE if os.environ.get("AUTOPIPE_IDLE") == "1" else BELOW_NORMAL   # automount changes it: below normal for a map somebody waits for, idle for the rest
JOB_LIMIT_PROCESS_MEMORY, JOB_LIMIT_KILL_ON_CLOSE = 0x100, 0x2000
JOB_LIMIT_JOB_TIME, JOB_LIMIT_SILENT_BREAKAWAY = 0x4, 0x1000
TOO_LONG = 1460            # run()'s exit code when it had to be stopped (Windows' own number for "timed out")
CPU_S, WALL_S = 1800, 10800   # the slowest real step took 84 s of a processor; wall: idle priority beside the game is slow


class IO(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ("r", "w", "o", "rt", "wt", "ot")]


class BASIC(ctypes.Structure):
    _fields_ = [("PerProcessUserTimeLimit", ctypes.c_longlong), ("PerJobUserTimeLimit", ctypes.c_longlong),
                ("LimitFlags", W.DWORD), ("MinimumWorkingSetSize", ctypes.c_size_t), ("MaximumWorkingSetSize", ctypes.c_size_t),
                ("ActiveProcessLimit", W.DWORD), ("Affinity", ctypes.c_size_t), ("PriorityClass", W.DWORD),
                ("SchedulingClass", W.DWORD)]


class EXT(ctypes.Structure):
    _fields_ = [("Basic", BASIC), ("Io", IO), ("ProcessMemoryLimit", ctypes.c_size_t), ("JobMemoryLimit", ctypes.c_size_t),
                ("PeakProcessMemoryUsed", ctypes.c_size_t), ("PeakJobMemoryUsed", ctypes.c_size_t)]


K.CreateJobObjectW.restype = W.HANDLE
K.SetInformationJobObject.argtypes = [W.HANDLE, ctypes.c_int, ctypes.c_void_p, W.DWORD]
K.QueryInformationJobObject.argtypes = [W.HANDLE, ctypes.c_int, ctypes.c_void_p, W.DWORD, ctypes.c_void_p]
K.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
K.CloseHandle.argtypes = [W.HANDLE]


K.TerminateJobObject.argtypes = [W.HANDLE, W.UINT]
K.GetCurrentProcess.restype = W.HANDLE


MINE = threading.local()   # .threads: how many the steps started from this thread may use themselves (order.py)


def work(here):
    """Where a step's logs and in-between files go: below the mesh folder the game chose, so nothing is written among the mounter's own files."""
    out = os.environ.get("RYKERS_MAPS_OUT") or os.path.join(os.path.dirname(here), "mount", "out")
    return os.path.join(out, "cache", "work")


def cap_self(mem_mb):
    """A memory cap for this process itself. Not for what it starts (silent breakaway): run() gives each of those its own."""
    job = K.CreateJobObjectW(None, None)
    if not job:
        return False
    try:
        e = EXT()
        e.Basic.LimitFlags = JOB_LIMIT_PROCESS_MEMORY | JOB_LIMIT_SILENT_BREAKAWAY
        e.ProcessMemoryLimit = int(mem_mb) << 20
        return bool(K.SetInformationJobObject(job, 9, ctypes.byref(e), ctypes.sizeof(e)) and K.AssignProcessToJobObject(job, K.GetCurrentProcess()))
    finally:
        K.CloseHandle(job)


def run(cmd, log, mem_mb=1024, env=None, cwd=None, cpu_s=None, wall_s=None, owner=None):
    """cpu_s: seconds of processor time (all its threads and children together), wall_s: seconds on the clock; then it is stopped: TOO_LONG.
    owner.child is kept on the running process, so a watchdog (goldgames.py) or a cancel can stop it."""
    cpu_s, wall_s = cpu_s or CPU_S, wall_s or WALL_S
    job = K.CreateJobObjectW(None, None)
    if not job:
        raise OSError("CreateJobObjectW failed")
    p, q = None, EXT()
    try:
        e = EXT()
        e.Basic.LimitFlags = JOB_LIMIT_PROCESS_MEMORY | JOB_LIMIT_KILL_ON_CLOSE | JOB_LIMIT_JOB_TIME
        e.ProcessMemoryLimit = int(mem_mb) << 20
        e.Basic.PerJobUserTimeLimit = int(cpu_s * 10_000_000)   # Windows itself ends the whole job then
        if not K.SetInformationJobObject(job, 9, ctypes.byref(e), ctypes.sizeof(e)):
            raise OSError("SetInformationJobObject failed")
        t = time.perf_counter()
        n = str(getattr(MINE, "threads", None) or os.environ.get("AUTOPIPE_THREADS") or 1)
        full_env = dict(os.environ, AUTOPIPE_THREADS=n, OPENBLAS_NUM_THREADS=n, AUTOPIPE_IDLE="1" if PRIORITY == IDLE else "0", **(env or {}))   # numpy would take every core for itself
        with open(log, "w", encoding="utf-8", errors="replace") as f:
            p = subprocess.Popen([cmd[0], "-B", "-X", "utf8"] + list(cmd[1:]) if cmd[0] == sys.executable else cmd, stdout=f, stderr=subprocess.STDOUT, cwd=cwd, env=full_env,
                                 creationflags=PRIORITY | NO_WINDOW)
            if owner is not None:
                owner.child = p
            if not K.AssignProcessToJobObject(job, int(p._handle)):   # right after start; children it makes join the job too
                try:
                    p.kill()
                except OSError:
                    pass
                try:
                    p.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    pass
                raise OSError("AssignProcessToJobObject failed")
            try:
                rc = p.wait(wall_s)
            except subprocess.TimeoutExpired:
                K.TerminateJobObject(job, TOO_LONG); rc = TOO_LONG
                try:
                    p.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    try:
                        p.kill()
                    except OSError:
                        pass
                    try:
                        p.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        pass
            if rc in (TOO_LONG, 0xC0000044, 1816):   # "quota exceeded": what Windows gives a job whose processor time is up
                rc = TOO_LONG
                f.seek(0, 2); f.write("\nstopped: it took too long (at most %d s of processor time, %d s on the clock)\n" % (cpu_s, wall_s))
        K.QueryInformationJobObject(job, 9, ctypes.byref(q), ctypes.sizeof(q), None)
        return rc, round(time.perf_counter() - t, 1), round(q.PeakProcessMemoryUsed / 2 ** 20)
    finally:
        if p is not None and p.poll() is None:
            try:
                p.kill(); p.wait(timeout=2)
            except (OSError, subprocess.TimeoutExpired):
                pass
        K.CloseHandle(job)
