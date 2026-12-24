"""Rykers Mod's map mounter. Sandbox.asi starts it in the background with the small Python beside it:
  python\\python.exe -I -B automount.py --idle --out <mesh folder>
It finds the maps of YOUR OWN installed games (Half-Life 2, its episodes, Lost Coast, HL2 Workshop, Garry's Mod and its Workshop,
Black Mesa and its Workshop, Blue Shift), converts the new ones one at a time at low priority into the mesh folder and adds them to
maps.txt there. Game files are only read. Nothing is downloaded, uploaded or shared. --dry-run lists what it would do and writes nothing."""
import os, runpy, sys
sys.dont_write_bytecode = True   # nothing is written among these files

main = os.path.join(os.path.dirname(os.path.abspath(__file__)), "mount", "automount.py")
sys.argv[0] = main
runpy.run_path(main, run_name="__main__")
