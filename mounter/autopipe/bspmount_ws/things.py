"""Things a map places by entity class instead of as a prop: chargers, crates, health kits, weapons, mines, turrets, thumpers, vehicles...
dress(bsp, fs) reads the entities and fills in what the engine's code knows and the map doesn't say: the model of a class without a model key
(public Source SDK 2013 code and the games' own FGDs), what can't be seen when the map loads, and the parts of a model that move by themselves.
bsp.entities() gives the dressed list from then on, so every step sees the same. Goes by class and keyvalues only, never by a map's or a thing's name.
Keys it adds: model; _thing "solid" | "pickup"; _unseen; _later (a point_template makes it); _bones; _of (the entity this is a part of)."""
import re, struct
import numpy as np
from .nums import atof, floats

I, W, P, C = "models/items/", "models/weapons/", "models/props_combine/", "models/combine_turrets/"
PICKUP = {   # small, never solid
    "item_healthkit": I + "healthkit", "item_healthvial": "models/healthvial", "item_battery": I + "battery", "item_ammo_pistol": I + "boxsrounds",
    "item_ammo_pistol_large": I + "boxsrounds", "item_box_srounds": I + "boxsrounds", "item_large_box_srounds": I + "boxsrounds",
    "item_ammo_smg1": I + "boxmrounds", "item_ammo_smg1_large": I + "boxmrounds", "item_box_mrounds": I + "boxmrounds", "item_large_box_mrounds": I + "boxmrounds",
    "item_ammo_ar2": I + "combine_rifle_cartridge01", "item_ammo_ar2_large": I + "combine_rifle_cartridge01", "item_box_lrounds": I + "combine_rifle_cartridge01",
    "item_large_box_lrounds": I + "combine_rifle_cartridge01", "item_ammo_357": I + "357ammo", "item_ammo_357_large": I + "357ammobox",
    "item_ammo_crossbow": I + "crossbowrounds", "item_box_buckshot": I + "boxbuckshot", "item_rpg_round": W + "w_missile_closed", "item_ml_grenade": W + "w_missile_closed",
    "item_ammo_smg1_grenade": I + "ar2_grenade", "item_ar2_grenade": I + "ar2_grenade", "item_ammo_ar2_altfire": I + "combine_rifle_ammo01",
    "weapon_357": W + "w_357", "weapon_alyxgun": W + "w_alyx_gun", "weapon_annabelle": W + "w_annabelle", "weapon_ar2": W + "w_irifle", "weapon_bugbait": W + "w_bugbait",
    "weapon_crossbow": W + "w_crossbow", "weapon_crowbar": W + "w_crowbar", "weapon_frag": I + "grenadeammo", "weapon_physcannon": W + "w_physics",
    "weapon_physgun": W + "w_physics", "weapon_pistol": W + "w_pistol", "weapon_rpg": W + "w_rocket_launcher", "weapon_shotgun": W + "w_shotgun", "weapon_smg1": W + "w_smg1",
    "weapon_stunstick": W + "w_stunbaton", "weapon_slam": W + "w_slam", "weapon_medkit": W + "w_medkit", "weapon_citizenpackage": W + "w_package",
    "weapon_citizensuitcase": W + "w_suitcase_passenger", "weapon_striderbuster": "models/magnusson_device", "npc_grenade_frag": W + "w_grenade", "npc_tripmine": W + "w_slam",
    "prop_coreball": P + "coreball", "item_suit": I + "hevsuit"}   # you walk through a suit, too: it is there to be taken
SOLID = {
    "item_healthcharger": P + "health_charger001", "item_suitcharger": P + "suit_charger001", "item_item_crate": I + "item_item_crate",
    "combine_mine": P + "combine_mine01", "npc_turret_floor": C + "floor_turret", "npc_turret_ceiling": C + "ceiling_turret", "npc_turret_ground": C + "ground_turret",
    "npc_combine_camera": "models/combine_camera/combine_camera", "prop_thumper": P + "combinethumper002", "prop_vehicle_airboat": "models/airboat",
    "prop_vehicle_jeep": "models/buggy", "prop_vehicle_prisoner_pod": "models/vehicles/prisoner_pod", "prop_vehicle_choreo_generic": "models/vehicles/prisoner_pod",
    "grenade_helicopter": "models/combine_helicopter/helicopter_bomb01", "physics_cannister": "models/fire_equipment/w_weldtank", "env_headcrabcanister": P + "headcrabcannister01b"}
