# Comparison with the MAME digiBLAST Driver

Date: 2026-11-20. OceanBlast baseline: v0.4.2 (`6a7ce27`).

MAME promoted the digiBLAST to working on 2026-11-07 ([mamedev/mame#16727](https://github.com/mamedev/mame/pull/16727), merge commit `9312ec90a3`; credits Ryan Holtz, Peter Wilhelmsen and David Haywood). This document compares that driver with the hardware assumptions in OceanBlast. It records where the two disagree, which side the available evidence supports, and what remains open. No OceanBlast code was changed for this comparison.

MAME sources read (BSD-3-Clause, `master` as of 2026-11-20):

| File | Content used here |
| --- | --- |
| `src/mame/misc/digiblast.cpp` | Memory map, clocks, GPIO, I2C wiring, screen |
| `src/devices/bus/digiblast/nand.cpp`, `slot.cpp` | Cartridge NAND types, EEPROM type and address |
| `src/devices/machine/nandflash.cpp` (last changed in `fc94247c28`) | Toshiba TC58128FT/256FT/512FT, command and address handling |
| `src/devices/machine/s3c24xx.cpp` | LCD timing, NAND controller ECC |
| `src/devices/sound/cs43l43.cpp`, `cs43l43.h` | Codec control port |
| `hash/digiblast_cart.xml` | Software list, EEPROM defaults, bad-dump flag |

OceanBlast evidence comes from the existing documents linked below and from new headless runs of the v0.4.2 x64 build (`bin/oceanblast.exe`, automatic preset, 600 million steps; 2 billion steps for the SDRAM check). The RAM images written for the SDRAM check were deleted after use.

## Summary

| Topic | MAME | OceanBlast | Evidence favours | Action |
| --- | --- | --- | --- | --- |
| SDRAM | 16 MiB | 32 MiB | MAME | Correct the documents; optional code change |
| GPH8 | TV-connection sense, 1 = LCD | Same; 1 selects the 12-bpp LCD mode | Both agree | Wording only |
| EEPROM | 1 KiB 24C08 on the cartridge, per-title default contents | 2 KiB 24C16, erased | MAME (one photographed cartridge) | Test the guest's 24C08 path before any switch |
| NAND `0x50` | Column, then page | First cycle used as page bits | MAME and the datasheet | Fix together with the spare-area synthesis |
| Clock and LCD timing | Fixed 200 MHz CPU, LCD rate from registers | Legacy instruction ratios, no LCD scan timing | Neither is calibrated | Measure Gormiti Masters |
| Bad dump | Winx + 5 Atari (NL FR DE TR) | Same image, already analysed and repaired | Both agree | Update outdated notes |

## 1. SDRAM size

**MAME:** `map(0x30000000, 0x30ffffff).mirror(0x02000000).ram()`. That is 16 MiB at `0x30000000`, mirrored at `0x32000000`. `0x31000000` to `0x31ffffff` is unmapped.

**OceanBlast:** `ADDR_SDRAM_SIZE` is 32 MiB ([address_map.h](../src/memory/address_map.h)). `0x30000000` to `0x31ffffff` is distinct RAM; `0x32000000` to `0x33ffffff` aliases `0x30000000` ([bus.cpp](../src/memory/bus.cpp)). [Hardware specifications](00_hardware_specs.md), the [memory map](01_memory_map.md) and the [docs index](README.md) state 32 MB.

**Evidence:**

- U-Boot reports `Bank #0: 30000000 16 MB` and relocates itself to `0x30F80000`, the top of a 16 MiB bank ([boot progress](03_boot_progress.md)).
- Every local game and combined image (15 files) passes `mem=16M` on the kernel command line. The kernel reports `Memory: 16MB = 16MB total`.
- The boot loader's memory-controller table (Rayman 3, data offset `0xf7c`) sets `BWSCON = 0x2211d120` (bank 6 is 32 bits wide), `BANKCON6 = 0x00018000` (SDRAM, 8 column address bits) and `BANKSIZE = 0xb2`. The `BANKSIZE` value is the SMDK2410 default and says nothing about the fitted parts. Eight column bits on a 32-bit bus match the usual 16 MiB arrangements (two 64-Mbit ×16 parts or one 128-Mbit ×32 part). The column width alone does not exclude every larger part.
- After 2 billion steps, the upper 16 MiB of the OceanBlast RAM image was all zero for Rayman 3, Gormiti Masters of the Gorm Island, Winx Club + 5 Atari Games (IT ES) and Cuccioli Cerca Amici. Nothing in the guest touches it.

**Assessment:** The console has 16 MiB. The extra 16 MiB in OceanBlast is unused, so it does not change guest behaviour. One difference remains: on real hardware the higher address lines are probably not connected, so `0x31000000` would alias `0x30000000`. MAME leaves it unmapped and OceanBlast backs it with separate RAM. Only a guest bug that writes beyond 16 MiB would notice.

**To do:** Correct the 32 MB statements in `00`, `01` and the docs index. Shrinking `ADDR_SDRAM_SIZE` is optional. It changes the checkpoint format and every canonical SDRAM hash (for example in [shared native entry](115_shared_native_entry_and_dispatch.md) and [page TLB generation](116_page_tlb_generation_and_flat_mmio.md)), so it belongs in its own change with new reference hashes.

## 2. GPH8

**MAME:** Port H returns the configuration switch "Display Connection": `0x100` = LCD (default), `0x000` = TV. The driver header calls GPH8 the TV-connection detection pin.

**OceanBlast:** When `GPHCON` configures GPH8 as an input, `GPHDAT` bit 8 reads 1 (pull-up, no TV cable). **Settings → Video → TV mode** or `--tv-out` connects the adapter and reads 0 ([bus.cpp](../src/memory/bus.cpp), [GPH8 LCD mode](42_wade_gph8_lcd_mode.md)).

**Assessment:** Both projects model the same pin with the same meaning. "12-bpp strap" describes the consequence, not the pin: with GPH8 = 1, `s3c2410fb_probe` keeps the handheld mode, and SDL selects `FB_LCD444Update`. MAME's software-list notes agree with OceanBlast's findings in TV mode:

| MAME note | OceanBlast finding |
| --- | --- |
| Crazy Jack: "bad video format in TV mode?" | The game writes packed 12-bpp pixels into the 16-bpp TV framebuffer ([automatic display selection](25_automatic_display_selection.md), [GPH8 LCD mode](42_wade_gph8_lcd_mode.md)) |
| Wade Hixton's Counter Punch: "too slow in TV mode?" | The TV path adds an RGB444 to RGB565 shadow blit, about 2.25 million step calls per fight frame ([GPH8 LCD mode](42_wade_gph8_lcd_mode.md)) |

One minor difference: MAME returns the switch whatever `GPHCON` says.

**New detail on the panel:** the handheld mode programs `LCDCON1 = 0x14c9`, which is `PNRMODE = 2` (8-bit single-scan STN) and `BPPMODE = 4` (12-bpp STN). `LCDCON3 = 0x5900` gives `HOZVAL = 89`, which is 240 × 3 / 8 − 1. The internal panel is therefore driven as a colour STN display. [Hardware specifications](00_hardware_specs.md) calls it a "Color TFT LCD". Only the TV mode (`LCDCON1 = 0x579`) is a TFT configuration.

**To do:** Describe GPH8 as the TV-cable sense pin wherever it is called a strap. Correct the panel type to STN, citing the register values.

## 3. EEPROM

**MAME:** Each cartridge carries an `I2C_24C08` (1,024 bytes) at address `0xa0` with E0 to E2 tied low, so it answers at 7-bit addresses `0x50` to `0x53`. The PR moved the EEPROM from the console to the cartridge and changed it from 24C16 to 24C08 "based on photographic evidence of carts". The software list supplies default contents for five titles:

| Title | MAME default EEPROM and reason given |
| --- | --- |
| Winx Club + 5 Atari Games (all three sets), Sponge Bob + 5 Atari Games | `0x00` fill: an `0xff` fill "gives corrupt tables" for high scores, random data crashes |
| Cuccioli Cerca Amici | Handcrafted: `0x00` blocks saves, `0xff` unlocks everything |
| Gormiti Lotta Oscura, Wade Hixton's Counter Punch | Handcrafted: otherwise no save can be created |

All defaults are marked handcrafted. None is a dump of a factory EEPROM.

**OceanBlast:** A 2,048-byte 24C16 at `0x50` to `0x57`, starting erased (`0xff`) ([I2C EEPROM](16_i2c_eeprom_and_player_startup.md), [i2c_eeprom.h](../src/memory/i2c_eeprom.h)). The launcher keeps one image per cartridge ([Chefs EEPROM health](91_chefs_eeprom_health.md)), which matches MAME's placement on the cartridge.

**Evidence:**

- Photograph B (provisionally Gormiti) and photograph C (provisionally SpongeBob plus Atari) show U4 marked `24C08AN` ([photographed cartridge hardware](39_photographed_cartridge_hardware.md)).
- The guest probes `0x57`, then `0x53`, then `0x50` ([I2C EEPROM](16_i2c_eeprom_and_player_startup.md)). These are the top bank addresses of a 24C16, a 24C08 and a smaller part. The guest therefore supports both sizes and uses the largest one that answers. With OceanBlast's 24C16 it takes the 24C16 path; on a cartridge with a 24C08 it takes the 24C08 path. MAME runs the path that the photographed cartridge would use.
- **Atari combined titles (resolved 2026-12-27):** With an erased EEPROM *Asteroids*, *Centipede*, *Missile Command* and *Super Breakout* show a record of `FFFFFF`. OceanBlast now starts these four titles with zeros and repairs existing saves ([Saves and states](123_saves_states_and_screenshots.md)). Tested on Sponge Bob + 5 Atari Games.
- **Gormiti Lotta Oscura (checked 2026-12-27):** The erased EEPROM works. The game asks for a name and stores it with a checksum. With zeros it does not ask, which matches MAME's note that no save can be created. No change needed.
- **Cuccioli Cerca Amici (resolved 2026-12-27):** The game stores three slots of 5 bytes and an XOR checksum in EEPROM bytes 0 to 15. A chip filled with `0xff` or `0x00` passes that check by accident. With `0xff` all slots are nameless and everything is unlocked, with `0x00` nothing can be unlocked. OceanBlast now starts such a chip with the 16 bytes that the game itself writes when all slots are deleted (`Vuoto`, three times): `d6 75 6f 74 6f d6 75 6f 74 6f d6 75 6f 74 6f d7`. Any content with a wrong checksum leads to the same state, which explains MAME's note "requires random data to init".

**Assessment:** On the evidence of one photograph, MAME is closer to the hardware. Other cartridges may carry other parts. The erased start state in OceanBlast may reproduce the problems MAME describes.

**To do:**
1. Run the guest's 24C08 path in OceanBlast (a 1 KiB model answering only at `0x50` to `0x53`). Check the five titles above with erased, zero-filled and MAME-default contents.
2. Switch the default only after that test. Existing user saves are 2,048-byte 24C16 images whose layout may differ from the 24C08 path. A switch therefore needs a migration plan, or it would lose user saves.

## 4. NAND

### Identity and geometry

Both projects present Toshiba TC58128FT, TC58256FT and TC58512FT identities by size: `98 73`, `98 75` and `98 76`, followed by `00 ff`. Pages are 512 + 16 bytes with 32 pages per block. Both took the trailing `00 ff` from the U-Boot script line `nidc check ${nkg} 4 98 73 00 ff`. The datasheets document only two ID bytes, and MAME's own review flagged the same point. Photographs B and C show memory marked `SanDisk` and `Matrix Memory`, so at least some retail cartridges use one-time programmable memory that only behaves like these parts.

### Command `0x50` (read spare area)

**MAME** (`nand_device::address_w`, `nandflash.cpp`): `0x50` selects pointer C. The first address cycle is the column: `byte_addr = 512 + (data & 0x0f)`. The following cycles are the page (two for 16 and 32 MiB parts, three for 64 MiB). Pointer C stays selected until `0x00` or `0xff`, and sequential reads move to the next page's spare area. This follows the Toshiba datasheets.

**OceanBlast** (`Bus::writeNandAddr`, [bus.cpp](../src/memory/bus.cpp)): after `0x50`, the first cycle becomes page bits 0 to 7, the second bits 8 to 15 and the third bits 16 to 23. Linux sends the column first, then the page. The resulting page number is therefore `page × 256 + column`. The column is never applied to the spare offset, which always starts at byte 0. Every command resets the state. On the real part, `0x50` also points a following program command at the spare area, but OceanBlast implements no programming.

**Guest-visible effect in v0.4.2:** Reads that land beyond the image return `0xff` ("good block"). Reads that land inside the image return byte 0 of an unrelated page's spare area. For blank spare areas, that byte is synthesised ECC and is not `0xff`, so the block is reported bad:

| Cartridge | Kernel scan | Blocks reported bad by OceanBlast |
| --- | --- | --- |
| Crazy Jack | scans | 0, 1 |
| Sponge Bob + 5 Atari Games (IT ES) | scans | 1 to 6 |
| Winx Club + 5 Atari Games (IT ES) | scans | 1 to 6 |
| Winx Club + 5 Atari Games (NL FR DE TR), `[b]` and `[f]` | scans | 1 to 7 |
| Rayman 3, Gormiti Masters, Gormiti Lotta Oscura, Gormiti Agguato nella Valle, Cuccioli Cerca Amici | "Skipping bad block check" | none |

The pattern matches the mapping. For Crazy Jack, block 1 maps to page 8,192 plus the column, inside the root filesystem, while block 2 maps past the data. For 32 MiB images, blocks 1 to 6 map into data, and block 7 maps into data only for the NL image, whose root filesystem is larger. Before `c4a39c5`, x86 builds additionally reported blocks 993 and 994, because a 32-bit offset wrapped back into the image.

All of these blocks lie in the `u-boot` partition (blocks 0 to 10). The root filesystem is read through `mtdblock`, which ignores the bad-block table, so no visible defect follows. The guest state still differs from hardware. With correct decoding and blank spare areas, MAME reports no bad blocks.

### Spare-area contents

**MAME** returns the dumped spare bytes unchanged (`0xff` in blank dumps) and computes the hardware ECC in the NAND controller (`NFECC`).

**OceanBlast** returns dumped spare bytes when a page has any. Otherwise it synthesises two 3-byte Hamming ECC values into spare bytes 0 to 5 (`calculateNandEcc256`, [bus.cpp](../src/memory/bus.cpp)). Byte 5 is the small-page bad-block marker in Linux. The default Linux 16-byte layout places ECC at bytes 0, 1, 2, 3, 6 and 7, never at 5. Once `0x50` is decoded correctly, every scanning kernel would therefore mark nearly every written block bad. The decoding fix and the synthesis must change together. MAME boots every title from blank spare areas, which suggests that neither U-Boot nor Linux needs ECC bytes in the spare area. The code comment says the synthesis exists for U-Boot read verification, so that must be re-checked on a branch before the synthesis is removed.

Three local dumps contain real spare data: Cuccioli Cerca Amici (20,616 pages), Gormiti Lotta Oscura (57,914) and Gormiti Agguato nella Valle (32,351). All three use the same pattern: two data bytes followed by two `0xff` bytes, at offsets 0, 1, 4, 5, 8, 9, 12 and 13. Byte 5 is non-`0xff` on the first or second page of 644, 1,812 and 1,013 blocks respectively. All three kernels skip the bad-block scan, so this has no effect in either emulator. MAME describes such data as "spare data of unknown format". It is not known whether it was read from the chip or added by the dumping tool.

### Other NAND differences

| Behaviour | MAME | OceanBlast |
| --- | --- | --- |
| `0x01` (second half page) | Column + 256 | `writeNandCmd` sets column 256, but the first address cycle overwrites it with the raw byte. Latent bug if the guest reads a column ≥ 256 |
| `0x70` (status) | Status byte | Not handled; a preceding read stays active and returns page data |
| `0x80`/`0x10`, `0x60`/`0xd0` (program, erase) | Implemented, NAND persisted as NVRAM | Not implemented; writes are dropped |
| Ready/busy | 25 µs read time | Always ready |
| 128 MiB Samsung identity (`ec 79 a5 c0`) | Not offered | Present but unreachable: the `> 30 MiB` check precedes the `> 100 MiB` check |

### Gormiti partition layout

The kernels on Gormiti Lotta Oscura and Gormiti Agguato nella Valle create seven partitions: `rootfs` from `0x170000` to `0x3f70000` and `data` from `0x3f70000` to the end of the chip. That layout fits a 64 MiB part. On the identified 32 MiB part (`0x75`), `data` becomes the invalid range `0x03f70000-0x02000000`. Mounting `mtdblock6` fails both as SquashFS and as YAFFS ("NAND geometry problems"). The root filesystems end at `0x103713f` and `0x1cb2619`, so both dumps are complete within 32 MiB. MAME also treats both as 32 MiB and reports that saves work through the EEPROM. MAME's second Winx + 5 Atari Games set is a 64 MiB image, so the same software was shipped on different NAND sizes.

**To do:**
1. Change the `0x50` decoding (column, then page; column applied to the spare offset) and the spare-area synthesis in one change. Expected results: no bad blocks on the blank-spare titles above, and new canonical hashes for every title whose kernel scans.
2. Fix the `0x01` column on the side.
3. Status, program and erase can wait until a guest is seen to use them.

## 5. Clock, LCD timing and Gormiti Masters

**Shared basis:** Both use a 12 MHz crystal. The guest programs `MPLLCON = 0x52011`, `CLKDIVN = 3`: FCLK 180 MHz, HCLK 90 MHz, PCLK 45 MHz ([register clocks](23_register_clocks_and_iis_pause.md); the guest NAND driver also logs `HCLK = 90000000`).

**MAME:** The ARM920T runs at a fixed 200 MHz, independent of `MPLLCON`, so it is 11% above the programmed FCLK. The ARM core counts cycles per instruction; the driver adds no cache or SDRAM wait-state timing. Peripheral and LCD timing follow the programmed clocks. The TV-mode screen default (50 Hz, 455 × 262) is marked "not accurate". The driver carries `MACHINE_IMPERFECT_TIMING`, and the PR author wrote that "the timing stuff will need hardware tests".

**OceanBlast:** Legacy instruction ratios on a 20-million-tick time base ([cartridge_settings.h](../src/core/cartridge_settings.h)). The ratios are documented as historical compatibility settings, not measured frequencies:

| Ratio | Steps per modelled second | Cartridges |
| ---: | ---: | --- |
| 2 | 40 million | Crazy Jack, DigiQUAD |
| 3 | 60 million | Most other titles and all video cartridges |
| 4 | 80 million | Rayman 3 |
| 5 | 100 million | Gormiti Agguato nella Valle, Lotta Oscura, Masters of the Gorm Island |
| 6 | 120 million | Wade Hixton's Counter Punch |

OceanBlast does not model LCD scan timing: there is no `LCDCON5` scan phase and no frame interrupt ([guest time and LCD waits](38_guest_time_and_lcd_wait_diagnostics.md)).

**LCD frame rate from the guest registers:** handheld mode uses `LCDCON1 = 0x14c9` (`CLKVAL = 20`), `LCDCON2 = 0x27c000` (160 lines), `LCDCON3 = 0x5900` (`HOZVAL = 89`, `LINEBLANK = 0`, `WDLY = 0`) and `LCDCON4 = 0xb00` (`WLH = 0`). With the S3C2410 STN formula, which MAME implements in `lcd_configure_stn`:

- VCLK = HCLK / (2 × CLKVAL) = 2.25 MHz
- one line = 90 VCLK + 16 + 16 HCLK = 3,632 HCLK
- one frame = 160 lines = 581,120 HCLK, which gives **154.9 Hz**

Nothing in OceanBlast or MAME suggests that any game paces itself by this rate.

**Gormiti Masters of the Gorm Island:** MAME's driver carries "FIXME: Gormiti Masters of the Gorm Island runs too fast in LCD mode", and the software list marks it `supported="partial"`. In OceanBlast, Masters received ratio 5 together with Lotta Oscura in `8477ed5`. The justification there concerns Lotta Oscura only: ratio 3 decodes its intro video 17 s late, ratio 6 ends its post-intro music 1 s early. Masters itself has not been measured. If the Masters game loop is not paced by a timer, its speed scales with instruction throughput. MAME, at 200 MHz without wait-state timing, would then run fastest, and OceanBlast at 100 million steps per second would be slower but still unverified. The TV path's extra conversion work would also explain why MAME notices the problem only in LCD mode.

**To do:**
1. Measure whether Masters paces itself, using the per-second syscall method from [GPH8 LCD mode](42_wade_gph8_lcd_mode.md): `gettimeofday`, `_newselect` or `nanosleep` calls per rendered frame.
2. If it does not, calibrate its ratio against a real-hardware recording rather than inheriting Lotta Oscura's value.

## 6. Bad dump

**MAME:** `wxatarib`, Winx Club + 5 Atari Games (4 language version), CRC32 `eb1d8fda`, SHA-1 `f192ffe38eadcc8e3b9b59db76379806e400892f`, is now `status="baddump"` and `supported="no"`: "SquashFS data for the launcher fails decompression independently of emulation." The PR states that a single set was identified as a bad dump.

**OceanBlast:** The same image is `Winx Club + 5 Atari Games [V+G] (NL FR DE TR) [b].bin`. [ROM integrity](14_rom_integrity.md), [ARM920T CP15 semantics](119_arm920t_cp15_and_transfer_semantics.md) and the accompanying text file locate the cause: data page 60,309 (raw offset `0x1e5e350`) reads as `0xff`, and the zlib blocks at root-filesystem offsets `0x1bfbf56` and `0x1c02b7e` fail. The `[f]` image (CRC32 `653adfeb`) restores that page from the byte-identical blocks of the IT/ES Winx and SpongeBob combined cartridges.

**Assessment:** Both projects agree. Two OceanBlast notes are now out of date: [ROM integrity](14_rom_integrity.md) says the XML does not mark the set as a bad dump, and the `[b]` text file says "not flagged as baddump".

### Other software-list differences

Every other local image that MAME lists matches its CRC32 and SHA-1 (10 games, 2 combined cartridges and 7 video cartridges).

OceanBlast has images that MAME lacks:

| Image | Size | CRC32 | MAME status |
| --- | ---: | --- | --- |
| Gormiti Agguato nella Valle [G] (IT) | 34,603,008 | `ddeec7ea` | Listed as "known to exist but not dumped" |
| MP3 player 256MB | 17,301,504 | `b048a789` | "MP3 Player" listed as not dumped ([MP3 firmware probe](48_mp3_cartridge_firmware_probe.md)) |
| Gormiti Dalle Origini all'Eclissi [V] (IT) | 69,206,016 | `8bf52908` | Not mentioned |
| Winx Club 1 [V] (NL FR EN TR) | 69,206,016 | `ee696172` | Not mentioned |

MAME has two sets that OceanBlast's preset table does not know: `wxataria` (Winx Club + 5 Atari Games IT/ES, 64 MiB, CRC32 `09897866`) and `sonicx1a` (Sonic X 1, set 2, CRC32 `63c9ccc0`). Without an entry, OceanBlast would run them at the unrecognised-cartridge ratio of 1.

## Further differences

| Topic | MAME | OceanBlast |
| --- | --- | --- |
| CS43L43 control port | I2C device at `0x20` (7-bit `0x10`); acknowledges and applies its volume register | Every non-EEPROM I2C address returns NACK; each boot logs about 20 lines of `s3c2410-i2c: ack was not received` |
| Battery ADC | `0x3ff` on every channel | 750; the boot script calls `checkbattery boot 620 830` |
| Keys | GPF0 to 7 and GPG0, 8 to 13 | Same pin assignment for every key checked in [cartridge presets and GPIO keys](45_cartridge_presets_gpio_keys_and_tlb_invalidation.md) |
| NAND boot | Hardware NAND boot with `NCON = 1` | First 4 KiB copied to the Steppingstone directly |

## Questions for the MAME team

1. Which cartridges were photographed for the 24C08, and does a readable marking exist for any cartridge other than Gormiti?
2. Were the handcrafted EEPROM defaults derived from a real unit or from game code?
3. What reference showed that Gormiti Masters runs too fast: a recording, a timer in the game, or comparison with TV mode?
4. Do chip markings exist for the TC58xxxFT assumption, or only the `nidc` IDs?
5. Do you have a second dump of the international Winx combined cartridge? Our analysis isolates the fault to one page (60,309), which may help.

## Open questions for real hardware

A serial-console capture (UART0, 115,200 baud) of a real console booting any cartridge would answer several of these at once: U-Boot banner and RAM report, kernel NAND messages, bad-block scan, I2C acknowledgements and the EEPROM probe result.

1. **SDRAM:** Markings of the SDRAM parts on the console board. Does `0x31000000` alias `0x30000000`?
2. **NAND identity:** Complete READ ID response (all four bytes) of a 16, 32 and 64 MiB cartridge, and the U1 marking on each.
3. **Bad blocks:** Does a real Crazy Jack or Winx + 5 Atari cartridge report any bad eraseblocks at boot?
4. **Spare area:** A raw read of the spare area of a Cuccioli or Gormiti Lotta Oscura cartridge. Is the 2 + 2 byte pattern on the chip?
5. **Gormiti NAND size:** READ ID of Gormiti Lotta Oscura and Agguato nella Valle (`0x75` or `0x76`). Does the `data` partition mount on hardware?
6. **EEPROM:** U4 marking on each cartridge type, and a read-out of an unused cartridge's EEPROM (factory contents).
7. **Display:** Panel type and marking. Is it a colour STN panel, and does its refresh rate match the 154.9 Hz implied by the registers?
8. **TV-out:** Is GPH8 low with the TV cable connected, and what does the TV picture show for Crazy Jack?
9. **Speed:** Recordings of Gormiti Masters of the Gorm Island in handheld mode with a measurable in-game timer or animation, of the Wade Hixton fight counter, and of the Gormiti Lotta Oscura intro video with its music.
10. **Battery ADC:** The ADC value with fresh batteries and with the mains adapter.
11. **Codec:** Is the CS43L43 at I2C address `0x10`, and do the volume controls act through it?
12. **Winx NL page 60,309:** Is it blank on a second copy of the cartridge?
