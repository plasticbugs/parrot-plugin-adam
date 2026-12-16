#!/bin/sh
# test/adam/mame.sh OUT SECONDS [MAME options] -- MAME's adam, headless,
# with a snapshot every SNAP_EVERY frames (600) into OUT, and Lua scripts
# of ours (LUA=file). The ROMs: ADAM_ROMS, a folder with MAME's adam.zip,
# adam_kb.zip, adam_ddp.zip, adam_fdc.zip and adam_prn.zip.
#
# Never a window: SDL_VIDEODRIVER=dummy, -video none -videodriver dummy
# -window -nomaximize, and -seconds_to_run so it can't hang.
#   test/adam/mame.sh out 60 -flop1 "$PWD/game.dsk"
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: test/adam/mame.sh OUT SECONDS [options]}
secs=${2:?usage: test/adam/mame.sh OUT SECONDS [options]}
shift 2
: "${ADAM_ROMS:?ADAM_ROMS: the folder with MAME's adam.zip and its devices' zips}"
mkdir -p "$out/cfg" "$out/nvram" "$out/snap" "$out/diff"
export SNAP_EVERY=${SNAP_EVERY:-600}
script=$out/run.lua
cat "$here/snap.lua" > "$script"
for f in ${LUA:-}; do cat "$f"; done >> "$script"     # (LUA="A.lua B.lua": each, in turn)
SDL_VIDEODRIVER=dummy mame adam -rompath "$ADAM_ROMS" "$@" \
    -cfg_directory "$out/cfg" -nvram_directory "$out/nvram" -snapshot_directory "$out/snap" \
    -diff_directory "$out/diff" -noreadconfig -snapname 'f%i' \
    -autoboot_script "$script" \
    -video none -videodriver dummy -window -nomaximize -sound none \
    -nothrottle -skip_gameinfo -seconds_to_run "$secs" >"$out/mame.log" 2>&1 || {
    tail -5 "$out/mame.log" >&2
    exit 1
}
