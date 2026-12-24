// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Whose a person or vehicle is to the game: every check of the population type goes through here. Included by guns.h, inside menu.h's namespace.
//
// The game's numbers (1.0.2.1, read in the program, ag\realcity and ag\realboth): GET_ENTITY_POPULATION_TYPE gives its inner type t as t + 1 from 2 on.
// So the city's traffic and people say 6 or less, the game's permanent ones (your own cars, the story's people) 7, a script's (a mission's, and all the
// mod makes) 8. GTA V said 5, 6 and 7: test 6 took 6 for "the game keeps it by itself" and 7 for a mission's, and so held no street car at all.
enum Pop { POP_CITY, POP_KEPT, POP_SCRIPT };
Pop popOf(const Entity& e) {
    const int t = int(ENTITY::GET_ENTITY_POPULATION_TYPE(e));
    return t == 7 ? POP_KEPT : t == 8 ? POP_SCRIPT : POP_CITY;
}
// What the mod made is never another script's, whatever the game says: DOES_ENTITY_BELONG_TO_THIS_SCRIPT asks about the thread that asks, and what was made
// on the worker fiber may be another thread's to the game (or the mod's thread changes). So: what make() made (ours.h; a race's, a co-op ride, a friend's
// copies and bodies), what is on g_made, a friend's things and the zombies of RykersOutfits.asi.
const std::vector<Entity>& zombieList(ULONGLONG t);  // zombies.h
namespace coop { bool isRide(const Entity& e); }      // coop.h
bool modMade(const Entity& e) { return weMade(e) || mine(e) || theirs(e) || friendAt(e) >= 0 || coop::isRide(e) || has(zombieList(GetTickCount64()), e); }
bool scriptsOwn(const Entity& e) {  // a mission entity of another script than this one: a mission's, or one the game keeps for good
    return ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) && !ENTITY::DOES_ENTITY_BELONG_TO_THIS_SCRIPT(e) && !modMade(e);
}
bool gamesOwn(const Entity& e) { return popOf(e) == POP_KEPT || scriptsOwn(e); }  // never the mod's to take, move or give away. Kept for good is the game's even if the mod made it: it took it (a car you keep)
bool ofOurScript(const Entity& e) { return popOf(e) == POP_SCRIPT && !scriptsOwn(e); }  // a mission entity of the mod's own