X, V = "models/props_xen/", "models/props_vehicles/"
BM_PICKUP = {   # Black Mesa: other models for some of the same classes, and its own classes
    "item_healthkit": W + "w_medkit", "item_battery": W + "w_battery", "item_ammo_357": W + "w_357ammobox", "item_ammo_crossbow": W + "w_crossbow_clip",
    "item_weapon_357": W + "w_357", "item_weapon_crowbar": W + "w_crowbar", "item_weapon_crossbow": W + "w_crossbow", "item_weapon_frag": W + "w_grenade",
    "item_weapon_glock": W + "w_glock", "item_weapon_gluon": W + "w_egon_pickup", "item_weapon_hivehand": W + "w_hgun", "item_weapon_mp5": W + "w_mp5",
    "item_weapon_shotgun": W + "w_shotgun", "item_weapon_rpg": W + "w_rpg", "item_weapon_satchel": W + "w_satchel", "item_weapon_snark": "models/xenians/snarknest",
    "item_weapon_tau": W + "w_gauss", "item_weapon_tripmine": W + "w_tripmine", "item_ammo_glock": W + "w_9mmclip", "item_ammo_energy": W + "w_gaussammo",
    "item_ammo_mp5": W + "w_9mmarclip", "item_ammo_shotgun": W + "w_shotbox", "item_grenade_mp5": W + "w_argrenade", "item_grenade_rpg": W + "w_rpgammo",
    "item_ammo_canister": W + "w_weaponbox", "item_longjump": W + "w_longjump", "item_tow_missile": "models/props_marines/tow_missile_projectile",
    "grenade_satchel": W + "w_satchel", "grenade_tripmine": W + "w_tripmine", "prop_flare": "models/props_junk/flare", "item_suit": "models/props_am/hev_suit"}
BM_SOLID = {
    "item_healthcharger": "models/props_blackmesa/health_charger", "item_suitcharger": "models/props_blackmesa/hev_charger",
    "item_crate": I + "item_item_crate", "npc_plantlight": X + "xen_protractinglight", "npc_plantlight_stalker": X + "xen_plantlightstalker",
    "npc_puffballfungus": X + "xen_puffballfungus", "npc_xentree": X + "foliage/hacker_tree", "npc_sentry_ceiling": "models/npcs/sentry_ceiling",
    "npc_sentry_ground": "models/npcs/sentry_ground", "npc_xenturret": X + "xen_turret", "nihilanth_pylon": X + "nil_pylon", "misc_xen_healing_pylon": X + "nil_pylon",
    "prop_xen_grunt_pod": X + "agruntpod", "prop_xen_grunt_pod_dynamic": X + "agruntpod", "prop_xen_int_barrel": X + "interloper/int_barrel",
    "prop_barrel_cactus": X + "foliage/xen_barrel_cactus", "prop_barrel_cactus_semilarge": X + "foliage/xen_barrel_cactus_semilarge",
    "prop_barrel_cactus_adolescent": X + "foliage/xen_barrel_cactus_adolescent", "prop_barrel_cactus_infant": X + "foliage/xen_barrel_cactus_infant",
    "prop_barrel_cactus_exploder": X + "foliage/xen_barrel_cactus_exploder", "prop_barrel_interloper": X + "interloper/int_cyst_large",
    "prop_barrel_interloper_small": X + "interloper/int_cyst_small", "env_mortar_controller": "models/props_st/airstrike_map", "npc_abrams": V + "abrams", "npc_lav": V + "lav",
    "prop_retinalscanner": "models/props_lab/retinalscanner", "env_xen_pushpad": "models/xenians/jump_pad", "prop_train_awesome": V + "oar_awesome_tram",
    "prop_train_apprehension": V + "oar_tram", "prop_surgerybot": "models/props_questionableethics/qe_surgery_bot_main", "env_xen_healpool": X + "xen_healingpool_full",
    "prop_hev_charger": X + "xen_charger_crystal", "prop_radiation_charger": X + "xen_charger_crystal", "prop_web_burnable": X + "gonarch/gonarch_web_test"}
