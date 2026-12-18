# MTG Table Companion for the LCDwiki ES3C35P

Port of https://github.com/jknpj/MTG-Table-Companion-ESP32-CYD (GPL-3.0, see LICENSE).
Display and touch drivers from AndyGJorgensen's starter project (MIT, see LICENSE.drivers).

Upload with PlatformIO (environment es3c35p). README.md is the original manual; on this board:
- The DISPLAY GAMMA setting does nothing.
- No touch calibration is needed.
- The microSD card uses the on-board SDIO slot.

Token art (optional): python -m pip install pillow, then python tools/fetch_tokens.py --as-of 2026-10-24, then upload again.

## Life sync between boards (ESP-NOW)

Flash the same firmware on every board. Boards that are on can hear each other, and boards that have
**joined** share the life counter: life, commander damage, poison and other counters, monarch, initiative,
player count and starting life. Tokens, decks and settings are not shared.

- **Settings, page 3 of 3:** SYNC ON / OFF turns the radio on or off (remembered after a restart), and shows
  how many boards are nearby and how many have joined.
- **Sync screen:** opens when you tap LIFE COUNTER on the main menu, and after you confirm a new match.
  SYNC ON/OFF, CONNECT (join) or LEAVE, the number of boards nearby and the number connected.
  Press PLAY to open the life counter. Boards start out not joined each time they power up.
- A green dot on the life counter's center button means you are joined and another joined board is in range.
- Starting a new match on a board that then joins beats the older match on the other boards.
- Boards only hear others with the same `-DSYNC_TABLE=` number in platformio.ini (1-255).
  Give a second group of boards a different number.
- The newest edit wins. If two boards are edited in the same instant, one of the edits is lost.
- Packets are not encrypted.
- Test the protocol on a PC: g++ -std=gnu++17 -Isrc tools/test_sync.cpp -o test_sync && ./test_sync
