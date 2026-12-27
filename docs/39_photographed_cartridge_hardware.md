# Photographed Cartridge Hardware

## Evidence and Identification

Three supplied photographs show cartridge boards; a fourth shows the right-hand portion of an opened console. The reported cartridge group contains a SpongeBob/Atari combination, Gormiti, and an MP3-player module. The supplied description and reported original image order provisionally associate A with the MP3-player module, B with Gormiti, and C with SpongeBob plus five Atari games. These assignments are not independently confirmed by paired cartridge labels; original publication links are unavailable. Board appearance alone is insufficient to assign a language or storage capacity to a particular dump.

| Photograph | Direct observations | Identification limits |
| --- | --- | --- |
| A | U1 marked `SAMSUNG 601`, `K9T1G08U0M`, `PCB0`, lot `UHL636BA`; Grey Innovation branding; date code `0547`; populated J2 mini-USB connector; the eight-pin footprint U4 is empty | Provisionally MP3-player module; exact model and advertised capacity unconfirmed |
| B | Memory marked `SanDisk`, `11?51-01` (third digit unclear), `4725864`, `0726`, `S2069A 1290211`; U4 marked `ATMEL 714`, `24C08AN`, `SU27 D`; Hawkeye Global branding; date code `0728`; J2 footprint empty | Provisionally Gormiti |
| C | Memory marked `Matrix Memory`, `11270-01`, `4547584`, `0547`, `S2012A 1080625`; U4 marked `ATMEL 542`, `24C08AN`, `SU27 D`; Grey Innovation branding; date code `0547`; J2 footprint empty | Provisionally SpongeBob plus five Atari games |
| D | Partial console board with display, button assembly, wire harness, inductors, diodes and capacitors; eight-pin IC near U4 marked `34063`; a coil appears detached or damaged | Power-converter region; the complete board is described in [real-hardware findings](122_real_hardware_findings_and_accuracy.md) |

All three cartridge boards are marked `0003.38-3L-PCB1` and have 32 contacts on the visible side. The board has two overlapping memory footprints: the wide U1 footprint, used by the Samsung part in A, and a narrower one, used by the parts in B and C. U2 is an empty five-pin footprint on all three.

> **Correction (2026-12-27):** Earlier versions read U1 in photograph A as `K9F1G08U0M`, a large-page part, read the memory in B and C as `Mask Memory`, and called the EEPROM U2. Enlarged photographs show `K9T1G08U0M`, `Matrix Memory` and `SanDisk`, and U4.

The populated and unpopulated footprints establish board assembly differences. An absent component on the photographed side does not establish the absence of equivalent storage elsewhere in the cartridge or console. Branding and printed numbers are observations, not a complete revision chronology.

## Cartridge Memory

**Samsung `K9T1G08U0M` (A):** An indexed excerpt of Samsung's preliminary datasheet gives 128M x 8 bits, organized as (512 + 16) bytes x 262,144 pages. This is small-page NAND:

| Representation | Size |
| --- | ---: |
| Data only | 134,217,728 bytes |
| Data and spare area | 138,412,032 bytes |
| Physical page | 528 bytes |

The complete datasheet was not available, so the READ ID bytes and the block size are not verified. The photographs therefore give no evidence of large-page NAND in any cartridge.

The recognized MP3-player firmware dump has 17,301,504 bytes, which is 32,768 pages of 528 bytes or 16 MiB of data. If it comes from a module like the one in A, it covers only one eighth of this chip. The pairing is not confirmed.

**Matrix and SanDisk parts (B, C):** Matrix Semiconductor made one-time programmable 3-D memory. [SanDisk completed the purchase of the company in January 2006](https://www.sec.gov/Archives/edgar/data/0001000180/000095013406015727/f22399e10vq.htm), which fits the date codes: `Matrix Memory` in 2005 and `SanDisk` in 2007 at the same board position. The capacity and the READ ID response of these parts are unknown.

OceanBlast interprets cartridge data as 512-byte data pages, optionally with 16-byte OOB, and synthesizes Toshiba-family IDs for 16, 32 and 64 MiB images. That matches the page size of all tested dumps. The IDs of the real parts still need a READ ID capture.

## Cartridge EEPROM

U4 in photographs B and C is an Atmel `24C08AN`, which belongs to the 8-Kbit serial EEPROM family. The [Atmel AT24C02A/04A/08A/16A datasheet](https://ww1.microchip.com/downloads/en/DeviceDoc/doc0976.pdf) specifies 1,024 bytes for the 24C08A and bank-select bits in the I2C address. This is a photographic identification, not an electrical measurement. The MP3-player module in A has no EEPROM on the visible side.

The existing [EEPROM model](16_i2c_eeprom_and_player_startup.md) first exposed 2,048 bytes through the guest-supported 24C16 probe path. Since v0.4.3 it models the 1,024-byte 24C08 ([real-hardware findings](122_real_hardware_findings_and_accuracy.md)). Cartridge-local EEPROM and console device settings may require distinct models.

## Preservation and Further Verification

For each hardware sample, useful follow-up evidence includes a label/board pairing, photographs of both board sides, readable chip codes, NAND READ-ID bytes, a complete dump retaining spare bytes, and any separate EEPROM image. This would connect physical geometry to the existing [dump integrity records](14_rom_integrity.md). Photographs alone do not diagnose corrupted ROM contents, software timing, missing VSync or audio distortion.

Image contents are not redistributed here. SHA-256 identities refer to the supplied originals and allow later source attribution without exposing local storage paths:

| Photograph | SHA-256 |
| --- | --- |
| A | `d19c6d4a65f677663cfd96eab1b70dd1a77efd940d8624228a6d9028724086c3` |
| B | `eb2d68e9822a7d612071bb8dca279f41f5f3292b42e4588f8e92614050e5485f` |
| C | `06d5d620e0529536589bd97a66e502c3e1fbb5cfaf0b45be4964d97a3fb258da` |
| D | `e2fa601bc5e931ffad6564370c80cc689d0c33a65f1d13826c0155d15d0d31c9` |