FALLS = {"item_item_crate", "item_crate", "combine_mine", "npc_turret_floor", "npc_sentry_ground"}   # and every item_ and weapon_ that isn't solid
MOST_FALL = 256   # inches
AMMO = ("pistol", "smg1", "ar2", "rockets", "buckshot", "grenade", "smg1", "smg1", "ar2", "smg2")   # item_ammo_crate, AmmoType 0..9
PROPS = ("prop_physics", "prop_physics_multiplayer", "prop_physics_override", "prop_dynamic", "prop_dynamic_override", "prop_door_rotating", "prop_ragdoll", "prop_detail")   # drawn since before
LEAVE = ("npc_", "monster_", "generic_actor", "cycler_actor", "cycler_flex", "misc_dead_", "func_", "info_", "filter_", "env_", "trigger_", "logic_", "point_", "ai_", "scripted_",
         "game_", "path_", "keyframe_", "move_", "light", "undefined", "item_dynamic_resupply", "prop_static", "hammer_")   # people and creatures come later; the rest draws nothing
ASK = ("npc_furniture", "monster_generic", "cycler")   # a thing or a body: its bones say
BODY = re.compile(rb"valvebiped|bip01|bip_head", re.I)
LUA = re.compile(r"""^\s*(?:ENT\.Model|SWEP\.WorldModel)\s*=\s*(?:Model\s*\(\s*)?["']([^"']+\.mdl)["']""", re.M | re.I), re.compile(r"""^[^\n-]*:SetModel\s*\(\s*["']([^"']+\.mdl)["']""", re.M | re.I)
THUMP = {"soundloop": "coast.thumper_ambient", "soundstart": "coast.thumper_startup", "soundstop": "coast.thumper_shutdown", "soundtop": "coast.thumper_top", "sounddust": "coast.thumper_dust"}


def body(m):
    """a person or a creature: a skeleton of one, or a model made of flesh (a crow has no such bones)"""
    o = int.from_bytes(m[308:312], "little")
    return bool(BODY.search(m)) or 312 <= o < len(m) and m[o:m.find(b"\0", o)].lower() in (b"flesh", b"alienflesh", b"bloodyflesh", b"zombieflesh", b"antlion")


def num(e, k, d=0.0):
    return atof(e[k]) if e.get(k) not in (None, "") else d


def scale(e):
    s = num(e, "modelscale", 1.0)
    return round(s, 4) if 0.01 <= s <= 100 else 1.0


def unseen(e, asked):
    """Not to be seen when the map loads. One that starts off and has a name some output calls stays: the game hides and shows it."""
    m = int(num(e, "rendermode"))
    return m == 10 or (m and e.get("renderamt") not in (None, "") and num(e, "renderamt") <= 0) or bool(int(num(e, "effects")) & 32) or \
        bool(num(e, "startdisabled") and not asked)


def ghost(fs, m):
    """A model that draws nothing: none of its materials exists, or all of them only add light (black ones). Maps hang voices and cameras on such."""
    from hl2mount.mdl import MDL
    try:
        M = MDL(fs.read(m)); n = 0
        for t in M.textures:
            f = [x for x in (re.sub(r"[\\/]+", "/", "materials/%s/%s.vmt" % (c, t)).lower() for c in M.cdtextures) if fs.has(x)]
            if f and not re.search(rb'"?\$additive"?\s+"?1', fs.read(f[0]) or b"", re.I):
                return False
            n += 1
        return n > 0
    except (ValueError, struct.error, IndexError, TypeError, AttributeError):
        return False


def lua_model(fs, c):
    """A Garry's Mod class of an addon or a mode: the model its own script names. The script is read as text, never run."""
    if not re.fullmatch(r"[a-z0-9_\-]+", c):
        return None
    roots = [""]
    for s in fs.sources:
        if s.kind == "dir":
            import glob, os
            roots += ["gamemodes/%s/entities/" % os.path.basename(p) for p in sorted(glob.glob(os.path.join(glob.escape(s.obj), "gamemodes", "*")))[:64]]
        elif s.kind == "vpk" and "garrysmod" in s.label.lower():
            roots += sorted({"/".join(p.split("/")[:2]) + "/entities/" for p in s.list("gamemodes/")})[:64]
    for r in dict.fromkeys(roots):
        for d in ("entities/", "weapons/") if r else ("lua/entities/", "lua/weapons/"):
            for f in (c + ".lua", c + "/shared.lua", c + "/init.lua"):
                b = fs.read(r + d + f)
                t = b.decode("utf-8", "replace") if b else ""
                for rx in LUA:
                    m = rx.search(t)
                    if m:
                        return m.group(1)
    return None


