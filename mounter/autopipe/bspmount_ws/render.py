"""How see-through a brush entity or a prop is, and in which colour: rendermode, renderamt, rendercolor, renderfx, and what the map itself changes about
them as it starts. Goes by keys and connections only, never by names of maps or things.

The rule (SDK = memory of the public engine code; FGD = the games' own base.fgd; SEEN = what the installed maps use it for):
  mode 0 Normal               drawn whole, renderamt means nothing (FGD: "used by the selected Render Mode"); rendercolor still colours it (SEEN: light beams)
  1 Color, 2 Texture, 3 Glow, 4 Solid, 5 Additive, 7, 8, 9    on brushes and models all the same: laid over by renderamt / 255, times the picture's own
                              see-through part. The names only differ for sprites. "Additive" doesn't add: only a material with $additive does (SDK)
  6 Environmental             the same (no installed map has one)
  10 Don't render             not drawn. So is every other mode but 0 at renderamt 0. Both stay as solid as they were: solidity isn't asked here
  renderfx                    5, 6 fade away for good; 7, 8 become whole; 15 and 16 flicker around 180; the pulses, strobes and flickers go around renderamt,
                              which is what we draw. All of them need a mode other than 0
  Alpha, Color, AddOutput "renderamt 0", env_render    change it. What the map does within START_S of its start is taken in here; later ones aren't drawn"""
import heapq, itertools
from . import parts
from .nums import atof, floats

START_S = 1.0
WHOLE = 230      # of 255. An opaque picture from here on is drawn whole: our see-through parts hide at most 60 % of what is behind them. What the maps have
                 # between 183 and 229 is nearly all window glass at 200, where seeing too much is better than a wall
WHOLE_LIT = 129  # the same for an opaque picture that lights itself (monitors, falling slime, lamps): the drawer's glass has no light of its own, so a screen at
                 # 160 went black. From where it hides more than half it stays whole; a white pane at 128 is still seen through
UNLIT = ("unlitgeneric", "unlittwotexture")
WHITE = (255, 255, 255)
RESTS = {5: 0, 6: 0, 7: 255, 8: 255, 15: 180, 16: 180}   # renderfx that end up at an amount of their own
KEYS = ("rendermode", "renderamt", "rendercolor", "renderfx")


def _low(v):
    return str(v or "").strip().lower()


def _name(n, want):
    return bool(n) and (n == want or (want.endswith("*") and n.startswith(want[:-1])))


def _set(k, name, arg):
    if name == "alpha": k["renderamt"] = arg if arg.strip() else "0"
    elif name == "color": k["rendercolor"] = arg
    elif name == "addoutput":
        w = arg.split(None, 1)
        if len(w) == 2 and w[0].lower() in KEYS: k[w[0].lower()] = w[1].strip()


def started(ents):
    """{entity: its render keys} for those that the map's own start changes: logic_auto, on through relays, within START_S."""
    by, order = {}, itertools.count()
    for i, e in enumerate(ents):
        if _low(e.get("targetname")): by.setdefault(_low(e["targetname"]), []).append(i)
    find = lambda to: [i for n, l in by.items() if _name(n, to) for i in l] if to.endswith("*") else by.get(to, [])
    todo, outs, new, off, n = [], {}, {}, {i: atof(_low(e.get("startdisabled"))) != 0 for i, e in enumerate(ents) if _low(e.get("classname")) == "logic_relay"}, 0
    put = lambda at, i, o: at <= START_S and heapq.heappush(todo, (at, next(order), i, o))
    for i, e in enumerate(ents):
        if _low(e.get("classname")) == "logic_auto" and not _low(e.get("globalstate")):
            for o in parts.outputs(e):
                if o["on"] in ("onmapspawn", "onnewgame"): put(o["delay"], i, o)
    while todo and n < 20000:   # a map may loop for ever
        at, _, frm, o = heapq.heappop(todo); n += 1
        for i in find(o["to"]) if o["to"] != "!self" else [frm]:
            c, q = _low(ents[i].get("classname")), o["in"]
            if q in ("alpha", "color", "addoutput"):
                if q != "addoutput" or o["arg"].split(None, 1)[:1] and o["arg"].split()[0].lower() in KEYS:
                    _set(new.setdefault(i, {x: ents[i][x] for x in KEYS if x in ents[i]}), q, o["arg"])
            elif c == "logic_relay":
                if q in ("enable", "disable", "toggle"): off[i] = not off[i] if q == "toggle" else q == "disable"
                elif q == "trigger" and not off[i]:
                    if i not in outs: outs[i] = [p for p in parts.outputs(ents[i]) if p["on"] == "ontrigger"]
                    for p in outs[i]: put(at + p["delay"], i, p)
            elif c == "env_render" and q == "use":
                f = parts.flags(ents[i])   # "no renderfx / renderamt / rendermode / rendercolor"
                for t in find(_low(ents[i].get("target"))):
                    s = new.setdefault(t, {x: ents[t][x] for x in KEYS if x in ents[t]})
                    for bit, x in ((1, "renderfx"), (2, "renderamt"), (4, "rendermode"), (8, "rendercolor")):
                        if not f & bit and x in ents[i]: s[x] = ents[i][x]
    return new


