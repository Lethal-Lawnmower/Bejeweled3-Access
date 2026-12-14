#!/bin/sh
# Makes dist/Bejeweled3-Access-<version>.zip from the Linux build. Usage: package.sh VERSION
# Prism and its notices come from the last MSVC-made package (dist/Bejeweled3-Access-0.2.1, Prism 0.18.3).
set -e
version="$1"
[ -n "$version" ] || { echo "usage: package.sh VERSION" >&2; exit 1; }
root="$(cd "$(dirname "$0")/../.." && pwd)"
old="$root/dist/Bejeweled3-Access-0.2.1"
out="$root/dist/Bejeweled3-Access-$version"
[ ! -e "$out" ] || { echo "$out already exists" >&2; exit 1; }
"$root/tools/linux/build.sh"
mkdir -p "$out/licences/mingw-w64"
cp "$root/build-linux/winmm.dll" "$old/prism.dll" "$root/packaging/README.txt" "$out/"
cp "$root/LICENSE" "$out/licences/LICENSE-Bejeweled3-Access.txt"
cp -r "$old/licences/prism" "$out/licences/"
cp /usr/share/licenses/mingw-w64-crt/COPYING.MinGW-w64-runtime.txt "$out/licences/mingw-w64/"
(cd "$out" && bsdtar -a -cf "../Bejeweled3-Access-$version.zip" ./*)
echo "packaged $out.zip"
