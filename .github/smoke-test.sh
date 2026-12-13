#!/usr/bin/env bash
set -euo pipefail

dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
tar -C "$dir" --strip-components=1 -xzf "$1"

symbols=$(ldd -r "$dir/base.so" 2>&1)
if grep -E 'not found|undefined symbol' <<<"$symbols"; then
	exit 1
fi

export HOME=$dir/home XDG_CONFIG_HOME=$dir/home/config XDG_DATA_HOME=$dir/home/data
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"

log=$(timeout 60 "$dir/openetqw" </dev/null 2>&1 || true)
echo "$log"
grep -q "Couldn't find the Enemy Territory: Quake Wars paks" <<<"$log"
