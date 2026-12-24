"""starts.py: where a player can start, best first. Games and modes name their spawn points differently; what they share is a word in the class name."""
from .nums import floats
FIRST = ("info_player_start", "info_player_deathmatch", "info_player_combine", "info_player_rebel")
NOT = ("npc", "item", "weapon", "trigger", "logic", "point_", "env_", "effect", "maker", "ragdoll", "vehicle")


def rank(c):
    c = (c or "").lower()
    if c in FIRST:
        return FIRST.index(c)
    if c.startswith("info_player_") or c == "gmod_player_start":
        return 10
    if "spawn" in c and not any(w in c for w in NOT):
        return 11
    return 12 if c == "info_teleport_destination" else None


def starts(ents):
    """The spawn entities, best kind first, in the map's order. None at all: the thing nearest the middle of the map's things, as a stand-in."""
    ok = sorted((e for e in ents if e.get("origin") and rank(e.get("classname")) is not None), key=lambda e: rank(e["classname"]))
    if ok:
        return ok
    pts = [(floats(e["origin"]), e) for e in ents if e.get("origin") and not str(e.get("model", "")).startswith("*")]
    if not pts:
        return []
    mid = [sorted(p[0][k] for p in pts)[len(pts) // 2] for k in range(3)]
    e = min(pts, key=lambda p: sum((p[0][k] - mid[k]) ** 2 for k in range(3)))[1]
    return [{"classname": "rykers_middle", "origin": e["origin"], "angles": "0 0 0"}]
