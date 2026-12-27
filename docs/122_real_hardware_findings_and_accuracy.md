# Real-Hardware Findings, 24C08 EEPROM, 16 MB SDRAM & Video Timing Comparison

Date: 2026-12-10.

## 1. Confirmed Physical Hardware Observations

From physical `VIC-2A` mainboard photos, original LCD module markings, kernel binary inspection, and real-hardware gameplay recordings:

- **SoC:** `SAMSUNG OCEAN-L-20`, date code `0540`, `QB32533R` (S3C2410A ARM920T, `id 0x32410002`, 180 MHz core / 90 MHz HCLK / 45 MHz PCLK).
- **Physical SDRAM:** `2× SAMSUNG K4S641632H-UC75` (64 Mbit, 4M×16 each on a 32-bit bus) = **16 MB total** (`0x30000000–0x30FFFFFF`), matching the digiBLAST Linux 2.6.11 kernel command line (`mem=16M`, `Memory: 16MB = 16MB total`).
- **Internal LCD:** `Giantplus GPG24164IS1` (2.7" 240×160, 4096 colors, 1/160 duty 8-bit single-scan Color STN; alternate 22-pin variant `LM425A01` / `Giantplus 307039413`). A third module is marked `WD-X2416Y-1CLWb` / `1410056701011D`, also with 22 contacts.
- **Board Support ICs:** `U6` (`L324` quad op-amp) and `U4` (`34063` DC/DC converter). The complete list is in section 5.
- **Cartridge Save EEPROM:** **1 KB `24C08`** per cartridge (4 banks `0x50–0x53`), not a 2 KB `24C16` console-board EEPROM. Inspection of the kernel `eeprom_24cxx` chip table (`0xc019189c`) confirms it probes `0x57` (2048 B `24C16`), `0x53` (1024 B `24C08`), and `0x50` (16 B).

## 2. Implemented Changes

1. **`24C08` 1 KB Per-Cartridge EEPROM (`src/memory/i2c_eeprom.h`, `src/memory/bus.cpp`, `src/core/cartridge_nvram.h`, `src/display/launcher.h`, `src/main.cpp`):**
   - Reduced `I2cEeprom` to `kSize = 1024` bytes (`0x50–0x53`, 10-bit wrap `0x3ff`), returning NACK on `0x54–0x57` (`0xae`) so Linux `eeprom_24cxx` auto-detects `24C08`.
   - Preserved seamless migration: both `Bus::loadEeprom` and `prepareCartridgeNvram` accept legacy 2048-byte `.nvram` / `board.nvram` files (retaining the first 1024 bytes and upgrading per-cartridge saves in-place).
   - Updated launcher strings (all 7 languages), CLI help, and banner (`Samsung OCEAN-L-2D`, see the correction below).
2. **16 MB Physical SDRAM (`src/memory/address_map.h`, `src/display/display_win32.cpp`, `src/display/display_sdl.cpp`, `src/memory/bus.cpp`):**
   - Updated `ADDR_SDRAM_SIZE` from `32 * 1024 * 1024` to `16 * 1024 * 1024` and removed hardcoded 32 MB constants in the Win32/SDL display presenters and `tests/cpu_regression.cpp`.

## 3. Verification

- **Portable CTest suite (`build/portable`):** **19/19 passed** (13.04 s), including updated `i2c_eeprom`, `cartridge_nvram`, and `cpu_regression`.
- **x64 JIT CTest suite (`build/jit`):** **13/13 passed** (7.73 s).
- **Live ROM checks (`build/jit/oceanblast_jit_player.exe`, `--engine jit --clock-mips 0`):**
  - *Wade Hixton's Counter Punch* (`4.5B` steps + `1.5B` reload): I2C log confirmed `[I2C COMPLETE] ack=0 data=0xae` followed by `[I2C COMPLETE] ack=1 data=0xa6`; wrote and reloaded exact 1024-byte NVRAM containing `SPSAVE0`; `Memory: 16MB = 16MB total`.
  - *Superstar Chefs*, *Pitfall: The Lost Expedition*, and *Rayman 3* (`800M` steps each): all exited `0` with `Memory: 16MB = 16MB total`, active framebuffer at `0x302a0000`, and 1024-byte NVRAM output.

## 4. Gate T2 Real-Hardware Video Timing Comparison

### *Wade Hixton's Counter Punch* (`ratio = 6` vs. calibrated `ratio = 5`)

Compared a real-hardware gameplay recording against `oceanblast_jit_player.exe` (`--audio-capture-only`):

| Event | Real Hardware Video | OceanBlast (`ratio = 6`) | OceanBlast (`ratio = 5`) |
| --- | ---: | ---: | ---: |
| Round 1 `89 -> 86` | 5.0 s | 4.0 s | 4.0–5.0 s |
| Round 1 `86 -> 83` | 4.4 s | 4.0 s | 5.0 s |
| Round 1 `83 -> 80` | 4.8 s | 4.0 s | 4.0 s |
| **Total `89 -> 80` (9 ticks)** | **14.2 s** | **12.0 s** (~15% fast) | **14.0 s** (~1.4% diff) |
| **KO countdown (`1 -> 4`)** | **~6.0 s** | **5.0 s** | **~6.0–7.0 s** |

At `ratio = 5`, *Wade Hixton*'s Round 1 timer matches the real-hardware pace within ~1.4% (`14.0 s` vs. `14.2 s`), reduces the host CPU budget from 120 MIPS to 100 MIPS, and delivered `1,970,992` guest PCM frames over `86.0 s` without audio dropouts.

### *Superstar Chefs* (`ratio = 3`)

Compared a real-hardware gameplay recording against `oceanblast_jit_player.exe` at `ratio = 3`: the top-platform snail completes a full cycle in **4.0 s** on both real hardware and OceanBlast (`1,698,517` guest PCM frames over `70.0 s`), confirming `ratio = 3`.

## 5. Mainboard Inventory (2026-12-27)

Read from two photographs that show both sides of a `VIC-2A` board with date code `0543`, and one collage of display modules.

> **Correction:** The last character of the SoC name is a zero, identical to the zeros of the date code below it: `OCEAN-L-20`, not `OCEAN-L-2D`. U4 is a `34063`, not a `74HC04A`. No `74HC04A` is visible on this board.

| Part | Marking | Function |
| --- | --- | --- |
| U2 | `SAMSUNG OCEAN-L-20`, `0540`, `QB32533R` | SoC |
| U8, U10 | `K4S641632H-UC75`, date `534` | 2 x 8 MB SDRAM |
| U1 | `43L43KZ`, `DH0422` | Cirrus Logic CS43L43 audio codec, matches the `cs43l43` kernel driver |
| U9 | `SPY0030A-PS011` | Sunplus audio driver for the speaker |
| U4 | `34063` with a 150 uH coil (L4) | DC/DC converter |
| U5 | `5117E` with a 10 uH coil (L5) | Not identified, probably a second DC/DC converter |
| U6 | `L324` | Quad op-amp |
| U11 and a similar part next to R81 | `M56RB L115B`, `M55RB L113B` | Not identified, probably voltage regulators |
| U3 | Not readable | Three-pin part, not identified |
| Y2 | `R120CAG5` | Main crystal, matches 12 MHz |
| Y3 | `32.768` type | Clock crystal |
| R1, R2, R3, R13 | `22R0` | Four resistor arrays between the cartridge connector and the SoC |
| J2 | 22 contacts | Display |
| J3 | Board edge, 30 contacts on the visible side | TV adapter |
| J4 | `BLACK`, `RED` | Display backlight |

**Empty positions:** U15 is a memory footprint with 28 pads per row (56 in total). That is not the 48-pin package of the cartridge NAND, so it was probably meant for a parallel flash chip. R41, R82, C36, D10, Q6 and Q8 are also empty.

**Cartridge connector:** 32 pins, the same number as the contacts on the visible side of the cartridges.

**Option resistors:** R4 to R9, R60, R61, R65, R68 to R73, R76, R77, R96 to R99, R103 and R104 sit next to the SoC, several of them unpopulated. An owner reported in 2021 that the console does not turn on when R73 is removed or moved to R65. The meaning of the others is unknown.

**Not visible in the photographs:** the serial port (UART0) pins, because no test point is labelled; the pinout of J3; the pinout of the cartridge connector; anything under the chips and on inner layers.

| Photograph | SHA-256 |
| --- | --- |
| Mainboard, component side | `cfd7fdb4f548f3dd6386460fd64cf9c7b252067c55a32fdbd93d0aa26ea3994b` |
| Mainboard, cartridge side | `01c31f946cead48a01635031bea496961ff0b3ba4762b745b51d86cc31eb7890` |
| Display modules | `13dec5f6e09907add6db594568e41a8c5703de072ec94b48639dc712c899bcc4` |

## 6. Loading Times and EEPROM Bus Speed (2026-12-27)

Recordings of a console with a digital display adapter were compared with emulator snapshots taken at exact guest times (`--snapshot-interval`). `--record-frames` follows the host clock and is not usable for this. The recordings have about 30 pictures per second, so single values are accurate to roughly 0.1 s.

### EEPROM transfers were too fast

The guest kernel programs `IICCON = 0xe8`. With `PCLK = 45 MHz` this is `45 MHz / 512 / 9 = 9.77 kHz`, about 0.92 ms per byte, and the kernel prints `bus frequency set to 9 KHz`. OceanBlast finished every byte after 50 ticks (2.5 us). A game that reads the whole 1 KB EEPROM at startup was therefore almost one second too fast. The byte time now follows `IICCON` and `PCLK`.

*Cuccioli Cerca Amici*, seconds:

| Phase | Console (three recordings) | Ratio 3 before | Ratio 3 now |
| --- | ---: | ---: | ---: |
| "games" logo (boot loader, kernel start) | 6.2 (one recording) | 3.6 | 3.6 |
| LOADING screen | 5.1 to 5.3 | 5.0 | 5.1 |
| Black screen, EEPROM is read | 1.67 to 1.73 | 0.6 | 1.5 |
| Engine Software logo | 1.9 to 2.0 | 1.9 | 2.0 |
| Black screen | 2.2 to 2.3 | 2.2 | 2.2 |
| Intro until the title | 15.9 | 16.2 | 16.2 |

### *Spider-Man: Mysterio's Menace* confirms ratio 3

The two black phases before the first level depend on the CPU speed. The first one reads nothing from the cartridge. The ranges come from two brightness thresholds (12 % and 30 %).

| Phase | Console | Ratio 3 | Ratio 4 | Ratio 5 |
| --- | ---: | ---: | ---: | ---: |
| Last comic picture to city map | 2.1 to 2.2 s | 2.2 to 2.3 s | 1.7 to 1.8 s | 1.4 to 1.6 s |
| City map to level | 2.9 to 3.5 s | 3.4 to 3.5 s | 2.5 to 2.6 s | not measured |

The scroll speed while running is the same at ratios 3, 4 and 5 (about 195 pixels per second), so it says nothing about the CPU speed.

### *Rayman 3* stays at ratio 4

The scroll speed is the same at ratios 3 and 4 (about 4 pixels per 1/30 s). At ratio 3 the picture moves in uneven steps of 0 to 10 pixels, at ratio 4 in steps of 2 to 6. A console recording shows steps of mostly 2 to 5. This supports ratio 4 but does not prove it, because the adapter averages several display pictures.

### Known differences

- The boot loader phase is 2.6 s too short. A likely cause is that the boot loader runs without the data cache, which a fixed ratio does not model. Not verified.
- NAND busy and transfer times are not modeled. The kernel sets 5 HCLK cycles per byte, so 528 bytes take about 29 us. Loading *Cuccioli* reads about 3,400 pages, which adds up to roughly 0.1 to 0.2 s.
- The EEPROM write cycle time is not modeled.
- The colors of the original display cannot be calibrated from the recordings, because the camera shifts them too much.
- The numbers in the adapter's info line describe the adapter, not the console. Only its count of about 155 decoded pictures per second confirms the display clock.
