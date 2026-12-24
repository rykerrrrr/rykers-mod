"""goldlook: which model an entity class has, and what a model's moves are called and do. The class -> model table is the player's own editor
files (.fgd, studio("...")), the mod's own first, then any other GoldSource .fgd on this PC. Hardly any player has one (they come with map editors and a few mods): then
NAMED, the classes of Half-Life and its two expansions whose model has another name; else a model file named like the class. Read only."""
import glob, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.path.insert(2, os.path.join(os.path.dirname(HERE), "goldmount"))
import goldbsp as G, goldmdl

HEAD = re.compile(r"@\w+Class\b([^=\[]*?)=\s*([\w$]+)", re.S)
# the bodies: which of a model's moves the numbers of "pose" mean, by class (SDK); any other class: the model's own lying moves in their order
LIE = {"monster_scientist_dead": "lying_on_back lying_on_stomach dead_sitting dead_hang dead_table1 dead_table2 dead_table3", "monster_barney_dead": "lying_on_back lying_on_side lying_on_stomach",
       "monster_otis_dead": "lying_on_back lying_on_side lying_on_stomach", "monster_hgrunt_dead": "deadstomach deadside deadsitting", "monster_human_grunt_ally_dead": "deadstomach deadside deadsitting",
       "monster_hevsuit_dead": "deadback deadsitting deadstomach deadtable"}
NAMED = dict(x.split("=") for x in """
item_healthkit=w_medkit env_beverage=can weaponbox=w_chainammo op4mortar=mortar monster_cockroach=roach monster_rat=bigrat monster_tripmine=p_tripmine monster_alien_slave=islave monster_alien_slave_dead=islave
monster_alien_grunt=agrunt monster_alien_controller=controller monster_bullchicken=bullsquid monster_ichthyosaur=icky monster_gargantua=garg monster_bigmomma=big_mom monster_tentacle=tentacle2 monster_flyer_flock=aflock
monster_sitting_scientist=scientist monster_hevsuit_dead=player monster_houndeye_dead=houndeye_dead monster_grunt_repel=hgrunt monster_male_assassin=massn monster_assassin_repel=massn monster_human_grunt_ally=hgrunt
monster_human_grunt_ally_dead=hgrunt monster_grunt_ally_repel=hgrunt monster_human_medic_ally=hgrunt_medic monster_human_torch_ally=hgrunt_torch monster_drillsergeant=drill monster_shocktrooper=strooper monster_pitdrone=pit_drone
monster_pitworm_up=pit_worm_up monster_alien_voltigore=voltigore monster_alien_babyvoltigore=baby_voltigore monster_op4loader=loader xen_plantlight=light xen_spore_small=fungus(small) xen_spore_medium=fungus xen_spore_large=fungus(large)
ammo_9mmar=w_9mmarclip ammo_9mmbox=w_chainammo ammo_buckshot=w_shotbox ammo_357=w_357ammobox ammo_crossbow=w_crossbow_clip ammo_rpgclip=w_rpgammo ammo_gaussclip=w_gaussammo ammo_argrenades=w_argrenade ammo_556=w_saw_clip
ammo_762=w_m40a1clip ammo_spore=spore_ammo weapon_handgrenade=w_grenade weapon_tripmine=p_tripmine weapon_snark=w_squeak weapon_hornetgun=w_hgun weapon_m249=w_saw weapon_sniperrifle=w_m40a1 weapon_eagle=w_desert_eagle
weapon_shockrifle=w_shock weapon_sporelauncher=w_spore_launcher weapon_pipewrench=w_pipe_wrench weapon_grapple=w_bgrap weapon_penguin=w_penguinnest item_ctfaccelerator=w_accelerator item_ctfbackpack=w_backpack
item_ctflongjump=w_jumppack item_ctfportablehev=w_porthev item_ctfregeneration=w_health""".split())
_fgd = {}


