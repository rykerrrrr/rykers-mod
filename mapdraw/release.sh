#!/bin/bash
# release.sh: the file for players, in out/ : no names of folders of the PC it is made on in it. Nothing is downloaded.
set -euo pipefail
cd "$(dirname "$0")"; H=$(cygpath -w "$HOME"); P=$(cygpath -w "$PWD")
export CARGO_ENCODED_RUSTFLAGS=$(printf -- '-Ctarget-feature=+crt-static\x1f--remap-path-prefix=%s=rykers-map-draw\x1f--remap-path-prefix=%s=home\x1f-Clink-arg=/PDBALTPATH:RykersMapDraw.pdb' "$P" "$H")
# A DLL left in out/ from an earlier build must never pass for this build's.
rm -f out/RykersMapDraw.dll
set +e
cargo build --release --offline -j "${J:-4}" --target-dir target/public 2>&1 | grep -E "^error|Finished" -A6
build=${PIPESTATUS[0]}
set -e
if [ "$build" -ne 0 ]; then
  echo "cargo build failed (status $build)" >&2
  exit "$build"
fi
mkdir -p out
cp target/public/release/RykersMapDraw.dll out/
name=$(basename "$HOME")
if [ -n "$name" ]; then
  check=0
  grep -a -q -i -F -e "$name" -- out/RykersMapDraw.dll || check=$?
  if [ "$check" -eq 0 ]; then
    echo "A NAME IS LEFT IN IT" >&2
    rm -f out/RykersMapDraw.dll
    exit 1
  elif [ "$check" -gt 1 ]; then
    echo "could not check the DLL for the user name (grep status $check)" >&2
    rm -f out/RykersMapDraw.dll
    exit "$check"
  fi
fi
ls -l out
sha256sum out/RykersMapDraw.dll
