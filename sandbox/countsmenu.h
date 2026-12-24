// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The menu's side of the checkbox "Autosave: Story Goes On" (counts.h). Included by menu.h, inside its namespace.
//
// While the game saves for real, nothing of sandbox may stand in a mission's way. The game can't be asked whether a mission begins, only what
// notNow() in sandbox.cpp asks: when the gameplay camera stops showing (a cutscene), what the player made is put away and the tools rest.
bool countsCoop() { return coop::holds(); }
bool countsGuest() {
    return g_net.role() == net::IN_GAME || g_net.role() == net::JOINING;
}
bool countsTogether() { return g_net.role() != net::OFF || g_hostBy; }
void land();  // fly.h
void stopEmote();                // emotes.h
void endPhoto(const char* why);  // photo.h
bool countsAnimal() { return notYourself(); }
void raceLeaving();  // races.h
// Everything the player made, and what could hold the story up. `say`: only if something went.
void countsPutAway(const char* say) {
    ballOver("put away");
    prune();
    size_t n = 0;
    for (size_t i = g_made.size(); i-- > 0;)
        if (g_made[i].kind == LINK ? unlink(g_made[i].link) : removeIt(g_made[i].e, g_made[i].kind)) {
            g_made.erase(g_made.begin() + i);
            ++n;
        }
    ++g_putAways;  // what is being made just now sees it by that
    cityOver();
    stopMaking(true);
    n += endZombies();
    rocketsOver();  // or one goes off in the story
    lampsOver();  // their bulbs too: with the spawn menu's key off nothing else would
    raceLeaving();  // or its Never Wanted would go on into the story
    g_orders.clear();
    g_builds.clear();
    close();
    lookAway();
    endPhoto("autosave: a cutscene, or over");
    effectsOver("autosave: a cutscene, or over");
    stopEmote();
    takeGun(NO_GUN);
    land();
    ownWeather();
    if (g_clockStopped) stopClock(false);  // a mission may wait for an hour, or for stars
    policeLeaving();
    teamsLeaving();  // nobody stands still or fights for you in a mission
    logf("autosave box: put away %zu, %zu left", n, g_made.size());
    if (say && n) notify(say);
}
void countsTick(ULONGLONG t) {
    for (Item& i : g_tabs[OPTIONS].items)  // the two choices show only while they are asked for
        if (i.key == GO_ON_STORY || i.key == GO_ON_WORLD) i.ok = counts::choosing() && (i.key == GO_ON_STORY || counts::g_worldSafe);
    static ULONGLONG since = 0;
    static bool done = false;
    const bool scene = counts::on() && !g_lens && !photoOn() && !rolling() && !gameCam() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && exists(me());
    if (!scene) {
        since = 0;
        done = false;
        return;
    }
    if (!since) since = t;
    if (done || t - since < 400) return;
    done = true;
    countsPutAway("A cutscene: what you made in sandbox was put away, so the story can go on");
}
void countsNote() {  // in the Options tab
    const float x = X0 + kSide + .008f, y = kBottom - .074f;
    if (counts::on()) text("Autosave is ON: the game saves for real, with everything you do. It counts.", x, y, .018f, kNo, 0, 1.f);
    else if (counts::choosing()) text(counts::g_worldSafe ? "Where should your story go on from? Click From My Story Save (best) or From The World As It Is Now." : "Click From My Story Save: the world as it is now can't be kept safely.", x, y, .018f, kText, 0, 1.f);
    else if (counts::g_phase == counts::ASKED) text("Click Autosave once more to turn it on: from then on the game saves for real.", x, y, .018f, kText, 0, 1.f);
}
