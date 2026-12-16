#!/usr/bin/env python3
"""test/adam/statecmp.py A.state B.state -- two ADAM state dumps (MAME's from
test/adam/state.lua, the model's -dump), frame by frame: the frames whose
video memory and registers are the same, the first that differ and how."""
import struct
import sys

REC = 4 + 4 + 16 + 8 + 0x4000 + 0x10000


def frames(path):
    out = {}
    with open(path, 'rb') as f:
        while True:
            r = f.read(REC)
            if len(r) < REC:
                break
            n = struct.unpack_from('<I', r, 4)[0]
            out[n] = r
    return out


def main():
    a, b = frames(sys.argv[1]), frames(sys.argv[2])
    common = sorted(set(a) & set(b))
    same_v = same_all = 0
    shown = 0
    for n in common:
        ra, rb = a[n], b[n]
        va, vb = ra[24:24 + 8 + 0x4000], rb[24:24 + 8 + 0x4000]
        if va == vb:
            same_v += 1
            if ra[8:] == rb[8:]:
                same_all += 1
            continue
        if shown < 5:
            diff = [i for i in range(len(va)) if va[i] != vb[i]]
            regs = [i for i in diff if i < 8]
            vr = [i - 8 for i in diff if i >= 8]
            pa = struct.unpack_from('<8H', ra, 8)
            pb = struct.unpack_from('<8H', rb, 8)
            print(f"frame {n}: {len(vr)} video bytes differ"
                  + (f" ({vr[0]:04X}-{vr[-1]:04X})" if vr else "")
                  + (f", registers {regs}" if regs else "")
                  + f"; PC {pa[0]:04X} / {pb[0]:04X}")
            shown += 1
    print(f"{same_v} of {len(common)} frames: the same video memory and registers;"
          f" {same_all} the same Z80 registers and RAM too")


if __name__ == '__main__':
    main()
