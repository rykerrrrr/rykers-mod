// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The sitting pose, played as the game's own clip. In the game the seat scenarios never started on somebody stuck on a seat (log: "doesn't
// start the pose 3168E410" each time). The game has the clips those scenarios play: ambient@scenarios@sit@<kind>@<male_a|female_a>@average@base, each
// with one clip, "base" (read from the game's anim.rpf). They are played as SixM plays clips, live (GPL, with thanks): the
// dictionary is asked for, then PLAY_ENTITY_SCRIPTED_ANIM with a block that has to stay there while it plays. Unproven: that it plays on somebody stuck
// on a seat. When no clip plays, seats.h falls back to the scenarios. Included by seats.h, inside menu.h's namespace.
constexpr uint32_t kSitClip = 0x44E21C90;  // "base"
const uint32_t kSitDicts[4][3] = {
    {0xFFF8FD07, 0xF992B33D, 0x738A24DF},  // a chair: ...sit@chair@male_a..., the office chair, the armchair
    {0x96B76682, 0xFFF8FD07, 0},           // a stool: ...sit@chair@noback@male_a..., the chair
    {0xEA6CB769, 0xADE7C693, 0xFFF8FD07},  // a bench: ...sit@bench@male_a..., male_b, the chair
    {0xFC8798A2, 0x96B76682, 0}};          // a plank: ...sit@bench@noback@male_a..., the chair without a back
const uint32_t kSitDictsF[4] = {0xC5F75676, 0x9274C9CA, 0x49BC2256, 0x6CB0A750};  // the female_a ones, tried first for a woman's body
struct SitClip {
    Ped p;
    uint32_t dict = 0;
    int kind = 0, step = 0, plays = 0, state = 0;  // state: 1 plays, 0 tried, -1 no clip plays on this one
    bool female = false, on = false;
    ULONGLONG asked = 0, played = 0, look = 0, freed = 0;
    uint32_t drop = 0;  // a dictionary to let go of a moment after the clip stopped
    alignas(16) uint8_t block[0x200];
};
SitClip g_sitClips[16];  // the blocks stay here while the clips play, and a moment after
bool g_noClips = false, g_clipPlayed = false;  // no clip ever played: the scenarios at once from then on
uint32_t sitDict(int kind, bool female, int step) {
    if (kind < 0 || kind > 3) return 0;
    if (female) {
        if (step == 0) return kSitDictsF[kind];
        --step;
    }
    return step < 3 ? kSitDicts[kind][step] : 0;
}
bool dictUsed(uint32_t d, const SitClip* not_) {
    for (const SitClip& c : g_sitClips)
        if (&c != not_ && c.p.valid() && c.dict == d) return true;
    return false;
}
SitClip* clipOf(const Ped& p, bool make, ULONGLONG t) {
    for (SitClip& c : g_sitClips)
        if (c.p.valid() && c.p == p) return &c;
    if (!make) return nullptr;
    for (SitClip& c : g_sitClips)
        if (!c.p.valid() && !c.drop && (!c.freed || t - c.freed > 3000)) {
            c = SitClip{};
            c.p = p;
            return &c;
        }
    return nullptr;
}
void playClip(SitClip& c, ULONGLONG t) {
    memset(c.block, 0, sizeof c.block);
    const uint32_t forever = 0xFFFFFFFF, plays = 0x4000;
    const float one = 1.f;
    memcpy(c.block + 8, &c.dict, 4);
    memcpy(c.block + 12, &kSitClip, 4);
    memcpy(c.block + 0x18, &one, 4);
    memcpy(c.block + 0x1C, &one, 4);
    memcpy(c.block + 0x28, &forever, 4);  // until it is stopped
    memcpy(c.block + 0x38, &plays, 4);
    TASK::PLAY_ENTITY_SCRIPTED_ANIM(c.p, Any(reinterpret_cast<uintptr_t>(c.block)));
    ++c.plays;
    c.played = t;
}
void askClip(SitClip& c, ULONGLONG t) {
    c.asked = t;
    c.played = 0;
    c.plays = 0;
    if (c.dict) STREAMING::REQUEST_ANIM_DICT(int(c.dict));
}
int nextClip(SitClip& c, ULONGLONG t) {
    if (c.dict && !dictUsed(c.dict, &c)) STREAMING::REMOVE_ANIM_DICT(int(c.dict));
    c.dict = sitDict(c.kind, c.female, ++c.step);
    if (c.dict) return askClip(c, t), 0;
    if (!g_clipPlayed && !g_noClips) g_noClips = true, logf("seats: none of the game's sitting clips plays: its scenarios from now on");
    return c.state = -1;
}
// Somebody on a seat of this kind (0 chair, 1 stool, 2 bench, 3 plank): 1 the clip plays, 0 still trying, -1 none plays (the scenarios then).
int sitClip(const Ped& p, int kind, ULONGLONG t) {
    SitClip* const was = clipOf(p, false, t);
    if (!was && g_noClips) return -1;
    SitClip* const c = was ? was : clipOf(p, true, t);
    if (!c) return -1;
    if (!c->dict && c->state >= 0) {
        c->kind = kind;
        c->female = PED::IS_PED_MALE(p) == FALSE;
        c->dict = sitDict(kind, c->female, 0);
        askClip(*c, t);
    }
    if (c->state < 0 || t < c->look) return c->state;
    c->look = t + 150;
    if (!c->played) {
        if (STREAMING::HAS_ANIM_DICT_LOADED(int(c->dict))) playClip(*c, t);
        else if (t - c->asked > 3000) {
            logf("seats: the game doesn't load the sitting clips %08X", c->dict);
            return nextClip(*c, t);
        }
        return c->state = 0;
    }
    if (ENTITY::IS_ENTITY_PLAYING_ANIM(p, int(c->dict), int(kSitClip), 1)) {
        if (!c->on) logf("seats: the sitting clip %08X plays (way %d)", c->dict, c->step);
        if (c->on && t - c->played > 20000) c->plays = 1;  // it played a long while: something ending it now and then doesn't use up the tries
        c->on = g_clipPlayed = true;
        return c->state = 1;
    }
    if (t - c->played < 900) return c->state;  // a moment to begin
    if (c->plays < (c->on ? 6 : 2)) return playClip(*c, t), c->state;  // it ended: once more
    logf("seats: the sitting clip %08X doesn't play", c->dict);
    if (c->on) return c->state = -1;  // it played, and stopped for good: the scenarios
    return nextClip(*c, t);
}
bool clipPlays(const Ped& p) {
    const SitClip* c = clipOf(p, false, 0);
    return c && c->state > 0;
}
void stopClip(const Ped& p) {  // before they get up or let go: the clip ends, the block stays a moment
    SitClip* c = clipOf(p, false, 0);
    if (!c) return;
    if (c->played && c->dict && exists(p)) TASK::STOP_ANIM_TASK(p, int(c->dict), int(kSitClip), 4.f);
    c->drop = c->dict;
    c->p = Ped{};
    c->freed = GetTickCount64();
}
void clipsTick(ULONGLONG t) {  // a body that went: its block is free again a moment later; dictionaries nobody plays are let go of
    for (SitClip& c : g_sitClips) {
        if (c.p.valid() && !exists(c.p)) c.drop = c.dict, c.p = Ped{}, c.freed = t;
        if (c.drop && !c.p.valid() && t - c.freed > 3000) {
            if (!dictUsed(c.drop, &c)) STREAMING::REMOVE_ANIM_DICT(int(c.drop));
            c.drop = 0;
        }
    }
}
