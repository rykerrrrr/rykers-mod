import sys
if not __package__: sys.path.append(sys.path.pop(0))   # Python puts this folder first: behind its own modules and numpy with it
import os, sys, ctypes

# hl2fix: below-normal priority (BELOW_NORMAL_PRIORITY_CLASS), so the PC and any running game stay smooth
ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)

# "python -I bspmount_ws ..." runs this file directly; -I leaves the current folder off sys.path, so add our folder.
# hl2ws: our folder (the mounter's hl2ws) also holds the changed hl2mount copy (Workshop VPKs, guard = the mounter's mount\out); the
# original the mounter's mount\hl2mount is NOT put on the path, so the copy is the one imported.
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, os.path.dirname(here))
from bspmount_ws.main import main

sys.exit(main(sys.argv[1:]))
