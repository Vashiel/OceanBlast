# Real-Hardware Findings, 24C08 EEPROM, 16 MB SDRAM & Video Timing Comparison

Date: 2026-12-10.

## 1. Confirmed Physical Hardware Observations

From physical `VIC-2A` mainboard photos, original LCD module markings, kernel binary inspection, and real-hardware gameplay recordings:

- **SoC:** `SAMSUNG OCEAN-L-2D` (S3C2410A ARM920T, `id 0x32410002`, 180 MHz core / 90 MHz HCLK / 45 MHz PCLK).
- **Physical SDRAM:** `2× SAMSUNG K4S641632H-UC75` (64 Mbit, 4M×16 each on a 32-bit bus) = **16 MB total** (`0x30000000–0x30FFFFFF`), matching the digiBLAST Linux 2.6.11 kernel command line (`mem=16M`, `Memory: 16MB = 16MB total`).
- **Internal LCD:** `Giantplus GPG24164IS1` (2.7" 240×160, 4096 colors, 1/160 duty 8-bit single-scan Color STN; alternate 22-pin variant `LM425A01` / `Giantplus 307039413`).
- **Board Support ICs:** `U6` (`L324` quad op-amp) and `U4` (`74HC04A` hex inverter).
- **Cartridge Save EEPROM:** **1 KB `24C08`** per cartridge (4 banks `0x50–0x53`), not a 2 KB `24C16` console-board EEPROM. Inspection of the kernel `eeprom_24cxx` chip table (`0xc019189c`) confirms it probes `0x57` (2048 B `24C16`), `0x53` (1024 B `24C08`), and `0x50` (16 B).

## 2. Implemented Changes

1. **`24C08` 1 KB Per-Cartridge EEPROM (`src/memory/i2c_eeprom.h`, `src/memory/bus.cpp`, `src/core/cartridge_nvram.h`, `src/display/launcher.h`, `src/main.cpp`):**
   - Reduced `I2cEeprom` to `kSize = 1024` bytes (`0x50–0x53`, 10-bit wrap `0x3ff`), returning NACK on `0x54–0x57` (`0xae`) so Linux `eeprom_24cxx` auto-detects `24C08`.
   - Preserved seamless migration: both `Bus::loadEeprom` and `prepareCartridgeNvram` accept legacy 2048-byte `.nvram` / `board.nvram` files (retaining the first 1024 bytes and upgrading per-cartridge saves in-place).
   - Updated launcher strings (all 7 languages), CLI help, and banner (`Samsung OCEAN-L-2D`).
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
