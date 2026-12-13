#!/usr/bin/env bash
set -euo pipefail

platform=$1
build=$2
name=$3
libs=${4:-}

mkdir -p "$name"
git archive HEAD base | tar -x -C "$name"
cp COPYING.txt README.md Configuration.md "$name/"

if [ "$platform" = linux ]; then
	strip --strip-unneeded -o "$name/openetqw" "$build/openetqw"
	strip --strip-unneeded -o "$name/base.so" "$build/base.so"
	tar -czf "$name.tar.gz" "$name"
else
	x86_64-w64-mingw32-strip --strip-unneeded -o "$name/openetqw.exe" "$build/openetqw.exe"
	x86_64-w64-mingw32-strip --strip-unneeded -o "$name/base.dll" "$build/base.dll"
	cp "$libs/bin/SDL2.dll" "$libs/bin/OpenAL32.dll" "$libs/bin/libcurl-4.dll" "$name/"

	imports=$(x86_64-w64-mingw32-objdump -p "$name"/*.exe "$name"/*.dll | sed -n 's/^\s*DLL Name: //p' | sort -u)
	for dll in $(grep -iE '^(lib|sdl|openal|zlib)' <<<"$imports"); do
		if [ ! -f "$name/$dll" ]; then
			echo "$dll is not in the package" >&2
			exit 1
		fi
	done
	zip -qr "$name.zip" "$name"
fi
