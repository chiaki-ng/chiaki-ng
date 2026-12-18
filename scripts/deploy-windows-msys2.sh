#!/usr/bin/env bash

set -euo pipefail

if [[ $# -ne 5 ]]; then
    echo "usage: $0 <output-dir> <exe-path> <tool-dir> <msys-prefix> <qml-dir>" >&2
    exit 1
fi

output_dir="$1"
exe_path="$2"
tool_dir="$3"
msys_prefix="$4"
qml_dir="$5"

mkdir -p "$output_dir"
cp "$exe_path" "$output_dir/"

export PATH="${tool_dir}:${msys_prefix}/bin:${msys_prefix}/share/qt6/bin:${PATH}"
export QT_PLUGIN_PATH="${msys_prefix}/share/qt6/plugins"
export QML2_IMPORT_PATH="${msys_prefix}/share/qt6/qml"

# Read each binary's import table with objdump instead of running ldd: ldd loads the binary, and
# under the x64 emulation MSYS2 uses on Windows ARM that load could hang the job for hours
objdump_cmd=""
for candidate in llvm-objdump objdump; do
    if command -v "$candidate" >/dev/null; then
        objdump_cmd="$candidate"
        break
    fi
done
if [[ -z "$objdump_cmd" ]]; then
    echo "error: neither llvm-objdump nor objdump found" >&2
    exit 1
fi

# Where the imports are looked up; anything not found here is a Windows system DLL
search_dirs=("$tool_dir" "$msys_prefix/bin")

# DLLs to leave for Windows to supply. The GPU driver installs its own Vulkan loader, so use that
# rather than a bundled one that may not work with the installed driver
skip_dlls=("vulkan-1.dll")

declare -A queued_paths=()
declare -A scanned_paths=()
declare -A copied_paths=()

queue=()

extract_dependencies() {
    local binary="$1"
    local imports
    if ! imports="$("$objdump_cmd" -p "$binary" | awk '/DLL Name:/ { sub(/\r$/, "", $3); print $3 }')"; then
        echo "error: $objdump_cmd could not read $binary" >&2
        exit 1
    fi

    local name dir
    while IFS= read -r name; do
        [[ -n "$name" ]] || continue
        local skip skipped=false
        for skip in "${skip_dlls[@]}"; do
            if [[ "${name,,}" == "${skip,,}" ]]; then
                skipped=true
                break
            fi
        done
        [[ "$skipped" == false ]] || continue
        for dir in "${search_dirs[@]}"; do
            if [[ -f "$dir/$name" ]]; then
                printf '%s\n' "$dir/$name"
                break
            fi
        done
    done <<< "$imports"
}

enqueue_dependency() {
    local dependency="$1"

    [[ -n "$dependency" ]] || return 0

    if [[ -z "${copied_paths["$dependency"]+x}" ]]; then
        echo "Copied $dependency"
        cp -f "$dependency" "$output_dir/"
        copied_paths["$dependency"]=1
    fi

    if [[ -z "${queued_paths["$dependency"]+x}" ]]; then
        queue+=("$dependency")
        queued_paths["$dependency"]=1
    fi
}

scan_dependencies() {
    while [[ ${#queue[@]} -gt 0 ]]; do
        current="${queue[0]}"
        queue=("${queue[@]:1}")

        if [[ -n "${scanned_paths["$current"]+x}" ]]; then
            continue
        fi
        scanned_paths["$current"]=1

        # A command substitution, not a process substitution, so a failed read stops the script
        dependencies="$(extract_dependencies "$current")"
        while IFS= read -r dependency; do
            enqueue_dependency "$dependency"
        done <<< "$dependencies"
    done
}

# SDL3 and Steam Tools can be loaded dynamically and may not appear in the executable's imports.
shopt -s nullglob
for sdl3 in "$msys_prefix/bin"/SDL3*.dll; do
    if [[ -f "$sdl3" ]]; then
        enqueue_dependency "$sdl3"
    fi
done
steam_tools_dll="$tool_dir/libcpp-steam-tools.dll"
if [[ ! -f "$steam_tools_dll" ]]; then
    # cpp-steam-tools is built in-tree, not installed into the MSYS2 prefix
    build_dir="$(dirname "$(dirname "$exe_path")")"
    steam_tools_dll="$build_dir/third-party/cpp-steam-tools/libcpp-steam-tools.dll"
fi
if [[ -f "$steam_tools_dll" ]]; then
    enqueue_dependency "$steam_tools_dll"
fi
shopt -u nullglob

# FFmpeg is linked through pkg-config and libplacebo's libav glue, but avformat/swscale are
# pulled in by that glue rather than by the executable, so they are not in its import table.
for ffmpeg_dll in "$msys_prefix/bin"/avformat*.dll "$msys_prefix/bin"/swscale*.dll; do
    if [[ -f "$ffmpeg_dll" ]]; then
        enqueue_dependency "$ffmpeg_dll"
    fi
done

exe_name="$(basename "$exe_path")"
exe_output="$output_dir/$exe_name"
queue+=("$exe_output")
queued_paths["$exe_output"]=1
scan_dependencies

windeployqt6.exe --no-translations --qmldir="$qml_dir" "$exe_output"

# windeployqt6 only deploys QML plugins for QML it can find on disk. When the app's QML is
# compiled into the binary as a .qrc resource there is nothing for it to scan, so the whole
# qml/ module tree is missing and the app dies at startup with "module ... is not installed".
# Stage the module tree from the MSYS2 prefix; the plugin DLLs it contains are picked up by the
# dependency scan below.
qml_src="$msys_prefix/share/qt6/qml"
if [[ -d "$qml_src" ]]; then
    echo "Staging QML modules from $qml_src"
    mkdir -p "$output_dir/qml"
    cp -Rf "$qml_src/." "$output_dir/qml/"
fi

# Qt plugins and other deployed DLLs may have dependencies not imported by the executable.
# Repeat until the closure is complete: a plugin staged in one pass can pull in a library that
# another plugin needs, which a single pass over the initial file list would miss.
for ((pass = 1; pass <= 8; pass++)); do
    if ! staged_binaries="$(find "$output_dir" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print)"; then
        echo "error: could not enumerate deployed binaries in $output_dir" >&2
        exit 1
    fi
    added=0
    while IFS= read -r binary; do
        [[ -n "$binary" ]] || continue
        if [[ -z "${queued_paths["$binary"]+x}" ]]; then
            queue+=("$binary")
            queued_paths["$binary"]=1
            added=$((added + 1))
        fi
    done <<< "$staged_binaries"
    if [[ $added -eq 0 ]]; then
        break
    fi
    scan_dependencies
done

# Remove system-provided DLLs that Windows already supplies and
# should not be bundled with the MSYS2 build (e.g. D3D compiler). Use
# case-insensitive globbing to catch variants like `D3Dcompiler_47`.
(
    shopt -s nocaseglob
    rm -f "$output_dir"/d3dcompiler*.dll
)

echo "Deployment ready: $output_dir"
