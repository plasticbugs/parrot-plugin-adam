The first release. ADAM is a Coleco ADAM that plays ADAM disks, data packs and cartridges on a ColecoVision.

- It needs MAME's `adam.zip` in `/BIOS`. The cart asks for it if it isn't there. No ROMs, disks or games come with it.
- Put disks (.dsk), data packs (.ddp) and cartridges (.col, .rom) in `/ADAM` and press A on one to start it. Started on its own, it goes to SmartWriter.
- What the ADAM writes to a disk or data pack is saved in its file on the card.
- It's an ADAM with 64K, the 64K memory expander and the Super Game Module's sound chip. Cartridges can be up to 4 MB.
- With MAME's `sp0256-al2.bin` in `/BIOS` too, the speech card talks, as in Beyond Trek.
- A USB keyboard is the ADAM's keyboard. The controllers and USB pads are its joysticks and keypads.
- F10 on the keyboard, or Home on a pad, opens the plugin's menu. There you change disks and the cartridge, reset, and pick the timing.

Source: https://github.com/plasticbugs/parrot-plugin-adam/tree/v0.1.1
