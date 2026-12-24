# Credits

Rykers Mod is free software under the GNU General Public License, version 3 or (at your option) any later version
(GPL-3.0-or-later). The full text is in COPYING.

## Not affiliated
Rykers Mod is an unofficial fan mod. It is not made by, endorsed by or connected to Rockstar Games or Take-Two Interactive.
"Grand Theft Auto", "GTA" and "GTA VI" are trademarks of Take-Two Interactive. All other names belong to their owners. No
game code, game files or converted maps are in it. Names of other games are there only to say which of your own games the map mounter can read.
The film and the photo behind the app are our own recording of the mod. It is also not affiliated with the projects below.

## Needed to run it, installed separately, not in this download
- **Kerosene** (ACDevkit and the Kerosene contributors), MIT: the mod loader and menu that Sandbox.asi and RykersOutfits.asi plug into.
- **ViceHook** (Ethan Aldrich), MIT: the host that loads Kerosene and calls the game's script functions.
- **Vodka**, GPL-3.0-or-later: the runner the game plays in. The save lock follows its save folder layout, and the online guard
  checks that its network cut-off is there. {DRAWER}The map drawer holds parts of its code, see below.{/DRAWER}

{DRAWER}
## In the download, made with code that isn't ours
- **RykersMapDraw.dll**, the map drawer. It is under GPL-3.0-or-later like the rest of Rykers Mod. Most of its drawing comes from a
  version of **Vodka** 0.8.1 that we changed for Rykers Mod in 2026: how a map is written into the game's picture, and parts of the
  shader. Vodka is by the Vodka contributors, under GPL-3.0-or-later. Also in it: `zlib-rs` (Trifecta Tech Foundation, Zlib licence)
  and Microsoft's `windows` libraries for Rust (MIT or Apache-2.0). The whole source is in the folder `mapdraw` of the public repo of
  Rykers Mod, next to the source of the mod.
{/DRAWER}

## In the download, not ours, under their own licences
Both are in `Rykers\mounter\python`, unchanged but with the parts left out that the map mounter doesn't need. It runs only for that,
and doesn't touch any other Python on your PC.
- **Python** 3.13.17 (Python Software Foundation and its contributors), PSF License: `LICENSE.txt` there, with the licences of
  what is built into it (bzip2, libffi, xz, zlib, Microsoft's C runtime and others).
- **NumPy** 2.3.4 (the NumPy developers), BSD-3-Clause: `numpy-2.3.4.dist-info\LICENSE.txt` there, with the licences of what
  NumPy carries (OpenBLAS, LAPACK, the GCC runtime and others).

## In the source, not ours, under their own licences
- `kerosene_addon.h`: Kerosene's addon header (MIT, copyright (c) 2026 ACDevkit and the Kerosene contributors).
- The way a clothing piece is loaded and put on follows Kerosene's `metaped.cpp`; the model key and the weapon groups follow its
  `util.cpp` and `weapons.cpp` (MIT, same copyright).
- ViceHook's SDK headers (MIT, copyright (c) 2026 Ethan Aldrich). The names of the script functions come from the GTA VI NativeDB
  of ScriptHook VI, CC BY 4.0.

## Learned from, no code copied
- **FasterMP**, which was SixM (GPL-3.0-or-later): how to play animation clips, keep limp people safe and look after the game's tables.
- **VISE** (MIT), through Kerosene: the script calls that paint cars.

## Sounds and pictures
The sounds of the menu are made by the mod itself from sine waves and noise. `glow.png` is our own picture. `props.txt` holds our
own names and groups with the game's numbers for its props.

## How it was made
AI tools were used to help write the code and the texts. The mod was tried in the game by a person.

## The MIT licence
It is the licence of these parts that are built into the mod's programs:
- the headers of Kerosene: Copyright (c) 2026 ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, https://kerosene.gg)
- the headers of ViceHook: Copyright (c) 2026 Ethan Aldrich
{DRAWER}
- the `windows` libraries for Rust, in the map drawer: Copyright (c) Microsoft Corporation.
{/DRAWER}

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
