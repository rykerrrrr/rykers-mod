// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Between Sandbox.asi and SandboxInput.dll.
#pragma once
// What is kept from the game: nothing; Q, Z, X and V; all but walking; everything; with a gun of ours in the hands also the mouse's buttons, the
// wheel and R; while it holds something E too; while that is turned, the mouse's movement and Shift as well. On a seat everything that would make you
// move, fight or get up; beside one E. INPUT_FLY on top of any of these while you fly: what walks, jumps and ducks, for V and for flying.
enum { INPUT_OFF = 0, INPUT_SANDBOX = 1, INPUT_MENU = 2, INPUT_TYPING = 3, INPUT_GUN = 4, INPUT_HOLD = 5, INPUT_TURN = 6, INPUT_SIT = 7, INPUT_BESIDE = 8, INPUT_FLY = 64 };
enum { INPUT_LET_V = 1, INPUT_LET_Q = 2, INPUT_SWAP_AQ = 4, INPUT_SWAP_WZ = 8 };  // SandboxInputLetKeys. SWAP: these two have changed places (playkeys.h)
enum { INPUT_KEY = 1, INPUT_CLICK = 2, INPUT_RIGHT = 3, INPUT_WHEEL = 4 };
struct InputEvent { int what, value; float x, y; };  // value: the key, or how far the wheel turned; x, y: 0..1 of the window
