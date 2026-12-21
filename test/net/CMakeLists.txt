# test/net: a plugin for test/run.sh (main.c says what it does), with NET.
# Its cvcart_features() is what test/host/plugin.cmake reads to build it for
# this computer; it builds for the cart too, from a CMakeLists.txt that adds
# this folder.
add_executable(nettest main.c)
parrotcart_screen(nettest)
cvcart_features(nettest NET)
cvcart_plugin(nettest ID parrotcart.nettest NAME "Net Test" VERSION 1.0.0 BY "Parrot Cart"
              FILE NETTEST.CVP)
