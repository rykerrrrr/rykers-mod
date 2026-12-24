// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What passes through what. A wheel bumped into the thing it was on. Three ways:
//   1. only the one part that was clicked was told to the game, never the others that are welded to it;
//   2. things the game won't wake fall by our own hand (falling.h), and there its own object was ground and wall to a wheel, and the wheel ground to it;
//   3. there a vehicle that drove also shoved the wheels that are on it.
// So for each tie that passes through (wheels, motors, and axles and ball sockets with their box on) all that is welded to the one end passes through all that
// is welded to the other, as far as it can reach. What isn't of the same build is bumped into as before, and so is one wheel by another. Two things welded
// together, hard or soft, never push each other either. It all comes from the ties, so copies, saved builds and things let go again need nothing more.
// Included by tools.h before wantOf(), inside menu.h's namespace; falling.h asks passes().
struct Through { Entity a, b; };
std::vector<Through> g_passing;                 // yours, from g_links
std::unordered_map<uint64_t, std::vector<uint64_t>> g_passOf;  // the same, for passes()
constexpr size_t kMostThrough = 400;            // twice as many calls each frame at most
bool passes(const Entity& a, const Entity& b) {
    const auto i = g_passOf.find(a.a);
    return i != g_passOf.end() && std::find(i->second.begin(), i->second.end(), b.a) != i->second.end();
}
void letPass(const Entity& a, const Entity& b) {  // TRUE: for this frame only. Which of the two has to come first isn't known: both ways
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(b, a, TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(a, b, TRUE);
}
struct Round { Vector3 mid; float r; };
Round roundOf(const Entity& e) {
    const Sizes s = sizesOf(keyOf(e));
    return {outOf(e, (s.lo + s.hi) * .5f), size(s.hi - s.lo) * .5f};
}
// Each of one side with each of the other that it can touch while it turns about `hinge`: how far they are from there stays the same however it turns.
// The nearest come first, and the two that are tied are always in it.
void throughAll(const Entity& a, const Entity& b, const Vector3& hinge, const std::vector<Entity>& as, const std::vector<Entity>& bs, std::vector<Through>* out) {
    struct Near { float gap; Through t; };
    std::vector<Near> all;
    std::vector<float> from;
    for (const Entity& y : bs) { const Round q = roundOf(y); from.push_back(size(q.mid - hinge) - q.r); }
    for (const Entity& x : as) {
        const Round q = roundOf(x);
        const float reach = size(q.mid - hinge) + q.r + .3f;
        for (size_t i = 0; i < bs.size(); ++i)
            if (!(x == bs[i]) && !(x == a && bs[i] == b) && !has(as, bs[i]) && from[i] < reach) all.push_back({from[i], {x, bs[i]}});
    }
    std::sort(all.begin(), all.end(), [](const Near& p, const Near& q) { return p.gap < q.gap; });
    if (all.size() > 60) all.resize(60);
    for (const Near& n : all) if (out->size() < kMostThrough) out->push_back(n.t);
    out->push_back({a, b});
}
std::vector<Entity> weldedTo(const Entity& e) {  // it, and all that is one with it
    std::vector<Entity> v{e};
    for (size_t i = 0; i < v.size() && v.size() < 260; ++i)
        for (const Link& l : g_links) {
            if ((l.kind != L_WELD && l.kind != L_SOFT) || !l.b.valid() || !exists(l.a) || !exists(l.b)) continue;
            if (l.a == v[i] && !has(v, l.b)) v.push_back(l.b);
            if (l.b == v[i] && !has(v, l.a)) v.push_back(l.a);
        }
    return v;
}
bool passing(const Link& l) { return l.b.valid() && (l.nohit || l.kind == L_NOHIT || l.kind == L_WELD || l.kind == L_SOFT); }
void throughTick(ULONGLONG t) {  // each frame, once the ties to what is gone are off
    static uint64_t was = 0;
    static ULONGLONG next = 0;
    uint64_t is = g_links.size();
    for (const Link& l : g_links) is = (is ^ (uint64_t(l.id) << 8 | uint64_t(l.kind) << 1 | uint64_t(l.nohit))) * 0x100000001B3ull;
    if (is != was || t >= next) {
        was = is, next = t + 1000;
        g_passing.clear(), g_passOf.clear();
        for (const Link& l : g_links) {
            if (!passing(l) || !exists(l.a) || !exists(l.b)) continue;
            if (l.nohit && (l.kind == L_AXIS || l.kind == L_BALL)) throughAll(l.a, l.b, outOf(l.a, l.la), weldedTo(l.a), weldedTo(l.b), &g_passing);
            else g_passing.push_back({l.a, l.b});
        }
        for (const Through& x : g_passing) g_passOf[x.a.a].push_back(x.b.a), g_passOf[x.b.a].push_back(x.a.a);
    }
    for (const Through& x : g_passing) letPass(x.a, x.b);
}
