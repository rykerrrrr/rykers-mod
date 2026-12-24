// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What the shared city does, for the log: one line when it changes hands, and at most one line every 30 s. Included by crowd.h.
//
// Counts only, never names: "sent" is what of your own game's city the others get now, "got" what a friend's game sends you, and of that what stands here
// ("shown") and why the rest doesn't. Boats, aircraft, police and two-wheelers by your own menu's groups (lists.h): what isn't on your menu can't be told apart.
enum CitySort { C_PLAIN, C_BOAT, C_AIR, C_POLICE, C_BIKE, C_SORTS };
struct CityPass {  // one look of makeCopies at what friends send: [0] people, [1] vehicles
    int hidden[2] = {}, limit[2] = {}, room[2] = {}, wait[2] = {}, far_[2] = {}, other[2] = {};
};
struct CityEvents {  // since the last line
    int made[2] = {}, failed[2] = {}, inside = 0, notHere = 0, ownerGone = 0, leftGone = 0, faded = 0;
    std::vector<std::pair<std::string, int>> why;  // could not be made, and why
};
CityPass g_cityPass, g_cityLast;
CityEvents g_cityEv;
int g_leftNow[2] = {}, g_leftKept = 0, g_leftWanted = 0;  // your own city where you see a friend's: still there at the last look
bool isThere(const net::Peer& p);
int citySortOf(Kind kind, uint64_t key, bool siren) {
    if (kind == PERSON) {
        const Item* const i = itemOf(PEOPLE, key);
        if (!i) return C_PLAIN;
        const std::string& cat = g_tabs[PEOPLE].cats[size_t(i->cat)];
        return cat == "Police" || cat == "SWAT" ? C_POLICE : C_PLAIN;
    }
    if (siren) return C_POLICE;
    const Item* const i = itemOf(VEHICLES, key);
    if (!i) return C_PLAIN;
    const std::string& cat = g_tabs[VEHICLES].cats[size_t(i->cat)];
    return cat == "Boats" ? C_BOAT : cat == "Helicopters" || cat == "Planes" ? C_AIR : cat == "Emergency & Military" ? C_POLICE : cat.find("Bicycles") != std::string::npos ? C_BIKE : C_PLAIN;
}
void cityFailed(const Copy& c, const char* why) {
    if (!c.crowd) return;
    ++g_cityEv.failed[c.kind == CAR];
    for (auto& w : g_cityEv.why) if (w.first == why) return void(++w.second);
    if (g_cityEv.why.size() < 6) g_cityEv.why.push_back({why, 1});
}
std::string citySorts(const int* n, const int* of = nullptr) {
    std::string s;
    const char* const names[] = {"", "boats", "aircraft", "police", "two-wheelers"};
    char b[48];
    for (int k = 1; k < C_SORTS; ++k) {
        if (!n[k] && !(of && of[k])) continue;
        if (of && of[k]) snprintf(b, sizeof b, "%s%s %d of %d", s.empty() ? "" : ", ", names[k], n[k], of[k]);
        else snprintf(b, sizeof b, "%s%s %d", s.empty() ? "" : ", ", names[k], n[k]);
        s += b;
    }
    return s.empty() ? s : " (" + s + ")";
}
void citySummary(ULONGLONG t, int follow, bool now) {  // now: it just changed hands
    static ULONGLONG next = 0;
    if (!now && t < next) return;
    int sent[2] = {}, sentSort[C_SORTS] = {};
    for (const Own& o : g_own)
        if (o.in && o.crowd && o.kind != PROP && exists(o.e)) ++sent[o.kind == CAR], ++sentSort[citySortOf(o.kind, o.key, o.kind == CAR && VEHICLE::IS_VEHICLE_SIREN_ON(o.e))];
    int got[2] = {}, shown[2] = {}, gotSort[C_SORTS] = {}, shownSort[C_SORTS] = {};
    for (int w = 0; w < net::kSlots; ++w)
        for (const Copy& c : g_copies[w]) {
            if (!c.in || !c.has || !c.crowd || c.kind == PROP) continue;
            const int s = citySortOf(c.kind, c.key, c.siren);
            ++got[c.kind == CAR], ++gotSort[s];
            if (c.e.valid()) ++shown[c.kind == CAR], ++shownSort[s];
        }
    const CityPass& p = g_cityLast;
    CityEvents& e = g_cityEv;
    const int busy = sent[0] + sent[1] + got[0] + got[1] + g_leftNow[0] + g_leftNow[1] + e.made[0] + e.made[1] + e.failed[0] + e.failed[1] + e.leftGone + e.faded;
    if (!now && !busy) return;
    next = t + 30000;
    std::string why;
    for (const auto& w : e.why) why += (why.empty() ? "" : ", ") + w.first + " " + std::to_string(w.second);
    if (why.size() > 150) why = why.substr(0, 147) + "...";
    // Two lines: logf() holds 500 characters
    logf("city: %s; sent %d vehicles, %d people%s; got %d vehicles, %d people, here %d and %d%s; not here (vehicles/people): hidden or not on your menu %d/%d, over the limit %d/%d, "
         "no room yet %d/%d, waiting %d/%d, too far %d/%d, not your city now %d/%d",
         follow >= 0 ? ("player " + std::to_string(follow + 1) + "'s").c_str() : "your own", sent[1], sent[0], citySorts(sentSort).c_str(), got[1], got[0], shown[1], shown[0],
         citySorts(shownSort, gotSort).c_str(), p.hidden[1], p.hidden[0], p.limit[1], p.limit[0], p.room[1], p.room[0], p.wait[1], p.wait[0], p.far_[1], p.far_[0], p.other[1], p.other[0]);
    logf("city: made %d/%d, could not be made %d/%d%s%s; gone again: %d stood in somebody, %d not your city now, %d taken back by their game; your own city here: %d vehicles, %d people "
         "(kept: %d yours or tied, %d while you're wanted), %d went, %d faded out",
         e.made[1], e.made[0], e.failed[1], e.failed[0], why.empty() ? "" : ": ", why.c_str(), e.inside, e.notHere, e.ownerGone, g_leftNow[1], g_leftNow[0], g_leftKept, g_leftWanted,
         e.leftGone, e.faded);
    g_cityEv = CityEvents{};
}
