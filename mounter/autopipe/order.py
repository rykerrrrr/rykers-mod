"""order.py: what each step of one map needs of the others, and running them: steps that don't need each other run at the same time.
A step here is a process of its own (jobrun.run), so a crash in one ends that one; the main thread only starts them, notes what they say and looks for
a cancel. How many at once: never more than a quarter of this PC's threads together, four at the most, and a second one only while memory is free."""
import ctypes, os, queue, threading, time

# step -> the steps whose files it reads. sky, ropes and convert read the game's map only.
NEEDS = {
    "convert": (), "sky": (), "ropes": (),
    "finish": ("convert",),                       # <map>.glb, props.json, the walk test
    "place": ("finish",),                         # the walked floors, _full.glb's box
    "build": ("place",),                          # the height the map stands at (its water)
    "fix": ("build",),                            # _build's world, convert's props and effects -> _full_v2.glb
    "ground": ("fix",),                           # writes ws_place.json again, which fix reads
    "preview": ("fix",),                          # draws _full_v2.glb
    "info": ("fix", "ground"),                    # the place, the start; the picture only by its name
    "ropemerge": ("fix", "ropes"),
    "skymerge": ("info", "ropemerge", "sky"),     # the map's line before the sky
    "parts": ("skymerge",),                       # -> _full_v3.glb
    "cutouts": ("parts",),                        # changes _full_v3.glb in place: nobody else has it open then
    "look": ("cutouts",), "grass": ("look",),     # -> _full_v4.glb, _full_v5.glb
    "lights": ("cutouts",),                       # the map's lamps; only the name of the glb
    "sounds": ("convert",),                       # sounds and weather: the game's files only
    "people": ("convert",),                       # who stands on the map and their models: the game's files only
    "living": ("lights", "cutouts"),              # which parts are drawn (_full_v3.glb), the lamps' lines, water.json
    "floor": ("living", "info"),                  # the parts' numbers
    "nav": ("floor",), "steps": ("floor", "sounds"),   # steps writes in the same sounds folder as sounds
    "chunks": ("floor", "grass"), "check": ("chunks",),   # the finished glb
}
WIDE = {"convert": 4, "look": 4, "build": 2}      # these have threads of their own (hl2mount.vtf.pool): at most so many
MB = {"look": 1500, "convert": 700, "finish": 700, "fix": 500, "check": 400}   # what a step takes at most, for the free memory rule; the others 400
MB_BIG = {"look": 3000, "convert": 2300, "fix": 700, "steps": 700, "finish": 700, "check": 600}   # Black Mesa: measured on bm_c4a1a1
KEEP_MB = 3000                                    # stays free for the game when a second step is started
MOST = 4


def quarter():
    return max(1, min(6, (os.cpu_count() or 4) // 4))


def free_mb():
    class M(ctypes.Structure):
        _fields_ = [("n", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(x, ctypes.c_ulonglong) for x in "abcdefg"]
    m = M(); m.n = ctypes.sizeof(m)
    return m.b / 1048576 if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)) else 0


class Halted(Exception):
    """This step's program was ended because another one failed, or the map was taken back."""


def run(steps, do, began, ended, look, halt, threads=None, free=free_mb, mb=MB):
    """steps: in the old order (the order of who goes first). In threads: do(step, threads it may use). In the caller's thread: began(step, running),
    ended(step, its result) and look() (once a second; raises when the map is taken back). halt(): end every program that runs. Raises what do() raised
    first; never returns while one is still running."""
    left, done, busy, said = list(steps), set(), {}, queue.Queue()
    most = threads or quarter()

    def work(k, n):
        try:
            said.put((k, do(k, n), None))
        except BaseException as e:
            said.put((k, None, e))

    def end(k, got, e):
        busy.pop(k)
        if e:
            look()   # taken back: that is said, not what came of it
            raise e
        done.add(k); ended(k, got)
    try:
        while left or busy:
            for k in list(left):
                spare = most - sum(busy.values())
                if spare < 1 or len(busy) >= MOST:
                    break
                if not all(x in done or x not in steps for x in NEEDS[k]):
                    continue
                if busy and free() < mb.get(k, 400) + KEEP_MB:
                    break
                left.remove(k); busy[k] = min(WIDE.get(k, 1), spare)
                try:
                    began(k, list(busy))
                except BaseException:
                    busy.pop(k, None)   # no thread was started: don't wait for a result that never comes
                    raise
                threading.Thread(target=work, args=(k, busy[k]), daemon=True).start()
            try:
                end(*said.get(timeout=1.0))
            except queue.Empty:
                pass
            look()
    except BaseException:
        t = time.time()
        while busy:
            halt()
            try:
                busy.pop(said.get(timeout=.5)[0])
            except queue.Empty:
                if time.time() - t > 60:
                    break
        raise