def look(k, brush=True):
    """-> None: as ever; "gone": not drawn; (amount 0..255, (r, g, b)): drawn so. k: an entity's keys"""
    num = lambda n, d: int(atof(str(k[n]))) if str(k.get(n) or "").strip() else d
    mode, amt, fx = num("rendermode", 0), num("renderamt", 255), num("renderfx", 0)
    if mode == 10: return "gone"
    amt = 255 if mode == 0 else max(0, min(255, RESTS.get(fx, amt)))
    if amt == 0: return "gone"
    c = tuple(max(0, min(255, int(x))) for x in floats(k["rendercolor"])) if str(k.get("rendercolor") or "").strip() else WHITE
    if brush and c == (0, 0, 0): c = WHITE   # what maps brought over from Half-Life's first engine carry on every crate and button: "not set" there
    return None if amt == 255 and c == WHITE else (amt, c)


def looks(ents, brushes=True, props=True):
    """{entity index: look} for every drawn brush entity and model that isn't drawn plainly"""
    new, out = started(ents), {}
    for i, e in enumerate(ents):
        m = _low(e.get("model")); b = m.startswith("*")
        if not (b and brushes or props and m.endswith(".mdl")): continue
        k = new.get(i, e); r = look(k, b) if i in new or any(x in e for x in KEYS) else None
        if r: out[i] = r
    return out


def light(gm):
    x = gm.get("extras") or {}
    return x.get("blend") == "additive" or bool(x.get("additive")) or (x.get("rykers_look") or {}).get("kind") == "light"


def through(gm, amt, unlit=False):
    """Would this material be laid over what is behind it at that amount?"""
    unlit = unlit or "KHR_materials_unlit" in (gm.get("extensions") or {})
    return light(gm) or gm.get("alphaMode", "OPAQUE") == "BLEND" or amt < ((WHOLE_LIT if unlit else WHOLE) if gm.get("alphaMode", "OPAQUE") == "OPAQUE" else 255)


def apply(gm, lk, unlit=False):
    """The look into a glTF material of its own (gm is changed). Water keeps its own: the engine's water has no such strength.
    Added light is brightness on the screen, not a surface's colour: its colour goes in as it is (GUESS, the look in the game decides)."""
    amt, c = lk; x = gm.setdefault("extras", {}); l = x.get("rykers_look") or {}
    if l.get("kind") == "water": return gm
    lit, see = light(gm), through(gm, amt, unlit); p = gm.setdefault("pbrMetallicRoughness", {})
    f = p.get("baseColorFactor", [1.0, 1.0, 1.0, 1.0]); f = [f[k] * (c[k] / 255 if lit else (c[k] / 255) ** 2.2) for k in range(3)] + [f[3] * (amt / 255 if see else 1.0)]
    if any(abs(a - 1) > 1e-4 for a in f): p["baseColorFactor"] = [round(a, 4) for a in f]
    if see and not lit:
        gm["alphaMode"] = "BLEND"; gm.pop("alphaCutoff", None); gm.pop("occlusionTexture", None)
        if "rykers_look" in x and l.get("kind") not in ("glass", "stain"): x["rykers_look"] = {**l, "kind": "glass"}
    x["rykers_render"] = {"version": 1, "amount": amt, "color": list(c)}
    return gm
