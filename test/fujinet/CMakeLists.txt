# test/fujinet: a plugin for test/run.sh (main.c says what it does), with
# NET and CARD. Its cvcart_features() is what test/host/plugin.cmake reads
# to build it for this computer; it builds for the cart too, from a
# CMakeLists.txt that adds this folder.
add_executable(fujitest main.c)
parrotcart_screen(fujitest)
cvcart_features(fujitest NET CARD)
cvcart_plugin(fujitest ID parrotcart.fujitest NAME "FujiNet Test" VERSION 1.0.0 BY "Parrot Cart"
              FILE FUJITEST.CVP)
