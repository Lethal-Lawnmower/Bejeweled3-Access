#!/bin/sh
# Builds the mod on Linux with clang and mingw-w64 (no Microsoft tools): build-linux/winmm.dll
# Needs: clang, mingw-w64-gcc, and Prism in deps/prism-x86. See docs/building.md.
set -e
root="$(cd "$(dirname "$0")/../.." && pwd)"
out="$root/build-linux"
prism="$root/deps/prism-x86"
tool=i686-w64-mingw32
mkdir -p "$out"
cd "$root"

flags="--target=i686-w64-windows-gnu -std=c++17 -O2 -fms-extensions -fasm-blocks -Wall
 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE -include tools/linux/seh_compat.h -Isrc/proxy"
objects=""
for file in src/proxy/*.cpp src/mod/*.cpp src/haptics/*.cpp; do
	object="$out/$(basename "$file" .cpp).o"
	# shellcheck disable=SC2086  # flags are separate words
	clang++ $flags -I"$prism/include" -ffile-prefix-map="$root"=. -c "$file" -o "$object"
	objects="$objects build-linux/$(basename "$object")"
done

# prism.dll is loaded on first use, so a missing file is logged instead of stopping the game.
{ printf 'LIBRARY prism.dll\nEXPORTS\n'; $tool-objdump -p "$prism/bin/prism.dll" | grep -oE ' prism_[a-z_0-9]+$'; } > "$out/prism.def"
$tool-dlltool --input-def "$out/prism.def" --output-delaylib "$out/libprism_delay.a"

# shellcheck disable=SC2086
$tool-g++ -shared -static -s -o "$out/winmm.dll" $objects src/proxy/winmm_exports.def \
	-Wl,--enable-stdcall-fixup "$out/libprism_delay.a" -luser32 -lbcrypt -lhid -lsetupapi -lws2_32 -lole32 -luuid
echo "built $out/winmm.dll"
