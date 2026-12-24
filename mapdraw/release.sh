#!/bin/bash
# release.sh: the file for players, in out/ : no names of folders of the PC it is made on in it. Nothing is downloaded.
cd "$(dirname "$0")"; H=$(cygpath -w "$HOME"); P=$(cygpath -w "$PWD")
export CARGO_ENCODED_RUSTFLAGS=$(printf -- '-Ctarget-feature=+crt-static\x1f--remap-path-prefix=%s=rykers-map-draw\x1f--remap-path-prefix=%s=home\x1f-Clink-arg=/PDBALTPATH:RykersMapDraw.pdb' "$P" "$H")
cargo build --release --offline -j ${J:-4} --target-dir target/public 2>&1 | grep -E "^error|Finished" -A6; mkdir -p out; cp target/public/release/RykersMapDraw.dll out/
grep -a -c -i "$(basename "$HOME")" out/RykersMapDraw.dll && echo "A NAME IS LEFT IN IT"; ls -l out; sha256sum out/RykersMapDraw.dll
