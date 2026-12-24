// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// places_palette.h: which real props serve as floor, wall, ramp and beam of the maps at sea, best first within a material. Owner: helper palette.
// Made by gen.py from the shapes in the player's own game files; only keys and sizes, no game data.
// Seen = the visible shape, solid = the collision shape stored with the model: both read offline, not yet stood on in the game.
// FLOOR: take the BIGGEST part that fits into the box (they are sorted so), then smaller ones. WALL: upright, as the model stands; the first one is the middle size, the big
// hangar doors only for a box at least that big. gap is the solid top (feet, wheels); a hair above the box becomes a negative gap.
// No prop of the list is grass, asphalt, brick or tile, and none of size has a strong colour: kPoor. Those get a plain part of the right size until a tint or a picture
// works (LOOKS.md). Most materials (not WOOD and GLASS) have containers: the surest floor there is. The first two are for GRASS only: their roofs share a picture that no other part has.
#pragma once
#include "places_format.h"
namespace places {
constexpr uint8_t pf = 1 << FLOOR, pw = 1 << WALL, pr = 1 << RAMP, pb = 1 << BEAM;
constexpr Part kParts[] = {
    {0x6445977A2171D20Eull, "Long container, grass", GRASS, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.121f, 2.821f}, 0, 0.f},  // 2.65 x 12.22 m, 2.82 high; seen top 99% level, solid 100%; 16078 triangles; not on the menu (over 9 m)
    {0x115951FAD4C55B36ull, "Container, grass", GRASS, pf, {-1.323f, -3.443f, 0.f}, {1.323f, 3.415f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 15181 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", GRASS, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0x2B154A8ECE8C814Aull, "Garage door", GRASS, pw, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 0, 0.f},  // 4.50 x 0.11 m, 4.11 high; seen top 47% level, solid 75%; 1308 triangles
    {0xC43A165BE0BB44E0ull, "Concrete block", CONCRETE, pw|pb, {-0.403f, -1.5f, 0.f}, {0.398f, 1.559f, 1.053f}, 0, 0.f},  // 0.80 x 3.06 m, 1.05 high; seen top 46% level, solid 62%; 3182 triangles
    {0x0B9A2CBB6BDA8AE3ull, "Hangar door", CONCRETE, pw, {-0.004f, -0.564f, -0.008f}, {20.f, 0.136f, 10.f}, 0, 0.f},  // 20.00 x 0.70 m, 10.01 high; seen top 27% level, solid 27%; 6537 triangles; not on the menu (over 9 m)
    {0x37DC370EE2EDE8FCull, "Long container", CONCRETE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", CONCRETE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", CONCRETE, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0x3E59F6DAFA8136FAull, "Statue block", CONCRETE, pf, {-3.003f, -0.509f, 0.f}, {3.003f, 0.509f, 3.001f}, 1, 0.f},  // 6.01 x 1.02 m, 3.00 high; seen top 84% level, solid 100%; 2536 triangles
    {0x5BBF8CB5E331AA21ull, "Concrete beam", CONCRETE, pf|pr, {-1.939f, -0.297f, -0.009f}, {2.141f, 0.303f, 0.617f}, 1, 0.006f},  // 4.08 x 0.60 m, 0.63 high; seen top 98% level, solid 98%; 2974 triangles
    {0x161FCB0EA29A245Dull, "Concrete barrier", CONCRETE, pw|pb, {-3.468f, -0.303f, 0.f}, {2.671f, 0.302f, 0.911f}, 0, 0.f},  // 6.14 x 0.60 m, 0.91 high; seen top 22% level, solid 42%; 11349 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", CONCRETE, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0x2B154A8ECE8C814Aull, "Garage door", CONCRETE, pw, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 0, 0.f},  // 4.50 x 0.11 m, 4.11 high; seen top 47% level, solid 75%; 1308 triangles
    {0x1EDC082BDD46336Full, "Black cabinet, flat", ASPHALT, pf|pr, {-1.f, -0.639f, 0.f}, {1.f, 0.f, 1.208f}, 4, 0.f},  // 2.00 x 1.21 m, 0.64 high; seen top 100% level, solid 100%; 1852 triangles
    {0x66AF8342B1F7ACE8ull, "Dark panel", ASPHALT, pf|pr, {-0.955f, -0.1f, -0.45f}, {0.955f, 0.f, 0.45f}, 4, 0.f},  // 1.91 x 0.90 m, 0.10 high; seen top 100% level, solid 100%; 66 triangles
    {0x37DC370EE2EDE8FCull, "Long container", ASPHALT, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", ASPHALT, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", ASPHALT, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", ASPHALT, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0x2B154A8ECE8C814Aull, "Garage door", ASPHALT, pw, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 0, 0.f},  // 4.50 x 0.11 m, 4.11 high; seen top 47% level, solid 75%; 1308 triangles
    {0x2B154A8ECE8C814Aull, "Garage door", METAL, pw, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 0, 0.f},  // 4.50 x 0.11 m, 4.11 high; seen top 47% level, solid 75%; 1308 triangles
    {0xBC0C83670B4BB044ull, "Garage door, small", METAL, pw, {0.f, -0.073f, -0.002f}, {3.498f, 0.037f, 3.594f}, 0, 0.f},  // 3.50 x 0.11 m, 3.60 high; seen top 45% level, solid 56%; 1196 triangles
    {0x3685F787CC17C26Dull, "Hangar door, folded", METAL, pw, {-0.01f, -0.39f, 0.001f}, {7.898f, 0.132f, 8.357f}, 0, 0.f},  // 7.91 x 0.52 m, 8.36 high; seen top 4% level, solid 5%; 15950 triangles
    {0xA71D764C1D1A2EF1ull, "Hangar door, folded, right", METAL, pw, {-7.942f, -0.385f, 0.001f}, {0.011f, 0.13f, 8.357f}, 0, 0.f},  // 7.95 x 0.52 m, 8.36 high; seen top 4% level, solid 7%; 15990 triangles
    {0x0B9A2CBB6BDA8AE3ull, "Hangar door", METAL, pw, {-0.004f, -0.564f, -0.008f}, {20.f, 0.136f, 10.f}, 0, 0.f},  // 20.00 x 0.70 m, 10.01 high; seen top 27% level, solid 27%; 6537 triangles; not on the menu (over 9 m)
    {0xDF673116CE4CCA2Dull, "Hangar door, right", METAL, pw, {-20.003f, -0.564f, -0.008f}, {0.f, 0.136f, 10.f}, 0, 0.f},  // 20.00 x 0.70 m, 10.01 high; seen top 27% level, solid 27%; 6540 triangles; not on the menu (over 9 m)
    {0x37DC370EE2EDE8FCull, "Long container", METAL, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0xB16B5FBCA6327BC4ull, "Long container, open", METAL, pf, {-1.323f, -6.079f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.18 m, 2.82 high; seen top 99% level, solid 100%; 14015 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", METAL, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x62DF50B04482C3EEull, "Container, open", METAL, pf, {-1.323f, -3.423f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.004f},  // 2.65 x 6.84 m, 2.82 high; seen top 98% level, solid 100%; 9905 triangles
    {0xA49E33A589EEEC8Aull, "Short container", METAL, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0x07AE53CD78E1B5CCull, "Container as a wall", METAL, pw, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", METAL, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0xBC0C83670B4BB044ull, "Garage door, small, flat", METAL, pr, {0.f, -0.073f, -0.002f}, {3.498f, 0.037f, 3.594f}, 5, 0.037f},  // 3.50 x 3.60 m, 0.11 high; seen top 89% level, solid 90%; 1196 triangles
    {0x50CBEC7E71E15131ull, "Steel post", METAL, pb, {-0.056f, -0.056f, -0.191f}, {0.056f, 0.056f, 3.833f}, 0, 0.f},  // 0.11 x 0.11 m, 4.02 high; seen top 29% level, solid 80%; 544 triangles
    {0x50CBEC7E71E15131ull, "Steel post, lying", METAL, pb, {-0.056f, -0.056f, -0.191f}, {0.056f, 0.056f, 3.833f}, 4, 0.f},  // 0.11 x 4.02 m, 0.11 high; seen top 45% level, solid 85%; 544 triangles
    {0x75E6D2E2004E968Bull, "Pole", METAL, pb, {-0.127f, -0.127f, -0.01f}, {0.127f, 0.127f, 7.513f}, 0, 0.f},  // 0.25 x 0.25 m, 7.52 high; seen top 23% level, solid 56%; 3646 triangles
    {0x7C98C7673AC1CBBCull, "Wooden shelf, its back up", WOOD, pf|pr, {-0.824f, -0.334f, -0.001f}, {0.825f, 0.004f, 2.362f}, 4, 0.f},  // 1.65 x 2.36 m, 0.34 high; seen top 100% level, solid 100%; 706 triangles
    {0x2E56DDF776DC5088ull, "Long table", WOOD, pf, {-1.5f, -0.5f, 0.f}, {1.5f, 0.5f, 0.75f}, 0, 0.f},  // 3.00 x 1.00 m, 0.75 high; seen top 100% level, solid 100%; 256 triangles
    {0x347BD44F920A7E54ull, "Wooden cabinet, flat", WOOD, pf|pr, {-0.676f, -0.523f, 0.f}, {0.676f, 0.f, 1.95f}, 4, 0.f},  // 1.35 x 1.95 m, 0.52 high; seen top 100% level, solid 100%; 1336 triangles
    {0xE39D839ADC929817ull, "Building fence", WOOD, pw, {-0.061f, -0.077f, -0.099f}, {8.08f, 0.175f, 3.075f}, 0, 0.f},  // 8.14 x 0.25 m, 3.17 high; seen top 8% level, solid 17%; 6225 triangles
    {0x7C98C7673AC1CBBCull, "Wooden shelf", WOOD, pw, {-0.824f, -0.334f, -0.001f}, {0.825f, 0.004f, 2.362f}, 0, 0.f},  // 1.65 x 0.34 m, 2.36 high; seen top 100% level, solid 100%; 706 triangles
    {0x92AC93D9399BD81Bull, "Plank", WOOD, pb, {-0.017f, -0.149f, 0.f}, {0.024f, 0.134f, 3.325f}, 2, 0.f},  // 0.28 x 3.32 m, 0.04 high; seen top 96% level, solid 97%; 1222 triangles
    {0x1323951DE7AEEE82ull, "Wooden post", WOOD, pb, {-0.071f, -0.07f, -0.193f}, {0.07f, 0.07f, 2.438f}, 0, 0.f},  // 0.14 x 0.14 m, 2.63 high; seen top 99% level, solid 99%; 1140 triangles
    {0x1323951DE7AEEE82ull, "Wooden post, lying", WOOD, pb, {-0.071f, -0.07f, -0.193f}, {0.07f, 0.07f, 2.438f}, 4, 0.f},  // 0.14 x 2.63 m, 0.14 high; seen top 99% level, solid 92%; 1140 triangles
    {0xA240F12DE9138F81ull, "Blocks on pallets", BRICK, pw, {-2.312f, -2.127f, 0.f}, {2.321f, 2.095f, 3.231f}, 0, 0.f},  // 4.63 x 4.22 m, 3.23 high; seen top 89% level, solid 89%; 30046 triangles
    {0xE39D839ADC929817ull, "Building fence", BRICK, pw, {-0.061f, -0.077f, -0.099f}, {8.08f, 0.175f, 3.075f}, 0, 0.f},  // 8.14 x 0.25 m, 3.17 high; seen top 8% level, solid 17%; 6225 triangles
    {0x37DC370EE2EDE8FCull, "Long container", BRICK, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", BRICK, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", BRICK, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", BRICK, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0x01CC55631FB1E7C7ull, "Partition wall", PLASTER, pw, {-0.75f, -0.11f, -0.006f}, {0.75f, 0.11f, 3.594f}, 0, 0.f},  // 1.50 x 0.22 m, 3.60 high; seen top 68% level, solid 73%; 148 triangles
    {0x78B8938BF109F036ull, "Office cabinet", PLASTER, pw, {-0.66f, -0.492f, 0.f}, {0.66f, -0.005f, 1.95f}, 0, 0.f},  // 1.32 x 0.49 m, 1.95 high; seen top 94% level, solid 95%; 742 triangles
    {0x37DC370EE2EDE8FCull, "Long container", PLASTER, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", PLASTER, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", PLASTER, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0x78B8938BF109F036ull, "Office cabinet, flat", PLASTER, pf|pr, {-0.66f, -0.492f, 0.f}, {0.66f, -0.005f, 1.95f}, 4, 0.f},  // 1.32 x 1.95 m, 0.49 high; seen top 100% level, solid 100%; 742 triangles
    {0xABE33AF182C978E7ull, "Luggage lockers, flat", TILE, pf|pr, {-1.202f, -0.24f, 0.f}, {1.2f, 0.222f, 1.95f}, 4, -0.006f},  // 2.40 x 1.95 m, 0.46 high; seen top 100% level, solid 96%; 2456 triangles
    {0x78B8938BF109F036ull, "Office cabinet, flat", TILE, pf|pr, {-0.66f, -0.492f, 0.f}, {0.66f, -0.005f, 1.95f}, 4, 0.f},  // 1.32 x 1.95 m, 0.49 high; seen top 100% level, solid 100%; 742 triangles
    {0xABE33AF182C978E7ull, "Luggage lockers", TILE, pw, {-1.202f, -0.24f, 0.f}, {1.2f, 0.222f, 1.95f}, 0, 0.f},  // 2.40 x 0.46 m, 1.95 high; seen top 91% level, solid 98%; 2456 triangles
    {0x1E561F15A62E559Eull, "Lockers", TILE, pw, {-2.373f, -0.033f, 0.f}, {2.373f, 0.496f, 2.801f}, 0, 0.f},  // 4.75 x 0.53 m, 2.80 high; seen top 87% level, solid 96%; 2900 triangles
    {0x37DC370EE2EDE8FCull, "Long container", TILE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", TILE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", TILE, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0xB87EAFCB43D6EED7ull, "Glass panel", GLASS, pw, {-0.619f, -0.023f, 0.f}, {0.619f, 0.023f, 2.751f}, 0, 0.f},  // 1.24 x 0.05 m, 2.75 high; seen top 100% level, solid 100%; 604 triangles
    {0x15ED636284F6BBE4ull, "Glass door", GLASS, pw, {-0.974f, -0.073f, 0.f}, {0.029f, 0.077f, 2.204f}, 0, 0.f},  // 1.00 x 0.15 m, 2.20 high; seen top 27% level, solid 31%; 1080 triangles
    {0xF01145AFD2451AFCull, "Glass table", GLASS, pf, {-1.225f, -0.499f, 0.f}, {1.225f, 0.5f, 0.75f}, 0, -0.002f},  // 2.45 x 1.00 m, 0.75 high; seen top 100% level, solid 100%; 2112 triangles
    {0x532500F225ED9992ull, "Glass table 2", GLASS, pf, {-1.225f, -0.5f, 0.f}, {1.225f, 0.5f, 0.75f}, 0, -0.01f},  // 2.45 x 1.00 m, 0.75 high; seen top 100% level, solid 100%; 1296 triangles
    {0xB87EAFCB43D6EED7ull, "Glass panel, flat", GLASS, pf|pr, {-0.619f, -0.023f, 0.f}, {0.619f, 0.023f, 2.751f}, 4, 0.f},  // 1.24 x 2.75 m, 0.05 high; seen top 91% level, solid 100%; 604 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", RED, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0x37DC370EE2EDE8FCull, "Long container", RED, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", RED, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x8FE45C3C4DE4D871ull, "Soda machine", RED, pw, {-0.54f, -0.469f, 0.f}, {0.544f, 0.475f, 1.851f}, 0, 0.f},  // 1.08 x 0.94 m, 1.85 high; seen top 91% level, solid 95%; 1474 triangles
    {0x932EC90E510258BDull, "Race barrier", RED, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", RED, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", ORANGE, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0x37DC370EE2EDE8FCull, "Long container", ORANGE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", ORANGE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x932EC90E510258BDull, "Race barrier", ORANGE, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", ORANGE, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", YELLOW, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0x37DC370EE2EDE8FCull, "Long container", YELLOW, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", YELLOW, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x932EC90E510258BDull, "Race barrier", YELLOW, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", YELLOW, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", GREEN, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0x37DC370EE2EDE8FCull, "Long container", GREEN, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", GREEN, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x2052FCB3317E1414ull, "Soda machine", GREEN, pw, {-0.54f, -0.469f, 0.f}, {0.544f, 0.475f, 1.851f}, 0, 0.f},  // 1.08 x 0.94 m, 1.85 high; seen top 91% level, solid 96%; 1873 triangles
    {0x932EC90E510258BDull, "Race barrier", GREEN, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", GREEN, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", BLUE, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0xA680704198A42597ull, "Blue-green table", BLUE, pf, {-0.76f, -0.76f, 0.f}, {0.76f, 0.76f, 0.45f}, 0, 0.f},  // 1.52 x 1.52 m, 0.45 high; seen top 100% level, solid 100%; 524 triangles
    {0x37DC370EE2EDE8FCull, "Long container", BLUE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", BLUE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x932EC90E510258BDull, "Race barrier", BLUE, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", BLUE, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x4C2D8C647F76FBAEull, "Gym mat", PURPLE, pf|pr, {-1.231f, -0.617f, 0.f}, {1.231f, 0.617f, 0.047f}, 0, 0.f},  // 2.46 x 1.23 m, 0.05 high; seen top 99% level, solid 100%; 544 triangles
    {0x37DC370EE2EDE8FCull, "Long container", PURPLE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", PURPLE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0x932EC90E510258BDull, "Race barrier", PURPLE, pw|pb, {0.f, -0.357f, 0.f}, {5.788f, 0.356f, 1.139f}, 0, 0.f},  // 5.79 x 0.71 m, 1.14 high; seen top 73% level, solid 74%; 456 triangles
    {0xCA6F283BC2BBA27Cull, "Race barrier, short", PURPLE, pw|pb, {0.f, -0.357f, 0.f}, {2.954f, 0.356f, 1.139f}, 0, 0.f},  // 2.95 x 0.71 m, 1.14 high; seen top 71% level, solid 72%; 288 triangles
    {0x37DC370EE2EDE8FCull, "Long container", WHITE, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", WHITE, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", WHITE, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
    {0xEE565D7A35A64654ull, "TV, its back up", WHITE, pf|pr, {-1.13f, -0.163f, -0.644f}, {1.13f, 0.002f, 0.644f}, 5, -0.002f},  // 2.26 x 1.29 m, 0.17 high; seen top 100% level, solid 100%; 1614 triangles
    {0x78B8938BF109F036ull, "Office cabinet, flat", WHITE, pf|pr, {-0.66f, -0.492f, 0.f}, {0.66f, -0.005f, 1.95f}, 4, 0.f},  // 1.32 x 1.95 m, 0.49 high; seen top 100% level, solid 100%; 742 triangles
    {0x01CC55631FB1E7C7ull, "Partition wall", WHITE, pw, {-0.75f, -0.11f, -0.006f}, {0.75f, 0.11f, 3.594f}, 0, 0.f},  // 1.50 x 0.22 m, 3.60 high; seen top 68% level, solid 73%; 148 triangles
    {0x0B9A2CBB6BDA8AE3ull, "Hangar door", WHITE, pw, {-0.004f, -0.564f, -0.008f}, {20.f, 0.136f, 10.f}, 0, 0.f},  // 20.00 x 0.70 m, 10.01 high; seen top 27% level, solid 27%; 6537 triangles; not on the menu (over 9 m)
    {0xDF673116CE4CCA2Dull, "Hangar door, right", WHITE, pw, {-20.003f, -0.564f, -0.008f}, {0.f, 0.136f, 10.f}, 0, 0.f},  // 20.00 x 0.70 m, 10.01 high; seen top 27% level, solid 27%; 6540 triangles; not on the menu (over 9 m)
    {0x2B154A8ECE8C814Aull, "Garage door", WHITE, pw, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 0, 0.f},  // 4.50 x 0.11 m, 4.11 high; seen top 47% level, solid 75%; 1308 triangles
    {0x2B154A8ECE8C814Aull, "Garage door, flat", WHITE, pr, {0.f, -0.074f, -0.002f}, {4.5f, 0.032f, 4.108f}, 5, 0.026f},  // 4.50 x 4.11 m, 0.11 high; seen top 91% level, solid 95%; 1308 triangles
    {0x1EDC082BDD46336Full, "Black cabinet, flat", BLACK, pf|pr, {-1.f, -0.639f, 0.f}, {1.f, 0.f, 1.208f}, 4, 0.f},  // 2.00 x 1.21 m, 0.64 high; seen top 100% level, solid 100%; 1852 triangles
    {0x66AF8342B1F7ACE8ull, "Dark panel", BLACK, pf|pr, {-0.955f, -0.1f, -0.45f}, {0.955f, 0.f, 0.45f}, 4, 0.f},  // 1.91 x 0.90 m, 0.10 high; seen top 100% level, solid 100%; 66 triangles
    {0x1EDC082BDD46336Full, "Black cabinet", BLACK, pw, {-1.f, -0.639f, 0.f}, {1.f, 0.f, 1.208f}, 0, 0.f},  // 2.00 x 0.64 m, 1.21 high; seen top 92% level, solid 94%; 1852 triangles
    {0x37DC370EE2EDE8FCull, "Long container", BLACK, pf, {-1.323f, -6.098f, 0.f}, {1.323f, 6.098f, 2.821f}, 0, 0.f},  // 2.65 x 12.20 m, 2.82 high; seen top 99% level, solid 100%; 17575 triangles; not on the menu (over 9 m)
    {0x07AE53CD78E1B5CCull, "Container", BLACK, pf, {-1.323f, -3.442f, 0.f}, {1.323f, 3.418f, 2.821f}, 0, 0.f},  // 2.65 x 6.86 m, 2.82 high; seen top 98% level, solid 100%; 14718 triangles
    {0xA49E33A589EEEC8Aull, "Short container", BLACK, pf, {-1.323f, -1.849f, 0.f}, {1.323f, 1.831f, 2.821f}, 0, 0.f},  // 2.65 x 3.68 m, 2.82 high; seen top 96% level, solid 99%; 7621 triangles
};
constexpr int kPartCount = int(sizeof kParts / sizeof *kParts);
// One leaf of the hangar door, for floors laid like shingles: the door lies with its outside up (side 5), each next one 6.67 m further along its +X; its two lower leaves
// (24 and 48 cm lower, 13.2 m towards -X) go under the doors before it. 67 m2 of level floor per door, against 32 of a long container. Seen 5 cm below the solid. Not in kParts: needs its own laying.
constexpr Part kHangarLeaf = {0x0B9A2CBB6BDA8AE3ull, "Hangar door, top leaf", METAL, pf, {13.224f, -0.579f, 0.f}, {19.996f, -0.359f, 10.f}, 5, 0.f};
constexpr bool kPoor[MATS] = {true, false, true, false, false, true, false, true, false, true, true, true, true, true, true, false, false};  // in the order of Mat: GRASS, ASPHALT, BRICK, TILE and the colours are stand-ins
}  // namespace places