class Dresser:
    def __init__(self, fs):
        self.fs, self.bm, self.lua, self.body, self.mdl, self.none = fs, fs.has("models/xenians/snarknest.mdl"), {}, {}, {}, {}

    def is_body(self, m):
        if m not in self.body:
            self.body[m] = body(self.fs.read(m) or b"")
        return self.body[m]

    def is_ghost(self, m):
        if m not in self.none:
            self.none[m] = ghost(self.fs, m)
        return self.none[m]

    def model(self, e, c):
        """(model, solid | pickup) or None: not a thing that is drawn"""
        own = e.get("model", "").strip().replace("\\", "/")
        own = own if own.lower().endswith(".mdl") else ""
        pick = (self.bm and BM_PICKUP.get(c)) or PICKUP.get(c)
        solid = (self.bm and BM_SOLID.get(c)) or SOLID.get(c)
        if c == "item_ammo_crate" and not own:
            k = int(num(e, "ammotype")); solid = I + "ammocrate_" + AMMO[k if 0 <= k < len(AMMO) else 0]
        if c == "item_item_crate":
            own = ""   # never its own (the code sets it)
            if int(num(e, "crateappearance")) == 1 and self.fs.has(I + "item_beacon_crate.mdl"):
                solid = I + "item_beacon_crate"
        if c == "env_headcrabcanister" and not int(num(e, "spawnflags")) & 0x1000:   # not yet come down
            return None
        if pick or solid:
            m = own or (pick or solid) + ".mdl"
            return (m, "pickup" if pick else "solid") if self.fs.has(m) else None
        if c in ASK or (own and not c.startswith(LEAVE)):
            return (own, "solid") if own and self.fs.has(own) and not self.is_body(own.lower()) else None
        if own or c.startswith(LEAVE) or not (c.startswith(("item_", "weapon_", "ttt_", "gmod_", "sent_", "ent_", "gmt_")) or "_" in c):
            return None
        if any(s.kind == "dir" and "garrysmod" in s.obj.lower() for s in self.fs.sources):
            if c not in self.lua:
                self.lua[c] = lua_model(self.fs, c)
            m = self.lua[c]
            if m and self.fs.has(m) and not self.is_body(m.lower()):
                return m, "pickup" if c.startswith(("item_", "weapon_")) or "ammo" in c else "solid"
        return None

    def beat(self, m):
        """What moves by itself in a model's first sequence, when it only goes to and fro along one line:
        [(bone, direction, [metres a frame])], frames a second, [when it is at its end, at its top] (0..1 of the round), or None"""
        if m not in self.mdl:
            self.mdl[m] = None
            try:
                self.mdl[m] = self._beat(m)
            except (ValueError, struct.error, IndexError):
                pass   # it stands still then, in one piece
        return self.mdl[m]

    def _beat(self, m):
        from hl2mount import pose
        d = self.fs.read(m)
        u = lambda f, o: struct.unpack_from(f, d, o)
        si, ai = u("<i", 192)[0], u("<i", 184)[0]
        a = ai + 100 * u("<h", si + u("<i", si + 60)[0])[0]
        fps, _f, n = u("<fii", a + 8)
        if not 2 <= n <= 400 or not 1 <= fps <= 120:
            return None
        F = [pose.bones(d, self.fs.read, None, k, True) for k in range(n)]
        F = np.array(F) @ np.linalg.inv(F[0])[None]
        out = []
        for b in range(F.shape[1]):
            T = F[:, b, :3, 3]; T = T - T[0]
            far = T[np.argmax(np.abs(T).sum(1))]; l = float(np.linalg.norm(far))
            if np.abs(F[:, b, :3, :3] - np.eye(3)).max() > 2e-3:
                return None
            if l < .5:
                continue
            w = far / l; s = T @ w
            if np.abs(T - s[:, None] * w).max() > .1:
                return None
            out.append((b, [round(float(x), 5) for x in w], [round(float(x) * .0254, 4) for x in s]))
        ev = sorted(u("<f", si + u("<i", si + 28)[0] + 80 * k)[0] for k in range(min(u("<i", si + 24)[0], 16)))
        low = int(np.argmax(np.abs(np.array([o[2] for o in out])).sum(0) < 1e-3 * n) or n - 1) if out else 0
        return (out, float(fps), [round(ev[-1], 4), round(ev[0], 4)] if len(ev) > 1 else [round(low / n, 4), 0]) if out else None


