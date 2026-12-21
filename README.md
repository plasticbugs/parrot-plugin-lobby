# Game Lobby

See who is playing ColecoVision games online. Game Lobby shows the FujiNet game lobby on your TV: each game's rooms, how many people are in each one, and whether it is open.

## Controls

- Stick up and down: pick a room
- Stick left and right: the page before or after
- Left fire: see the room
- Right fire: back to the list
- #: look at the lobby again
- RESET, or both fire buttons and \* held for 2 seconds: back to the cart's menu
- A USB game pad works like the controller. The d-pad or left stick is the stick, B and A are the fire buttons, and Y is #.
- A USB keyboard works too. The arrows pick a room and turn pages, Page Up and Page Down turn pages, Enter sees the room, Esc goes back, and R looks again.

Game Lobby looks at the lobby again by itself every minute.

## What it needs

- A Parrot Wi-Fi adapter, which is a Raspberry Pi Pico 2 W with the Parrot Wi-Fi firmware. Plug it into a powered USB hub on the cart. Online Updater, in Apps, sets it up and picks its Wi-Fi network.
- Game pads and a keyboard go on the same hub.

## Playing

Starting a game from the lobby comes in a later version. For now, Game Lobby shows where people are playing.

## Credits

- The rooms come from the FujiNet game lobby, which Game Lobby only reads: <https://lobby.fujinet.online>
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

FujiNet is a trademark of its owner. This plugin isn't made or approved by them.

## License

MIT. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects. The source: <https://github.com/plasticbugs/parrot-plugin-lobby>

## How it reads the lobby

Game Lobby asks the lobby for a page of ColecoVision rooms at a time, with one GET to `https://lobby.fujinet.online/view?bin=1&platform=coleco&pagesize=13&offset=N`. The answer is a short binary list, and `src/lobby.h` says how it is laid out. Game Lobby only reads. It never adds a room, sends chat or changes anything in the lobby.

`src/play.c` and `src/appkey.c` hold what Play will do once the cart's SDK can fetch files over TNFS and start a game when a plugin ends: fetch the room's game into `/FujiNet/ColecoVision/`, and write the room's server and the player's name as FujiNet app keys in `/FujiNet/Settings/`. Version 0.1.0 doesn't call them.

## Building

To build `build/LOBBY.CVP`:

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

## Testing

```sh
test/run.sh lobby lobby-offline lobby-list lobby-usb lobby-empty lobby-unplug lobby-unit
sim/test.sh lobby lobby-list lobby-usb
```

`test/run.sh` runs Game Lobby on the kit's model of the console, and in MAME when it has the ColecoVision BIOS. The online runs use the Wi-Fi adapter's model (`test/wifi`) and a stand-in lobby, `test/lobby/fake.py`, with the rooms in `test/lobby/rooms.json`. They check the pictures against `test/lobby/want/`, and that the lobby got nothing but GETs. `lobby-unit` checks the lobby's pages, Play's plan and the app keys, on FAT32, FAT16 and exFAT card images.

To see the real lobby in the simulator (it only reads):

```sh
test/wifi/build.sh
$TMPDIR/parrotcart-wifi/parrotwifi-model --socket net.sock --allow lobby.fujinet.online &
PC_NET=net.sock sim/run.sh src
```

The model joins a pretend network. Pick one in Online Updater first, or give the model a saved network with `test/lobby/fake.py creds FILE NAME PASSWORD` and `--creds FILE`.

- docs/getting-started.md: installing the tools, and using the card
- docs/features.md: the features and how to use them
- docs/testing.md and docs/simulator.md: the models and the simulator
- docs/release-checklist.md: what to check before you tag a release
