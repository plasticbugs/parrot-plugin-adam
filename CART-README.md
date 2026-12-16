# ADAM

A Coleco ADAM on the cart. ADAM disks, data packs and cartridges play on a ColecoVision, with a USB keyboard as the ADAM's keyboard.

## Controls

- Controllers and USB pads: the ADAM's joysticks and keypads
- On a pad, the bottom and right face buttons are the two fire buttons, the top and left ones are the keypad's \* and #, and L, R, ZL and ZR are 1 to 4
- F10, or Home on a pad: this plugin's menu, for the drives, the cartridge, the resets, the timing and the keys
- RESET, or both fire buttons and \* held for 2 seconds: back to the cart's menu

## The keyboard

- Letters, numbers and signs: as the PC keyboard types them
- F1 to F6: SmartKeys I to VI
- F7: WILD CARD
- F8: UNDO
- F9: HOME
- Insert: MOVE/COPY
- Home: STORE/GET
- Page Up: CLEAR
- Delete: INSERT
- End: PRINT
- Page Down: DELETE
- Esc: ESCAPE/WP
- Arrows: the arrows. Two at once make a diagonal.
- Caps Lock: LOCK, for the letters
- Shift and Ctrl: SHIFT and CONTROL

## What it needs

- MAME's `adam.zip` in `/BIOS`. The cart asks for it if it isn't there.
- For the speech card, which Beyond Trek talks with, MAME's `sp0256-al2.bin` in `/BIOS` too. Without it there's no speech card.
- A powered USB hub between the cart and the keyboard or pads.
- Disks (`.dsk`), data packs (`.ddp`) and cartridges (`.col`, `.rom`) go in `/ADAM`. Press A on one to start it. A disk starts in drive 1.
- What the ADAM writes to a disk or data pack is saved to its file on the card.
- Started without a file, it starts SmartWriter.
- It's an ADAM with 64K, the 64K memory expander and the Super Game Module's sound chip. Cartridges can be up to 4 MB.
- Timing in the menu is MAME's to start with. A real ADAM's adds the wait states a real ADAM has, for programs timed on one, such as the 4 MB Hitchhiker's Guide's films.

## Credits

- The ADAM follows MAME 0.288's adam driver, by Curt Coder, BSD 3-Clause: <https://github.com/mamedev/mame>
- Z80: MAME's, by Juergen Buchmueller and Andrei I. Holub, BSD 3-Clause: <https://github.com/mamedev/mame>
- SP0256 speech chip: MAME's, by Joseph Zbiciak and Tim Lindner, BSD 3-Clause: <https://github.com/mamedev/mame>
- Parrot Cart plugin template, SDK and libraries, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Coleco, ADAM and SmartWriter are trademarks of their owners. This plugin isn't made or approved by them.

## License

MIT, with the parts from MAME under BSD 3-Clause. Source: <https://github.com/plasticbugs/parrot-plugin-adam>
