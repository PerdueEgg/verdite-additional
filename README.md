# Verdite Additional

An AI-driven PC port of **King's Field Additional** and **King's Field Additional II** (FromSoftware, PSP, 2006), in Japanese or English.
Both games run in one program, without an emulator.

**You need your own copy of the games.** Nothing from the discs is in this repository or in the program. It reads everything from your `.iso` files.

## Status

**Version 0.4.0, a test release.** Both games run from the title to every ending. This was checked with automated runs that had help in battle, so nobody has yet reported a complete playthrough by hand. Expect bugs, and keep a backup of your saves (the folders `saves` and `saves II`).

## Requirements

- Windows 10 or 11, 64-bit
- An `.iso` of King's Field Additional (`ULJS-00070`), King's Field Additional II (`ULJS-00076`), or both

## Playing

1. Download the zip under [Releases](https://github.com/PerdueEgg/verdite-additional/releases) and unpack it anywhere you can save files.
2. Put your `.iso` files in that folder or the folder above it.
3. Start `VerditeAdditional.exe`. If it finds no disc, it asks for the file.

With both games present, it asks which one to play.

### English

English needs an `.iso` with the fan translation by **suddenlythis** applied. Patch your own disc with the instructions there, and keep the result next to the Japanese one:

- [King's Field Additional English translation](https://github.com/suddenlythis/kings-field-additional-i-psp-english)
- [King's Field Additional II English translation](https://github.com/suddenlythis/kings-field-additional-ii-psp-english)

F2 switches between Japanese and English while you play, if both discs are there. Saves work in both languages.
The translation is not part of this project. Please report translation problems to its author.

### Controls

| | Keyboard | Controller (Xbox) | PSP |
|---|---|---|---|
| Move / Choose | Arrow keys, W A S D | D-pad | D-pad |
| Interact / Confirm | E, Enter, Space, Z | A | Circle |
| Cancel / Guard | Right-click, Escape, X, Backspace | B | Cross |
| Attack | Left-click, C, Ctrl | X | Square |
| Magic | V | Y | Triangle |
| Status | Tab, I | RB | R |
| Quick Item | Q | LB | L |
| Map | M | Start | Start |
| Settings | F1 | | |
| Language | F2 | | |
| Save | F5 | Back | |
| Load | F9 | | |
| Full Screen | F11 | | |
| Bug Report | F12 | | |

In menus, text and the town, left-click confirms. In the dungeon it attacks, and E interacts.
Tab and M also close the screen that they opened.
On the town map, Cancel opens Status. Inside a place or a puzzle, Cancel leaves it.

### Picture

The game is drawn at the resolution of your window, with sharp lettering. The settings (F1) have the original look too:

| Setting | |
|---|---|
| Resolution | Native draws at the size of the window. Original draws at the PSP's 480 x 272 and enlarges the result. |
| Font | Modern or Original. The modern font needs Native resolution and the folder `fonts`. |
| Smooth Scaling | Off shows hard pixels. |
| Custom Pictures | Shows your own versions of the pictures, see below. |
| Export Pictures | Saves all pictures of the game as `.png` files. |

### Custom pictures

You can replace the game's pictures with larger or edited ones.

1. Press F1 and start **Export Pictures**. The pictures go to `pictures/original`.
2. Enlarge or edit them. Any size works, but keep the shape. `.png` and `.jpg` are read.
3. Put the new files in `pictures/custom`. Folders inside it are fine.
4. Turn on **Custom Pictures**. Turning it off and on again loads changed files.

Keep the 16-digit code in each file name. The game finds the picture by it. The rest of the name can change.

Pictures from the discs belong to FromSoftware. Please do not share them.

### Clear data

Save clear data when you finish the first game. The second game finds it by itself when you start a new game.

## Reporting bugs

Press **F12** where something looks wrong. This writes a folder in `reports` with a screenshot, a save at that exact spot and a short log. Zip it and attach it to an [issue](https://github.com/PerdueEgg/verdite-additional/issues), with a line on what you expected.

Comparisons with a real PSP are especially helpful: timing, colors, positions, sound and battle difficulty.

## Known issues

- Save files from a PSP or an emulator cannot be loaded.
- The speed of some screen transitions and of text is estimated.
- Sound effects have no reverb.

## How it works

Both games were made with FromSoftware's *Adventure Player*, an engine for adventure games. The games themselves are data for it: pictures, sounds and scripts. Verdite Additional is a new engine, written from scratch in C++, that plays this data. It is not a decompilation of the original program.

To build it yourself, see [docs/BUILDING.md](docs/BUILDING.md).

## License and credits

The code in `src` and `tools` is under the [MIT License](LICENSE). Third-party parts keep their own licenses, see [licenses](licenses/README.txt):

- [SDL 3](https://www.libsdl.org/)
- ATRAC3 and ATRAC3+ decoder from [FFmpeg](https://ffmpeg.org/), in the standalone form by [PPSSPP](https://github.com/hrydgard/ppsspp)
- [OpenH264](https://github.com/cisco/openh264) decoder by Cisco
- [stb_image and stb_truetype](https://github.com/nothings/stb) by Sean Barrett
- [BIZ UDMincho and UDPMincho](https://github.com/googlefonts/morisawa-biz-ud-mincho) fonts by Morisawa, SIL Open Font License

This is a fan project, not affiliated with or endorsed by FromSoftware. King's Field is a trademark of its owner.
