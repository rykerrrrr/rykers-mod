// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Wheels of the Wheel tool fell over on their side. Between two frames the game's own bumping and rubbing on the ground tips a
// wheel further than the axle's joint (tools.h, L_AXIS) took back in the next one. So a wheel's axle is held three times as hard as other axles, and a
// wheel that lies more than 20 degrees off its axle all the same is turned straight at once about the point it turns on, keeping its own turn round the
// axle. Included by tools.h before the joints, inside menu.h's namespace.
constexpr float kWheelHold = 30.f, kWheelOff = .35f;
float wheelHold() { return std::min(kWheelHold, .6f / g_step); }  // more than that in one frame overshoots
Vector3 straightWheel(const Link& l, Body* a, const Body* b, const Vector3& ua, const Vector3& ub, const Vector3& pb, Vector3* pa) {  // the wheel's axle now; *pa: where it turns on
    const Vector3 want = ub, c = cross(ua, want);  // the way round it was put on, as the joint holds it
    const float s = size(c), off = std::atan2(s, dot(ua, want));
    if (off < kWheelOff || s < 1e-4f || !a || !(a->e == l.a) || l.a == g_held.e || follows(l.a) || !finite(pb)) return ua;
    const Axes now = square(turned(axesOf(l.a), c * (off / s)));
    const Vector3 at = pb - now.out(l.la);  // its own middle, so that the point it turns on stays where it is
    if (!finite(at)) return ua;
    static ULONGLONG said = 0;
    if (GetTickCount64() - said > 5000) said = GetTickCount64(), logf("tools: a wheel lay %.0f degrees off its axle: turned straight", off * 57.3f);  // shows in the game's log that it works
    ENTITY::SET_ENTITY_ROTATION(l.a, angles(now), 2, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.a, at, TRUE, TRUE, FALSE, -1.f);
    const Sizes z = sizesOf(keyOf(l.a));
    a->ax = now;
    *pa = pb;
    a->mid = at + now.out((z.lo + z.hi) * .5f);
    const Vector3 wb = b ? b->w : vec(0, 0, 0);
    a->w = wb + want * dot(a->w - wb, want);  // it turns as what it is on, and round its axle: no tipping left
    return now.out(l.line);
}
// The axle is the tyre's thinnest side, whichever way its model was made (taking the model's up was wrong: a tyre modelled standing would
// have had a diameter for an axle). Boxes all as wide, as in the pretend game: up, as before.
Vector3 axleOf(const Sizes& s) {
    const Vector3 d = s.hi - s.lo;
    if (d.x < d.z * .9f && d.x <= d.y) return vec(1, 0, 0);
    if (d.y < d.z * .9f && d.y < d.x) return vec(0, 1, 0);
    return vec(0, 0, 1);
}
void wheelStands(const Sizes& s, const Vector3& at, const Vector3& u, const Vector3& front, Vector3* where, Axes* ax) {  // place(): its axle along u, its hub half its width off the surface
    const Vector3 line = axleOf(s);
    const Axes a = standing(u, front);
    *ax = line.x > .5f ? Axes{a.u, a.f, a.r * -1.f} : line.y > .5f ? Axes{a.r, a.u, a.f * -1.f} : a;
    Vector3 hub = (s.lo + s.hi) * .5f;
    if (line.x > .5f) hub.x = s.lo.x;
    else if (line.y > .5f) hub.y = s.lo.y;
    else hub.z = s.lo.z;
    *where = at - ax->out(hub);
}
// A tyre the game won't wake falls by our hand (falling.h). There it was laid on its side like any box: now it rolls on its tread.
bool isWheel(const Entity& e, Vector3* line) {
    for (const Link& l : g_links)
        if (l.wheel && l.a == e && l.b.valid()) return *line = l.line, true;
    return false;
}
float wheelRim(const Sizes& s, const Vector3& line) {  // half the tyre's height
    const Vector3 d = (s.hi - s.lo) * .5f;
    return std::max(std::max(d.x * (1 - line.x), d.y * (1 - line.y)), d.z * (1 - line.z));
}
float wheelUnder(const Axes& ax, const Sizes& s, const Vector3& line) {  // as underOf, for a disc: how far its lowest point lies under its own middle point
    const float half = dot((s.hi - s.lo) * .5f, line), z = std::min(1.f, std::fabs(ax.out(line).z));
    return wheelRim(s, line) * std::sqrt(1 - z * z) + half * z - ax.out((s.lo + s.hi) * .5f).z;
}
void wheelGround(const Axes& ax, const Sizes& s, const Vector3& line, Vector3* v, Vector3* w, float dt) {  // on the ground: it hardly slides across, and rolls along
    const Vector3 a = ax.out(line), roll = cross(a, vec(0, 0, 1));
    const float l = size(roll), r = wheelRim(s, line), k = std::min(1.f, 7.f * dt);
    if (l < .3f || r < .02f) {  // lies flat: as any thing
        *v = *v * std::max(0.f, 1 - 7.f * dt);
        *w = *w * std::max(0.f, 1 - 9.f * dt);
        return;
    }
    const Vector3 f = roll * (1 / l), side = unit(vec(a.x, a.y, 0));
    *v = *v - side * (dot(*v, side) * k);
    const float slip = dot(*v, f) + dot(cross(*w, vec(0, 0, -r)), f);  // how fast its tread slides along the ground
    *v = *v - f * (slip * k * .5f);
    *w = *w + a * (slip * k * .5f / (r * l));
}
