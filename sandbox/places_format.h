// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// places_format.h: what the three helpers of the maps at sea share. Each owns ONE file, nobody else writes in it:
//   maps      -> sandbox\places.h          the engine: builds a Map out of parts, going there and back, safety, menu, probe; and the map Flatgrass (places_flatgrass.h)
//   palette   -> sandbox\places_palette.h  which real props serve as floor, wall, beam..., with their real sizes (kParts below)
//   construct -> sandbox\places_construct.h the map Construct as a Map table (and more areas in the same way)
// Metres. A map has its own origin (0,0,0) = the middle of its main floor, TOP of the floor at z = 0, +Y north. The engine adds where it lies at sea and how high.
// Angles in the TABLES are degrees (easy to read); the engine turns them into radians. yaw: to the left seen from above. pitch: the +Y end goes up.
#pragma once
#include <cstdint>
namespace places {
enum Mat : uint8_t { GRASS, CONCRETE, ASPHALT, METAL, WOOD, BRICK, PLASTER, TILE, GLASS, RED, ORANGE, YELLOW, GREEN, BLUE, PURPLE, WHITE, BLACK, MATS };
enum Use : uint8_t { FLOOR, WALL, RAMP, BEAM, ANY };  // FLOOR and RAMP: driven and walked on, so level tops and no gaps. WALL: only has to look closed and stop things
enum : uint8_t { B_HIDDEN = 1, B_SOFT = 2, B_MUST = 4, B_ROAM = 8 };  // not seen, only there to stand on | may be left out when there are too many objects | without it the map isn't safe: no trip if it can't be made
// B_ROAM (added by maps, 23:55): a FLOOR too big to lay whole (Flatgrass' field). Only the parts near players and things are there and move along; if that can't be proven safe, the middle of it is laid fixed, as big as the objects allow. Unpitched only.
struct Box { Mat mat; Use use; float x, y, z, sx, sy, sz, yaw, pitch; uint8_t flags; };  // middle and full size of a solid the engine fills with parts. It may stand out by up to one part's overhang at the sides marked nowhere: keep 0.5 m free round openings
struct Deco { uint64_t key; float x, y, z, yaw; uint8_t flags; };  // one prop of the menu's allow list as it is, standing with its lowest point at z
struct Spot { float x, y, z, yaw; };
struct Map { const char* name; const char* about; const Box* boxes; int nBoxes; const Deco* decos; int nDecos; Spot arrive, car, friends[8]; float radius; };  // about: one short line for the menu. radius: beyond it one is "not at the map" any more
struct Part { uint64_t key; const char* name; Mat mat; uint8_t uses; float lo[3], hi[3]; uint8_t up; float gap; };  // uses: 1 << Use. lo, hi: the model's real box. up: which side lies on top (0 +Z, 1 -Z, 2 +X, 3 -X, 4 +Y, 5 -Y). gap: how far the solid lies inside the box on the top side
}  // namespace places
