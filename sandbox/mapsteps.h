// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Footsteps on a mounted map: the game's side of stepcore.h. Included by mapents.h after mapsounds.h (whose mixer plays them). walk.h read the map's step
// files with its floor (g_steps) and laid the soft hidden floor, so GTA's own steps are quiet; its slabs go when you leave, and GTA's steps are back.
// Other parts of the mod may ask here: at() what a point of the map is made of, ofPart() a moving part, play() a step of a surface by its name ("ladder", "wood").
namespace footsteps {
constexpr int kOwner = 1 << 21, kPeople = 6;
struct Bones { int l, r; };
Bones bones() { static const Bones b{int(joaat("SKEL_L_Foot")), int(joaat("SKEL_R_Foot"))}; return b; }
struct One { Entity e; mstep::Walker w; };
One g_one[mcore::kMostBodies];
mstep::Picker g_pick;
std::vector<mstep::Step> g_steps;
ULONGLONG g_t = 0;
int g_no = 0, g_count = 0;
bool g_told = false, g_feetWork = false;  // g_feetWork: somebody's feet did tell (the bones answer), for everybody

const mstep::Table* data() { return mfloor::here() ? mfloor::g_steps.get() : nullptr; }  // also with footsteps off: what breaks asks too
const mstep::Table* table() { return mfloor::g_stepOptions.on ? data() : nullptr; }
mcore::Hit hit(const mcore::V& a, const mcore::V& b) {
    mcore::Hit h = mcore::ray(*mfloor::g_floor, a, b, mcore::FRONT);
    if (mfloor::g_parts) for (const auto& p : mfloor::g_parts->all) {
        if (!p->solid) continue;
        const mcore::Hit q = mcore::ray(*p, a, b, mcore::FRONT);
        if (q.any && (!h.any || q.t < h.t)) h = q;
    }
    return h;
}
std::string at(const Vector3& from, const Vector3& to) {  // the surface's name where that line meets the map (scripts/surfaceproperties); "": none, or the map has no such data
    const mstep::Table* t = data();
    if (!t) return "";
    const mcore::Hit h = hit(mfloor::toMap(from), mfloor::toMap(to));
    return h.any && h.mat < t->surfs.size() ? t->surfs[h.mat].name : "";
}
std::string ofPart(int part) {
    const mstep::Table* t = data();
    const mcore::Part* p = t && mfloor::g_parts ? mfloor::g_parts->find(part) : nullptr;
    return p && p->mat < t->surfs.size() ? t->surfs[p->mat].name : "";
}
void play(int surf, int side, float loud, const mcore::V& where, bool mine = false) {
    const mstep::Table* t = table();
    std::string name;
    const mmix::Sound* s = t && loud > 0 ? t->sound(surf, side, &name) : nullptr;
    if (!s) return;
    noise::start();
    const std::string& file = s->files[size_t(g_pick.file(name, s->files.size(), noise::dice(0, .999f)))];
    const float all = mfloor::g_stepOptions.loud / 100 * std::sqrt(noise::dice(s->vol[0], s->vol[1]));  // root: Black Mesa writes .25 where Half-Life 2 has 1 (GUESS)
    noise::g_mix.play(kOwner + (g_no = (g_no + 1) % 64), mfloor::g_soundDir + L"\\" + hl2core::widen(file), false, loud * all, noise::dice(s->pitch[0], s->pitch[1]), where, false, std::max(4.f, s->full), 40, 0, mine);
    ++g_count;
}
void play(const char* surface, int side, float loud, const Vector3& where) {  // the ladder job's step: play("ladder", side, .6f, feet)
    if (const mstep::Table* t = table()) play(t->find(surface), side, loud, mfloor::toMap(where), true);
}
void off() { for (One& o : g_one) o = One{}; g_t = 0, g_told = false; }
void tick(ULONGLONG t) {
    mfloor::readStepOptions(t);
    const mstep::Table* tab = table();
    if (!tab || flying()) return off();
    const float dt = g_t && t > g_t ? float(t - g_t) / 1000 : 0;
    if (g_t && dt <= 0) return;
    g_t = t;
    Vector3 c, r;
    keeplit::eye(&c, &r);
    noise::hear(mfloor::toMap(c), mcore::v3(std::cos(r.z), std::sin(r.z), 0), t);  // also when Map Life is off
    if (t - noise::g_moved > 120) return;  // the game is paused: nobody walks, and no steps pile up for later
    if (!g_told) g_told = true, logf("map steps: %zu surfaces, %zu sounds, %s floor", tab->surfs.size(), tab->book.sounds.size(), mfloor::g_soft ? "soft" : "hard");
    const auto ground = [&](mcore::V p, float up, float down, mcore::V* q) {
        const mcore::Hit h = hit(p + mcore::v3(0, 0, up), p - mcore::v3(0, 0, down));
        if (!h.any || h.n.z < .35f) return -1;
        return *q = h.at, int(h.mat);
    };
    int people = 0;
    for (int b = 0; b < mcore::kMostBodies; ++b) {
        One& o = g_one[b];
        const bool there = b < mfloor::g_nBodies && !mfloor::g_bodies[b].car && !mfloor::g_bodies[b].thing && exists(mfloor::g_body[b]) && (!b || (mfloor::g_stepOptions.people && mcore::len(mfloor::g_bodies[b].at - mfloor::g_bodies[0].at) < 25 && ++people <= kPeople));
        if (!there || !(o.e == mfloor::g_body[b])) o = One{};
        if (!there) continue;
        o.e = mfloor::g_body[b];
        const Ped p(o.e);
        const mcore::Body& now_ = mfloor::g_bodies[b];
        mstep::Look l;
        l.at = now_.at, l.v = now_.v, l.size = sizeShown(o.e);
        const float reach = 2 * std::max(1.f, l.size);
        l.busy = now_.ragdoll || PED::IS_PED_SWIMMING(p) || PED::IS_PED_CLIMBING(p) || PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) || ENTITY::IS_ENTITY_DEAD(p);
        l.sneak = PED::IS_PED_DUCKING(p) != 0;
        l.ladder = PED::_IS_PED_CLIMBING_LADDER(p) != 0;
        if (mfloor::g_stepOptions.feet) {
            l.foot[0] = mfloor::toMap(PED::GET_PED_BONE_COORDS(o.e, bones().l, vec(0, 0, 0))), l.foot[1] = mfloor::toMap(PED::GET_PED_BONE_COORDS(o.e, bones().r, vec(0, 0, 0)));
            l.feet = mcore::fin(l.foot[0]) && mcore::fin(l.foot[1]) && mcore::len(l.foot[0] - l.at) < reach && mcore::len(l.foot[1] - l.at) < reach && mcore::len(l.foot[0] - l.foot[1]) > .001f;  // two real feet near the body
        }
        g_steps.clear();
        o.w.feetWork = o.w.feetWork || g_feetWork;
        o.w.tick(dt, l, mfloor::g_stepOptions, *tab, ground, &g_steps);
        g_feetWork = o.w.feetWork;
        for (const mstep::Step& s : g_steps) {
            play(s.surf, s.side, s.loud, s.at, !b);
        }
    }
}
}  // namespace footsteps
