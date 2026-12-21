# Game Lobby

See who is playing ColecoVision games online, and join them. Game Lobby shows the FujiNet game lobby on your TV: each game's rooms, how many people are in each one, and whether it is open. Pick a room, and it gets the game and starts it.

## Controls

- Stick up and down: pick a room
- Stick left and right: the page before or after
- Left fire: see the room, then play in it
- Right fire: back to the list, or stop Play
- #: look at the lobby again
- \*: your name
- RESET, or both fire buttons and \* held for 2 seconds: back to the cart's menu
- A USB game pad works like the controller. The d-pad or left stick is the stick, B and A are the fire buttons, Y is # and X is \*.
- A USB keyboard works too. The arrows pick a room and turn pages, Page Up and Page Down turn pages, Enter sees the room and plays, Esc goes back, R looks again and N is your name.

Game Lobby looks at the lobby again by itself every minute.

## What it needs

- A Parrot Wi-Fi adapter, which is a Raspberry Pi Pico 2 W with the Parrot Wi-Fi firmware. Plug it into a powered USB hub on the cart. Online Updater, in Apps, sets it up and picks its Wi-Fi network.
- To play: Parrot Wi-Fi 0.2.1 or newer on the adapter, and cart firmware 1.26 or newer. Game Lobby says so if either is older.
- Game pads and a keyboard go on the same hub.

## Playing

Pick a room that is open and press fire on its page. Game Lobby checks the room in the lobby again, gets the game from its server onto the card, and goes back to the cart's menu, which starts it. The game then joins the room you picked.

- The games go in `/FujiNet/ColecoVision` on the card. The menu lists them there too, so you can start one again without the lobby.
- Game Lobby keeps the copy on the card up to date. It asks the server about the game each time, and gets it again only when the server has a new one. When the server can't be reached, the copy on the card starts.
- Game Lobby writes the room for the game in `/FujiNet/Settings`, where FujiNet games look for it.
- It only gets games made for the ColecoVision with FujiNet. If a room's game isn't one, it says so.

## Your name

The games show your name to the other players. The first time you play, Game Lobby asks for one. Press \* (or N on a keyboard) to change it.

- A name is 2 to 8 letters and numbers.
- On the controller, the stick changes the letter and moves, the keypad puts in a digit, and \* rubs one out. Fire saves it.
- On a keyboard, type it and press Enter.

The name is kept in `/FujiNet/Settings` on the card, where the games read it.

## Credits

- The rooms come from the FujiNet game lobby, which Game Lobby only reads: <https://lobby.fujinet.online>
- The games come from their own servers, which Game Lobby only reads. Each game is by its own makers.
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

FujiNet is a trademark of its owner. This plugin isn't made or approved by them.

## License

MIT. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects. The source: <https://github.com/plasticbugs/parrot-plugin-lobby>

## How it reads the lobby

Game Lobby asks the lobby for a page of ColecoVision rooms at a time, with one GET to `https://lobby.fujinet.online/view?bin=1&platform=coleco&pagesize=13&offset=N`. The answer is a short binary list, and `src/lobby.h` says how it is laid out. Game Lobby only reads. It never adds a room, sends chat or changes anything in the lobby.

## How Play works

- `src/play.c` checks the room first: it is open, its game has a `tnfs://` address and a `.col` or `.rom` file, and its server fits in an app key. It also holds the name rules.
- `src/go.c` does the rest, a step at a time from the loop. It asks the TNFS server for the game's size and time (`cvnet_stat`). When `/PLUGINS/LOBBY.SAV` says the copy on the card has the same size and time, that copy is used. Otherwise the game comes onto the card under a `.new` name (`cvnet_get_file`), and is checked: 32K plus up to twelve 8K pages, a ColecoVision header, and `FUJI` at $7CFC. Only then does it take the place of the old copy. When the server can't be reached, a copy on the card that checks out is used.
- It writes the room's server URL as the lobby's app key for the game, with the kit's `cvappkey.h`, then asks the menu to start the game (`cvk_menu_start`).
- `src/store.c` keeps `/PLUGINS/LOBBY.SAV`: two copies of one sector with a CRC, so a power cut loses at most the last change.

## Building

To build `build/LOBBY.CVP`:

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

## Testing

```sh
test/run.sh lobby lobby-offline lobby-list lobby-usb lobby-empty lobby-unplug lobby-play lobby-play-fail lobby-name lobby-unit
sim/test.sh lobby lobby-list lobby-usb lobby-play
```

`test/run.sh` runs Game Lobby on the kit's model of the console, and in MAME when it has the ColecoVision BIOS. The online runs use the Wi-Fi adapter's model (`test/wifi`) and a stand-in lobby, `test/lobby/fake.py`, with the rooms in `test/lobby/rooms.json`. They check the pictures against `test/lobby/want/`, and that the lobby got nothing but GETs. The Play runs add a TNFS server (`test/wifi/tnfsserv.py`) with stand-in games that `fake.py clients` makes, and a card image. They check the game, the app keys and `LOBBY.SAV` on the card, that a second Play only asks for the game's size and time, and each way Play can fail. `lobby-unit` checks the lobby's pages, Play's plan, the name, the app keys and `LOBBY.SAV`, on FAT32, FAT16 and exFAT card images.

To see the real lobby in the simulator, with a folder as the card (it only reads the lobby and the game servers):

```sh
test/wifi/build.sh
$TMPDIR/parrotcart-wifi/parrotwifi-model --socket net.sock --allow lobby.fujinet.online --allow apps.irata.online &
PC_NET=net.sock sim/run.sh src --card CARDFOLDER
```

The model joins a pretend network. Pick one in Online Updater first, or give the model a saved network with `test/lobby/fake.py creds FILE NAME PASSWORD` and `--creds FILE`.

- docs/getting-started.md: installing the tools, and using the card
- docs/features.md: the features and how to use them
- docs/testing.md and docs/simulator.md: the models and the simulator
- docs/release-checklist.md: what to check before you tag a release
