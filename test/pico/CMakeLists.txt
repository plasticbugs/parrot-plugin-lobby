# test/pico: a plugin for test/run.sh (main.c says what it does), with
# PICO_UF2. Its cvcart_features() is what test/host/plugin.cmake reads to
# build it for this computer; it builds for the cart too, from a
# CMakeLists.txt that adds this folder.
add_executable(picotest main.c)
parrotcart_screen(picotest)
cvcart_features(picotest PICO_UF2)
cvcart_plugin(picotest ID parrotcart.picotest NAME "Pico Test" VERSION 1.0.0 BY "Parrot Cart"
              FILE PICOTEST.CVP)
