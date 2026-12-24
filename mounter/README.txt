The map mounter of Rykers Mod: our own scripts, the same licence as the mod.

What it does: it finds maps in the games YOU have installed, and makes the ones you pick ready for the Maps tab.
Your game files are only read, never changed. Nothing is downloaded, uploaded or shared: every map is made on
your own PC from your own games, and stays there.

Games: Half-Life 2, Episode One and Two, Lost Coast, Half-Life 2 Workshop maps, Garry's Mod and its Workshop maps,
Black Mesa and its Workshop maps, Half-Life, Opposing Force, Blue Shift and other GoldSource games.

Needs: only the games. The small Python in the folder "python" runs these scripts, and nothing has to be installed for it. It is only for the
map mounter: it doesn't touch another Python on this PC, and the parts that talk to the internet are left out of it.

Where the maps go: %LOCALAPPDATA%\larp\meshes (or mesh_dir in meshdraw.ini). A map takes about 0.2 to 1 GB.
It stops while the disk would go under 10 GB free.

Your settings: a text file mods\Rykers\mounter.txt, one line for each.
  on=0                      turns the mounter off
  folder=(its folder)        a GoldSource game that isn't on Steam

Made by others, in the folder "python":
  Python 3.13.17, (c) Python Software Foundation (python.org), PSF License: python\LICENSE.txt
  NumPy 2.3.4, (c) NumPy Developers (numpy.org), BSD License: python\numpy-2.3.4.dist-info\LICENSE.txt. The same file has the licences of what
    NumPy brings along: OpenBLAS and LAPACK (BSD), the GCC runtime library (GPL with its exception for programs like this one), and Microsoft's
    C++ runtime. Two more parts of it: python\numpy\ma\LICENSE and python\numpy\random\LICENSE.md
Their files are as they came, only fewer: no tests, no C headers, nothing for the internet. make-runtime.py in our source makes this folder again
from the two official downloads, and python\files.txt has the SHA-256 of each file.
