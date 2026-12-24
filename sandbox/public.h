// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// public.h: the words and switches of this build. Standalone: net.h includes it, so every file sees the same.
#pragma once
#ifndef RYKERS_PUBLIC
#define RYKERS_PUBLIC 1
#endif
constexpr bool kPublic = RYKERS_PUBLIC != 0;
#ifndef RYKERS_SUITS  // costumes of an addon's own: not in this build, and always 0 here
#define RYKERS_SUITS (!RYKERS_PUBLIC)
#endif
#define RYKERS_OUTFITS "RykersOutfits.asi"
#define RYKERS_OUTFITS_NAME "RykersOutfits"
#define RYKERS_OUTFITS_NEW "RykersOutfits.asi"
#define RYKERS_A_SUIT "costume"
// RYKERS_PUBLIC_MARK: one line at file scope in Sandbox.asi and RykersOutfits.asi; the public pack's check tells the public programs by this text
#define RYKERS_PUBLIC_MARK extern "C" __declspec(dllexport) const char kRykersPublicBuild[] = "RYKERS_PUBLIC_BUILD";
#define RYKERS_GET_NEWEST "get it where you got the mod, and close the game first"
#define RYKERS_NO_RELAY "Co-op is a beta. No relay set: use your own (Tailscale, Hamachi, or a relay of your own)."
#define RYKERS_NO_SERVER "No relay set: use your own. Join with an invite: that works without one."
