import sys
if not __package__: sys.path.append(sys.path.pop(0))   # Python puts this folder first: behind its own modules and numpy with it
import os, sys

# "python -I bspmount ..." runs this file directly; -I leaves the current folder off sys.path, so add our folder,
# and hl2mount's folder (..\..\mount) so its VPK/VTF/MDL readers can be imported (not copied).
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, os.path.dirname(here))
sys.path.insert(3, os.path.join(os.path.dirname(os.path.dirname(here)), "mount"))
from bspmount.main import main

sys.exit(main(sys.argv[1:]))
