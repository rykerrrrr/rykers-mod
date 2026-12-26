// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Skins: another of a person's own looks, for the sandbox's tool Skin (sandbox\skin.h). Included by outfits.cpp before its exports.
//
// A model has a list of whole looks in the game's outfit data; a person of it wears one, mostly picked at random. Look N goes on through the same
// routines as the man's look (wearMan): the key of look N (0x05B56080, the invalid key past the last), its files asked for, then the whole look put on
// (0x019E4E60, mode 2). Kerosene's Character Looks puts them on the same way and saw all nine of one model's looks go on in game; here it is not seen in
// game yet. Never on the player, Jason or Lucia, or anybody of their models (the suits are on Jason's model): those are RykersOutfits' own.
//
// Which look somebody wears the game doesn't say. So what each look is made of (the items on the person right after it went on) is kept, and before
// the first change what the person wore: when that is one of the looks seen, it is known which, and R can put it back.
#include <map>
struct SkinPerson { Ped p; uint64_t model = 0; std::vector<uint32_t> was; };
std::map<uint64_t, std::map<int, std::vector<uint32_t>>> g_skinItems;  // model: look: the items it is made of
std::vector<SkinPerson> g_skinWas;                                      // what the people wore before their first change, the last 64
std::map<uint64_t, std::vector<uint32_t>> g_skinIds;                    // model: the ids of its looks
constexpr int kMostSkins = 128;
std::vector<uint32_t> itemsOn(const Ped& p) {
    std::vector<Worn> now;
    std::vector<uint32_t> v;
    if (!wornBy(p, &now)) return v;
    for (const Worn& w : now) if (w.item) v.push_back(w.item);
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
uint64_t skinModel(const Ped& p, const char** why) {  // the model whose looks they may wear; 0: not them (why)
    *why = "nobody there";
    if (!guardOpen() || !usable()) { *why = "not now"; return 0; }
    if (!here(p)) return 0;
    *why = "never the player";
    if (p == PLAYER::PLAYER_PED_ID() || PED::IS_PED_A_PLAYER(p)) return 0;
    const uint64_t model = ENTITY::GET_ENTITY_MODEL(p);
    *why = "Jason, Lucia and the suits keep their own looks";
    for (int i = 0; i < kLeads; ++i) if (const Ped q = pedOf(i); (here(q) && q == p) || model == leadModel(i)) return 0;
    *why = "the game doesn't know the model";
    return model;
}
int skinIds(uint64_t model, std::vector<uint32_t>* ids) {  // 1 read, 0 the model has none or isn't known, -1 not this game
    const auto had = g_skinIds.find(model);
    if (had != g_skinIds.end()) return *ids = had->second, 1;
    if (!canSwap()) return -1;
    const uint32_t number = guardedModel(model);
    if (number == kNoModel) return 0;
    ids->clear();
    uint32_t filed = 0;
    for (int i = 0; i < kMostSkins; ++i) {
        alignas(16) uint8_t key[16] = {};
        bool read = false;
        for (int k = 0; k < 3 && !read; ++k) { if (k) WAIT(50); if (!guardOpen()) return ids->clear(), 0; read = guardedLook(number, uint32_t(i), key); }
        if (!read) return ids->clear(), 0;  // asked again next time
        uint32_t id = 0, under = 0;
        memcpy(&id, key, 4);
        memcpy(&under, key + 4, 4);
        if (!i) filed = under;
        if (!id || !under || under != filed || (i && id == ids->front())) break;
        ids->push_back(id);
    }
    g_skinIds[model] = *ids;
    logf("skins: model %016llX has %zu looks", (unsigned long long)model, ids->size());
    return 1;
}
bool skinWear(const Ped& p, uint64_t model, int index, uint32_t id) {  // worker fiber: waits for the files, up to 10 s
    if (!guardOpen()) return false;
    const uint32_t number = guardedModel(model);
    alignas(16) uint8_t key[16] = {};
    if (number == kNoModel || !guardedLook(number, uint32_t(index), key)) return false;
    uint32_t got = 0;
    memcpy(&got, key, 4);
    if (got != id) return false;  // not the list read before
    Key k;
    memcpy(&k.lo, key, 8);
    memcpy(&k.hi, key + 8, 4);
    const bool in = load(p, {k}, 10.0)[0] != 0;
    if (!guardOpen()) return false;
    int r = 0;
    for (int i = 0; i < 20 && !r && !g_faulted && guardOpen() && here(p); ++i) {
        if (i) WAIT(250);
        if (!guardOpen()) return false;
        const uint64_t ped = pedObject(p);
        r = ped ? guardedEquip(ped, key) : 0;
    }
    logf("skins: look %d (%08X) of model %016llX: %s, %s", index, id, (unsigned long long)model, in ? "loaded" : "NOT LOADED", r > 0 ? "taken" : r ? "FAULT" : "refused");
    return r > 0;
}
std::vector<uint32_t>* skinWas(const Ped& p, uint64_t model) {
    for (SkinPerson& s : g_skinWas) if (s.p == p && s.model == model) return &s.was;
    return nullptr;
}
int skinOf(const Ped& p, uint64_t model, const std::vector<uint32_t>& items) {  // which look these items are; -1: not one seen
    const auto m = g_skinItems.find(model);
    if (m == g_skinItems.end() || items.empty()) return -1;
    for (const auto& l : m->second) if (l.second == items) return l.first;
    return -1;
}
// what 0: how many looks; 1: which they wear now; 2: which they wore before the first change. -1 not known, -2 not them, -3 not this game.
int skinsOf(const Ped& p, int what) {
    const char* why = "";
    const uint64_t model = skinModel(p, &why);
    if (!model) return -2;
    std::vector<uint32_t> ids;
    const int r = skinIds(model, &ids);
    if (r < 0) return -3;
    if (what == 0) return r ? int(ids.size()) : 0;
    if (what == 1) return skinOf(p, model, itemsOn(p));
    const std::vector<uint32_t>* was = skinWas(p, model);
    return was ? skinOf(p, model, *was) : -1;
}
const char* skinPut(const Ped& p, int index) {  // worker fiber; null: on
    if (!guardOpen()) return "Rykers Mod is off";
    const char* why = "";
    const uint64_t model = skinModel(p, &why);
    if (!model) return why;
    std::vector<uint32_t> ids;
    const int r = skinIds(model, &ids);
    if (r < 0) return "this game version isn't supported";
    if (!r || ids.empty()) return "the game has no other looks for them";
    if (index < 0 || index >= int(ids.size())) return "there is no such look";
    if (!skinWas(p, model)) {
        const std::vector<uint32_t> now = itemsOn(p);
        if (now.empty()) return "their look can't be read now";
        if (g_skinWas.size() >= 64) g_skinWas.erase(g_skinWas.begin());
        g_skinWas.push_back({p, model, now});
    }
    if (!skinWear(p, model, index, ids[size_t(index)])) return g_faulted ? "the game's dressing failed: " W_NAME " is off until the game restarts" : "the look wouldn't go on";
    for (int i = 0; i < 10 && guardOpen() && here(p); ++i) {  // what it is made of, once it has landed
        WAIT(100);
        const std::vector<uint32_t> now = itemsOn(p);
        if (now.empty()) continue;
        g_skinItems[model][index] = now;
        break;
    }
    return nullptr;
}
