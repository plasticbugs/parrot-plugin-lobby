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

MIT. The source: <https://github.com/plasticbugs/parrot-plugin-lobby>
