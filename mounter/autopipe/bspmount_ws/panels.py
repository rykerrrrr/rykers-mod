"""Fade panels (func_areaportalwindow): in Source a black or white brush closes a window or door from afar, so what is behind it needn't be drawn,
and fades away as you come near. Our maps are always drawn whole, so the panel only blocks the view: it is not drawn (collision stays as it is).
Goes by classes and keyvalues only, never by names. What the engine does (GUESS: from memory of its code): the window takes over the look of the
first entity that "target" names, hides that one, and draws it at an opacity between translucencylimit (near) and 1 (from fadedist on)."""
from . import parts

MIDDLE = 0.5   # we can only draw a panel or not: from here on "drawn" is nearer to what the game shows close by


def _low(e, k):
    return str(e.get(k) or "").strip().lower()


def _hit(name, want):
    return bool(name) and (name == want or (want.endswith("*") and name.startswith(want[:-1])))


def find(ents):
    """-> ({index of the panel entity: index of its window}, [(index or None, window, why it is drawn all the same)])"""
    drop, keep = {}, []
    wins = [i for i, e in enumerate(ents) if _low(e, "classname") == "func_areaportalwindow" and _low(e, "target")]
    if not wins:
        return drop, keep
    brush = [i for i, e in enumerate(ents) if _low(e, "model").startswith("*") and _low(e, "targetname")
             and not _low(e, "classname").startswith(parts.NOT_DRAWN)]
    back = {_low(ents[w], "backgroundbmodel") for w in wins} - {""}   # drawn behind the panel at any distance
    exact, pre, _ = parts._targets(ents)
    stay = set()
    for w in wins:
        want = _low(ents[w], "target")
        i = next((i for i in brush if _hit(_low(ents[i], "targetname"), want)), None)
        if i is None:
            keep.append((None, w, "no brush has its target's name")); continue
        n, c = _low(ents[i], "targetname"), _low(ents[i], "classname")
        why = ("translucencylimit %g: the pane stays tinted" % parts.num(ents[w], "translucencylimit") if parts.num(ents[w], "translucencylimit") >= MIDDLE else
               "it is the background of a window too" if any(_hit(n, b) for b in back) else
               "%s: a thing of its own, not a panel" % c if c in parts.ALWAYS else
               "the map's logic switches it" if parts._named(n, exact, pre) else
               "it is fixed to %s" % ents[i]["parentname"] if ents[i].get("parentname") else None)
        if why:
            stay.add(i); keep.append((i, w, why))
        else:   # one name on several: the engine fades the first only, but its twins (same name, same class) are panels as well
            for t in brush:
                if _low(ents[t], "targetname") == n and _low(ents[t], "classname") == c:
                    drop.setdefault(t, w)
    return {i: w for i, w in drop.items() if i not in stay}, keep


def see_through(inf):
    """Real glass, a grate, water: it doesn't close the view, so that face of a panel is drawn as ever"""
    return inf.get("alpha", "OPAQUE") != "OPAQUE" or bool(inf.get("water")) or bool(inf.get("additive"))