def fgd(path):
    """{class: model} of one editor file; a class without its own model takes its base's"""
    if path in _fgd: return _fgd[path]
    t = open(path, "rb").read().decode("latin-1"); t = re.sub(r"//[^\n]*", "", t); own, base = {}, {}
    for h, c in HEAD.findall(t):
        c = c.lower(); m = re.search(r'studio\(\s*"([^"]+\.mdl)"', h, re.I)
        if m: own.setdefault(c, m.group(1).replace("\\", "/").lower())
        base.setdefault(c, [x.strip().lower() for m in re.findall(r"base\(([^)]*)\)", h, re.I) for x in m.split(",")])
    def look(c, deep=0): return own.get(c) or next((x for x in (look(b, deep + 1) for b in base.get(c, []) if deep < 6) if x), None)
    _fgd[path] = {c: look(c) for c in base if look(c)}; return _fgd[path]


_every = None


def every_fgd():
    """The editor files on this PC that speak of GoldSource things, once"""
    global _every
    if _every is None:
        _every = []
        for c in G.libraries():
            for deep in range(1, 7):
                for p in sorted(glob.glob(os.path.join(glob.escape(c), "*" + os.sep, *["*" + os.sep] * (deep - 1), "*.fgd"))) if deep < 4 else sorted(glob.glob(os.path.join(glob.escape(c), "*Half-Life*", *["*"] * (deep - 1), "*.fgd"))):
                    try:
                        if os.path.getsize(p) < 8 << 20 and len([k for k in fgd(p) if k.startswith("monster_")]) > 5 and p not in _every: _every.append(p)
                    except (OSError, ValueError): pass
        _every.sort(key=lambda p: -len(fgd(p)))
    return _every


class Looks:
    def __init__(s, game, files, others=True):
        s.F, s.mdl, s.why = files, {}, {}; mine = [os.path.join(d, f) for d in game.dirs for f in sorted(os.listdir(d)) if f.lower().endswith(".fgd")]
        s.tabs = [fgd(p) for p in mine] + ([fgd(p) for p in every_fgd() if p not in mine] if others else [])
        s.stems = {k.rsplit("/", 1)[1][:-4]: k for k in files.list("models/", ".mdl") if k.count("/") == 1}

    def of(s, c):
        """A class -> a model that is there, or None"""
        c = c.lower()
        if c in s.why: return s.why[c]
        got = next((t[c] for t in s.tabs if t.get(c) and s.F.path(t[c]) and "/vhe-" not in t[c]), None) or (s.stems.get(NAMED[c]) if c in NAMED else None)
        if not got:
            for pre, forms in (("monster_", ("%s",)), ("weapon_", ("w_%s",)), ("ammo_", ("w_%s", "w_%sclip")), ("item_", ("w_%s", "%s")), ("xen_", ("%s",))):
                if c.startswith(pre):
                    k = re.sub(r"_(dead|repel)$", "", c[len(pre):]); got = next((s.stems[f % x] for x in (k, k.replace("_", ""), k.replace("human_", "h")) for f in forms if f % x in s.stems), None)
                    if not got and c[len(pre):] != k: got = s.of(pre + k)
                    break
        s.why[c] = got; return got

    def model(s, p):
        if p not in s.mdl:
            try: s.mdl[p] = goldmdl.Model(p, s.F.read)
            except (ValueError, IndexError, __import__("struct").error) as e: s.mdl[p] = None; s.why[p] = str(e)
        return s.mdl[p]

    def move(s, p, name):
        m = s.model(p) if p else None; q = m.seq(name) if m else None
        return m.about(q) if q else None

    def start(s, p, e, body=False):
        """The name of the move a thing begins with"""
        m = s.model(p) if p else None
        if not m or not m.seqs: return None
        n = next((str(e[k]).strip().lower() for k in ("sequencename", "m_iszsequence_on", "m_iszsequence_off", "m_iszsequence") if e.get(k)), "")
        q = m.seq(n) if n else None
        if q is None and str(e.get("sequence", "")).strip() and int(G.num(e, "sequence")) < len(m.seqs) and int(G.num(e, "sequence")) >= 0: q = m.seqs[int(G.num(e, "sequence"))]
        if q is None and body:
            k = int(G.num(e, "pose")); t = [x for x in (m.seq(y) for y in LIE.get(str(e.get("classname", "")).lower(), "").split()) if x] or [x for x in m.seqs if x.name.startswith(("lying", "dead"))]
            q = t[k] if 0 <= k < len(t) else t[0] if t else None
        if q is None: q = next((x for x in m.seqs if x.activity == "ACT_IDLE"), None) or next((x for x in m.seqs if x.name.startswith("idle")), m.seqs[0])
        return q.name
