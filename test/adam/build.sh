#!/bin/sh
# test/adam/build.sh OUT -- the ADAM alone on the Mac (test/adam/model.c):
# src/adam.c, src/adamnet.c and the rest, without the cart's loop.
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
out=${1:?usage: test/adam/build.sh OUT}
sdk=$repo/sdk/firmware/revc/sdk
cc -std=c11 -O2 -g -Wall -Wextra -Wno-unused-parameter -DADAM_HOST ${MODEL_CFLAGS:-} \
    -I"$repo/lib" -I"$sdk" -I"$repo/test/host" \
    "$here/model.c" "$repo/src/adam.c" "$repo/src/adamnet.c" "$repo/src/keys.c" "$repo/src/roms.c" \
    "$repo/src/speech.c" "$repo/src/sp0256.c" "$repo/src/pcm.c" \
    "$repo/lib/tms9918/tms.c" "$repo/lib/ay2sn/ay2sn.c" "$repo/test/host/tms9918.c" "$sdk/swzip.c" \
    -o "$out"
