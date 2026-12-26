// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A piece of a kept suit that is gone by itself goes back on at once. Included by outfits.cpp after keep.h.
//
// Now and then the game takes only the head off (seen in the log). What makes it do that isn't known: in a test where a copy of your own car stood
// inside yours and burned again and again, the losses came within seconds of it being made anew; a long ride without it lost nothing. The log line
// says what the body and its vehicle went through, for proof next time.
// keepWatch looks every two seconds and then changes the whole outfit anew: for seconds a human head would show. Here only the piece that is
// missing is put on, without a word, as long as the rest of the suit is still there. Everything else is keepWatch's: another outfit, clothes over it, a
// helmet in the head's place, a mission that wants certain clothes.
constexpr ULONGLONG kPatchLook = 100, kPatchGap = 500, kPatchSlow = 5000, kPatchHold = 1500;
unsigned lostPieces(int i, const std::vector<Worn>& v) {  // 0: nothing is missing, or it isn't for here
    const Keep& k = picked().of[i];
    const Kept& g = g_kept[i];
    if (!keeps(i) || k.suit < g_leads[i].first || k.suit >= g_leads[i].end || !suitThere(k.suit) || (i == LUCIA && !g_tex.build)) return 0;
    const unsigned want = g.got ? g.got : kStyles[k.style].mask | (i == LUCIA ? unsigned(HEAD) : 0u), on = suitOnHim(v, k.suit), lost = want & ~on;
    if (!lost || !(on & want) || (lost & BODY) || (suitOnHim(v) & lost) || (g.bare && ownClothes(v)) || (i == LUCIA && inMan(pedOf(i), v) != 1)) return 0;
    for (const Worn& w : v) if (w.item && !isSuit(w.item) && (coveredBy(w.cat) & lost)) return 0;
    return lost;
}
bool missionsClothes(int i) {  // as keepWatch has it
    const uint32_t held = !inSand() && !g_inMissions && g_kept[i].got ? heldOutfit(g_leads[i].id) : 0;
    return held && held != g_kept[i].held && !isSuit(held);
}
void patchLoop() {
    for (int i = 0; i < kLeads; ++i) {
        if (!guardOpen()) return;
        if (!g_kept[i].patch) continue;
        g_kept[i].patch = false;
        const Ped p = pedOf(i);
        std::vector<Worn> v;
        if (!here(p) || !wornBy(p, &v)) continue;
        unsigned lost = lostPieces(i, v);
        const int suit = picked().of[i].suit;
        std::vector<Key> keys;
        for (int n = 0; n < kPieces; ++n) if (lost & (1u << n)) keys.push_back(keyFor(kSuits[suit][n].item, kSuits[suit][n].pack, 0));
        if (keys.empty()) continue;
        const std::vector<char> in = load(p, keys, 2.0);
        if (!guardOpen()) return;
        if (g_faulted) return;
        if (!here(p) || !wornBy(p, &v) || picked().of[i].suit != suit || !(lost &= lostPieces(i, v))) continue;  // it can have taken a while
        for (size_t n = 0; n < keys.size(); ++n) if (in[n] && !has(v, uint32_t(keys[n].lo))) putOn(p, keys[n]);
        if (!guardOpen()) return;
    }
}
void KEROSENE_CALL patchJob(void*) {
    if (!guardOpen()) return;
    patchLoop();
    if (guardOpen()) g_busyUntil = 0;
}
void patchWatch(ULONGLONG now) {
    static ULONGLONG next = 0, rode = 0, hitAt = 0;
    static bool ride = false;
    static float car = -1.f, carStep = 0.f, hit = 0.f;  // the body health of the player's vehicle
    if (now < next || !g_keepBegun || now < g_busyUntil || g_faulted || !guardOpen() || !usable()) return;
    next = now + kPatchLook;
    for (const Lead& L : g_leads) if (!L.pending && (L.want != kStay || L.next != kStay)) return;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || (!inSand() && !CAM::IS_GAMEPLAY_CAM_RENDERING())) return;  // sandbox has no cutscenes, but a camera of its own
    bool go = false;
    for (int i = 0; i < kLeads; ++i) {
        Kept& g = g_kept[i];
        const Ped p = pedOf(i);
        std::vector<Worn> v;
        if (g_leads[i].pending || !keeps(i) || !here(p) || !wornBy(p, &v) || v.empty()) { g.lostAt = 0, g.lostSeen = 0; continue; }
        if (g.patches && now - g.patchedFrom > 60000) {
            if (g.patches > 8) logf("%s: and %d times more in that minute", g_leads[i].name, g.patches - 8);
            g.patches = 0;
        }
        if (p == PLAYER::PLAYER_PED_ID()) {
            if (const bool is = PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) != FALSE; is != ride) ride = is, rode = now, car = -1.f, hit = 0.f, hitAt = 0;
            if (ride) {
                const float h = VEHICLE::GET_VEHICLE_BODY_HEALTH(PED::GET_VEHICLE_PED_IS_USING(p, FALSE));
                carStep = car >= 0.f ? h - car : 0.f;
                if (carStep < 0.f) hit = carStep, hitAt = now;
                car = h;
            }
        }
        const unsigned lost = lostPieces(i, v);
        if (!lost) { g.lostAt = 0, g.lostSeen = 0; continue; }
        if (!g.lostAt) g.lostAt = now;
        if (++g.lostSeen < 4) continue;  // four times in a row: not in the middle of a change
        if (PED::IS_PED_GETTING_INTO_A_VEHICLE(p) || PED::IS_PED_ON_ANY_BIKE(p)) { g.lostSeen = 0; continue; }  // the game's own helmet may be on its way
        const bool often = g.patches >= (inSand() ? 8 : 3);
        if (now - g.patchedAt < (often ? kPatchSlow : kPatchGap) || (often && !inSand()) || missionsClothes(i)) continue;  // in the story keepWatch has the last word
        g.patchedAt = now;
        if (!g.patches++) g.patchedFrom = now;
        g.patch = go = true;
        if (g.patches > 8) continue;  // then a line a minute
        char car_[96] = "";
        if (ride)
            snprintf(car_, sizeof car_, ", its body %.0f (%+.0f since the last look, last hit %.0f %.1f s ago)", car, carStep, hit, hitAt ? double(now - hitAt) / 1000. : -1.);
        logf("%s: pieces %X of the " W_SUIT " are gone, putting them back (the player %s %.1f s%s, on fire %d, ragdoll %d)", g_leads[i].name, lost, ride ? "in a vehicle for" : "on foot for",
             rode ? double(now - rode) / 1000. : -1., car_, FIRE::IS_ENTITY_ON_FIRE(p) != FALSE, PED::IS_PED_RAGDOLL(p) != FALSE);
    }
    if (!go) return;
    g_busyUntil = GetTickCount64() + 10000;
    if (g_api->post_job(g_api->context, W_NAME, patchJob, nullptr) != KEROSENE_OK) g_busyUntil = 0;  // the next look tries again
}
// Friends don't see a piece that is as good as back on: their game would dress the body there twice for nothing.
bool patching(int lead, const std::vector<Worn>& v) {
    Kept& g = g_kept[lead];
    if (!lostPieces(lead, v)) return false;
    if (!g.lostAt) g.lostAt = GetTickCount64();  // seen here first
    return GetTickCount64() - g.lostAt < kPatchHold;
}
