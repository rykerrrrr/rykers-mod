// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// places_none.h: the build without maps at sea (edition.h: RYKERS_PLACES 0). Included by places.h instead of the layouts. No map can be named, gone to
// or invited to: kMapN is 0, and the menu puts nothing under Places. (One empty entry, because C++ has no empty table.)
namespace places {
constexpr Map kNoMap = {"", "", nullptr, 0, nullptr, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {}, 0};
const Map* const kMaps[] = {&kNoMap};
const float kOver[] = {0.f};
const char* mapMissing(int) { return ""; }
}  // namespace places
