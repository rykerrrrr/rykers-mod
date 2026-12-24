"""make-runtime.py: the small Python that goes with the map mounter (Rykers\\mounter\\python), out of two official downloads and nothing else.
  python -I make-runtime.py <folder with the two downloads> <folder to make: ...\\python>
Any Python 3.9 or newer runs it, also the one inside the first download. It downloads nothing. It stops when a download isn't, byte for byte, the
one named here. Every file it keeps is as it came (numpy's are compared with numpy's own list, RECORD); three small text files are ours:
  python313._pth            where this Python looks for code: its own folder. Not the PC's other Pythons, not PYTHONPATH, not the user's packages
  numpy\\_distributor_init_local.py   numpy's own place for such a thing: one thread for its matrix part. With one for each core of the PC every
                            step would ask Windows for 0.7 GB more, and results would hang on how many cores there are
  files.txt                 SHA-256, size and name of every file here. Sandbox.asi knows files.txt by its SHA-256 (mounter.h) and starts nothing else
Left out: everything that can talk to the internet (_socket, _ssl, OpenSSL), windows and sounds, databases, XML; numpy's tests, C headers, f2py, type lists.
The same downloads give the same files, so the SHA-256 at the end is always the same one."""
import base64, csv, hashlib, io, os, shutil, sys, zipfile

PY = ("python-3.13.17-embed-amd64.zip", "9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38")     # python.org
NP = ("numpy-2.3.4-cp313-cp313-win_amd64.whl", "56209416e81a7893036eea03abcb91c130643eb14233b2515c90dcac963fe99d")   # pypi.org
KEEP = ("python.exe", "python313.dll", "python313.zip", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt",
        "_ctypes.pyd", "libffi-8.dll", "_bz2.pyd", "_lzma.pyd", "_queue.pyd", "select.pyd",
        "unicodedata.pyd",   # an error's text needs it when a line of code has a letter beyond ASCII
        "_wmi.pyd")          # numpy asks for the Windows version as it starts; without this one Python would start cmd.exe for it, every time
NOT_IN = {"tests", "testing", "include", "f2py", "typing", "_pyinstaller", "doc", "core", "_examples"}
NOT = {"conftest.py", "_simd.cp313-win_amd64.pyd", "_configtool.py"}
LICENCES = {"numpy-2.3.4.dist-info/LICENSE.txt", "numpy/ma/LICENSE", "numpy/random/LICENSE.md"}
OURS = {"python313._pth": "python313.zip\n.\n",
        "numpy/_distributor_init_local.py": "# Rykers Mod: one thread for numpy's matrix part (OpenBLAS), before it loads. See make-runtime.py\nimport os\nos.environ[\"OPENBLAS_NUM_THREADS\"] = \"1\"\n"}


def wanted(n):
    p = n.split("/")
    if n in LICENCES or p[0] == "numpy.libs": return not n.endswith("/")
    return p[0] == "numpy" and not NOT_IN & set(p[1:-1]) and p[-1] not in NOT and p[-1].endswith((".py", ".pyd")) and "_tests.cp313" not in p[-1]


def main(src, out):
    if os.path.exists(out): sys.exit("%s is there already: name a new folder, or move it away first" % out)
    Z = []
    for name, sha in (PY, NP):
        b = open(os.path.join(src, name), "rb").read()
        if hashlib.sha256(b).hexdigest() != sha: sys.exit("%s is not the official one: SHA-256 %s, wanted %s" % (name, hashlib.sha256(b).hexdigest(), sha))
        Z.append(zipfile.ZipFile(io.BytesIO(b)))
    files = {n: Z[0].read(n) for n in KEEP}
    rec = {r[0]: r[1] for r in csv.reader(io.StringIO(Z[1].read("numpy-2.3.4.dist-info/RECORD").decode()))}
    for n in Z[1].namelist():
        if not wanted(n): continue
        b = Z[1].read(n)
        if rec.get(n) != "sha256=" + base64.urlsafe_b64encode(hashlib.sha256(b).digest()).rstrip(b"=").decode(): sys.exit("%s is not as numpy's own list says" % n)
        if b: files[n] = b                # an app that goes by hashes can't tell an empty file from anybody's: those few are left out ...
        elif n.endswith("/__init__.py"): sys.exit("%s is empty, and Python needs it" % n)   # ... and none of them is needed
    for n, t in OURS.items():
        if n in files: sys.exit("%s is in a download too" % n)
        files[n] = t.encode("ascii")
    files["files.txt"] = ("RYKERS PYTHON 1\n" + "".join("%s %d %s\n" % (hashlib.sha256(files[n]).hexdigest(), len(files[n]), n.replace("/", "\\")) for n in sorted(files))).encode("ascii")
    half = out + ".making"
    if os.path.isdir(half): shutil.rmtree(half)
    z = io.BytesIO()
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        for n in sorted(files):
            p = os.path.join(half, *n.split("/")); os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as f: f.write(files[n])
            pack.writestr(zipfile.ZipInfo(n), files[n], zipfile.ZIP_DEFLATED)
    os.rename(half, out)
    print("%d files, %.1f MB, %.1f MB packed: %s" % (len(files), sum(map(len, files.values())) / 1e6, len(z.getvalue()) / 1e6, out))
    print("files.txt SHA-256 (kPythonList in Sandbox's mounter.h): %s" % hashlib.sha256(files["files.txt"]).hexdigest())


if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    main(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]))