def start_kit(E, made):
    """names of what the map itself makes on you as it starts (a suit, guns, ammo): the game puts that in your hands at once, so it never lies there"""
    from . import parts
    T = {e.get("targetname", "").strip().lower(): e for e in E if e.get("classname", "").lower() == "point_template"}
    by = {o["to"] for a in E if a.get("classname", "").lower() == "logic_auto" for o in parts.outputs(a) if o["in"] == "forcespawn"}
    you = [floats(e.get("origin")) for e in E if e.get("classname", "").lower() == "info_player_start"]
    kit = {str(v).strip().lower() for t in by if t in T for k, v in T[t].items() if re.fullmatch(r"template\d\d", k)} & made
    near = lambda e: any(abs(a[0] - b[0]) < 96 and abs(a[1] - b[1]) < 96 and abs(a[2] - b[2]) < 96 for a in [floats(e.get("origin"))] for b in you)
    return lambda e, n: n in kit and near(e)


class Under:
    """What is solid under a thing, in the map's inches: brushes, solid brush entities, ground, static props and the solid things (their collision shapes)"""
    def __init__(self, bsp, fs, E, spots):
        import os, sys
        sys.path.append(os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "colmount", "tools"))
        import solids
        from .collision import model_brushes, brush_planes
        from .world import disp_geometry, angle_matrix
        self.S, self.M, self.R, self.spots = solids, solids.Models(fs), angle_matrix, spots
        N, D, at, self.wet = [], [], [0], []
        def brushes(mi, org, R):
            for bi in model_brushes(bsp, mi):
                c = int(bsp.brushes[bi]["contents"])
                if not c & 0x403B:   # solid, window, grate, slime, water, moveable
                    continue
                n, d, _ = brush_planes(bsp, bi)
                if len(n):
                    n = n.astype(float) @ R.T; N.append(n); D.append(d.astype(float) + n @ org); at.append(at[-1] + len(n)); self.wet.append(not c & 0x400B)
        brushes(0, np.zeros(3), np.eye(3)); self.T, self.O = [], []
        for di in range(len(bsp.dispinfo)):
            g = disp_geometry(bsp, di, lambda s: None)
            if g is not None:
                self.tris(np.asarray(g[0], float)[g[3]], -1)
        for p in bsp.static_props()[0]:
            if p["solid"]:
                self.put(p["model"], p["origin"], p["angles"], 1, p["solid"] != 6, -1)
        for i, e in enumerate(E):
            m, c = e.get("model", ""), e.get("classname", "").lower()
            if e.get("_later") or e.get("_unseen"):
                continue
            if m.startswith("*") and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models):
                if solids.solid_brush_entity(e):
                    brushes(int(m[1:]), np.array(floats(e.get("origin"))), angle_matrix(*floats(e.get("angles"))))
            elif (e.get("_thing") == "solid" or (c in PROPS and c not in ("prop_ragdoll", "prop_detail"))) and num(e, "solid", 6) and not falls(e, c) and not (c.startswith("prop_dynamic") and int(num(e, "spawnflags")) & 256):
                self.put(m, floats(e.get("origin")), floats(e.get("angles")), scale(e), num(e, "solid", 6) == 2, i)
        self.N, self.D, self.at, self.wet = (np.concatenate(N), np.concatenate(D), np.array(at[:-1]), np.array(self.wet)) if N else (None, None, None, None)

    def tris(self, A, i):   # only what lies in the column of some thing
        lo, hi = A.min((0, 1)), A.max((0, 1))
        if ((self.spots[:, 0] > lo[0] - 64) & (self.spots[:, 0] < hi[0] + 64) & (self.spots[:, 1] > lo[1] - 64) & (self.spots[:, 1] < hi[1] + 64) & (self.spots[:, 2] > lo[2] - 64)).any():
            self.T.append(A); self.O.append(np.full(len(A), i))

    def put(self, m, org, ang, s, box, i):
        for P, t in self.M.hulls(m, box) or []:
            self.tris((np.asarray(P, float) * s @ self.R(*ang).T + np.array(org, float))[t], i)

    def ready(self):
        self.A = np.concatenate(self.T) if self.T else np.zeros((0, 3, 3)); self.lo, self.hi = self.A.min(1), self.A.max(1)

    def top(self, x, y, z):
        """the highest solid surface at (x, y) not above z, the highest water there, and whether the point itself is in a wall"""
        best, water, stuck = -np.inf, -np.inf, False
        if self.N is not None:
            a = self.D - self.N[:, 0] * x - self.N[:, 1] * y; nz = self.N[:, 2]; flat = np.abs(nz) < 1e-5
            with np.errstate(divide="ignore", invalid="ignore"):
                h = np.where(flat, 0, a / nz)
            up = np.minimum.reduceat(np.where(nz >= 1e-5, h, np.inf), self.at); dn = np.maximum.reduceat(np.where(nz <= -1e-5, h, -np.inf), self.at)
            ok = np.logical_and.reduceat(~flat | (a >= 0), self.at) & (up > dn) & np.isfinite(up)
            stuck = bool((ok & ~self.wet & (up > z) & (dn < z)).any())
            for w in (False, True):
                k = up[ok & (self.wet == w) & (up <= z)]
                if len(k) and w: water = float(k.max())
                elif len(k): best = float(k.max())
        k = (self.lo[:, 0] <= x) & (self.hi[:, 0] >= x) & (self.lo[:, 1] <= y) & (self.hi[:, 1] >= y) & (self.lo[:, 2] <= z)
        if k.any():
            A = self.A[k]; u, v = A[:, 1] - A[:, 0], A[:, 2] - A[:, 0]; det = u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]; ok = np.abs(det) > 1e-9
            A, u, v, det = A[ok], u[ok], v[ok], det[ok]; px, py = x - A[:, 0, 0], y - A[:, 0, 1]
            s, t = (px * v[:, 1] - py * v[:, 0]) / det, (u[:, 0] * py - u[:, 1] * px) / det
            h = (A[:, 0, 2] + s * u[:, 2] + t * v[:, 2])[(s >= -1e-6) & (t >= -1e-6) & (s + t <= 1 + 1e-6)]; h = h[h <= z]
            if len(h): best = max(best, float(h.max()))
        return best, water, stuck

    def shape(self, e, fs):
        h = self.M.hulls(e["model"])
        P = np.concatenate([p for p, t in h]) if h else np.array([[b[3 * (k >> i & 1) + i] for i in range(3)] for b in [struct.unpack_from("<6f", fs.read(e["model"]), 104)] for k in range(8)])
        return np.asarray(P, float) * scale(e) @ self.R(*floats(e.get("angles"))).T + np.array(floats(e.get("origin")))


