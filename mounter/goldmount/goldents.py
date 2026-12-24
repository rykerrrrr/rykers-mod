"""goldents: a GoldSource map's entities -> the "RYKERS ENTS" data our map runtime already runs (LIVING-MAPS.md 1, 2.3; GOLD-FORMAT.md).
GoldSource entities have no outputs: they name a target, a killtarget and a delay, and the thing they name answers in its own way. Here
every such line becomes ordinary outputs with the right input for each kind of thing. Everything goes by entity class and keyvalues; the
rules are the known behaviour of the classes, written anew (what the engine does, from memory, is marked SDK). No map, game or model is named.

How names work here: things that share a name but answer to different inputs get names of their own ("lift", "lift~2"), and whoever
pointed at the name points at each of them. "#12" is a private name of entity 12, "ms12~3" the third source of multisource 12.
"""
import math, os, re, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, os.path.join(os.path.dirname(HERE), "goldmount"))
import goldbsp as G

U = G.UNIT
TOG, ON, OFF, SET = 0, 1, 2, 3          # how a thing is used
# what a keyvalue may be called without being a multi_manager's target (the engine takes these for itself)
ENTVARS = set("""classname globalname origin oldorigin velocity basevelocity movedir angles avelocity v_angle punchangle idealpitch pitch_speed ideal_yaw yaw_speed modelindex model absmin absmax mins maxs
size ltime nextthink movetype solid skin body effects gravity friction light_level gaitsequence sequence frame animtime framerate scale rendermode renderamt rendercolor renderfx health frags weapons
takedamage deadflag view_ofs button impulse spawnflags flags colormap team max_health teleport_time armortype armorvalue waterlevel watertype target targetname netname message dmg_take dmg_save dmg
dmgtime noise noise1 noise2 noise3 speed air_finished pain_finished radsuit_finished angle wait _more""".split())
BUILD = {"infodecal", "info_node", "info_node_air", "info_texlights", "info_compile_parameters", "info_null", "info_translucent", "func_group", "func_detail", "phlt_copy_brush", "info_sunlight", "info_hullshape",
         "func_clip", "func_monsterclip", "info_overview_point", "custom_precache", "todo", "info_smoothvalue", "info_lights"}
BUTTON = {1: "button1", 2: "button2", 3: "button3", 4: "button4", 5: "button5", 6: "button6", 7: "button7", 8: "button8", 9: "button9", 10: "button10", 11: "button11", 12: "latchlocked1", 13: "latchunlocked1",
          14: "lightswitch2", 21: "lever1", 22: "lever2", 23: "lever3", 24: "lever4", 25: "lever5"}          # SDK: 9 for any other number, 0 = silent
MATERIAL = ["glass", "wood", "metal", "flesh", "cinder", "ceiling", "computer", "glass_strong", "rock"]
BREAK = {"glass": ["debris/bustglass1.wav", "debris/bustglass2.wav"], "wood": ["debris/bustcrate1.wav", "debris/bustcrate2.wav"], "metal": ["debris/bustmetal1.wav", "debris/bustmetal2.wav"],
         "computer": ["debris/bustmetal1.wav", "debris/bustmetal2.wav"], "flesh": ["debris/bustflesh1.wav", "debris/bustflesh2.wav"], "cinder": ["debris/bustconcrete1.wav", "debris/bustconcrete2.wav"],
         "rock": ["debris/bustconcrete1.wav", "debris/bustconcrete2.wav"], "ceiling": ["debris/bustceiling.wav"]}
NORM, STATIC, IDLE = 0.8, 1.25, 2.0      # how fast a sound falls off (SDK)
PERSON = {"scientist", "sitting_scientist", "cleansuit_scientist", "scientist_female", "scientist_hev", "barney", "otis", "gman", "human_grunt", "human_grunt_ally", "human_medic_ally", "human_torch_ally",
          "human_assassin", "male_assassin", "hwgrunt", "worker", "construction", "technician", "janitor", "chef", "recruit", "drillsergeant", "bodyguard", "blkop_osprey_crew", "barney_hev", "rosenberg",
          "medic_ally_repel", "grunt_ally_repel", "torch_ally_repel", "grunt_repel", "assassin_repel", "hwgrunt_repel", "human_civilian"}
FX = ("env_beam", "env_laser", "env_lightning", "env_spark", "env_shooter", "gibshooter", "env_explosion", "env_bubbles", "env_blood", "env_funnel", "env_warpball", "env_electrified_wire", "env_rope", "env_smoker",
      "env_steam", "env_rain", "env_snow", "env_fog", "env_fire", "env_particle", "env_shockwave", "env_quakefx", "env_decal", "env_dlight", "env_elight", "env_spritetrain", "op4mortar", "env_te_", "env_laser_xen",
      "env_nukewave", "env_toxiccloud", "env_blowercannon", "env_weather", "env_customize", "env_beverage")
ALWAYS_NAMED = re.compile(r"^(target|killtarget|netname|message)$")


def low(e, k):
    return str(e.get(k, "") or "").strip().lower()


def flags(e):
    return int(G.num(e, "spawnflags")) & 0xFFFFFFFF


def m(x, n=4):
    return round(float(x) * U + 0.0, n)


def same(*a):
    return (a, a, a)


def clean(n):
    """A name the runtime finds as it is: small letters, no "all that begin with" star, nothing it reads as itself."""
    n = n.strip().lower()
    if n.startswith("!"): n = "_" + n[1:]
    if n.endswith("*"): n = n.rstrip("*") + "+"
    return "player_" if n == "player" else n


class Entry(dict):
    pass


