# Saves, Saved States, Fast Forward & Screenshots

Date: 2026-12-27.

## 1. When game saves are written

| | Before | Now |
| --- | --- | --- |
| Time of writing | Once, when the emulator ended normally | Within one second after the game changed the EEPROM, and again on exit |
| Closing the Windows launcher | The game process was ended after 500 ms, finished or not | Up to 3 s; the save is the first thing written |
| Way of writing | Straight into the save file | Into a temporary file that then replaces the save file |
| Linux with `--gui` | No saves without `--nvram` | Automatic, one file per cartridge |

A game process that was ended by force 3 s after its start on Windows, and 12 s after its start on Linux, left a complete save file.

| System | Folder |
| --- | --- |
| Windows | `sessions` next to `oceanblast.exe` |
| Linux | `$XDG_DATA_HOME/oceanblast`, otherwise `~/.local/share/oceanblast` |

Saves are in `nvram`, screenshots in `screenshots`. `--no-nvram` turns the automatic save file off, `--nvram <path>` selects another one.

## 2. Saved states

`F2` saves the state, `F3` loads it, also while the game is paused. The launcher has both in the File menu. `--save-state <path>` writes a state on exit, `--load-state <path>` starts from one.

- There is one state per cartridge. It is stored next to the save file with the extension `.state` and takes 16.8 MB.
- A state holds the CPU, all devices, the 16 MB of RAM and the EEPROM. The cartridge itself is read-only and not part of it.
- Loading a state also brings back the game save of that moment. The replaced save is kept as `<save>.before-state`.
- The file carries the size and CRC32 of the cartridge and a checksum. It is checked completely before the running game is touched. Damaged files, files that were cut off and states of other cartridges are refused.
- Values in a state that index memory are limited to their range, because players share such files. 1,500 states with random device values ran without an invalid memory access under AddressSanitizer. Before the limits, such a file could write outside the EEPROM.
- The MP3 player cartridge refuses states, because its USB storage is a file that keeps changing.
- The format may change between versions. In-game saves are the safe way to keep progress.

### Proof

Every run was split in two: up to second 20 or 22, state, then ten more seconds in a new process. The result was compared with the same run in one piece. CPU registers, the complete RAM, the picture and the EEPROM were identical for all 13 cartridges:

*Crazy Jack*, *Rayman 3*, *Spider-Man*, *Wade Hixton's Counter Punch*, *Superstar Chefs*, *DigiQUAD*, *Pitfall*, *Cuccioli Cerca Amici*, the three *Gormiti* games, *Sonic X 1* (video) and *Sponge Bob + 5 Atari Games* (combined).

A state of *Superstar Chefs* saved on Windows x64 was continued for 6 s by the x64 JIT, the x64 interpreter, the 32-bit Windows version and the Linux x64 JIT. CPU registers and RAM were identical in all four.

*Crazy Jack* and *Rayman 3* were also compared with button presses every 0.8 s through the whole run, again without a difference. Such a comparison needs the input at the same instruction in both runs. The first part ends one instruction before the full second; without correcting for that, two code addresses in RAM differ.

## 3. Fast forward and screenshots

Holding `Tab` runs the game as fast as the computer allows, without sound. *Crazy Jack* reached 2.6 to 5.1 times the normal speed on the test machine. Losing the window focus ends it.

`F7` writes a PNG with the 240x160 pixels of the game. The raw framebuffer and register files that `F7` wrote before are only written with `--debug`. The memory dumps on exit are skipped when the player closes the window without `--debug`.

## 4. Folder and file names

Cartridges in folders with letters outside the system code page (for example Turkish or Japanese on a western Windows) could not be opened. Paths are now handled as UTF-8 inside the emulator, and the settings file of the launcher is converted to UTF-16 once. Checked with `Žluťoučký €`, `Jürgen é`, `Şule Ğ ı` and `日本`, including saving and loading again.

## 5. Atari records

*Asteroids*, *Centipede*, *Missile Command* and *Super Breakout* on the combined cartridges read an erased EEPROM as a record of `FFFFFF` (or `151515151515`), which nobody can beat. *Tempest* shows its own table. With zeros all of them start without a record. MAME fills the same four titles with zeros.

`initializeAtariSave` clears runs of three or more erased bytes at the start, so existing saves are repaired and real scores stay. Measured on *Sponge Bob + 5 Atari Games*: *Asteroids* and *Centipede* accept and store a score, and the *Centipede* record of 2204 is still there after a restart.

*Gormiti: Lotta Oscura* is the opposite case. With an erased EEPROM it asks for a name and stores it. With zeros it skips the question. It keeps the erased start.

## 6. Not covered

- Keys and messages of the SDL window on Linux were not tried with a real screen.
- One state per cartridge, no slots.