def falls(e, c):
    """The game lets it drop as the map starts. Not one that is held (items and guns: flag 1, crates: 1 asleep, 8 no motion) or tied to something."""
    if not e.get("_thing") or e.get("_later") or e.get("_unseen") or e.get("parentname"):
        return False
    return (c in FALLS or (e["_thing"] == "pickup" and c.startswith(("item_", "weapon_")))) and not int(num(e, "spawnflags")) & (9 if "crate" in c else 1 if c.startswith(("item_", "weapon_")) else 0)


def settle(bsp, fs, E):
    """Mappers place things a hand above the ground and the game drops them as the map starts: straight down here, onto what is solid, the lowest first.
    One that stands in something, or has nothing within MOST_FALL under it, stays where the map says."""
    L = [(floats(e.get("origin")), i) for i, e in enumerate(E) if falls(e, e.get("classname", "").lower())]
    if not L or not hasattr(bsp, "brushes"):
        return 0
    U = Under(bsp, fs, E, np.array([o for o, i in L], float)); U.ready(); n = 0
    for o, i in sorted(L, key=lambda x: (x[0][2], x[1])):
        e = E[i]; P = U.shape(e, fs); lo, hi = P.min(0), P.max(0); m = (lo + hi) / 2; h = (hi - lo) / 2
        if not np.isfinite(P).all():
            continue
        low = P[P[:, 2] < lo[2] + 1][:12]
        pts = [(m[0] + a * h[0], m[1] + b * h[1], lo[2]) for a, b in ((0, 0), (.7, .7), (-.7, .7), (.7, -.7), (-.7, -.7))] + [tuple(p + (m - p) * .05)[:2] + (p[2],) for p in low]
        got = [(z, *U.top(x + .013, y + .017, max(m[2], lo[2] + .5))) for x, y, z in pts]
        if got[0][3]:
            continue
        gap = min(z - t for z, t, w, _ in got); wet = max(w for z, t, w, _ in got)
        if np.isfinite(wet) and wet > lo[2] - gap:   # it swims, half under
            gap = min(gap, lo[2] + h[2] - wet)
        if .25 < gap <= MOST_FALL:
            e["origin"] = "%.7g %.7g %.7g" % (o[0], o[1], o[2] - gap); P = P - [0, 0, gap]; n += 1
        if e["_thing"] == "solid":   # the next one may stand on it
            for Q, t in U.M.hulls(e["model"]) or []:
                U.tris((np.asarray(Q, float) * scale(e) @ U.R(*floats(e.get("angles"))).T + np.array(floats(e["origin"])))[t], i)
            U.ready()
    return n


