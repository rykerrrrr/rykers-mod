import sys
if not __package__: sys.path.append(sys.path.pop(0))   # Python puts this folder first: behind its own modules and numpy with it
import os, sys

if not __package__:
    # "python -I hl2mount ..." runs this file directly; -I leaves the current folder off sys.path, so add it here.
    sys.path.insert(2, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    from hl2mount.convert import main
else:
    from .convert import main

sys.exit(main(sys.argv[1:]))