class Map:
    def __init__(s, b, name, sha="", drawn=None, light_lines=None, looks=None, titles=None, tracks=None, parts=None, log=None):
        """drawn: part ids with a picture (None: all). light_lines: {entity index: line of .lights.txt}. looks: goldlook.Looks (which model a class has,
        how long a move is). titles: {name: (text, settings)}. tracks: the game's own list of music files by CD track number."""
        s.b, s.name, s.sha, s.E = b, name, sha, b.ents
        s.lights, s.looks, s.titles, s.tracks, s.drawn = light_lines or {}, looks, titles or {}, tracks or [], drawn
        s.cls = [low(e, "classname") for e in s.E]
        s.part = G.part_ids(s.E) if parts is None else parts
        s.sounds, s.scripts, s.speech, s.actors, s.cameras, s.paths_, s.models = {}, [], [], {}, [], {}, {}
        s.status, s.why, s.dead, s.stats, s.extra, s.also = {}, {}, [], {}, [], {}
        s.scapes = {}
        s._names(); s._sources()
        s.spec = [s.uses(i) for i in range(len(s.E))]
        s._variants()

    # ---------------------------------------------------------------- names
    def _names(s):
        s.by, folded = {}, {}
        for i, e in enumerate(s.E):
            n = str(e.get("targetname", "") or "").strip()
            if n: s.by.setdefault(n, []).append(i)
        s.plain = {}
        for n in s.by:                                    # two names that differ only in big letters are two names there, one here
            k = clean(n); t, c = k, 2
            while t in folded: t = "%s~c%d" % (k, c); c += 1
            folded[t] = n; s.plain[n] = t
        s.fold = {}
        for n in s.by: s.fold.setdefault(n.lower(), n)
        s.made = set()                                    # names that exist only once something was made in the game
        for i, e in enumerate(s.E):
            for k in ("netname", "m_iszcrtentchildname"):
                if (k == "netname") == (s.cls[i] in ("monstermaker", "squadmaker", "env_xenmaker")) and e.get(k): s.made.add(str(e[k]).strip())
            if s.cls[i] in ("func_breakable", "trigger_renameplayer") and e.get("m_iszrename"): s.made.add(str(e["m_iszrename"]).strip())

    def ids(s, n):
        return s.by.get(str(n or "").strip(), [])

    def _sources(s):
        """multisource -> who feeds it: things whose target it is, and multi_managers that hold its name (at most 32, SDK)"""
        s.src, ms = {}, [i for i, c in enumerate(s.cls) if c == "multisource"]
        for i in ms:
            n = str(s.E[i].get("targetname", "") or "").strip(); k = {}
            for j, e in enumerate(s.E):
                if n and j != i and (str(e.get("target", "")).strip() == n or s.cls[j] == "multi_manager" and any(x[0] == n for x in s.manager(e))): k[j] = len(k) + 1
            s.src[i] = dict(list(k.items())[:32])
        s.master = {}
        for i, e in enumerate(s.E):
            for j in s.ids(e.get("master"))[:1]:
                if s.cls[j] == "multisource": s.master[i] = j

    def manager(s, e):
        """[(target name, seconds)] of a multi_manager: every key the engine doesn't take for itself; "name#2" is the same name again"""
        out = []
        for k, v in e.get("_more") or list(e.items()):
            if k in ENTVARS or k.startswith(("_", "zhlt_", "$")) or not isinstance(v, str): continue
            if k in ("delay", "killtarget", "master", "triggerstate", "origin2", "null") and k not in s.by: continue          # settings of other classes left in there: nobody has such a name
            out.append((s.fold.get(k.split("#")[0].strip(), k.split("#")[0].strip()), max(0.0, G.atof(v))))
        return out

    def _variants(s):
        """Each name -> [(name here, members)]: members of one answer to the same input and hang on the same master"""
        s.var, s.nm = {}, {}
        for n, l in s.by.items():
            g = {}
            for i in l: g.setdefault((s.spec[i], s.master.get(i) if s.lockable(i) else None, s.cls[i] == "multisource" and i), []).append(i)
            v = []
            for k, mem in enumerate(g.values()):
                t = s.plain[n] + ("~%d" % (k + 1) if k else "")
                v.append((t, mem))
                for i in mem: s.nm[i] = t
            s.var[n] = v

    def lockable(s, i):
        return s.cls[i] in ("func_door", "func_door_rotating", "func_button", "func_rot_button", "momentary_rot_button", "button_target", "trigger_once", "trigger_multiple", "trigger_teleport")

    def own(s, i):
        """The name others here call entity i by; one is given when it has none"""
        return s.nm.get(i) or "#%d" % i

    def ref(s, n, want=None):
        """A name inside a keyvalue: the variant that holds the wanted kind of thing"""
        for t, mem in s.var.get(str(n or "").strip(), []):
            if want is None or any(want(s.cls[i]) for i in mem): return t
        return None

    # ---------------------------------------------------------------- who does what when used: (toggle, on, off), each a list of (whom or None = itself, input, argument)
    def uses(s, i):
        c, e, f = s.cls[i], s.E[i], flags(s.E[i])
        me = "#%d" % i
        if c in ("func_door", "func_door_rotating", "func_water"):
            if f & 1: return same((None, "toggle" if f & 32 else "close", ""))          # it starts open: its first use brings it to where it was drawn
            return same((None, "toggle" if f & 32 else "open", ""))
        if c == "momentary_door": return ((), (), ())
        if c in ("func_button", "func_rot_button", "button_target"): return same((None, "press", ""))
        if c in ("trigger_relay", "multi_manager", "game_counter_set", "scripted_sentence", "env_render", "trigger_changetarget", "game_text") or c in ("trigger_auto",) and e.get("targetname"): return same((None, "trigger", ""))
        if c in ("trigger_random", "trigger_random_unique", "trigger_random_time"):
            timed = c == "trigger_random_time" or bool(f & 8); u = c == "trigger_random_unique" or bool(f & 16)
            return ((("#%d~t" % i, "toggle", ""),), (("#%d~t" % i, "enable", ""),), (("#%d~t" % i, "disable", ""),)) if timed else same((None, "pickrandomshuffle" if u else "pickrandom", ""))
        if c == "trigger_counter": return same((None, "add", "1"))
        if c == "game_counter": return (((None, "add", "1"),), ((None, "add", "1"),), ((None, "subtract", "1"),))
        if c in ("trigger_hurt", "trigger_push", "trigger_monsterjump"): return same((None, "toggle", "")) if e.get("targetname") else same()
        if c in ("trigger_changelevel",): return same((None, "changelevel", ""))
        if c == "trigger_camera": return same((None, "enable", ""))
        if c in ("trigger_cdaudio", "target_cdaudio"): return same((None, "trigger", ""))
        if c in ("func_train", "func_guntarget", "env_spritetrain"): return same((None, "toggle", ""))
        if c == "func_tracktrain": return (((None, "toggle", ""),), ((None, "resume", ""),), ((None, "stop", ""),))
        if c in ("func_trackchange", "func_trackautochange"): return same((None, "toggle", ""))
        if c in ("func_plat", "func_platrot"): return (((None, "toggle", ""),), ((None, "godown", ""),), ((None, "goup", ""),)) if f & 1 else same((None, "godown", ""))
        if c in ("path_track",):
            return (((None, "togglealternatepath", ""),), ((None, "enablealternatepath", ""),), ((None, "disablealternatepath", ""),)) if e.get("altpath") else (((None, "togglepath", ""),), ((None, "enablepath", ""),), ((None, "disablepath", ""),))
        if c == "func_rotating": return same((None, "toggle", ""), (me + "~s", "togglesound", "")) if s.fan(e) else same((None, "toggle", ""))
        if c == "func_pendulum": return same((me + "~r", "toggle", ""), (me + "~r", "trigger", ""))
        if c == "func_conveyor": return same((me + "~a", "toggle", ""), (me + "~b", "toggle", ""))
        if c in ("func_wall_toggle", "func_illusionary_toggle"): return (((None, "toggle", ""),), ((None, "enable", ""),), ((None, "disable", ""),))
        if c in ("func_wall", "func_illusionary", "func_wall_layered"): return same((me + "~f", "toggletest", "")) if s.alt(i) else same()
        if c in ("func_breakable", "func_pushable"): return same((None, "break", "")) if c == "func_breakable" or f & 128 else same()
        if c.startswith("light"): return (((None, "toggle", ""),), ((None, "turnon", ""),), ((None, "turnoff", ""),)) if c != "light_environment" else same()
        if c in ("env_sprite", "env_glow", "cycler_sprite"): return (((None, "showsprite" if f & 2 and c == "env_sprite" else "togglesprite", ""),), ((None, "showsprite", ""),), ((None, "hidesprite", ""),)) if c == "env_sprite" else same()
        if c in ("ambient_generic", "ambient_music"):
            if f & 32 and c == "ambient_generic": return (((None, "playsound", ""),), ((None, "playsound", ""),), ())      # one that doesn't loop is never "on", so "off" does nothing (SDK)
            if c == "ambient_music" and not f & 2: return same((None, "playsound", ""))
            return (((None, "togglesound", ""),), ((None, "playsound", ""),), ((None, "stopsound", ""),))
        if c == "speaker": return (((me + "~t", "toggle", ""),), ((me + "~t", "enable", ""),), ((me + "~t", "disable", ""),))
        if c == "env_fade": return same((None, "fade", ""))
        if c == "env_shake": return same((None, "startshake", ""))
        if c == "env_message": return same((None, "showmessage", ""))
        if c == "env_global":
            d = {0: "turnoff", 1: "turnon", 2: "remove", 3: "toggle"}.get(int(G.num(e, "triggermode")), "turnoff"); g = low(e, "globalstate")
            more = [("ms%d~g" % j, "toggle" if d == "toggle" else "setvalue", "1" if d == "turnon" else "" if d == "toggle" else "0") for j, x in enumerate(s.cls) if x == "multisource" and g and low(s.E[j], "globalstate") == g]
            return same((None, d, ""), *more)
        if c in ("scripted_sequence", "aiscripted_sequence"): return same((None, "beginsequence", ""))
        if c == "env_explosion": return same((None, "explode", ""))
        if c in ("monstermaker", "squadmaker", "env_xenmaker"): return same((None, "spawn", "")) if f & 4 or c == "env_xenmaker" else (((None, "toggle", ""),), ((None, "enable", ""),), ((None, "disable", ""),))
        if c in ("env_beam", "env_laser", "env_lightning", "env_spark", "env_state") or c.startswith(FX): return (((None, "toggle", ""),), ((None, "turnon", ""),), ((None, "turnoff", ""),))
        return same()

    def alt(s, i):
        """A brush model with a texture that has a second, switched picture ("+0name" and "+aname")"""
        k = G.model_of(s.E[i])
        if not 0 < k < len(s.b.models): return False
        if not hasattr(s, "_alt"): s._alt = {t["name"].lower()[2:] for t in s.b.tex if len(t["name"]) > 2 and t["name"][0] == "+" and t["name"][1].lower() in "abcdefghij"}
        if not s._alt: return False
        M = s.b.models[k]
        return any(t[:1] == "+" and t.lower()[2:] in s._alt for t in {s.b.texname(j) for j in range(M.firstface, min(M.firstface + M.numfaces, len(s.b.faces)))})

    # ---------------------------------------------------------------- firing
    def out(s, L, on, to, inp, arg="", delay=0.0, times=-1):
        L.append({"on": on, "to": to, "in": inp, "arg": arg, "delay": round(max(0.0, delay), 3), "times": times})

    def fire(s, L, i, n, on, how=TOG, delay=0.0, times=-1, key="target"):
        """Entity i uses everything called n"""
        n = str(n or "").strip()
        if not n: return
        if n not in s.var:
            s.dead.append((i, s.cls[i], key, n, "made" if n in s.made else "case" if n.lower() in s.fold else "none")); return
        for t, mem in s.var[n]:
            if s.cls[mem[0]] == "multisource":
                k = s.src[mem[0]].get(i)
                if k: s.out(L, on, "ms%d~%d" % (mem[0], k), "toggle", "", delay, times)
                continue
            for to, inp, arg in s.spec[mem[0]][how if how != SET else TOG]: s.out(L, on, to or t, inp, arg, delay, times)
            if not s.spec[mem[0]][TOG]: s.stats["fired at a thing that doesn't answer: " + s.cls[mem[0]]] = s.stats.get("fired at a thing that doesn't answer: " + s.cls[mem[0]], 0) + 1

    def kill(s, L, i, n, on, delay=0.0, times=-1):
        n = str(n or "").strip()
        if not n: return
        if n not in s.var:
            s.dead.append((i, s.cls[i], "killtarget", n, "made" if n in s.made else "case" if n.lower() in s.fold else "none")); return
        for t, mem in s.var[n]:
            if s.cls[mem[0]].startswith("light"): s.out(L, on, t, "turnoff", "", delay, times)
            s.out(L, on, t, "kill", "", delay, times)
            for k in mem:
                for a in s.also.get(k, ()): s.out(L, on, a, "kill", "", delay, times)

    def then(s, L, i, on, how=TOG, times=-1, more=0.0):
        """What a thing does when it is done: its killtarget goes, its target is used, both after its delay"""
        e = s.E[i]; d = max(0.0, G.num(e, "delay")) + more
        s.kill(L, i, e.get("killtarget"), on, d, times); s.fire(L, i, e.get("target"), on, how, d, times)

    @staticmethod
    def state(e, k="triggerstate", d=OFF):
        """trigger_relay and trigger_auto: 0 off, 1 on, 2 toggle; the key left out counts as 0 (SDK)"""
        v = e.get(k)
        return d if v in (None, "") else {0: OFF, 2: TOG}.get(int(G.atof(v)), ON)

    # ---------------------------------------------------------------- shapes and places
    def box(s, i):
        k = G.model_of(s.E[i])
        if not 0 < k < len(s.b.models): return None
        M = s.b.models[k]; return (M.mins, M.maxs) if np.isfinite(M.mins).all() and np.isfinite(M.maxs).all() and (M.maxs >= M.mins).all() else None

    def middle(s, i):
        """The middle of a brush thing in map units, else its origin"""
        o = np.array(G.vec(s.E[i].get("origin"))); b = s.box(i)
        return o + (b[0] + b[1]) / 2 if b is not None else o

    def volume(s, i, stand=True):
        """Where your middle is when you touch it. The map holds that itself: hull 1, the brush already grown by a standing person's half size.
        Else the brush as it is"""
        k = G.model_of(s.E[i]); b = s.box(i)
        if b is None: return []
        o = G.vec(s.E[i].get("origin")); out = []
        if stand and s.b.models[k].headnode[1] >= 0:
            try:
                for _, _, c in s.b.cells(k, 1, lambda x: x == G.SOLID, (b[0] - [17, 17, 37], b[1] + [17, 17, 37]), 400):
                    p = G.shape(c, o)
                    if p: out.append(p)
            except ValueError: out = []
        if out: return out[:64]
        if stand: s.stats["triggers with no standing hull: the bare brush"] = s.stats.get("triggers with no standing hull: the bare brush", 0) + 1
        return s.b.model_shapes(k, o)[:64]

    def floor(s, i, most=256):
        """Where a thing comes to lie: things to pick up, people and bodies fall down at the start (SDK), on the map or on a brush thing under them.
        None: it is inside something, or nothing is below"""
        p = np.array(G.vec(s.E[i].get("origin")))
        if not hasattr(s, "_sol"):
            s._sol = []
            for k, c in enumerate(s.cls):
                j = G.model_of(s.E[k])
                if 0 < j < len(s.b.models) and c.startswith("func_") and not c.startswith(("func_illusionary", "func_water", "func_ladder", "func_friction", "func_mortar", "func_clip", "func_monsterclip")) and not flags(s.E[k]) & (8 if c.startswith("func_door") else 0):
                    b = s.box(k)
                    if b is not None: o = np.array(G.vec(s.E[k].get("origin"))); s._sol.append((b[0] + o, b[1] + o, j, o))
        near = [x for x in s._sol if (x[0][:2] <= p[:2]).all() and (x[1][:2] >= p[:2]).all() and x[1][2] >= p[2] - most and x[0][2] <= p[2]]
        n = most + 1; q = np.repeat(p[None], n, 0); q[:, 2] += 1 - np.arange(n); hit = np.isin(s.b.contents_many(q), (G.SOLID,))
        for lo, hi, j, o in near: hit |= np.isin(s.b.contents_many(q - o, 0, j), (G.SOLID,)) & (q[:, 2] >= lo[2]) & (q[:, 2] <= hi[2])
        k = int(np.argmax(hit))
        return None if not hit.any() or k == 0 else [p[0], p[1], p[2] + 2 - k]

    def falls(s, i, o):
        z = s.floor(i) if hasattr(s.b, "contents_many") else None
        if z is not None and abs(z[2] - G.vec(s.E[i].get("origin"))[2]) > 1: o["pos"] = G.xyz(z); s.stats["things that fell to the floor"] = s.stats.get("things that fell to the floor", 0) + 1

    def around(s, i, r, h=36):
        p = np.array(G.vec(s.E[i].get("origin")))
        lo, hi = G.xyz(p - [r, r, 8]), G.xyz(p + [r, r, h + 36]); return [{"lo": [min(a, b) for a, b in zip(lo, hi)], "hi": [max(a, b) for a, b in zip(lo, hi)], "planes": []}]

    def base(s, i, cls=None, name=True, fl=0):
        e, c = s.E[i], s.cls[i]; a = G.angles(e); org = G.vec(e.get("origin")); bx = s.box(i)
        mdl = low(e, "model").endswith(".mdl") or c.startswith(("monster_", "cycler", "item_", "weapon_", "ammo_"))
        q = (-a[0], a[1], a[2]) if mdl else a              # a model's pitch counts the other way round than a brush's (SDK)
        o = {"id": i, "class": cls or c, "name": (s.nm.get(i) if name else None), "parent": None, "pos": G.xyz(s.middle(i) if bx is not None and not any(org) else org),
             "rot": G.quat(*q), "heading": round(a[1] % 360, 2), "flags": fl}
        if (cls or c) != c: o["was"] = c
        if flags(e): o["gflags"] = flags(e)
        if i in s.part:
            o["part"] = s.part[i]
            if s.drawn is not None and s.part[i] not in s.drawn: o["drawn"] = False
        p = s.ref(e.get("movewith"))
        if p: o["parent"] = p
        o["kv"] = {}
        if i in s.part and e.get("globalname"): o["kv"]["globalname"] = low(e, "globalname")   # the same thing on the next map
        return o

    def new(s, cls, name=None, pos=None, fl=0, kv=None, out=None, **more):
        o = {"id": len(s.E) + len(s.extra), "class": cls, "name": name, "parent": None, "pos": pos or [0, 0, 0], "rot": [0, 0, 0, 1], "heading": 0, "flags": fl, "kv": kv or {}, **more}
        if out: o["out"] = out
        s.extra.append(o); return o

    # ---------------------------------------------------------------- sounds: a key per file and fall-off, made into the list later (goldsound.py)
    def snd(s, waves, attn=NORM, vol=1.0):
        waves = [waves] if isinstance(waves, str) else waves
        w = [x.replace("\\", "/").strip().lower().lstrip("*/") for x in waves if x and x.strip()]
        w = [x for x in w if x and x != "common/null.wav"]
        if not w: return ""
        k = "|".join(w) if len(w) < 3 else "%s|+%d" % (w[0], len(w) - 1)
        if attn != NORM: k += "|a%g" % attn
        s.sounds.setdefault(k, {"waves": w, "attn": attn, "vol": vol}); return k

    @staticmethod
    def fan(e):
        w = str(e.get("message", "") or "").strip(); n = int(G.num(e, "sounds"))
        return w if w.lower().endswith(".wav") else "fans/fan%d.wav" % n if 1 <= n <= 5 else ""

    def lock_sounds(s, e, kv, use=None):
        n = int(G.num(e, "locked_sound")); u = int(G.num(e, "unlocked_sound"))
        t = lambda k: "buttons/%s.wav" % BUTTON.get(k, "button9") if k else ""
        for k, w in (("locked_sound", t(n)), ("unlocked_sound", use if use is not None else t(u))):
            w = s.snd(w)
            if w: kv[k] = w
        for a, k in (("locked_sentence", "locked_sentence"), ("unlocked_sentence", "unlocked_sentence")):
            if G.num(e, a): kv[k] = str(int(G.num(e, a)))

    # ---------------------------------------------------------------- movement
    def way(s, i):
        """The direction of a slide: the entity's angles as a direction; the old "0 -1 0" up and "0 -2 0" down"""
        a = G.angles(s.E[i])
        return [0, 0, 1.0] if a == (0.0, -1.0, 0.0) else [0, 0, -1.0] if a == (0.0, -2.0, 0.0) else G.forward(a[0], a[1])

    def slide(s, i, lip, speed, wait, start=0.0):
        b, d = s.box(i), np.array(s.way(i)); dist = float(np.abs(d) @ (b[1] - b[0])) - lip if b is not None else 0.0
        if dist < 0: d, dist = -d, -dist                   # more lip than brush: it goes the other way (SDK)
        if abs(dist) < 0.01: dist = 0.0
        return {"type": "slide", "dir": G.turn(d), "dist": m(dist), "speed": m(abs(speed) or 100.0), "start": start, "wait": round(wait, 3)}

    @staticmethod
    def axis(f, xb, yb, back):
        a = [1.0, 0, 0] if f & xb else [0, 1.0, 0] if f & yb else [0, 0, 1.0]
        return [-x for x in a] if f & back else a

    def swing(s, i, deg, speed, wait, start=0.0, two=False, ax=None):
        a = np.array(ax if ax is not None else s.axis(flags(s.E[i]), 64, 128, 2), float)
        if deg < 0: a, deg = -a, -deg
        return {"type": "turn", "pivot": G.xyz(G.vec(s.E[i].get("origin"))), "axis": G.turn(a), "deg": round(deg, 3), "speed": round(abs(speed) or 100.0, 3), "start": start, "wait": round(wait, 3), "two_way": two, "only": 0}

    # ---------------------------------------------------------------- one entity after the other
    def build(s):
        # which path points a train under a person's own control runs on: they don't set its speed (SDK)
        ents = []
        s._ways()
        for i, c in enumerate(s.cls):
            if not c: s.mark(i, "build", "no class"); continue
            if c in BUILD: s.mark(i, "build"); continue
            f = s.table.get(c)
            if f is None:
                f = next((h for p, h in s.prefix if c.startswith(p)), None)
            o = f(s, i, s.E[i], flags(s.E[i])) if f else None
            if f is None:
                s.mark(i, "unknown"); o = s.data(i)
            for x in (o if isinstance(o, list) else [o]):
                if x: ents.append(x)
        s._finish()
        for o in ents + s.extra:
            for k in ("kv",):
                o[k] = {a: str(v) for a, v in o.get(k, {}).items() if v not in (None, "")}
        lm = {}
        for i, c in enumerate(s.cls):
            if c == "info_landmark" and low(s.E[i], "targetname"): lm.setdefault(low(s.E[i], "targetname"), G.xyz(G.vec(s.E[i].get("origin"))))
        ents += s.extra
        cnt = {}
        for v in s.status.values(): cnt[v] = cnt.get(v, 0) + 1
        return {"format": "RYKERS ENTS", "version": 1, "map": s.name, "from": "goldsource", "bsp_sha": s.sha,
                "counts": {"entities": len(ents), "parts": sum("part" in o for o in ents), "outputs": sum(len(o.get("out", ())) for o in ents), "in the map": len(s.E), "added": len(s.extra), **cnt,
                           "dead targets": sum(d[4] == "none" for d in s.dead)}, "landmarks": lm, "ents": ents}

    def mark(s, i, st, why=""):
        s.status[i] = st
        if why: s.why[i] = why

    def data(s, i, cls=None, **more):
        """Nothing runs it yet: its place and every keyvalue"""
        o = s.base(i, cls); o["raw"] = {k: v for k, v in s.E[i].items() if k not in ("_more", "classname", "targetname", "origin", "angles", "spawnflags") and isinstance(v, str)}
        o.update(more); return o

    def _ways(s):
        s.free = set()
        for i, c in enumerate(s.cls):
            if c == "func_tracktrain" and not flags(s.E[i]) & 2:
                k, seen = next((j for j in s.ids(s.E[i].get("target")) if s.cls[j].startswith("path_")), None), set()
                while k is not None and k not in seen:
                    seen.add(k); k = next((j for j in s.ids(s.E[k].get("target")) if s.cls[j].startswith("path_")), None)
                s.free |= seen
        # trains whose way begins or goes on at something that is no path point: that thing gets one
        s.corner = {}
        for i, c in enumerate(s.cls):
            if c in ("func_train", "func_guntarget", "path_corner", "env_spritetrain"):
                l = s.ids(s.E[i].get("target"))
                if l and not any(s.cls[j].startswith("path_") for j in l): s.corner[l[0]] = "#%d~p" % l[0]

    def next_point(s, n):
        l = s.ids(n)
        for j in l:
            if s.cls[j].startswith("path_"): return s.nm[j], j
        return (s.corner[l[0]], l[0]) if l and l[0] in s.corner else (None, None)

    # ---- doors
    def door(s, i, e, f):
        c = s.cls[i]; water = c == "func_water"; turn = c == "func_door_rotating"; ko = bool(f & 1)
        named = bool(s.nm.get(i)); use = bool(f & 256); stay = bool(f & 32)
        wait = -1.0 if stay or G.num(e, "wait") < 0 else G.num(e, "wait")
        fl = (f & 8 or (8 if water else 0)) | (32 if stay else 0) | (256 if use and not water else 0) | (1024 if not use and not named and not water else 0)
        o = s.base(i, "func_door_rotating" if turn else "func_door", True, fl)
        sp = G.num(e, "speed")
        mv = s.swing(i, G.num(e, "distance"), sp, wait, float(ko), not f & 16 and not f & 192) if turn else s.slide(i, G.num(e, "lip"), sp, wait, float(ko))
        if ko: mv["wait"] = -1
        o["move"] = mv; L = []
        top, bottom = ("onfullyclosed", "onfullyopen") if ko else ("onfullyopen", "onfullyclosed")
        s.then(L, i, top); s.then(L, i, bottom)
        s.fire(L, i, e.get("netname"), top if ko else bottom, key="netname")
        for k, on in (("fireonopened", top), ("fireonclosed", bottom), ("fireonopening", "onclose" if ko else "onopen"), ("fireonclosing", "onopen" if ko else "onclose")):
            if e.get(k): s.fire(L, i, e[k], on, s.state(e, k + "_triggerstate", TOG), key=k)
        if ko and not stay and wait >= 0: s.out(L, top, "!self", "open", "", max(wait, 0.05)); s.stats["doors that start open"] = s.stats.get("doors that start open", 0) + 1
        if ko and not named and not use: o["kv"]["touch_closes"] = "1"; s.stats["start open and close by a touch (needs the runtime)"] = s.stats.get("start open and close by a touch (needs the runtime)", 0) + 1
        for k, w, r, most in (("noise1", "doors/doormove%d.wav", "movesnd", 10), ("noise2", "doors/doorstop%d.wav", "stopsnd", 8)):
            n = int(G.num(e, r))
            if 1 <= n <= most and not f & 0x80000000: o["kv"][k] = s.snd(w % n)
        s.lock_sounds(e, o["kv"])
        s.hold(i, o, "2048")
        for k in ("health", "dmg"):
            if G.num(e, k): o["kv"][k] = G.num(e, k)
        o["out"] = L
        if water: o["water"] = {-3: "water", -4: "slime", -5: "lava"}.get(int(G.num(e, "skin")), "water")
        s.mark(i, "handled" if s.box(i) is not None else "data", "" if s.box(i) is not None else "no brush"); return o

    def hold(s, i, o, how):
        """It hangs on a multisource: shut till that says yes"""
        if i in s.master and s.lockable(i):
            if s.nm.get(i) is None: o["name"] = "#%d" % i
            s.held.setdefault(s.master[i], []).append((o["name"], how))
            if s.truth(s.master[i]) is not True:
                if how == "2048": o["flags"] |= 2048; o["kv"]["held"] = "1"
                else: o["kv"]["startdisabled"] = "1"
        elif i in s.master: s.stats["master on a thing that can't be held yet: " + s.cls[i]] = s.stats.get("master on a thing that can't be held yet: " + s.cls[i], 0) + 1
    held = None

    def truth(s, j):
        """A multisource with nobody to feed it and no global state is always true"""
        return True if not s.src[j] and not low(s.E[j], "globalstate") else None

    # ---- buttons
    def button(s, i, e, f):
        c = s.cls[i]; rot = c == "func_rot_button"; tgt = c == "button_target"; stay = bool(f & 32) and not tgt
        w = G.num(e, "wait"); wait = -1.0 if w < 0 or stay else (w or 1.0)
        touch, shoot = bool(f & 256) and not tgt, G.num(e, "health") > 0 or tgt and not f & 1
        o = s.base(i, "func_rot_button" if rot else "func_button", True, (32 if stay or tgt else 0) | (256 if touch else 0) | (512 if shoot else 0) | (1024 if not touch and not (tgt and shoot) else 0))
        sp = G.num(e, "speed") or 40.0
        if rot: mv = s.swing(i, G.num(e, "distance"), sp, wait)
        else:
            mv = s.slide(i, G.num(e, "lip") or 4.0, sp, wait)
            if f & 1 or tgt or mv["dist"] < m(1): mv["dist"] = 0
        o["move"] = mv; L = []
        s.then(L, i, "onin")                              # a target is used when the button is all the way in, not at the touch (SDK)
        if stay or tgt: s.then(L, i, "onout")
        else:                                             # coming out again it takes its yes back, but only from a multisource (SDK)
            t = str(e.get("target", "")).strip()
            for nm, mem in s.var.get(t, []):
                if s.cls[mem[0]] == "multisource" and s.src[mem[0]].get(i): s.out(L, "onout", "ms%d~%d" % (mem[0], s.src[mem[0]][i]), "toggle", "", max(0.0, G.num(e, "delay")))
        if s.alt(i): s.out(L, "onin", "!self", "skin", "1"); s.out(L, "onout", "!self", "skin", "0")
        n = int(G.num(e, "sounds")); s.lock_sounds(e, o["kv"], "buttons/%s.wav" % BUTTON.get(n, "button9") if n else "")
        if rot and f & 1: o["kv"]["nosolid"] = "1"
        s.hold(i, o, "2048"); o["out"] = L; s.mark(i, "handled"); return o

    def wheel(s, i, e, f):
        o = s.base(i, "momentary_rot_button", True, 0 if not f & 1 else 2048)     # flag 1: not for hands, something else turns it
        d = G.num(e, "distance"); o["move"] = s.swing(i, d, G.num(e, "speed") or 100.0, -1.0)
        if d < 0: s.stats["wheels that begin at their end"] = s.stats.get("wheels that begin at their end", 0) + 1; o["kv"]["from_end"] = "1"
        if f & 16: o["kv"]["returnspeed"] = G.num(e, "returnspeed") or o["move"]["speed"]
        n = int(G.num(e, "sounds")); s.lock_sounds(e, o["kv"], "buttons/%s.wav" % BUTTON.get(n, "button9") if n else ""); L = []
        for t, mem in s.var.get(str(e.get("target", "")).strip(), []):
            k = s.cls[mem[0]]
            if k in ("momentary_door", "momentary_rot_button"): s.out(L, "position", t, "setposition")
            else: s.stats["a wheel turns something else: " + k] = s.stats.get("a wheel turns something else: " + k, 0) + 1
        if e.get("target") and str(e["target"]).strip() not in s.var: s.fire(L, i, e["target"], "position")
        s.hold(i, o, "2048"); o["out"] = L; s.mark(i, "handled"); return o

    def follows(s, i, e, f):
        o = s.base(i, "momentary_door"); mv = s.slide(i, G.num(e, "lip"), 100.0, -1.0, float(bool(f & 1)))
        mv["speed"] = round(max(mv["dist"] * 10, 0.1), 4)  # it is where the wheel says, ten times a second (SDK)
        n = int(G.num(e, "movesnd"))
        if 1 <= n <= 10: o["kv"]["noise1"] = s.snd("doors/doormove%d.wav" % n)
        o["move"] = mv; s.mark(i, "handled"); return o

    # ---- things that go round, up and along
    def fanlike(s, i, e, f):
        o = s.base(i, "func_rotating", True, f & 64); sp = abs(G.num(e, "speed")) or 100.0; fr = G.num(e, "fanfriction") / 100 or 1.0
        ax = np.array(s.axis(f, 4, 8, 2), float) * (-1 if G.num(e, "speed") < 0 else 1)
        o["move"] = {"type": "spin", "pivot": G.xyz(G.vec(e.get("origin"))), "axis": G.turn(ax), "max": round(sp, 3), "accel": round(sp * abs(fr) * 10, 3) if f & 16 else 0, "on": bool(f & 1)}
        w = s.fan(e)
        if w:
            at = STATIC if not f & 448 else IDLE if f & 128 else STATIC if f & 256 else NORM
            s.new("ambient_generic", "#%d~s" % i, o["pos"], 0 if f & 1 else 16, {"message": s.snd(w, at), "health": G.num(e, "volume") or 10}); s.also[i] = ["#%d~s" % i]
        if G.num(e, "dmg") or f & 32: o["kv"]["dmg"] = G.num(e, "dmg") or 2
        s.mark(i, "handled"); return o

    def pendulum(s, i, e, f):
        """Swings from where it was drawn to its distance and back: a door that opens and shuts for ever, held by a relay"""
        o = s.base(i, "func_door_rotating", True, f & 8 | 2048 * 0); d = G.num(e, "distance") or 90.0
        o["move"] = s.swing(i, d, (abs(G.num(e, "speed")) or 100.0) / 2, 0.0)       # it is at its full speed only in the middle; half is the mean
        o["name"] = o["name"] or "#%d" % i; r = "#%d~r" % i; damp = G.num(e, "damp") > 0
        L = [] if damp else [{"on": "onfullyclosed", "to": r, "in": "trigger", "arg": "", "delay": 0.02, "times": -1}]
        o["out"] = L; o["kv"]["swing"] = "1"
        s.new("logic_relay", r, None, 2, {"startdisabled": "" if f & 1 else "1"}, [{"on": "ontrigger", "to": o["name"], "in": "open", "arg": "", "delay": 0, "times": -1}])
        if f & 1: s.new("logic_auto", None, None, 1, None, [{"on": "onmapspawn", "to": r, "in": "trigger", "arg": "", "delay": 0.1, "times": -1}])
        if damp: s.stats["pendulums that swing out: one swing"] = s.stats.get("pendulums that swing out: one swing", 0) + 1
        s.also[i] = [r]; s.mark(i, "handled"); return o

    def plat(s, i, e, f):
        c = s.cls[i]; b = s.box(i); change = c.startswith("func_track"); named = s.nm.get(i)
        o = s.base(i, "func_platrot" if c != "func_plat" else "func_plat", True, 0); h = G.num(e, "height")
        if not h and not change: h = max(0.0, float(b[1][2] - b[0][2]) - 6) if b is not None else 0.0
        mv = {"type": "slide", "dir": [0, 0, -1 if h >= 0 else 1], "dist": m(abs(h)), "speed": m(abs(G.num(e, "speed")) or 150.0), "start": (1 if f & 8 else 0) if change else 0 if named else 1, "wait": 3}
        if c != "func_plat": mv.update(type="platrot", pivot=G.xyz(G.vec(e.get("origin"))), axis=G.turn(s.axis(f, 64, 128, 0)), deg=round(G.num(e, "rotation"), 3))
        o["move"] = mv
        for k, w, r, most in (("noise1", "plats/bigmove%d.wav", "movesnd", 2), ("noise2", "plats/bigstop%d.wav", "stopsnd", 2)):
            if 1 <= int(G.num(e, r)) <= most: o["kv"][k] = s.snd(w % int(G.num(e, r)))
        if change:
            for k in ("train", "toptrack", "bottomtrack"): o["kv"][k] = s.ref(e.get(k)) or ""
            if c == "func_trackautochange": o["kv"]["auto"] = "1"   # it sends the train on by itself
            s.mark(i, "handled")
        else: s.mark(i, "handled")
        return o

    def train(s, i, e, f):
        c = s.cls[i]; o = s.base(i, "func_train", True, 0); t, j = s.next_point(e.get("target")); mid = s.middle(i)
        o["move"] = {"type": "track", "pivot": G.xyz(mid), "speed": m(abs(G.num(e, "speed")) or 100.0), "start_speed": 0, "height": 0, "wheels": 0, "orient": 0, "first": j if j is not None else -1}
        if j in s.corner: o["move"]["first"] = -1
        if t: o["kv"]["target"] = t                       # its middle goes to the point, and it never turns (SDK)
        elif e.get("target"): s.dead.append((i, c, "target", str(e["target"]).strip(), "none"))
        go = not s.nm.get(i) or c == "func_guntarget" and f & 1
        if go and t: o["move"]["start_speed"] = o["move"]["speed"]
        for k, w, r, most in (("noise1", "plats/bigmove%d.wav", "movesnd", 2), ("noise2", "plats/bigstop%d.wav", "stopsnd", 2)):
            if 1 <= int(G.num(e, r)) <= most: o["kv"][k] = s.snd(w % int(G.num(e, r)))
        if f & 8: o["kv"]["nosolid"] = "1"
        if G.num(e, "dmg"): o["kv"]["dmg"] = G.num(e, "dmg")
        if any(G.vec(e.get("avelocity"))): o["kv"]["avelocity"] = e["avelocity"]; s.stats["trains that also spin"] = s.stats.get("trains that also spin", 0) + 1
        L = []
        if c == "func_guntarget" and e.get("message"): s.fire(L, i, e["message"], "ondeath", key="message")
        o["out"] = L
        s.mark(i, "handled" if t and s.box(i) is not None else "data", "" if t else "no way to go"); return o

    def tracktrain(s, i, e, f):
        o = s.base(i, "func_tracktrain", True, f & 1); t, j = s.next_point(e.get("target"))
        o["move"] = {"type": "track", "pivot": G.xyz(G.vec(e.get("origin"))), "speed": m(abs(G.num(e, "speed")) or 100.0), "start_speed": m(max(0.0, G.num(e, "startspeed"))), "height": m(G.num(e, "height")),
                     "wheels": m(G.num(e, "wheels") or 50.0), "orient": 2, "first": j if j is not None else -1}
        if t: o["kv"]["target"] = t
        elif e.get("target"): s.dead.append((i, s.cls[i], "target", str(e["target"]).strip(), "none"))
        n = int(G.num(e, "sounds"))
        if 1 <= n <= 6: o["kv"]["noise1"] = s.snd("plats/ttrain%d.wav" % n)
        if f & 8: o["kv"]["nosolid"] = "1"
        if not f & 2: o["kv"]["drive"] = "1"              # you may drive it yourself from its controls
        if G.num(e, "bank"): o["kv"]["bank"] = G.num(e, "bank")
        L = []; end = [str(s.E[k].get("netname")).strip() for k in range(len(s.E)) if s.cls[k] == "path_track" and s.E[k].get("netname") and not s.ids(s.E[k].get("target"))]
        if t and len(set(end)) == 1: s.fire(L, i, end[0], "onarrivedatdestinationnode", key="netname")
        o["out"] = L; s.mark(i, "handled" if t and s.box(i) is not None else "data", "" if t else "no way to go"); return o

    def controls(s, i, e, f):
        """The driver's place: until trains can be driven, E there starts and stops the train"""
        t = next((mem[0] for n, mem in s.var.get(str(e.get("target", "")).strip(), []) if s.cls[mem[0]] == "func_tracktrain"), None)
        if t is None: s.mark(i, "data", "no train"); return s.data(i)
        o = s.base(i, "func_button", False, 1024); o["parent"] = s.own(t); o["pos"] = G.xyz(s.middle(i)); o["kv"]["wait"] = "1"; o["controls"] = s.volume(i)
        o["out"] = [{"on": "onpressed", "to": s.own(t), "in": "toggle", "arg": "", "delay": 0, "times": -1}]; s.mark(i, "partly", "E starts and stops it; no steering of the speed"); return o

    def corner_(s, i, e, f):
        c = s.cls[i]; tr = c == "path_track"; o = s.base(i, "path_track" if tr else "path_corner", True, 0); L = []
        t, j = s.next_point(e.get("target"))
        jump = j is not None and s.cls[j] == "path_corner" and flags(s.E[j]) & 2 and j != i
        if t: o["kv"]["target"] = t
        elif e.get("target"): s.dead.append((i, c, "target", str(e["target"]).strip(), "none"))
        if jump:                                          # "teleport" is said by the point it jumps to; here by the one it leaves: a twin of this point
            tw = "#%d~j" % i; s.new("path_track", tw, o["pos"], 16, {"target": t}); o["kv"]["target"] = tw
        if e.get("speed") and G.num(e, "speed") and i not in s.free: o["kv"]["speed"] = G.num(e, "speed")
        if tr:
            a = s.ref(e.get("altpath"), lambda x: x.startswith("path_"))
            if a: o["kv"]["altpath"] = a
            if f & 0x8000: o["kv"]["alternate"] = "1"
            if f & 1: o["kv"]["disabled"] = "1"
            if e.get("netname"): s.fire(L, i, e["netname"], "ondeadend", key="netname")
        else:
            w = -1.0 if f & 1 else G.num(e, "wait")       # flag 1: it waits here till it is used again
            if w: o["kv"]["wait"] = w
        s.fire(L, i, e.get("message"), "onpass", times=1 if f & (2 if tr else 4) else -1, key="message")
        o["out"] = L; s.mark(i, "handled"); return o

    def belt(s, i, e, f):
        """What stands on it goes along: your middle over its top, between two pushes that swap when it is used (it runs the other way, SDK)"""
        o = s.base(i, "func_brush", True, 0); a = G.angles(e); sp = G.num(e, "speed") or 100.0; b = s.box(i); o["kv"]["belt"] = "%g" % m(sp)
        if b is not None:
            org = np.array(G.vec(e.get("origin"))); lo, hi = b[0] + org, b[1] + org; p, q = G.xyz([lo[0] - 8, lo[1] - 8, hi[2] + 4]), G.xyz([hi[0] + 8, hi[1] + 8, hi[2] + 48])
            vol = [{"lo": [min(x, y) for x, y in zip(p, q)], "hi": [max(x, y) for x, y in zip(p, q)], "planes": []}]
            for k, (nm, back) in enumerate((("~a", 0), ("~b", 180))):
                s.new("trigger_push", "#%d%s" % (i, nm), o["pos"], 1, {"pushdir": "0 %g 0" % (a[1] + back + (180 if sp < 0 else 0)), "speed": abs(sp), "startdisabled": "1" if k else ""}, vol=vol)
            s.also[i] = ["#%d~a" % i, "#%d~b" % i]
        if f & 2: o["kv"]["solidity"] = "1"
        s.mark(i, "handled"); return o

    # ---- brushes
    def wall(s, i, e, f):
        c = s.cls[i]
        if i not in s.part: s.mark(i, "baked"); return None
        o = s.base(i, {"func_wall_toggle": "func_wall_toggle", "func_illusionary_toggle": "func_wall_toggle", "func_illusionary": "func_illusionary"}.get(c, "func_brush"), True, 0)
        if c.endswith("_toggle"): o["flags"] = f & 1
        if s.alt(i):
            n = o["name"] or "#%d" % i; o["name"] = n
            s.new("logic_branch", "#%d~f" % i, None, 0, None, [{"on": a, "to": n, "in": "skin", "arg": b, "delay": 0, "times": -1} for a, b in (("ontrue", "1"), ("onfalse", "0"))])
        if c == "func_illusionary_toggle": o["kv"]["nosolid"] = "1"
        s.mark(i, "handled"); return o

    def breaks(s, i, e, f):
        c = s.cls[i]; push = c == "func_pushable"; mat = MATERIAL[int(G.num(e, "material"))] if 0 <= int(G.num(e, "material")) < len(MATERIAL) else "glass"
        may = not push or bool(f & 128); hard = mat == "glass_strong"
        o = s.base(i, "func_physbox" if push else "func_breakable", True, 0 if push else (f & 7) | (1 if hard else 0))
        if not push and f & 1: o["kv"]["health"] = "0"
        elif may and not hard: o["kv"]["health"] = max(1.0, G.num(e, "health"))
        L = []
        if may: s.then(L, i, "onbreak", times=1)
        if G.num(e, "explodemagnitude"): o["kv"]["explodemagnitude"] = G.num(e, "explodemagnitude")
        if G.num(e, "spawnobject"): o["kv"]["spawnobject"] = int(G.num(e, "spawnobject"))
        if may and mat in BREAK: o["kv"]["soundbreak"] = s.snd(BREAK[mat]); o["kv"]["material"] = mat
        if str(e.get("gibmodel", "")).strip(): o["kv"]["gibmodel"] = low(e, "gibmodel")
        o["out"] = L; s.mark(i, "handled"); return o

    # ---- triggers
    def touch(s, i, e, f):
        c = s.cls[i]; once = c in ("trigger_once", "trigger_autosave") or G.num(e, "wait") < 0
        o = s.base(i, "trigger_once" if once else "trigger_multiple", True, 2 if f & 2 else 1); L = []
        if s.box(i) is None: s.mark(i, "data", "no brush"); return s.data(i)
        o["vol"] = s.volume(i)
        if not once: o["kv"]["wait"] = G.num(e, "wait") or 0.2
        s.then(L, i, "ontrigger")
        w = s.snd(str(e.get("noise", "")))
        if w: s.noise(i, L, "ontrigger", w, o["pos"], "n")
        if e.get("message"): s.message(i, L, "ontrigger", str(e["message"]))
        s.hold(i, o, "off"); o["out"] = L
        if f & 2: s.mark(i, "data", "not for people")
        else: s.mark(i, "handled")
        return o

    def noise(s, i, L, on, key, pos, tag, delay=0.0):
        n = "#%d~%s" % (i, tag); s.new("ambient_generic", n, pos, 48, {"message": key, "health": 10}); s.out(L, on, n, "playsound", "", delay)

    def message(s, i, L, on, title, delay=0.0):
        t = s.words(title); n = "#%d~m" % i
        if t: s.new("env_message", n, None, 0, {"message": t}); s.out(L, on, n, "showmessage", "", delay)
        else: s.stats["texts that aren't in titles.txt"] = s.stats.get("texts that aren't in titles.txt", 0) + 1

    def words(s, title):
        t = s.titles.get(title.strip().lower()); x = t[0] if t else title if " " in title.strip() else ""
        return re.sub(r"\s+", " ", x.replace("\\n", " ")).strip() + ("" if " " in x.strip() else " ") if x.strip() else ""

    def pushes(s, i, e, f):
        o = s.base(i, "trigger_push", True, 1 | (128 if f & 1 else 0)); d = s.way(i)
        a = G.angles(e); o["kv"]["pushdir"] = "-90 0 0" if a == (0.0, -1.0, 0.0) else "90 0 0" if a == (0.0, -2.0, 0.0) else "%g %g %g" % a
        o["kv"]["speed"] = G.num(e, "speed") or 100.0; o["vol"] = s.volume(i)
        if f & 2: o["kv"]["startdisabled"] = "1"
        if o["kv"]["speed"] < 0: o["kv"]["speed"] = -o["kv"]["speed"]; q = [-x for x in d]; o["kv"]["pushdir"] = "%g %g 0" % (-math.degrees(math.asin(max(-1, min(1, q[2])))), math.degrees(math.atan2(q[1], q[0])))
        s.mark(i, "data" if f & 8 else "handled", "not for people" if f & 8 else ""); return o

    def hurts(s, i, e, f):
        o = s.base(i, "trigger_hurt", True, 1 if not f & 8 else 2); L = []; o["vol"] = s.volume(i); o["kv"]["damage"] = G.num(e, "dmg"); o["kv"]["damagetype"] = int(G.num(e, "damagetype"))
        if f & 2: o["kv"]["startdisabled"] = "1"
        s.then(L, i, "onhurtplayer", times=1 if f & 1 else -1); o["out"] = L
        s.mark(i, "data" if f & 8 else "handled", "not for people" if f & 8 else ""); return o

    def teleports(s, i, e, f):
        o = s.base(i, "trigger_teleport", True, 2 if f & 2 else 1); o["vol"] = s.volume(i); t = s.ref(e.get("target"))
        if t: o["kv"]["target"] = t
        elif e.get("target"): s.dead.append((i, s.cls[i], "target", str(e["target"]).strip(), "none"))
        s.hold(i, o, "off"); s.mark(i, "handled" if t and not f & 2 else "data", "" if t else "no place to go"); return o

    def level(s, i, e, f):
        o = s.base(i, "trigger_changelevel", True, 2 if f & 2 else 0); o["vol"] = s.volume(i); o["kv"].update(map=low(e, "map"), landmark=low(e, "landmark"))
        if e.get("changetarget"): o["kv"].update(changetarget=clean(str(e["changetarget"])), changedelay=G.num(e, "changedelay"))
        s.mark(i, "handled"); return o

    def cd(s, i, e, f):
        """Music by track number: the game's own list says which file"""
        n = int(G.num(e, "health")); touch = s.cls[i] == "trigger_cdaudio"; L = []
        o = s.base(i, "trigger_once", True, 1); o["vol"] = s.volume(i) if touch else s.around(i, G.num(e, "radius") or 64)
        s.out(L, "ontrigger", "cd~*", "stopsound"); w = s.track(n); ok = bool(w)
        if ok: s.music(n, w); s.out(L, "ontrigger", "cd~%d" % n, "playsound", "", 0.05)
        o["out"] = L; s.mark(i, "handled" if ok or n <= 0 else "data", "" if ok or n <= 0 else "no such track"); return o

    def track(s, n):
        return s.tracks[n - 1] if 1 <= n <= len(s.tracks) and s.tracks[n - 1] else None

    def music(s, n, w):
        if not any(x["name"] == "cd~%d" % n for x in s.extra): s.new("ambient_generic", "cd~%d" % n, None, 49, {"message": s.snd(w, 0), "health": 10})

    # ---- logic
    def relay(s, i, e, f):
        L = []; o = s.base(i, "logic_relay", True, 2 | (f & 1)); s.then(L, i, "ontrigger", s.state(e)); o["out"] = L; s.mark(i, "handled"); return o

    def auto(s, i, e, f):
        L = []; o = s.base(i, "logic_auto", False, 1); s.then(L, i, "onmapspawn", s.state(e), more=0.1); g = low(e, "globalstate")
        if g: o["kv"]["globalstate"] = g
        o["out"] = L; s.mark(i, "handled"); return o

    def many(s, i, e, f):
        L = []; o = s.base(i, "logic_relay", True, 2 if f & 1 else 0)   # flag 1: it may run several times at once; else it is deaf till its last one is out
        for n, d in sorted(s.manager(e), key=lambda x: x[1]): s.fire(L, i, n, "ontrigger", delay=d, key="multi_manager")
        w = G.num(e, "wait")
        if w: o["kv"]["wait"] = w
        o["out"] = L; s.mark(i, "handled"); return o

    def counts(s, i, e, f):
        L = []; n = int(G.num(e, "count")) or 2; o = s.base(i, "math_counter", True, 0); o["kv"].update(min=0, max=n); s.then(L, i, "onhitmax", times=1); o["out"] = L; s.mark(i, "handled"); return o

    def gcounter(s, i, e, f):
        L = []; o = s.base(i, "math_counter", True, 0); a, z = G.num(e, "frags"), G.num(e, "health"); o["kv"].update(min=min(0, a), max=z, startvalue=a)
        s.then(L, i, "onhitmax", times=1 if f & 1 else -1)
        if f & 2: s.out(L, "onhitmax", "!self", "setvaluenofire", "%g" % a)
        o["out"] = L; s.mark(i, "handled" if z > 0 else "data", "" if z > 0 else "no limit"); return o

    def setcount(s, i, e, f):
        L = []; o = s.base(i, "logic_relay", True, 2)
        for t, mem in s.var.get(str(e.get("target", "")).strip(), []):
            if s.cls[mem[0]] == "game_counter": s.out(L, "ontrigger", t, "setvalue", "%g" % G.num(e, "frags"))
        o["out"] = L; s.mark(i, "handled" if L else "data"); return o

    def dice(s, i, e, f):
        c = s.cls[i]; timed = c == "trigger_random_time" or bool(f & 8); u = c == "trigger_random_unique" or bool(f & 16); L = []
        T = [str(e.get("target%d" % k, "")).strip() for k in range(1, 33)]; T = [t for t in T if t][:16]
        o = s.base(i, "logic_case", not timed, 0)
        for k, t in enumerate(T): s.fire(L, i, t, "oncase%02d" % (k + 1), key="target%d" % (k + 1))
        o["out"] = L
        if timed:
            o["name"] = "#%d" % i; t = "#%d~t" % i; self_on = bool(f & 1)
            s.new("logic_timer", t, None, 0, {"userandomtime": 1, "lowerrandombound": G.num(e, "min_delay", 3) or 0.1, "upperrandombound": G.num(e, "max_delay", 7) or 1, "startdisabled": "" if self_on else "1"},
                  [{"on": "ontimer", "to": o["name"], "in": "pickrandomshuffle" if u else "pickrandom", "arg": "", "delay": 0, "times": 1 if f & 2 else -1}])
            s.also[i] = [t, o["name"]]
        s.mark(i, "handled"); return o

    def retarget(s, i, e, f):
        L = []; o = s.base(i, "logic_relay", True, 2); new, _ = s.next_point(e.get("m_isznewtarget")); d = G.num(e, "delay"); ok = False
        for t, mem in s.var.get(str(e.get("target", "")).strip(), []):
            if s.cls[mem[0]].startswith("path_") and new: s.out(L, "ontrigger", t, "addoutput", "target " + new, d); ok = True
        o["out"] = L; s.mark(i, "handled" if ok else "data", "" if ok else "only a path point can be sent elsewhere"); return o

    def looks_(s, i, e, f):
        """env_render: another way to draw its target. The runtime has "alpha"; what is at 0 is gone but stays solid"""
        L = []; o = s.base(i, "logic_relay", True, 2); mode, amt = int(G.num(e, "rendermode")), int(G.num(e, "renderamt"))
        a = 255 if mode == 0 or f & 2 else max(0, min(255, amt))
        for t, mem in s.var.get(str(e.get("target", "")).strip(), []):
            if s.cls[mem[0]] in ("env_sprite", "env_glow"): s.out(L, "ontrigger", t, "showsprite" if a else "hidesprite")
            else: s.out(L, "ontrigger", t, "alpha", "%d" % a)
        o["out"] = L; o["render"] = {"mode": mode, "amt": amt, "fx": int(G.num(e, "renderfx")), "color": [int(x) for x in G.vec(e.get("rendercolor"))], "keep": f & 15}
        s.mark(i, "partly", "the runtime takes alpha and does nothing with it"); return o

    def glob(s, i, e, f):
        o = s.base(i, "env_global", True, f & 1); o["kv"].update(globalstate=low(e, "globalstate"), initialstate=int(G.num(e, "initialstate"))); s.mark(i, "handled"); return o

    def multi(s, i, e, f):
        """All sources say yes -> its target is used and what hangs on it may work. A branch per source and a listener"""
        n = "ms%d" % i; L = []; src = s.src[i]; g = low(e, "globalstate"); names = ["%s~%d" % (n, k) for k in src.values()] + ([n + "~g"] if g else [])
        o = s.base(i, "logic_branch_listener", True, 0); o["name"] = n; o["called"] = s.nm.get(i)
        for k in names: s.new("logic_branch", k, None, 0, {"initialvalue": 0})
        for k, x in enumerate(names[:16]): o["kv"]["branch%02d" % (k + 1)] = x
        if len(names) > 16: s.stats["multisources with more than 16 sources"] = s.stats.get("multisources with more than 16 sources", 0) + 1
        if g: s.new("logic_auto", None, None, 0, {"globalstate": g}, [{"on": "onmapspawn", "to": n + "~g", "in": "setvalue", "arg": "1", "delay": 0, "times": -1}])
        s.then(L, i, "onalltrue", ON if g else TOG); o["out"] = L; s._ms[i] = o; s.mark(i, "handled"); return o

    def _finish(s):
        for j, l in s.held.items():
            if j not in s._ms or s.truth(j) is True: continue
            L = s._ms[j]["out"]
            for nm, how in l:
                yes, no = ("unlock", "lock") if how == "2048" else ("enable", "disable")
                s.out(L, "onalltrue", nm, yes); s.out(L, "onallfalse", nm, no); s.out(L, "onmixed", nm, no)
        for j, n in s.corner.items(): s.new("path_corner", n, G.xyz(G.vec(s.E[j].get("origin"))), 0, {"target": s.next_point(s.E[j].get("target"))[0] or ""} if s.E[j].get("target") else {})

    # ---- pictures, sounds, texts
    def lamp(s, i, e, f):
        if s.cls[i] == "light_environment": s.mark(i, "baked"); return None
        if not s.nm.get(i) and i not in s.lights: s.mark(i, "baked"); return None
        o = s.base(i, "light", True, f & 1)
        if i in s.lights: o["light"] = s.lights[i]
        if G.num(e, "style"): o["kv"]["style"] = int(G.num(e, "style"))
        if e.get("pattern"): o["kv"]["pattern"] = e["pattern"]
        s.mark(i, "handled" if i in s.lights else "partly", "" if i in s.lights else "no lamp line yet: the switch works, the light doesn't change"); return o

    def sprite(s, i, e, f):
        c = s.cls[i]; o = s.base(i, "env_sprite", True, f & 1 if c == "env_sprite" else 1)
        o["sprite"] = {"file": low(e, "model"), "scale": G.num(e, "scale") or 1.0, "fps": G.num(e, "framerate") or 10.0, "mode": int(G.num(e, "rendermode")), "amt": int(G.num(e, "renderamt")), "fx": int(G.num(e, "renderfx")),
                       "color": [int(x) for x in G.vec(e.get("rendercolor"))], "once": bool(f & 2 and c == "env_sprite")}
        if low(e, "model").endswith(".mdl"): o["model"] = low(e, "model")
        s.mark(i, "partly", "on and off work; Vodka doesn't draw it yet"); return o

    def ambient(s, i, e, f):
        c = s.cls[i]; w = str(e.get("message", "") or "").strip()
        if c == "ambient_music": at, fl = 0, 1 | (16 if f & 1 else 0) | (0 if f & 2 else 32)
        else:
            at = 0 if f & 1 else IDLE if f & 2 else STATIC if f & 4 else NORM if f & 8 else STATIC; fl = f & 1 | (16 if f & 48 else 0) | f & 32
        o = s.base(i, "ambient_generic", True, fl); k = s.speak(w, at) if w[:1] == "!" else s.snd(w, at)
        o["kv"].update(message=k, health=(G.num(e, "health") if c != "ambient_music" else G.num(e, "volume")) or (10 if c == "ambient_music" else 0), pitch=int(G.num(e, "pitch")) or 100)
        if not (f & 32) and G.num(e, "health") == 0 and c != "ambient_music": o["kv"]["health"] = 0
        for a in ("fadein", "fadeout", "preset", "volstart"):
            if G.num(e, a): o["kv"][a] = G.num(e, a)
        s.mark(i, "handled" if w else "data", "" if w else "no sound"); return o

    def speak(s, name, attn=NORM):
        """A sentence of the game's sentences.txt: "!NAME" one, "NAME" any of a group"""
        n = name.strip(); k = "say:" + n.lower() + ("|a%g" % attn if attn != NORM else "")
        if n.strip("!"): s.sounds.setdefault(k, {"say": n, "attn": attn, "vol": 1.0}); return k
        return ""

    def announcer(s, i, e, f):
        g = str(e.get("message", "") or "").strip(); o = s.base(i, "ambient_generic", False, 48); o["name"] = "#%d" % i
        if G.num(e, "preset") or not g: s.mark(i, "data", "its list of sentences is inside the game's program"); return s.data(i)
        o["kv"].update(message=s.speak(g, 0.3), health=G.num(e, "health") or 10)
        s.new("logic_timer", "#%d~t" % i, None, 0, {"userandomtime": 1, "lowerrandombound": 15, "upperrandombound": 135, "startdisabled": "1" if f & 1 else ""}, [{"on": "ontimer", "to": o["name"], "in": "playsound", "arg": "", "delay": 0, "times": -1}])
        s.also[i] = ["#%d~t" % i, o["name"]]; s.mark(i, "handled"); return o

    def room(s, i, e, f):
        n = int(G.num(e, "roomtype")); k = "gold_room_%d" % n; s.scapes[k] = {"loops": [], "randoms": [], "scapes": [], "dsp": n}
        if s.cls[i] == "trigger_sound":
            if not any(x["name"] == k for x in s.extra): s.new("env_soundscape_triggerable", k, None, 0, {"soundscape": k})
            o = s.base(i, "trigger_soundscape", True, 1); o["vol"] = s.volume(i); o["kv"]["soundscape"] = k
        else: o = s.base(i, "env_soundscape", True, 0); o["kv"].update(soundscape=k, radius=G.num(e, "radius") or 128)
        s.mark(i, "partly", "the room is found; the mixer has no echo yet"); return o

    def fade(s, i, e, f):
        o = s.base(i, "env_fade", True, f & 3); o["kv"].update(duration=G.num(e, "duration"), holdtime=G.num(e, "holdtime"), renderamt=G.num(e, "renderamt", 255), rendercolor=e.get("rendercolor", "0 0 0")); s.mark(i, "handled"); return o

    def shake(s, i, e, f):
        o = s.base(i, "env_shake", True, f & 1); o["kv"].update(amplitude=G.num(e, "amplitude"), duration=G.num(e, "duration"), radius=G.num(e, "radius"), frequency=G.num(e, "frequency")); s.mark(i, "handled"); return o

    def title(s, i, e, f):
        o = s.base(i, "env_message", True, 0); L = []; t = s.words(str(e.get("message", "") or "")); o["kv"]["message"] = t; s.then(L, i, "onshowmessage")
        if e.get("messagesound"): s.noise(i, L, "onshowmessage", s.snd(str(e["messagesound"]), 0), o["pos"], "n")
        o["out"] = L; o["title"] = low(e, "message"); s.mark(i, "handled" if t else "data", "" if t else "the text isn't in titles.txt"); return o

    def screen(s, i, e, f):
        o = s.base(i, "game_text", False, f & 1); n = "#%d" % i; o["name"] = n; L = [{"on": "ontrigger", "to": n, "in": "display", "arg": "", "delay": 0, "times": -1}]
        for k in ("x", "y", "effect", "color", "color2", "fadein", "fadeout", "holdtime", "fxtime", "channel"):
            if e.get(k): o["kv"][k] = e[k]
        o["kv"]["message"] = str(e.get("message", "") or "").replace("\\n", " "); o["kv"].setdefault("color", "255 255 255"); s.then(L, i, "ontrigger"); s.also[i] = [n]
        if s.nm.get(i): s.new("logic_relay", s.nm[i], None, 2, None, L)
        s.mark(i, "handled"); return o

    # ---- people, creatures, things
    def scripted(s, i, e, f):
        o = s.base(i, "scripted_sequence", True, 0); L = []; a = str(e.get("m_iszentity", "") or "").strip(); again = bool(f & 16)
        who = s.ids(a) or [k for k, c in enumerate(s.cls) if a and c == a.lower()]
        r = G.num(e, "m_flradius"); org = np.array(G.vec(e.get("origin")))
        if not s.ids(a) and who:
            who = sorted((k for k in who), key=lambda k: float(np.linalg.norm(np.array(G.vec(s.E[k].get("origin"))) - org))); near = [k for k in who if not r or np.linalg.norm(np.array(G.vec(s.E[k].get("origin"))) - org) <= r]; who = near or who[:1]
        play, idle = low(e, "m_iszplay"), low(e, "m_iszidle"); mdl = next((x for x in (s.model(k) for k in who) if x), None); mv = s.looks.move(mdl, play) if s.looks and mdl and play else None
        if mv:                                            # a move can use things by itself: at that moment of it (event 1003 names whom)
            for share, ev, opt in mv["events"]:
                if ev == 1003 and opt: s.fire(L, i, opt, "onbeginsequence", delay=share * mv["s"], times=-1 if again else 1, key="move's event")
            o["kv"]["seconds"] = mv["s"]
        s.then(L, i, "onendsequence", times=-1 if again else 1); o["out"] = L
        fl = [n for b, n in ((16, "repeatable"), (32, "leave_corpse"), (128, "no_interruptions"), (256, "override_ai")) if f & b]
        go = {0: "none", 1: "walk", 2: "run", 4: "jump", 5: "turn"}.get(int(G.num(e, "m_fmoveto")), "none")
        d = {"id": i, "name": s.nm.get(i), "actor": clean(a) if s.ids(a) else a.lower(), "actors": who[:64], "radius": m(r, 3), "pos": o["pos"], "rot": o["rot"], "heading": o["heading"], "go": go, "flags": fl, "repeat": G.num(e, "m_flrepeat"), "out": L}
        if s.ids(a): d["actor"] = s.nm[s.ids(a)[0]]
        if idle: d["idle"] = idle
        if play: d["play"] = play
        if not s.nm.get(i):
            n = o["name"] = d["name"] = "#%d" % i; d["flags"].append("start_on_spawn"); s.new("logic_auto", None, None, 1, None, [{"on": "onmapspawn", "to": n, "in": "beginsequence", "arg": "", "delay": 0.2, "times": -1}])
        elif idle: s.new("logic_auto", None, None, 1, None, [{"on": "onmapspawn", "to": o["name"], "in": "movetoposition", "arg": "", "delay": 0.2, "times": -1}])   # it stands ready, idling, till it is used (SDK)
        if mv is None and play: s.stats["scripts whose move wasn't found"] = s.stats.get("scripts whose move wasn't found", 0) + 1
        for k in who[:64]: s.actor(k, [play, idle])
        if not who: s.stats["scripts without their actor on the map"] = s.stats.get("scripts without their actor on the map", 0) + 1
        s.scripts.append(d); s.mark(i, "handled" if who else "partly", "" if who else "its actor isn't on the map (made later, or gone)"); return o

    def says(s, i, e, f):
        """The words come from the one who speaks: a sound there, and what follows, now; the lips from scenes.json"""
        L = []; a = str(e.get("entity", "") or "").strip(); w = str(e.get("sentence", "") or "").strip(); k = s.speak(w, G.num(e, "attenuation") and {1: IDLE, 2: STATIC, 3: NORM, 4: 0}.get(int(G.num(e, "attenuation")), NORM) or NORM)
        o = s.base(i, "logic_relay", True, 2 | (f & 1)); v = "#%d~v" % i; who = s.ids(a) or [j for j, c in enumerate(s.cls) if a and c == a.lower()][:1]
        if k:
            s.new("ambient_generic", v, o["pos"], 48, {"message": k, "health": min(10, G.num(e, "volume") or 10), "sourceentityname": s.own(who[0]) if who and s.nm.get(who[0]) else ""}); s.out(L, "ontrigger", v, "playsound"); s.also[i] = [v]
        s.then(L, i, "ontrigger"); o["out"] = L
        if s.nm.get(i) is None: s.stats["sentences nobody starts"] = s.stats.get("sentences nobody starts", 0) + 1
        s.speech.append({"id": i, "name": s.nm.get(i), "sentence": k, "actor": s.nm.get(who[0]) if who else a.lower(), "actors": who[:64], "radius": m(G.num(e, "radius"), 3), "duration": G.num(e, "duration"), "refire": G.num(e, "refire"),
                         "flags": [n for b, n in ((1, "once"), (2, "followers_only"), (4, "interrupt"), (8, "with_others")) if f & b], "voice": v, "out": L, "pos": o["pos"]})
        for j in who[:8]: s.actor(j, [])
        s.mark(i, "handled" if k else "data", "" if k else "no sentence"); return o

    def model(s, i):
        w = low(s.E[i], "model").replace("\\", "/")
        if w.endswith(".mdl"): return w
        return s.looks.of(s.cls[i]) if s.looks else None

    def actor(s, i, moves=()):
        if i not in s.actors:
            e = s.E[i]; md = s.model(i); a = G.angles(e)
            s.actors[i] = {"id": i, "class": s.cls[i], "name": s.nm.get(i), **({"model": md} if md else {}), "how": "key" if low(e, "model").endswith(".mdl") else "fgd" if md else "none", "skin": int(G.num(e, "skin")),
                           "body": max(0, int(G.num(e, "body"))), "pos": G.xyz(G.vec(e.get("origin"))), "rot": G.quat(-a[0], a[1], a[2]), "heading": round(a[1] % 360, 2), "flags": flags(e), "there": "start"}
        d = s.actors[i]
        if d.get("model"): s.models.setdefault(d["model"], set()).update(x for x in moves if x)
        return d

    def being(s, i, e, f):
        """A person or a creature. People get a class the runtime puts somebody for (npc_*); creatures and bodies keep theirs"""
        c = s.cls[i]; k = c[8:]; body = k.endswith("_dead") or k.startswith("deadbodies") or k == "hevsuit_dead"; man = k in PERSON and not body and not f & 0x80000000
        o = s.base(i, "npc_" + k if man else c, True, 0); o["kind"] = "person" if man else "body" if body else "creature"; L = []
        d = s.actor(i)
        if (man or body) and "sitting" not in k and "hang" not in k: s.falls(i, o); d["pos"] = o["pos"]
        mv = s.looks.start(d.get("model"), e, body) if s.looks else None
        if mv: d["move"] = mv; s.models[d["model"]].add(mv)
        for x, y in (("model", "model"), ("skin", "skin"), ("body", "body"), ("seq", "move")):
            if d.get(y): o[x] = d[y]
        n = int(G.num(e, "triggercondition")); t = e.get("triggertarget")
        if n and t:
            on = {1: "onseeyouangry", 2: "onhurt", 3: "onhalfhealth", 4: "ondeath", 5: "onsquadmemberdeath", 6: "onsquadleaderdeath", 7: "onhearworld", 8: "onhearyou", 9: "onhearfight", 10: "onseeyou", 11: "onseeyoucalm"}.get(n, "oncondition%d" % n)
            s.fire(L, i, t, on, key="triggertarget"); s.stats["maps wait for a fight: " + on] = s.stats.get("maps wait for a fight: " + on, 0) + 1
        o["out"] = L
        if G.num(e, "health"): o["kv"]["health"] = G.num(e, "health")
        if e.get("netname"): o["kv"]["squad"] = low(e, "netname")
        s.mark(i, "placed" if d.get("model") else "data", "" if d.get("model") else "its model isn't known"); return o

    def maker(s, i, e, f):
        t = low(e, "monstertype"); o = s.base(i); L = []; s.fire(L, i, e.get("target"), "onspawnnpc")
        md = (s.looks.of(t) if s.looks and t else None) or (low(e, "new_model") or None)
        o["maker"] = {"class": t, "model": md, "name": clean(str(e["netname"])) if e.get("netname") else None, "count": int(G.num(e, "monstercount", -1)), "live": int(G.num(e, "m_imaxlivechildren", -1)), "delay": G.num(e, "delay"),
                      "on": bool(f & 1), "one_a_use": bool(f & 4)}
        if md: s.models.setdefault(md, set())
        o["out"] = L; s.mark(i, "data", "the runtime makes nobody yet"); return o

    def thing(s, i, e, f):
        """A model that lies or stands there. Something that is used when you pick it up gets a small touch zone"""
        c = s.cls[i]; md = s.model(i); o = s.base(i); a = []; o["kind"] = "prop"; pick = c.startswith(("item_", "weapon_", "ammo_")) and c != "item_generic"
        for k, d in (("model", md), ("skin", int(G.num(e, "skin"))), ("body", max(0, int(G.num(e, "body")))), ("scale", G.num(e, "scale") if G.num(e, "scale") not in (0, 1) else 0)):
            if d: o[k] = d
        if pick and not f & 0x40000000: s.falls(i, o)
        mv = s.looks.start(md, e, False) if s.looks and md else None
        if mv: o["seq"] = mv
        if md: s.models.setdefault(md, set()).update([mv] if mv else [])
        if G.num(e, "rendermode"): o["render"] = {"mode": int(G.num(e, "rendermode")), "amt": int(G.num(e, "renderamt")), "color": [int(x) for x in G.vec(e.get("rendercolor"))], "fx": int(G.num(e, "renderfx"))}
        if pick and (e.get("target") or e.get("killtarget")):
            L = []; s.then(L, i, "ontrigger"); t = "#%d~p" % i; s.new("trigger_once", None, o["pos"], 1, None, L, vol=s.around(i, 32)); s.mark(i, "handled")
        else: s.mark(i, "placed" if md else "data", "" if md else "its model isn't known")
        return o

    def fx(s, i, e, f):
        """What sparks, glows or blows: metres and seconds, ready for whoever draws it"""
        c = s.cls[i]; o = s.base(i); g = lambda k, d=0.0: G.num(e, k, d); col = [int(x) for x in G.vec(e.get("rendercolor"))]; x = {"kind": c.split("_", 1)[-1], "on": bool(f & 1) or not s.nm.get(i)}
        if c in ("env_beam", "env_lightning"):
            a, b = s.ref(e.get("lightningstart")), s.ref(e.get("lightningend"))
            x.update(at=[a, b], life=g("life"), width=m(g("boltwidth") * 0.1), noise=m(g("noiseamplitude") * 0.1), color=col, amt=int(g("renderamt")), scroll=g("texturescroll"), every=g("striketime"), dmg=g("damage"), radius=m(g("radius")), sprite=low(e, "texture"))
            x["on"] = bool(f & 1) or not s.nm.get(i) and not g("life") > 0 or g("life") > 0 and bool(f & 1)
            for k, bit in (("ring", 16), ("shade_in", 128), ("shade_out", 256), ("sparks_a", 32), ("sparks_b", 64), ("random", 4)):
                if f & bit: x[k] = True
            for n in (e.get("lightningstart"), e.get("lightningend")):
                if n and str(n).strip() not in s.var: s.dead.append((i, c, "beam end", str(n).strip(), "none"))
        elif c == "env_laser": x.update(at=[None, s.ref(e.get("lasertarget"))], width=m(g("width") * 0.1), noise=m(g("noiseamplitude") * 0.1), color=col, amt=int(g("renderamt")), scroll=g("texturescroll"), dmg=g("damage"), sprite=low(e, "texture"))
        elif c == "env_explosion": x.update(size=g("imagnitude"), again=bool(f & 2), on=False, no=[n for b, n in ((1, "damage"), (4, "ball"), (8, "smoke"), (16, "mark"), (32, "sparks")) if f & b])
        elif c == "env_spark": x.update(every=g("maxdelay") or 1.5, on=not f & 32 or bool(f & 64))
        elif c in ("env_shooter", "gibshooter"):
            x.update(count=int(g("m_igibs")), every=g("delay"), speed=m(g("m_flvelocity")), spread=g("m_flvariance"), life=g("m_flgiblife"), model=low(e, "shootmodel"), again=bool(f & 1), on=False)
        else: x["raw"] = {k: v for k, v in e.items() if k not in ("_more", "classname", "targetname", "origin", "angles", "spawnflags") and isinstance(v, str)}
        if low(e, "model").endswith((".spr", ".mdl")): x["model"] = low(e, "model")
        o["fx"] = x; s.mark(i, "data", "no drawing yet"); return o

    def camera(s, i, e, f):
        o = s.base(i, "point_viewcontrol", True, f & 7); L = []; s.then(L, i, "onendfollow"); p = []; n, j = s.next_point(e.get("moveto")); seen = set()
        while n and j not in seen:
            seen.add(j); p.append(n); s.paths_[n] = {"pos": G.xyz(G.vec(s.E[j].get("origin"))), "rot": G.quat(*G.angles(s.E[j])), "wait": G.num(s.E[j], "wait"), "speed": m(G.num(s.E[j], "speed"))}; k = n; n, j = s.next_point(s.E[j].get("target"))
            if n: s.paths_[k]["next"] = n
        d = {"id": i, "class": "point_viewcontrol", "name": s.nm.get(i), "pos": o["pos"], "rot": o["rot"], "look": s.ref(e.get("target")), "path": p, "speed": m(G.num(e, "speed")), "accel": m(G.num(e, "acceleration", 500)), "decel": m(G.num(e, "deceleration", 500)),
             "hold": G.num(e, "wait"), "flags": [n for b, n in ((1, "start_at_player"), (2, "follow_player"), (4, "freeze_player")) if f & b], "out": L}
        s.cameras.append(d); o["out"] = L; o["kv"]["wait"] = G.num(e, "wait"); s.mark(i, "partly", "in scenes.json; the map runtime alone moves no camera"); return o

    def world(s, i, e, f):
        o = s.base(i); o["pos"] = [0, 0, 0]
        for k in ("skyname", "chaptertitle", "gametitle", "startdark", "maxrange", "newunit", "sounds"):
            if e.get(k): o["kv"][k] = e[k]
        L = []
        if e.get("chaptertitle"): s.message(i, L, "onmapspawn", str(e["chaptertitle"]), 1.0)
        n = int(G.num(e, "sounds"))
        if n > 0 and s.track(n): s.music(n, s.track(n)); s.out(L, "onmapspawn", "cd~%d" % n, "playsound", "", 0.5)
        if L: s.new("logic_auto", None, None, 1, None, L)
        s.mark(i, "handled"); return o

    def ladder(s, i, e, f):
        o = s.base(i, "func_ladder", True, 0); o["vol"] = s.volume(i, False); s.mark(i, "partly", "its place is there; climbing isn't"); return o

    def zone(s, i, e, f):
        o = s.data(i)
        if s.box(i) is not None: o["vol"] = s.volume(i)
        s.mark(i, "data"); return o

    def place(s, i, e, f):
        o = s.base(i); s.mark(i, "handled"); return o

    def plain_data(s, i, e, f):
        s.mark(i, "data"); return s.data(i)

    table = {}
    prefix = [("light", lamp), ("monster_furniture", thing), ("monster_", being), ("info_ctf", plain_data), ("item_ctf", plain_data), ("item_", thing), ("weapon_", thing), ("ammo_", thing), ("cycler", thing), ("xen_", thing), ("env_model", thing),
              ("func_tank", plain_data), ("info_player_", place)]
    for _x in FX: prefix.append((_x, fx))
    for _f, _c in ((door, "func_door func_door_rotating func_water"), (button, "func_button func_rot_button button_target"), (wheel, "momentary_rot_button"), (follows, "momentary_door"), (fanlike, "func_rotating"), (pendulum, "func_pendulum"),
                   (plat, "func_plat func_platrot func_trackchange func_trackautochange"), (train, "func_train func_guntarget"), (tracktrain, "func_tracktrain"), (controls, "func_traincontrols"), (corner_, "path_corner path_track"), (belt, "func_conveyor"),
                   (wall, "func_wall func_wall_toggle func_illusionary func_illusionary_toggle func_wall_layered func_seethrough"), (breaks, "func_breakable func_pushable"), (touch, "trigger_once trigger_multiple"), (pushes, "trigger_push"),
                   (hurts, "trigger_hurt"), (teleports, "trigger_teleport"), (level, "trigger_changelevel"), (cd, "trigger_cdaudio target_cdaudio"), (relay, "trigger_relay"), (auto, "trigger_auto"), (many, "multi_manager"), (counts, "trigger_counter"),
                   (gcounter, "game_counter"), (setcount, "game_counter_set"), (dice, "trigger_random trigger_random_unique trigger_random_time"), (retarget, "trigger_changetarget"), (looks_, "env_render"), (glob, "env_global"), (multi, "multisource"),
                   (sprite, "env_sprite env_glow cycler_sprite"), (ambient, "ambient_generic ambient_music"), (announcer, "speaker"), (room, "env_sound trigger_sound"), (fade, "env_fade"), (shake, "env_shake"), (title, "env_message"),
                   (screen, "game_text"), (scripted, "scripted_sequence aiscripted_sequence"), (says, "scripted_sentence"), (maker, "monstermaker squadmaker env_xenmaker"), (thing, "weaponbox world_items ammobox item_generic"), (camera, "trigger_camera"),
                   (world, "worldspawn"), (ladder, "func_ladder"), (place, "info_target info_landmark info_teleport_destination info_intermission trigger_transition"),
                   (zone, "trigger_gravity trigger_monsterjump func_friction trigger_autosave trigger_endsection func_healthcharger func_recharge func_mortar_field func_tankcontrols trigger_playerfreeze trigger_respawn trigger_motion game_zone_player "
                          "player_respawn_zone trigger_xen_return trigger_onsight trigger_look trigger_c4 trigger_security trigger_securityred func_op4mortarcontroller func_monitor"),
                   (plain_data, "game_end game_player_equip game_player_hurt game_score game_team_master player_loadsaved player_weaponstrip player_freeze info_bigmomma trigger_changevalue trigger_copyvalue trigger_condition trigger_setorigin "
                                "trigger_createentity trigger_script trigger_entity_iterator trigger_change_class trigger_changemodel trigger_numericdisplay trigger_vote trigger_setcvar trigger_command trigger_hurt_remote trigger_renameplayer env_state "
                                "scripted_action point_checkpoint path_waypoint calc_position motion_manager info_movewith trigger_anchor game_monstercounter game_player_counter game_achievement info_displacer_earth_target info_displacer_xen_target "
                                "info_pitworm info_monster_goal target_autosave trigger_cameratarget trigger_playercheck trigger_changesky")):
        for _x in _c.split(): table[_x] = _f


def translate(b, name, sha="", **k):
    """(the ents.json document, the Map with its sounds, scripts, actors, models, counts)"""
    M = Map(b, name, sha, **k); M.held, M._ms = {}, {}
    d = M.build(); return d, M
