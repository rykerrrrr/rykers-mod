// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Noclip, as in Garry's Mod: V flies you through everything, V again and you walk on. Included by hands.h, inside menu.h's namespace.
//
// W A S D go where you look, Space up, Ctrl down, Shift faster, Alt slower. The guns work as ever. You are held still and moved bit by bit; the keys are
// kept from the game meanwhile (INPUT_FLY). Works as an animal too; not in a vehicle and not on a seat.
bool g_flying = false;
Ped g_flier;
Vector3 g_flyAt, g_flySpeed;
bool flying() { return g_flying; }
bool flying(Vector3* v) { *v = g_flySpeed; return g_flying; }
void land() {
    if (!g_flying) return;
    g_flying = false;
    if (!exists(g_flier)) return;
    ENTITY::FREEZE_ENTITY_POSITION(g_flier, FALSE);
    ENTITY::SET_ENTITY_COLLISION(g_flier, TRUE, TRUE, FALSE);
    if (g_flier == me()) ENTITY::SET_ENTITY_VELOCITY(g_flier, atMost(g_flySpeed, 12.f));
}
void flyTick(bool may, bool vHit) {
    const Ped p = me();
    const bool no = PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) || seated() || PED::IS_PED_DEAD_OR_DYING(p, TRUE);
    if (g_flying && (no || !(p == g_flier) || PED::IS_PED_RAGDOLL(p))) {  // died, fell over, became somebody else
        land();
        return;
    }
    if (vHit) {
        if (g_flying) {
            const Vector3 at = g_flyAt;  // a little above the ground: onto it, not into it
            alignas(16) float z[4] = {}, n[4] = {};
            if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at + vec(0, 0, 1), reinterpret_cast<Any>(z), reinterpret_cast<Any>(n)) && std::isfinite(z[0]) && z[0] > at.z - 1 && z[0] < at.z + 1)
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(at.x, at.y, z[0] + 1), FALSE, FALSE, FALSE, 0);
            return land();
        }
        if (no) return notify(seated() ? "Get up first, with E" : "Get out of the vehicle first");
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        g_flying = true;
        g_flier = p;
        g_flyAt = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        g_flySpeed = vec(0, 0, 0);
        ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
        notify("Noclip: W A S D, Space up, Ctrl down, Shift faster, Alt slower. V again to stop: you fall from where you are");
        return;
    }
    if (!g_flying) return;
    const Vector3 is = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    if (finite(is) && size(is - g_flyAt) > 20.f) g_flyAt = is;  // brought somewhere else meanwhile, as with Go To
    auto down = [&](int vk) { return float(may && !g_typing && GetAsyncKeyState(vk) < 0); };
    Vector3 way = g_view.dir * (down('W') - down('S')) + g_view.right * (down('D') - down('A')) + vec(0, 0, down(VK_SPACE) - down(VK_CONTROL));
    if (size(way) > 1) way = unit(way);
    const float fast = down(VK_SHIFT) ? 60.f : down(VK_MENU) ? 2.5f : 14.f;
    g_flySpeed = g_flySpeed + (way * fast - g_flySpeed) * std::min(1.f, g_step * 9.f);
    if (size(g_flySpeed) < .02f) g_flySpeed = vec(0, 0, 0);
    g_flyAt = g_flyAt + g_flySpeed * g_step;
    g_flyAt.z = within(g_flyAt.z, -150.f, 2500.f);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_flyAt, FALSE, FALSE, FALSE, 0);
    ENTITY::SET_ENTITY_HEADING(p, g_view.yaw);
}
