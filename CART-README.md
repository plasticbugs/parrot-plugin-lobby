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

MIT. The source: <https://github.com/plasticbugs/parrot-plugin-lobby>