def dress(bsp, fs):
    from . import parts
    E = bsp.entities()
    if getattr(bsp, "dressed", None) is not None:
        return E
    D = Dresser(fs)
    exact, pre, _ = parts._targets(E)
    made = set()
    for e in E:
        if e.get("classname", "").lower() == "point_template" and not int(num(e, "spawnflags")) & 1:
            made |= {str(v).strip().lower() for k, v in e.items() if re.fullmatch(r"template\d\d", k)}
    made.discard("")
    stars = tuple(x[:-1] for x in made if x.endswith("*") and len(x) > 1)
    more = []; kit = start_kit(E, made)
    for i, e in enumerate(E):
        c, n = e.get("classname", "").lower(), e.get("targetname", "").strip().lower()
        if not c or c == "worldspawn":
            continue
        if n and (n in made or (stars and n.startswith(stars))) and c not in ("point_template", "info_landmark", "logic_auto") and not c.startswith(("npc_", "info_player")):
            e["_later"] = True
        if e.get("model", "").startswith("*"):
            continue
        if c not in PROPS:
            got = D.model(e, c)
            if not got:
                continue
            e["model"], e["_thing"] = got
        elif not e.get("model", "").lower().endswith(".mdl"):
            continue
        if unseen(e, parts._named(n, exact, pre)) or (e.get("_thing") and (D.is_ghost(e["model"].lower().replace("\\", "/")) or (c == "prop_dynamic_ornament" and not e.get("initialowner"))
                                                    or (e.get("_later") and e["_thing"] == "pickup" and kit(e, n)))):
            e["_unseen"] = True
        if c == "prop_thumper" and not e.get("_unseen"):
            b = D.beat(e["model"].lower().replace("\\", "/"))
            if b:
                moving, fps, at = b
                big = int(num(e, "dustscale", 128)) not in (0, 128)
                e.update(THUMP, soundhit="coast.thumper_large_hit" if big else "coast.thumper_hit")
                e["_bones"] = [-1] + [m[0] for m in moving]; e["_beat"] = {"fps": fps, "n": len(moving[0][2]), "hit": at[0], "top": at[1]}
                for bone, w, s in moving:
                    more.append({"classname": "prop_thumper_bar", "origin": e.get("origin", "0 0 0"), "angles": e.get("angles", "0 0 0"), "model": e["model"], "skin": e.get("skin", "0"),
                                 "modelscale": e.get("modelscale", "1"), "parentname": e.get("parentname", ""), "_thing": "pickup", "_bones": [bone], "_of": i, "_beat": {"dir": w, "at": s}, **({"_later": True} if e.get("_later") else {})})
    try:
        settle(bsp, fs, E)
    except (ValueError, IndexError, KeyError, struct.error) as x:   # a broken map: they stay where it says
        print("things: not settled: %s: %s" % (type(x).__name__, str(x)[:120]))
    E = E + more   # after the map's own, so their numbers stay
    bsp.dressed = E
    return E
