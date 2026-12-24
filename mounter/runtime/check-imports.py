"""check-imports.py <mounter folder>...: with the packed Python: every module that any script there names can be imported, or is a script of ours.
  python\\python.exe -I -B check-imports.py <folder>"""
import ast, importlib, os, sys
bad, seen = [], {}
for root in map(os.path.abspath, sys.argv[1:]):
    files = [os.path.join(d, f) for d, ds, fs in os.walk(root) if not set(os.path.relpath(d, root).split(os.sep)) & {"python", ".git", "tests", "test", "out", "runtime", "__pycache__"} for f in fs if f.endswith(".py")]
    own = {os.path.basename(f)[:-3] for f in files} | {os.path.basename(os.path.dirname(f)) for f in files if f.endswith("__init__.py")}
    for f in files:
        for n in ast.walk(ast.parse(open(f, encoding="utf-8").read())):
            names = [a.name for a in n.names] if isinstance(n, ast.Import) else [n.module] + ["%s.%s" % (n.module, a.name) for a in n.names] if isinstance(n, ast.ImportFrom) and n.module and not n.level else []
            for m in names:
                if m.split(".")[0] in own: continue
                if m not in seen:
                    try: importlib.import_module(m); seen[m] = True
                    except ImportError:
                        up, _, what = m.rpartition("."); seen[m] = bool(up) and up in sys.modules and hasattr(sys.modules[up], what)
                if not seen[m]: bad.append("%s: %s" % (os.path.relpath(f, root), m))
            if isinstance(n, ast.Attribute):   # np.linalg..., numpy's parts are loaded when they are first used
                q, k = n, []
                while isinstance(q, ast.Attribute): k.insert(0, q.attr); q = q.value
                if isinstance(q, ast.Name) and q.id in ("np", "numpy"):
                    o = importlib.import_module("numpy")
                    for a in k[:2]:
                        if not hasattr(o, a):
                            if o is sys.modules["numpy"] or type(o).__name__ == "module": bad.append("%s: numpy.%s" % (os.path.relpath(f, root), ".".join(k[:2])))
                            break
                        o = getattr(o, a)
    print("%d scripts in %s" % (len(files), root))
print("%d modules asked for: %s" % (len(seen), ", ".join(sorted(m for m in seen if "." not in m)))); print("missing: " + ("; ".join(sorted(set(bad))) or "none")); sys.exit(bool(bad))
