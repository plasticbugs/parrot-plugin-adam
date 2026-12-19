# ADAM: A Coleco ADAM on the cart: ADAM disks and cartridges play on a ColecoVision with a USB keyboard.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/ADAM.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(adam C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-16).
set(BUILD_EPOCH 1797379200)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(adam src/main.c src/adam.c src/adamnet.c src/keys.c src/page.c src/roms.c src/lists.c src/pcm.c
               src/speech.c src/sp0256.c
               ${PARROTCART_DIR}/lib/tms9918/tms.c ${PARROTCART_DIR}/lib/tms9918/mirror.c
               ${PARROTCART_DIR}/lib/ay2sn/ay2sn.c
               ${PARROTCART_DIR}/lib/arcade/arclist.c ${PARROTCART_DIR}/lib/arcade/arcdac.c
               ${PARROTCART_SDK}/sdk/swzip.c)
# the frame kernel, reading the console's controller 2 too (cvf_input2); the
# lists run back to back while the speech card talks or a program plays
# samples through the volumes (src/lists.c)
# the emulator's hot files: each file's variables from one base address
# (porting.md, "Memory and the build")
set_source_files_properties(src/adam.c src/sp0256.c ${PARROTCART_DIR}/lib/tms9918/tms.c
                            ${PARROTCART_DIR}/lib/tms9918/mirror.c ${PARROTCART_DIR}/lib/ay2sn/ay2sn.c
                            PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
parrotcart_frames(adam CONTROLLER2 BACK_TO_BACK)
cvfont_use(adam)

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   MIDI_TIMED                    with MIDI_IN or MIDI_OUT: MIDI sent on time
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(adam PADS KEYBOARD PSRAM CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(adam ID parrotcart.adam NAME "ADAM" VERSION 0.1.1 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE ADAM.CVP
              HOME /ADAM NEEDS /BIOS/adam.zip
              OPENS .dsk .ddp .col .rom USES standalone FILE_ICON src/file_icon.txt)
set_property(TARGET adam APPEND PROPERTY LINK_DEPENDS
             ${CMAKE_CURRENT_SOURCE_DIR}/src/icon.txt ${CMAKE_CURRENT_SOURCE_DIR}/src/file_icon.txt)
