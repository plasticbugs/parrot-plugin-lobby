# Game Lobby: the FujiNet game lobby's ColecoVision games on the TV, through
# the cart's Parrot Wi-Fi adapter.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/LOBBY.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(game_lobby C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-21).
set(BUILD_EPOCH 1797811200)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(game_lobby src/main.c src/lobby.c src/play.c src/store.c src/go.c)
parrotcart_screen(game_lobby)           # text and pictures, drawn for you: the screen kernel
cvfont_use(game_lobby)                  # the 6x8 font: 40 columns, lower case

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   MIDI_TIMED                    with MIDI_IN or MIDI_OUT: MIDI sent on time
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
#   NET                           Wi-Fi, through a Parrot Wi-Fi adapter on the hub
#                                 (new-plugin.py has no net feature yet: added by hand;
#                                 with CARD, Play fetches the games to the card)
cvcart_features(game_lobby PADS KEYBOARD NET CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(game_lobby ID parrotcart.lobby NAME "Game Lobby" VERSION 0.2.1 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE LOBBY.CVP)
set_property(TARGET game_lobby APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/icon.txt)
