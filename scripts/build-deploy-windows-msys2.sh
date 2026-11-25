#!/usr/bin/env bash

set -euo pipefail

if [[ $# -lt 3 || $# -gt 4 ]]; then
	echo "usage: $0 <output-dir> <build-dir> <msys-prefix> [jobs]" >&2
	exit 1
fi

output_dir="$1"
build_dir="$2"
msys_prefix="$3"
jobs="${4:-4}"

export PATH="${msys_prefix}/bin:/usr/bin:${msys_prefix}/share/qt6/bin:${PATH}"

script_dir="${BASH_SOURCE[0]%/*}"
if [[ "$script_dir" == "${BASH_SOURCE[0]}" ]]; then
	script_dir="."
fi
repo_root="$(cd "$script_dir/.." && pwd)"

resolve_path() {
	if [[ "$1" == /* ]]; then
		printf '%s\n' "$1"
	else
		printf '%s/%s\n' "$repo_root" "$1"
	fi
}

output_dir="$(resolve_path "$output_dir")"
build_dir="$(resolve_path "$build_dir")"

if [[ ! "$jobs" =~ ^[1-9][0-9]*$ ]]; then
	echo "error: jobs must be a positive integer" >&2
	exit 1
fi

if [[ ! -d "$msys_prefix" ]]; then
	echo "error: MSYS2 prefix does not exist: $msys_prefix" >&2
	exit 1
fi

export PKG_CONFIG_PATH="${msys_prefix}/lib/pkgconfig${PKG_CONFIG_PATH:+:${PKG_CONFIG_PATH}}"

for command_name in cmake ninja pkg-config windeployqt6.exe; do
	if ! command -v "$command_name" >/dev/null 2>&1; then
		echo "error: required build tool not found in PATH: $command_name" >&2
		exit 1
	fi
done

echo "Configuring Chiaki for MSYS2 prefix $msys_prefix"
cmake -S "$repo_root" -B "$build_dir" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_PREFIX_PATH="$msys_prefix" \
	-DCHIAKI_ENABLE_GUI=ON \
	-DCHIAKI_ENABLE_CLI=OFF \
	-DCHIAKI_ENABLE_TESTS=OFF \
	-DCHIAKI_ENABLE_STEAMDECK_NATIVE=OFF \
	-DCHIAKI_ENABLE_LEGION_GO_NATIVE=ON \
	-DCHIAKI_ENABLE_ROGALLY_NATIVE=AUTO \
	-DCHIAKI_LIB_ENABLE_OPUS=ON \
	-DCHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER=ON

echo "Building Chiaki"
cmake --build "$build_dir" --target chiaki --parallel "$jobs"

echo "Deploying portable app to $output_dir"
"$repo_root/scripts/deploy-windows-msys2.sh" \
	"$output_dir" \
	"$build_dir/gui/chiaki.exe" \
	"$build_dir/third-party/cpp-steam-tools" \
	"$msys_prefix" \
	"$repo_root/gui/src/qml"
