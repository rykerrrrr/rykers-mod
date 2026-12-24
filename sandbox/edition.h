// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// edition.h: which parts are in this build. Standalone: net.h includes it before everything else.
//
//   RYKERS_MAPS     maps of the games you own: the tab Maps, their hidden floors, lamps, the map mounter, mounted props and the way to the map drawer. CL=/DRYKERS_MAPS=0 leaves them out
//   RYKERS_COOP     2: the tab Friends stands in its place, grey, "Coming soon" on it, and no socket can be opened. Ask with RYKERS_COOP == 1, never #if RYKERS_COOP
//   RYKERS_EFFECTS  2: the same for the tab Effects. Ask with RYKERS_EFFECTS == 1
//   RYKERS_PLACES, RYKERS_RACES, RYKERS_BALL, RYKERS_SIXM   parts that aren't finished. They are not in this source, and always 0 here
#pragma once
#include "public.h"
#ifndef RYKERS_MAPS
#define RYKERS_MAPS 1
#endif
#ifndef RYKERS_PLACES
#define RYKERS_PLACES (!RYKERS_PUBLIC)
#endif
#ifndef RYKERS_RACES
#define RYKERS_RACES (!RYKERS_PUBLIC)
#endif
#ifndef RYKERS_COOP
#define RYKERS_COOP (RYKERS_PUBLIC ? 2 : 1)
#endif
#ifndef RYKERS_BALL
#define RYKERS_BALL (!RYKERS_PUBLIC)
#endif
#ifndef RYKERS_EFFECTS
#define RYKERS_EFFECTS (RYKERS_PUBLIC ? 2 : 1)
#endif
#ifndef RYKERS_SIXM
#define RYKERS_SIXM (!RYKERS_PUBLIC && RYKERS_COOP == 1)
#endif
// RACE_TEXT("Finish the race first"): a piece of text that only stands there when there are races
#define RACE_TEXT(s) ""
// COOP_TEXT("Friends see it too."): a piece of text that only stands there when playing together is on
#define COOP_TEXT(s) ""
// BALL_TEXT("A ball can't sit"): the same for the rolling ball
#define BALL_TEXT(s) ""
constexpr bool kBall_ = RYKERS_BALL != 0;
constexpr bool kMaps_ = RYKERS_MAPS != 0, kPlaces_ = RYKERS_PLACES != 0, kCoop = RYKERS_COOP == 1, kCoopSoon = RYKERS_COOP == 2, kEffects_ = RYKERS_EFFECTS == 1, kEffectsSoon = RYKERS_EFFECTS == 2;
