#!/usr/bin/env python3
"""test/adam/mkwritetest.py OUT.dsk -- a 160K ADAM disk for the write-back
test: its boot block (block 0, which EOS loads at $C800 and runs) writes
itself to block 5 through EOS's DCB for drive 1 ($FEEE), then stops with a
green border. After a run, block 5 of the file on the card must be block
0. The image keeps the drives' interleave (src/adamnet.c): block b is the
file's 512-byte sectors 8(b/4) + {0,2,4,6}[b%4] and {5,7,1,3}[b%4]."""
import sys

code = bytes([
    0x21, 0x00, 0xC8, 0x22, 0xEF, 0xFE,     # ld hl,$C800 / ld ($FEEF),hl: the buffer
    0x21, 0x00, 0x04, 0x22, 0xF1, 0xFE,     # ld hl,$0400 / ld ($FEF1),hl: its length
    0x21, 0x05, 0x00, 0x22, 0xF3, 0xFE,     # ld hl,5 / ld ($FEF3),hl: block 5
    0x21, 0x00, 0x00, 0x22, 0xF5, 0xFE,     # ld hl,0 / ld ($FEF5),hl
    0x3E, 0x03, 0x32, 0xEE, 0xFE,           # ld a,3 / ld ($FEEE),a: write
    0x3A, 0xEE, 0xFE, 0xE6, 0x80, 0x28, 0xF9,   # wait: ld a,($FEEE) / and $80 / jr z,wait
    0x3E, 0x02, 0xD3, 0xBF, 0x3E, 0x87, 0xD3, 0xBF,  # border green: register 7 = 2
    0x18, 0xFE,                             # jr $
])
block0 = (code + b"PARROT CART ADAM WRITE TEST " * 40)[:1024]
img = bytearray(160 * 1024)


def put(b, data):
    t, j = divmod(b, 4)
    for half, sec in enumerate(((0, 2, 4, 6)[j], (5, 7, 1, 3)[j])):
        o = (t * 8 + sec) * 512
        img[o:o + 512] = data[half * 512:half * 512 + 512]


put(0, block0)
open(sys.argv[1], "wb").write(img)
