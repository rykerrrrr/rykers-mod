"""hl2ws: the draft "Workshop" chapter for maps.txt, and a check that the Maps tab would take it. Does NOT change maps.txt.
  python -I maps_draft.py <id>/<map> ...      (in menu order; each needs out\\workshop\\220\\<id>\\<map>\\<map>.ws.json)
Writes the mounter's hl2ws\\maps_workshop_draft.txt (the lines to append). Then reads the real out\\hl2\\maps.txt (read only) + the draft
in memory with a line-by-line port of maps.h read() (the mounter's mapstab\\sandbox\\maps.h) and prints what the tab would do."""
import sys, os, json, struct, math
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(os.path.dirname(HERE), "mount", "out"))
LO, HI = (-1324.9, 7147.9, -300.3), (1024.0, 8364.8, 500.0)   # maps.h kLoX.. kHiZ
NAME_BYTES = 192   # vodka_draw_bridge.h kNameBytes


def word(s, under=True):
    return 0 < len(s) <= 64 and all(("a" <= c <= "z") or ("0" <= c <= "9") or (under and c == "_") for c in s)


def plain(s):
    return 0 < len(s) <= 60 and all(32 <= ord(c) < 127 and c != "|" for c in s)


def file_ok(n, end):
    if len(n) < 5 or len(n) >= NAME_BYTES or n[0] == "/" or not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def numbers(s, n):   # strtof-like: exactly n finite numbers split by spaces
    parts = s.strip(" ").split()
    if len(parts) != n or s != s.lstrip("\t"):
        return None
    try:
        v = [float(p) for p in parts]
    except ValueError:
        return None
    return v if all(math.isfinite(x) for x in v) and all(p[0].isdigit() or p[0] in "-+." for p in parts) else None


def in_box(v):
    return all(LO[k] <= v[k] <= HI[k] for k in range(3))


def png_size(path):
    b = open(path, "rb").read(24)
    if len(b) < 24 or b[:8] != b"\x89PNG\r\n\x1a\n" or b[12:16] != b"IHDR":
        return None
    w, h = struct.unpack(">II", b[16:24])
    return (w, h) if 0 < w <= 1024 and 0 < h <= 1024 else None


def read(text, game="hl2"):
    lines = [l[:-1] if l.endswith("\r") else l for l in text.split("\n")]
    if lines[0] != "RYKERS MAPS 1":
        return {"problem": "first line"}
    keys, chapters, maps, skipped, unknown = [], [], [], [], set()
    names = {}
    for n, s in enumerate(lines[1:], 2):
        if not s:
            continue
        kind, _, rest = s.partition(" ")
        if kind == "game":
            g, _, nm = rest.partition(" ")
            if g != game or not plain(nm):
                skipped.append((n, "game"))
        elif kind == "chapter":
            k, _, t = rest.partition(" ")
            if not word(k, False) or not plain(t) or k in keys:
                skipped.append((n, "chapter"))
            else:
                keys.append(k); chapters.append(k + " " + t if k[0].isdigit() else t)
        elif kind == "map":
            f = rest.split("|")
            why = None
            if len(f) != 11: why = "11 fields"
            elif not word(f[0]) or f[0] in names: why = "name"
            elif not keys or f[1] != keys[-1]: why = "chapter"
            elif not file_ok(f[2], ".glb") or (f[3] != "-" and not file_ok(f[3], ".glb")) or not file_ok(f[4], ".png"): why = "file name"
            else:
                mb = numbers(f[5], 1); at = numbers(f[6], 3); st = numbers(f[7], 4); sz = numbers(f[10], 3)
                if not mb or not 0 < mb[0] <= 4096: why = "MB"
                elif not at or not in_box(at): why = "place"
                elif not st or not in_box(st) or not 0 <= st[3] <= 360: why = "start"
                elif not sz or min(sz) < 0 or max(sz) > 1e5: why = "size"
                elif len(maps) >= 1000: why = "1000 maps"
            if why:
                skipped.append((n, why)); continue
            names[f[0]] = len(maps)
            maps.append({"name": f[0], "chapter": chapters[-1], "draw": f[2], "pic": f[4], "mb": float(f[5]), "at": numbers(f[6], 3),
                         "start": numbers(f[7], 4), "size": [int(x + .5) for x in numbers(f[10], 3)]})
        elif kind in ("next", "prev"):
            f = rest.split("|")
            if len(f) != 4 or f[0] not in names or not word(f[1]) or (f[3] != "-" and not (lambda v: v and in_box(v) and 0 <= v[3] <= 360)(numbers(f[3], 4))):
                skipped.append((n, "link"))
        else:
            unknown.add(kind)
    return {"maps": maps, "chapters": chapters, "skipped": skipped, "unknown_kinds_logged_once": sorted(unknown)}


if __name__ == "__main__":
    out = ["chapter ws Workshop"]
    for a in sys.argv[1:]:
        item, name = a.split("/")
        I = json.load(open(os.path.join(OUT, "workshop", "220", item, name, name + ".ws.json")))
        if not I["budget_700_ok"]:
            print("NOT ADDED (over 700 MB):", a, I["gpu_mb"]); continue
        out.append("# workshop item %s" % item)
        out.append(I["maps_txt_line"])
    draft = "\n".join(out) + "\n"
    open(os.path.join(HERE, "maps_workshop_draft.txt"), "w", newline="\n").write(draft)
    real = open(os.path.join(OUT, "hl2", "maps.txt"), encoding="ascii").read()
    for label, text in (("real maps.txt", real), ("real + draft", real + draft)):
        r = read(text)
        print("%s: %d maps, %d chapters, %d lines left out %s, unknown kinds %s" % (label, len(r["maps"]), len(r["chapters"]),
              len(r["skipped"]), r["skipped"][:5], r["unknown_kinds_logged_once"]))
    for m in read(real + draft)["maps"]:
        if m["chapter"] == "Workshop":
            ps = png_size(os.path.join(OUT, m["pic"].replace("/", os.sep)))
            print("  %s: draw exists %s, picture %s, %.1f MB, at %s, start %s, size %s" % (
                m["name"], os.path.isfile(os.path.join(OUT, m["draw"].replace("/", os.sep))), ps, m["mb"], m["at"], m["start"], m["size"]))
