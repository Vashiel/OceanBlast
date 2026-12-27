#include "bus.h"
#include "../core/utf8_path.h"
#include <iostream>
#include <fstream>
#include <cstring>
#include <cstdlib>
#include <iomanip>

namespace oceanblast {

Bus::Bus() {
    steppingstone.resize(ADDR_STEPPINGSTONE_SIZE, 0);
    sdram.resize(ADDR_SDRAM_SIZE, 0);
    sdramPtr = sdram.data();
    usbHost.reset();
    mmioReg(0x4C000004) = 0x5c080;
    mmioReg(0x4C000010) = 4;
    mmioReg(0x4C000014) = 0;
    mmioReg(0x4A000008) = 0xFFFFFFFF;
    mmioReg(0x4A00001C) = 0x000007FF;
    mmioReg(0x56000054) = 0x000000FF;
    mmioReg(0x56000064) = 0x0000FFFF;
    mmioReg(0x560000A4) = 0xFFFFFFF0;
    mmioReg(0x560000A8) = 0x00000000;
}

Bus::~Bus() {}

bool Bus::saveMmioProfile(const std::string& path) const {
    std::ofstream output(path);
    output << "physical_address,guest_reads,guest_writes\n";
    for (const auto& item : mmioAccesses)
        output << "0x" << std::hex << item.first << std::dec << ','
               << item.second.reads << ',' << item.second.writes << '\n';
    output.flush();
    return static_cast<bool>(output);
}

bool Bus::loadEeprom(const std::string& path) {
    std::ifstream file(utf8Path(path), std::ios::binary | std::ios::ate);
    if (!file) return false;
    const auto fileSize = file.tellg();
    if (fileSize != std::streampos(I2cEeprom::kSize) &&
        fileSize != std::streampos(I2cEeprom::kLegacySize)) {
        return false;
    }
    std::array<u8, I2cEeprom::kSize> image;
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(image.data()), image.size())) return false;
    eeprom.restore(image);
    return true;
}

bool Bus::saveEeprom(const std::string& path) const {
    // Replace the old save only after the new one is complete on disk.
    const auto target = utf8Path(path);
    auto temporary = target; temporary += ".tmp";
    const auto& image = eeprom.contents();
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(image.data()), image.size());
    file.close();
    if (!file) return false;
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    return !error;
}

void Bus::transferState(StateStream& stream) {
    stream.values(lastFault, lastFaultAddr, buttonMask, regTcon, regIntmsk, regSrcpnd, uart0TxLevelActive, regIntpnd,
                  nfconf, nfcmd, nfstat, nandAddrCycle, nandColAddr, nandPageAddr, nandByteOffset, nandReadActive, nandReadSpare,
                  adcPending, i2cPending, i2cAddressPhase, eeprom, timer4, clocks,
                  dma2Active, dma2ReloadPending, dma2Paused, dma2Src, dma2Count, dma2Dst, dma2ItemSize,
                  dma2SrcFixed, dma2DstFixed, dma2EmittedBytes, dma2GuardBase, dma2GuardSize, tvAdapter,
                  mmioRegs, unmappedMmioReg, iisConWritten, iisModWritten, iisPsrWritten);
    stream.counts(adcTimer, i2cTimer, dma2Timer, dma2Period, dma2NextAudioTimer, dma2ReloadWindow);
    stream.bytes(steppingstone.data(), steppingstone.size());
    stream.bytes(sdram.data(), sdram.size());
    if (!stream.loading()) return;
    // State files are shared between players: values that index RAM must stay in range.
    if (dma2ItemSize != 2 && dma2ItemSize != 4) dma2ItemSize = 1;
    dma2Count -= dma2Count % dma2ItemSize;
    dma2EmittedBytes = std::min(dma2EmittedBytes, dma2Count);
    if (dma2Active) {
        dma2Period = std::max<decltype(dma2Period)>(dma2Period, 1);
        dma2Timer = std::min(dma2Timer, dma2Period);
    }
    dma2PcmPending.clear();
    instructionPage = UINT32_MAX;
    ++mappingGeneration;
    invalidateCodeEpoch();
    refreshHostFrameCapture();
    if (hostFrameSize) hostFrameCapture.adopt(sdramPtr + (hostFrameBase - ADDR_SDRAM_BASE));
}

void Bus::reset() {
    invalidateCodeEpoch();
    usbHost.reset();
    flushTlb();
    clearLastFault();
    sdramPtr = sdram.data();
    std::fill(steppingstone.begin(), steppingstone.end(), 0);
    std::fill(sdram.begin(), sdram.end(), 0);
    hostFrameEnabled = hostNativeVideo = false; hostFrameBase = hostFrameSize = 0; hostFrameCapture.configure(0, 0);
    mmioRegs.fill(0);
    unmappedMmioReg = 0;
    iisConWritten = iisModWritten = iisPsrWritten = false;
    mmioAccesses.clear();
    irqDiagnostics = {};
    clocks.reset();
    mmioReg(0x4C000004) = 0x5c080;
    mmioReg(0x4C000010) = 4;
    mmioReg(0x4C000014) = 0;
    mmioReg(0x4A000008) = 0xFFFFFFFF; // INTMSK default: all masked
    mmioReg(0x4A00001C) = 0x000007FF; // INTSUBMSK default: all sub-masked
    mmioReg(0x56000054) = 0x000000FF; // GPFDAT default: all pulled up
    mmioReg(0x56000064) = 0x0000FFFF; // GPGDAT default: all pulled up
    mmioReg(0x560000A4) = 0xFFFFFFF0; // EINTMASK default: all ext masked
    mmioReg(0x560000A8) = 0x00000000; // EINTPEND default: clear
    buttonMask = 0;
    uart0TxLevelActive = false;
    timer4.reset();
    regTcon = 0;
    regSrcpnd = 0;
    regIntpnd = 0;
    regIntmsk = ~0u;
    dma2Active = false;
    dma2ReloadPending = false;
    dma2Paused = false;
    dma2RedundantEnables = 0;
    dma2Timer = 0;
    dma2PcmPending.clear();
    dma2GuardSize = 0;
    adcPending = false;
    adcTimer = 0;
    i2cPending = false;
    i2cTimer = 0;
    i2cAddressPhase = false;
    eeprom.resetBus();

    nfconf = 0;
    nfcmd  = 0;
    nfstat = 0x1; // Ready
    nandAddrCycle = 0;
    nandColAddr = 0;
    nandPageAddr = 0;
    nandByteOffset = 0;
    nandReadActive = false;
    nandReadSpare = false;

    // Reload Steppingstone SRAM from Cartridge NAND Flash
    if (!cartNand.empty()) {
        size_t pageSize = rawNand528 ? 528 : 512;
        size_t dataSize = 512;
        for (size_t p = 0; p < 8 && (p * pageSize + dataSize) <= cartNand.size(); ++p) {
            std::memcpy(steppingstone.data() + (p * dataSize),
                        cartNand.data() + (p * pageSize),
                        dataSize);
        }
    }
}

bool Bus::loadCartridge(const std::string& path) {
    invalidateCodeEpoch();
    std::ifstream file(utf8Path(path), std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[Bus] Error: Could not open cartridge file: " << path << std::endl;
        return false;
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    cartNand.resize(size);

    if (file.read(reinterpret_cast<char*>(cartNand.data()), size)) {
        rawNand528 = (size % 528 == 0);
        size_t totalPages = rawNand528 ? (size / 528) : (size / 512);

        std::cout << "[Bus] Loaded NAND Cartridge: " << path << " (" << size << " bytes / " 
                  << std::fixed << std::setprecision(1) << (size / (1024.0 * 1024.0)) << " MB)" << std::endl;
        std::cout << "[Bus] NAND Format: " << (rawNand528 ? "Raw 528-byte pages (512 Data + 16 OOB)" : "Flat 512-byte pages")
                  << " Total Pages: " << totalPages << std::endl;

        // Hardware Steppingstone Boot: S3C2410 SoC hardware autonomously copies
        // the first 8 pages of 512 data bytes (4096 bytes total) into Steppingstone boot SRAM at 0x00000000.
        size_t pageSize = rawNand528 ? 528 : 512;
        size_t dataSize = 512;
        for (size_t p = 0; p < 8 && (p * pageSize + dataSize) <= cartNand.size(); ++p) {
            std::memcpy(steppingstone.data() + (p * dataSize),
                        cartNand.data() + (p * pageSize),
                        dataSize);
        }

        std::cout << "[Bus] Steppingstone: Autonomously loaded first 4096 boot bytes into SRAM at 0x00000000." << std::endl;

        // Preload boot splash from NAND (page 384) into SDRAM 0x30300000 and 0x30310000 for immediate display
        if (cartNand.size() >= (384 + 128) * pageSize) {
            for (size_t p = 0; p < 128; ++p) {
                size_t srcOff = (384 + p) * pageSize;
                size_t dstOff0 = 0x300000 + (p * 512);
                size_t dstOff1 = 0x310000 + (p * 512);
                if (srcOff + 512 <= cartNand.size()) {
                    if (dstOff0 + 512 <= ADDR_SDRAM_SIZE) {
                        std::memcpy(sdram.data() + dstOff0, cartNand.data() + srcOff, 512);
                    }
                    if (dstOff1 + 512 <= ADDR_SDRAM_SIZE) {
                        std::memcpy(sdram.data() + dstOff1, cartNand.data() + srcOff, 512);
                    }
                }
            }
        }

        return true;
    }
    return false;
}

u8 Bus::read8PhysSlow(u32 addr) {
    // 1. Steppingstone SRAM (0x00000000 - 0x00000FFF)
    if (addr < ADDR_STEPPINGSTONE_SIZE) {
        return steppingstone[addr];
    }
    // 2. SDRAM Primary (0x30000000 - 0x30FFFFFF)
    if (addr >= ADDR_SDRAM_BASE && (addr - ADDR_SDRAM_BASE) < ADDR_SDRAM_SIZE) {
        return sdram[addr - ADDR_SDRAM_BASE];
    }
    // Mirror of SDRAM (0x32000000 - 0x32FFFFFF)
    if (addr >= 0x32000000 && (addr - 0x32000000) < ADDR_SDRAM_SIZE) {
        return sdram[addr - 0x32000000];
    }
    // 3. NAND Data Register byte access (0x4E00000C)
    if (addr == 0x4E00000C) {
        return readNandByte();
    }
    // 4. MMIO Registers
    if (addr >= ADDR_MEMCON_BASE && addr < 0x5C000000) {
        u32 val = readMmio(addr & ~3);
        int shift = (addr & 3) * 8;
        return (val >> shift) & 0xFF;
    }
    return 0;
}

bool Bus::peek8(u32 va, u8& val) const {
    MmuFault fault = MmuFault::NONE;
    u32 pa = translate(va, &fault);
    if (fault != MmuFault::NONE) return false;
    val = const_cast<Bus*>(this)->read8Phys(pa);
    return true;
}

bool Bus::peek32(u32 va, u32& val) const {
    MmuFault fault = MmuFault::NONE;
    u32 pa = translate(va, &fault);
    if (fault != MmuFault::NONE) return false;
    if (pa >= ADDR_SDRAM_BASE && (pa - ADDR_SDRAM_BASE) <= (ADDR_SDRAM_SIZE - 4) && (pa & 3) == 0) {
        std::memcpy(&val, sdram.data() + (pa - ADDR_SDRAM_BASE), 4);
        return true;
    }
    if (pa <= (ADDR_STEPPINGSTONE_SIZE - 4) && (pa & 3) == 0) {
        std::memcpy(&val, steppingstone.data() + pa, 4);
        return true;
    }
    u8 b0 = const_cast<Bus*>(this)->read8Phys(pa);
    u8 b1 = const_cast<Bus*>(this)->read8Phys(pa + 1);
    u8 b2 = const_cast<Bus*>(this)->read8Phys(pa + 2);
    u8 b3 = const_cast<Bus*>(this)->read8Phys(pa + 3);
    val = b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    return true;
}

void Bus::write8PhysSlow(u32 addr, u8 val) {
    if (addr < ADDR_STEPPINGSTONE_SIZE) {
        steppingstone[addr] = val;
        recordCodeWrite(addr,1);
        return;
    }
    if (addr >= ADDR_SDRAM_BASE && (addr - ADDR_SDRAM_BASE) < ADDR_SDRAM_SIZE) {
        beforeRamWrite(addr, 1);
        sdram[addr - ADDR_SDRAM_BASE] = val;
        captureFrameWrite(addr, 1);
        return;
    }
    if (addr >= 0x32000000 && (addr - 0x32000000) < ADDR_SDRAM_SIZE) {
        beforeRamWrite(addr - 0x02000000, 1);
        sdram[addr - 0x32000000] = val;
        captureFrameWrite(addr - 0x02000000, 1);
        return;
    }

    // Direct byte write to NAND controller registers
    if (addr == 0x4E000004) {
        writeNandCmd(val);
        return;
    }
    if (addr == 0x4E000008) {
        writeNandAddr(val);
        return;
    }

    // MMIO registers
    if (addr >= ADDR_MEMCON_BASE && addr < 0x5C000000) {
        u32 regAddr = addr & ~3;
        u32 cur = readMmio(regAddr);
        int shift = (addr & 3) * 8;
        cur = (cur & ~(0xFF << shift)) | (static_cast<u32>(val) << shift);
        writeMmio(regAddr, cur);
        return;
    }
}

u16 Bus::read16PhysSlow(u32 pa) {
    if (pa >= ADDR_SDRAM_BASE && (pa - ADDR_SDRAM_BASE) <= (ADDR_SDRAM_SIZE - 2) && (pa & 1) == 0) {
        u16 val;
        std::memcpy(&val, sdram.data() + (pa - ADDR_SDRAM_BASE), 2);
        return val;
    }
    if (pa <= (ADDR_STEPPINGSTONE_SIZE - 2) && (pa & 1) == 0) {
        u16 val;
        std::memcpy(&val, steppingstone.data() + pa, 2);
        return val;
    }
    if (pa == 0x4E00000C) return readNandByte();
    u16 b0 = read8Phys(pa);
    u16 b1 = read8Phys(pa + 1);
    return b0 | (b1 << 8);
}

u32 Bus::read32PhysSlow(u32 pa) {
    if (pa >= ADDR_SDRAM_BASE && (pa - ADDR_SDRAM_BASE) <= (ADDR_SDRAM_SIZE - 4) && (pa & 3) == 0) {
        u32 val;
        std::memcpy(&val, sdram.data() + (pa - ADDR_SDRAM_BASE), 4);
        return val;
    }
    if (pa <= (ADDR_STEPPINGSTONE_SIZE - 4) && (pa & 3) == 0) {
        u32 val;
        std::memcpy(&val, steppingstone.data() + pa, 4);
        return val;
    }
    if (pa == 0x4E00000C) return readNandByte();
    if (pa >= ADDR_MEMCON_BASE && pa < 0x5C000000) return readMmio(pa);

    u32 b0 = read8Phys(pa);
    u32 b1 = read8Phys(pa + 1);
    u32 b2 = read8Phys(pa + 2);
    u32 b3 = read8Phys(pa + 3);
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

void Bus::write16PhysSlow(u32 pa, u16 val) {
    write8Phys(pa, val & 0xFF);
    write8Phys(pa + 1, (val >> 8) & 0xFF);
}

void Bus::write32PhysSlow(u32 pa, u32 val) {
    if (pa == 0x30207fec) {
        static int wpCount = 0;
        if (wpCount++ < 10) {
            std::cout << "[WATCHPOINT 0x30207fec WRITE #" << wpCount << "] val=0x" << std::hex << val << std::dec << std::endl;
        }
    }
    if (pa >= ADDR_SDRAM_BASE && (pa - ADDR_SDRAM_BASE) <= (ADDR_SDRAM_SIZE - 4) && (pa & 3) == 0) {
        beforeRamWrite(pa, 4);
        std::memcpy(sdram.data() + (pa - ADDR_SDRAM_BASE), &val, 4);
        captureFrameWrite(pa, 4);
        return;
    }
    if (pa <= (ADDR_STEPPINGSTONE_SIZE - 4) && (pa & 3) == 0) {
        std::memcpy(steppingstone.data() + pa, &val, 4);
        recordCodeWrite(pa,4);
        return;
    }
    if (pa >= ADDR_MEMCON_BASE && pa < 0x5C000000) {
        writeMmio(pa, val);
        return;
    }

    write8Phys(pa, val & 0xFF);
    write8Phys(pa + 1, (val >> 8) & 0xFF);
    write8Phys(pa + 2, (val >> 16) & 0xFF);
    write8Phys(pa + 3, (val >> 24) & 0xFF);
}

static const u8 nand_ecc_table[256] = {
    0x00, 0x55, 0x56, 0x03, 0x59, 0x0c, 0x0f, 0x5a, 0x5a, 0x0f, 0x0c, 0x59, 0x03, 0x56, 0x55, 0x00,
    0x65, 0x30, 0x33, 0x66, 0x3c, 0x69, 0x6a, 0x3f, 0x3f, 0x6a, 0x69, 0x3c, 0x66, 0x33, 0x30, 0x65,
    0x66, 0x33, 0x30, 0x65, 0x3f, 0x6a, 0x69, 0x3c, 0x3c, 0x69, 0x6a, 0x3f, 0x65, 0x30, 0x33, 0x66,
    0x03, 0x56, 0x55, 0x00, 0x5a, 0x0f, 0x0c, 0x59, 0x59, 0x0c, 0x0f, 0x5a, 0x00, 0x55, 0x56, 0x03,
    0x69, 0x3c, 0x3f, 0x6a, 0x30, 0x65, 0x66, 0x33, 0x33, 0x66, 0x65, 0x30, 0x6a, 0x3f, 0x3c, 0x69,
    0x0c, 0x59, 0x5a, 0x0f, 0x55, 0x00, 0x03, 0x56, 0x56, 0x03, 0x00, 0x55, 0x0f, 0x5a, 0x59, 0x0c,
    0x0f, 0x5a, 0x59, 0x0c, 0x56, 0x03, 0x00, 0x55, 0x55, 0x00, 0x03, 0x56, 0x0c, 0x59, 0x5a, 0x0f,
    0x6a, 0x3f, 0x3c, 0x69, 0x33, 0x66, 0x65, 0x30, 0x30, 0x65, 0x66, 0x33, 0x69, 0x3c, 0x3f, 0x6a,
    0x6a, 0x3f, 0x3c, 0x69, 0x33, 0x66, 0x65, 0x30, 0x30, 0x65, 0x66, 0x33, 0x69, 0x3c, 0x3f, 0x6a,
    0x0f, 0x5a, 0x59, 0x0c, 0x56, 0x03, 0x00, 0x55, 0x55, 0x00, 0x03, 0x56, 0x0c, 0x59, 0x5a, 0x0f,
    0x0c, 0x59, 0x5a, 0x0f, 0x55, 0x00, 0x03, 0x56, 0x56, 0x03, 0x00, 0x55, 0x0f, 0x5a, 0x59, 0x0c,
    0x69, 0x3c, 0x3f, 0x6a, 0x30, 0x65, 0x66, 0x33, 0x33, 0x66, 0x65, 0x30, 0x6a, 0x3f, 0x3c, 0x69,
    0x03, 0x56, 0x55, 0x00, 0x5a, 0x0f, 0x0c, 0x59, 0x59, 0x0c, 0x0f, 0x5a, 0x00, 0x55, 0x56, 0x03,
    0x66, 0x33, 0x30, 0x65, 0x3f, 0x6a, 0x69, 0x3c, 0x3c, 0x69, 0x6a, 0x3f, 0x65, 0x30, 0x33, 0x66,
    0x65, 0x30, 0x33, 0x66, 0x3c, 0x69, 0x6a, 0x3f, 0x3f, 0x6a, 0x69, 0x3c, 0x66, 0x33, 0x30, 0x65,
    0x00, 0x55, 0x56, 0x03, 0x59, 0x0c, 0x0f, 0x5a, 0x5a, 0x0f, 0x0c, 0x59, 0x03, 0x56, 0x55, 0x00
};

static void calculateNandEcc256(const u8* dat, u8* ecc) {
    u8 reg1 = 0, reg2 = 0, reg3 = 0;
    for (int j = 0; j < 256; ++j) {
        u8 idx = nand_ecc_table[dat[j]];
        reg1 ^= (idx & 0x3F);
        if (idx & 0x40) reg3 ^= static_cast<u8>(j);
        if (idx & 0x80) reg2 ^= static_cast<u8>(~j);
    }
    ecc[0] = ~reg1;
    ecc[1] = ~reg2;
    ecc[2] = ~reg3;
}

u8 Bus::readNandByte() {
    if (cartNand.empty()) return 0xFF;

    if (nfcmd == 0x90) { // Read ID
        // Production Nikko digiBLAST cartridges use Toshiba NAND chips (Mfr 0x98):
        // 16 MB: Toshiba TC58128FT (0x98, 0x73, 0x00, 0xFF)
        // 32 MB: Toshiba TC58256FT (0x98, 0x75, 0x00, 0xFF)
        // 64 MB: Toshiba TC58512FT (0x98, 0x76, 0x00, 0xFF)
        // 128 MB / Dev: Samsung K9K1G08U0M (0xEC, 0x79, 0xA5, 0xC0)
        u8 mfrId = 0x98; // Toshiba
        u8 devId = 0x73; // 16 MB
        u8 id3   = 0x00;
        u8 id4   = 0xFF;

        if (cartNand.size() > 100 * 1024 * 1024) {
            mfrId = 0xEC;
            devId = 0x79;
            id3   = 0xA5;
            id4   = 0xC0;
        } else if (cartNand.size() > 65 * 1024 * 1024) {
            devId = 0x76; // 64 MB (e.g. Cuccioli)
        } else if (cartNand.size() > 30 * 1024 * 1024) {
            devId = 0x75; // 32 MB (e.g. Gormiti)
        }

        u8 ret = 0xFF;
        switch (nandByteOffset) {
            case 0: ret = mfrId; break;
            case 1: ret = devId; break;
            case 2: ret = id3;   break;
            case 3: ret = id4;   break;
            default: ret = 0xFF; break;
        }
        nandByteOffset++;
        return ret;
    }

    if (nandReadActive) {
        // 64-bit: a 24-bit page address times 528 exceeds 4 GiB; a 32-bit
        // size_t would wrap into the cartridge instead of reading past it.
        uint64_t pageSize = rawNand528 ? 528 : 512;
        uint64_t baseOffset = nandPageAddr * pageSize;

        // Check if this page in the dump contains real OOB data
        bool pageHasRawOob = false;
        if (rawNand528 && (baseOffset + 528 <= cartNand.size())) {
            for (size_t k = 0; k < 16; ++k) {
                if (cartNand[baseOffset + 512 + k] != 0xFF) {
                    pageHasRawOob = true;
                    break;
                }
            }
        }

        u8 b = 0xFF;
        if (nandReadSpare) {
            u32 oobCol = nandColAddr;
            if (pageHasRawOob) {
                // Return authentic raw OOB bytes directly from the dump
                if (baseOffset + 512 + oobCol < cartNand.size()) {
                    b = cartNand[baseOffset + 512 + oobCol];
                }
            } else if (baseOffset + 512 <= cartNand.size()) {
                // For dumps with erased/blanked OOB (0xFF), dynamically synthesize
                // standard Linux MTD 256-byte 1-bit Hamming ECC to allow U-Boot read verification
                u8 ecc1[3], ecc2[3];
                calculateNandEcc256(cartNand.data() + baseOffset, ecc1);
                calculateNandEcc256(cartNand.data() + baseOffset + 256, ecc2);
                if (oobCol < 3) b = ecc1[oobCol];
                else if (oobCol < 6) b = ecc2[oobCol - 3];
                else b = 0xFF;
            }
            nandColAddr++;
            if (nandColAddr >= 16) {
                nandColAddr = 0;
                nandPageAddr++;
            }
            return b;
        } else {
            if (nandColAddr < 512) {
                if (baseOffset + nandColAddr < cartNand.size()) {
                    b = cartNand[baseOffset + nandColAddr];
                }
            } else if (nandColAddr < 528) {
                u32 oobCol = nandColAddr - 512;
                if (pageHasRawOob) {
                    if (baseOffset + 512 + oobCol < cartNand.size()) {
                        b = cartNand[baseOffset + 512 + oobCol];
                    }
                } else if (baseOffset + 512 <= cartNand.size()) {
                    u8 ecc1[3], ecc2[3];
                    calculateNandEcc256(cartNand.data() + baseOffset, ecc1);
                    calculateNandEcc256(cartNand.data() + baseOffset + 256, ecc2);
                    if (oobCol < 3) b = ecc1[oobCol];
                    else if (oobCol < 6) b = ecc2[oobCol - 3];
                    else b = 0xFF;
                }
            }

            nandColAddr++;
            if (nandColAddr >= 528) {
                nandColAddr = 0;
                nandPageAddr++;
            }
            return b;
        }
    }

    return 0xFF;
}


void Bus::writeNandCmd(u8 cmd) {
    nfcmd = cmd;
    nandAddrCycle = 0;
    nandColAddr = 0;
    nandPageAddr = 0;
    nandByteOffset = 0;

    switch (cmd) {
        case 0x00: // Read 1st half page (col 0..255)
            nandReadActive = true;
            nandReadSpare = false;
            nandColAddr = 0;
            break;
        case 0x01: // Read 2nd half page (col 256..511)
            nandReadActive = true;
            nandReadSpare = false;
            nandColAddr = 256;
            break;
        case 0x50: // Read Spare Area (col 0..15 in OOB)
            nandReadActive = true;
            nandReadSpare = true;
            nandColAddr = 0;
            break;
        case 0x90: // Read ID
            nandReadActive = false;
            nandByteOffset = 0;
            break;
        case 0xFF: // Reset
            nandReadActive = false;
            nandReadSpare = false;
            break;
        default:
            break;
    }
}

void Bus::writeNandAddr(u8 addr) {
    if (nfcmd == 0x90) {
        nandByteOffset = 0;
        return;
    }

    if (nfcmd == 0x50) { // Read Spare: Address cycles are Row (Page) address only
        switch (nandAddrCycle) {
            case 0:
                nandPageAddr = (nandPageAddr & ~0xFF) | addr;
                break;
            case 1:
                nandPageAddr = (nandPageAddr & ~0xFF00) | (static_cast<u32>(addr) << 8);
                break;
            case 2:
                nandPageAddr = (nandPageAddr & ~0xFF0000) | (static_cast<u32>(addr) << 16);
                break;
            default:
                break;
        }
        nandAddrCycle++;
        return;
    }

    switch (nandAddrCycle) {
        case 0: // Column Address A0..A7
            nandColAddr = addr;
            break;
        case 1: // Page Address A9..A16 (Row Byte 1)
            nandPageAddr = (nandPageAddr & ~0xFF) | addr;
            break;
        case 2: // Page Address A17..A24 (Row Byte 2)
            nandPageAddr = (nandPageAddr & ~0xFF00) | (static_cast<u32>(addr) << 8);
            break;
        case 3: // Page Address A25 (Row Byte 3, for devices > 16MB)
            nandPageAddr = (nandPageAddr & ~0xFF0000) | (static_cast<u32>(addr) << 16);
            break;
        default:
            break;
    }
    nandAddrCycle++;
}


u32 Bus::readMmio(u32 addr, bool guestAccess) {
    // Linux polls DSTAT only after queueing the next buffer (waitforload).
    if (guestAccess && addr == 0x4B000094) latchPendingDma2();
    if (mmioProfiling && guestAccess) ++mmioAccesses[addr].reads;
    if (usbHostEnabled && addr >= ADDR_USBHOST_BASE && addr < ADDR_USBHOST_BASE + 0x100)
        return usbHost.read(addr - ADDR_USBHOST_BASE);
    switch (addr) {
        // NAND Flash Controller (0x4E000000)
        case 0x4E000000: return nfconf;
        case 0x4E000004: return nfcmd;
        case 0x4E000008: return 0;
        case 0x4E00000C: return readNandByte();
        case 0x4E000010: return nfstat | 0x1; // Bit 0: Ready

        // UART 0 (0x50000000)
        case 0x50000010: return 0x06; // UTRSTAT0: Transmitter empty (bit 2) & Transmit buffer empty (bit 1)
        case 0x50000014: return 0x00; // UERSTAT0
        case 0x50000018: return 0x00; // UFSTAT0
        case 0x5000001C: return 0x00; // UMSTAT0

        // DMA Controller Channel 2 (0x4B000080 - IIS Audio)
        case 0x4B000094: // DSTAT2
        case 0x4B000098: // DCSRC2: current source address, used by ALSA's PCM pointer
        case 0x4B00009C: { // DCDST2
            if (!dma2Active || !dma2Period) return getMmioReg(addr);
            const u32 totalItems = dma2Count / dma2ItemSize;
            const u32 done = uint64_t(totalItems) * (dma2Period - dma2Timer) / dma2Period;
            if (addr == 0x4B000094) return totalItems - done;
            if (addr == 0x4B000098) return dma2Src + (dma2SrcFixed ? 0 : done * dma2ItemSize);
            return dma2Dst + (dma2DstFixed ? 0 : done * dma2ItemSize);
        }
        case 0x4B0000A0: return getMmioReg(0x4B0000A0); // DMASKTRIG2

        // Interrupt Controller (0x4A000000)
        case 0x4A000000: return regSrcpnd;
        case 0x4A000008: return regIntmsk;
        case 0x4A000010: return regIntpnd;
        case 0x4A000014: return getMmioReg(0x4A000014); // INTOFFSET
        case 0x4A00001C: return getMmioReg(0x4A00001C); // INTSUBMSK

        // Clock & Power (0x4C000000)
        case 0x4C000014: return getMmioReg(0x4C000014); // CLKDIVN

        // PWM Timers (0x51000000)
        case 0x51000008: return regTcon;
        case 0x51000040: return timer4.observe(); // Read-only countdown observation.

        // Watchdog Timer (0x53000000)
        case 0x53000000: return getMmioReg(0x53000000); // WTCON

        // I2C Controller (0x54000000)
        case 0x54000000: return getMmioReg(0x54000000); // IICCON
        case 0x54000004: return getMmioReg(0x54000004); // IICSTAT
        case 0x54000008: return getMmioReg(0x54000008); // IICADD
        case 0x5400000C: return getMmioReg(0x5400000C); // IICDS

        // ADC Controller (0x58000000)
        case 0x58000000: return (getMmioReg(0x58000000) & ~0x1) | (1 << 15); // ADCCON: Bit 0 cleared, Bit 15 (ECFLG) conversion complete
        case 0x58000004: return getMmioReg(0x58000004); // ADCTSC
        case 0x58000008: return getMmioReg(0x58000008); // ADCDLY
        case 0x5800000C: return 750; // ADCDAT0: Normal battery voltage level (750 counts)
        case 0x58000010: return 750; // ADCDAT1

        // GPIO & System Status Registers (0x56000000)
        case 0x56000054: { // GPFDAT: Active-low inputs for buttons
            u32 gpf = 0xFF;
            if (buttonMask & (1 << 4)) gpf &= ~(1 << 0);  // BTN_A -> GPF0 (KEY_1)
            if (buttonMask & (1 << 5)) gpf &= ~(1 << 5);  // BTN_B -> GPF5 (KEY_2)
            if (buttonMask & (1 << 6)) gpf &= ~(1 << 1);  // BTN_L -> GPF1 (KEY_4)
            if (buttonMask & ((1 << 7) | (1 << 10))) gpf &= ~(1 << 4); // BTN_R / BTN_C -> GPF4 (KEY_5)
            if (buttonMask & (1 << 0)) gpf &= ~(1 << 2);  // BTN_UP -> GPF2
            if (buttonMask & (1 << 2)) gpf &= ~(1 << 3);  // BTN_LEFT -> GPF3
            if (buttonMask & (1 << 3)) gpf &= ~(1 << 6);  // BTN_RIGHT -> GPF6
            if (buttonMask & (1 << 1)) gpf &= ~(1 << 7);  // BTN_DOWN -> GPF7
            return gpf;
        }
        case 0x56000064: { // GPGDAT: Active-low inputs for buttons
            u32 gpg = 0xFFFF;
            if (buttonMask & (1 << 11)) gpg &= ~(1 << 0);  // BTN_REWIND -> GPG0 (KEY_B)
            if (buttonMask & (1 << 12)) gpg &= ~(1 << 13); // BTN_FORWARD -> GPG13 (KEY_N)
            if (buttonMask & (1 << 10)) gpg &= ~(1 << 12); // BTN_C -> GPG12 (KEY_3)
            if (buttonMask & ((1 << 7) | (1 << 8))) gpg &= ~(1 << 8);  // BTN_R / BTN_START -> GPG8 (KEY_RIGHTCTRL)
            if (buttonMask & ((1 << 9) | (1 << 13))) gpg &= ~(1 << 9); // BTN_SELECT / BTN_PLAY -> GPG9 (KEY_P)
            if (buttonMask & ((1 << 8) | (1 << 14))) gpg &= ~(1 << 10); // BTN_START / BTN_STOP -> GPG10 (KEY_S)
            if (buttonMask & ((1 << 6) | (1 << 9))) gpg &= ~(1 << 11); // BTN_L / BTN_SELECT -> GPG11 (KEY_LEFTCTRL)
            return gpg;
        }
        case 0x56000074: { // GPHDAT: input pins read the external level, not the written latch
            u32 value = getMmioReg(0x56000074);
            // GPH8 senses the TV adapter: it pulls the pin low, otherwise the pull-up holds it high.
            if (((getMmioReg(0x56000070) >> 16) & 3) == 0) value = tvAdapter ? value & ~0x100u : value | 0x100u;
            return value;
        }
        case 0x560000A4: return getMmioReg(0x560000A4); // EINTMASK
        case 0x560000A8: return getMmioReg(0x560000A8); // EINTPEND
        case 0x560000B0: return 0x32410002; // GSTATUS1: S3C2410A Chip ID
        case 0x560000B4: return 0x00000001; // GSTATUS2: Power-on reset flag

        default:
            return getMmioReg(addr);
    }
}

void Bus::writeMmio(u32 addr, u32 val) {
    if (mmioProfiling) ++mmioAccesses[addr].writes;
    if (usbHostEnabled && addr >= ADDR_USBHOST_BASE && addr < ADDR_USBHOST_BASE + 0x100) {
        usbHost.write(addr - ADDR_USBHOST_BASE, val);
        if (usbHost.irq()) requestIrq(26);
        return;
    }
    if (i2cLogging && addr >= ADDR_IIC_BASE && addr <= ADDR_IIC_BASE + 0x0c)
        std::cout << "[I2C WRITE] register=0x" << std::hex << addr << " value=0x" << val
                  << " control=0x" << getMmioReg(ADDR_IIC_BASE) << " status=0x" << getMmioReg(ADDR_IIC_BASE + 4)
                  << " data=0x" << getMmioReg(ADDR_IIC_BASE + 12) << std::dec << '\n';
    switch (addr) {
        // S3C2410 Interrupt Controller (W1C registers)
        case 0x4A000000: // SRCPND: Write 1 to clear
            if (mmioProfiling) for (u32 bit = 0; bit < 32; ++bit)
                if (val & regSrcpnd & (1u << bit)) ++irqDiagnostics.sourceClears[bit];
            regSrcpnd &= ~val;
            mmioReg(0x4A000000) = regSrcpnd;
            updateExtInterrupts();
            if (uart0TxLevelActive && !(regSrcpnd & (1u << 28))) updateUart0TxInterrupt();
            return;
        case 0x4A000008: // INTMSK
            regIntmsk = val;
            mmioReg(0x4A000008) = val;
            updateUart0TxInterrupt();
            selectPendingIrq();
            return;
        case 0x4A000010: { // INTPND: Write 1 to clear
            if (mmioProfiling) for (u32 bit = 0; bit < 32; ++bit)
                if (val & regIntpnd & (1u << bit)) ++irqDiagnostics.selectedClears[bit];
            regIntpnd &= ~val;
            selectPendingIrq();
            mmioReg(0x4A000010) = regIntpnd;
            return;
        }
        case 0x4A000018: // SUBSRCPND: Write 1 to clear
            mmioReg(0x4A000018) &= ~val;
            updateUart0TxInterrupt();
            return;
        case 0x4A00001C: // INTSUBMSK
            mmioReg(0x4A00001C) = val;
            updateUart0TxInterrupt();
            return;
        case 0x50000004: { // UCON0: transmit mode and interrupt trigger
            const bool wasIrqMode = ((getMmioReg(0x50000004) >> 2) & 3u) == 1u;
            mmioReg(0x50000004) = val;
            updateUart0TxInterrupt(!wasIrqMode);
            return;
        }

        // PWM Timers
        case 0x51000000: // TCFG0: timer 2..4 prescaler.
        case 0x51000004: // TCFG1: timer 4 input divider.
            mmioReg(addr) = val;
            timer4.configure(getMmioReg(0x51000000), getMmioReg(0x51000004));
            return;
        case 0x5100003C: // TCNTB4: applied on manual update or reload.
            mmioReg(0x5100003C) = val;
            timer4.setBuffer(val);
            return;
        case 0x51000008: // TCON
            timer4.control(val);
            regTcon = val;
            mmioReg(0x51000008) = val;
            return;

        // I2C Controller (0x54000000)
        case 0x54000000: // IICCON
            if ((getMmioReg(0x54000000) & 0x10) && !(val & 0x10) && (getMmioReg(0x54000004) & 0x20)) {
                i2cPending = true;
                i2cTimer = i2cByteTicks(val);
            }
            mmioReg(0x54000000) = val;
            return;
        case 0x54000004: // IICSTAT
            mmioReg(0x54000004) = (val & ~1u) | (getMmioReg(0x54000004) & 1u);
            if ((val & 0x30) == 0x30) { // START or repeated START.
                i2cAddressPhase = true;
                i2cPending = true;
                i2cTimer = i2cByteTicks(getMmioReg(0x54000000));
            } else {
                eeprom.stop();
                i2cPending = false;
                i2cTimer = 0;
            }
            return;
        case 0x54000008: // IICADD
            mmioReg(0x54000008) = val;
            return;
        case 0x5400000C: // IICDS
            mmioReg(0x5400000C) = val;
            return;

        case 0x4C000000: // LOCKTIME
        case 0x4C000008: // UPLLCON
        case 0x4C00000C: // CLKCON
            mmioReg(addr) = val;
            return;
        case 0x4C000004: // MPLLCON
            flushAudioClockBoundary();
            clocks.setMpll(val); mmioReg(0x4C000004) = val; updateClockedDevices(); return;
        case 0x4C000010: // CLKSLOW
            flushAudioClockBoundary();
            clocks.setSlow(val); mmioReg(0x4C000010) = val; updateClockedDevices(); return;
        case 0x4C000014: // CLKDIVN
            flushAudioClockBoundary();
            clocks.setDivider(val); mmioReg(0x4C000014) = val; updateClockedDevices(); return;

        // IIS Audio Controller (0x55000000)
        case 0x55000000: // IISCON
        case 0x55000004: // IISMOD
        case 0x55000008: // IISPSR
        case 0x5500000C: // IISFCON
        case 0x55000010: // IISFIFO
            if (addr != 0x55000010 && addr != 0x5500000C) flushAudioClockBoundary();
            if (addr == 0x55000000) iisConWritten = true;
            else if (addr == 0x55000004) iisModWritten = true;
            else if (addr == 0x55000008) iisPsrWritten = true;
            mmioReg(addr) = val;
            if (addr != 0x55000010 && addr != 0x5500000C) updateClockedDevices();
            return;

        // S3C2410 DMA Channel 2 (IIS Audio)
        case 0x4B0000A0: { // DMASKTRIG2
            mmioReg(0x4B0000A0) = val;
            if (val & (1 << 2)) { // STOP
                if (dma2Active) streamDma2Audio(false);
                dma2GuardSize = 0;
                if (audioCallback && dma2PcmPending.size() >= 2) {
                    audioCallback(dma2PcmPending.data(), dma2PcmPending.size() & ~size_t(1));
                }
                dma2Active = false;
                dma2ReloadPending = false;
                dma2Timer = 0;
                dma2PcmPending.clear();
                mmioReg(0x4B000094) = 0;
            } else if (val & (1 << 1)) { // ON
                if (dma2Active || dma2ReloadPending) { ++dma2RedundantEnables; return; }
                startDma2Transfer();
            } else if (dma2ReloadPending) {
                dma2ReloadPending = false;
                dma2Timer = 0;
            }
            return;
        }
        case 0x4B000090: // DCON2: Linux writes it last when queueing a buffer.
            mmioReg(addr) = val;
            latchPendingDma2();
            return;

        // ADC Controller (0x58000000)
        case 0x58000000: { // ADCCON
            mmioReg(0x58000000) = val;
            if (val & 1) { // ENABLE_START
                adcPending = true;
                adcTimer = 20; // Complete conversion in 20 cycles
            }
            return;
        }

        // NAND Flash Controller
        case 0x4E000000:
            nfconf = val;
            break;
        case 0x4E000004:
            writeNandCmd(val & 0xFF);
            break;
        case 0x4E000008:
            writeNandAddr(val & 0xFF);
            break;
        case 0x4E00000C:
            break;

        // UART0 transmit holding register; URXH at +0x24 is receive-only.
        case 0x50000020: {
            char ch = static_cast<char>(val & 0xFF);
            std::cout << ch << std::flush;
            updateUart0TxInterrupt(true);
            break;
        }
        case 0x50000024: return;

        // S3C2410 GPIO & External Interrupt Registers
        case 0x560000A4: // EINTMASK
            mmioReg(0x560000A4) = val;
            updateExtInterrupts();
            return;
        case 0x560000A8: // EINTPEND (W1C: Write 1 to clear)
            mmioReg(0x560000A8) &= ~val;
            updateExtInterrupts();
            return;

        default:
            mmioReg(addr) = val;
            if (addr >= 0x4d000000 && addr <= 0x4d00001c) refreshHostFrameCapture();
            break;
    }
}

void Bus::updateExtInterrupts() {
    const u32 active = getMmioReg(0x560000A8) & ~getMmioReg(0x560000A4);
    if (active & 0x000000F0u) requestIrq(4);
    if (active & 0x00FFFF00u) requestIrq(5);
}

void Bus::updateUart0TxInterrupt(bool emptyTransition) {
    // The existing UART sink consumes each byte immediately. Its transmit FIFO
    // remains empty, so IRQ mode must expose that condition to the guest driver.
    const u32 control = getMmioReg(0x50000004);
    const bool irqMode = ((control >> 2) & 3u) == 1u;
    const bool levelMode = (control & (1u << 9)) != 0;
    const u32 txBit = 1u << 1; // SUBSRCPND TXD0 -> main INT_UART0 (28)
    const bool subUnmasked = (getMmioReg(0x4A00001C) & txBit) == 0;
    uart0TxLevelActive = irqMode && levelMode && subUnmasked;
    if (irqMode && (levelMode || emptyTransition))
        mmioReg(0x4A000018) |= txBit;
    if (subUnmasked && (getMmioReg(0x4A000018) & txBit))
        requestIrq(28);
}

void Bus::requestIrq(u32 bit) {
    if (mmioProfiling) {
        ++irqDiagnostics.requests[bit];
        if (regSrcpnd & (1u << bit)) ++irqDiagnostics.alreadyPending[bit];
    }
    regSrcpnd |= (1 << bit);
    mmioReg(0x4A000000) = regSrcpnd;
    selectPendingIrq();
}

void Bus::selectPendingIrq() {
    if (regIntpnd) return; // Keep the selected source until acknowledgement.
    const u32 pending = regSrcpnd & ~regIntmsk;
    u32 selected = 0;
    if (pending) {
        while (!(pending & (1u << selected))) ++selected;
        regIntpnd = 1u << selected;
    }
    mmioReg(0x4A000010) = regIntpnd;
    mmioReg(0x4A000014) = selected;
}

void Bus::scheduleDma2Audio() {
    // Consumed samples are copied once per host callback batch (256 samples).
    // A RAM write into the uncopied source copies them first (protectDma2Audio),
    // so the producer can still reuse a consumed sample immediately.
    const u32 next = std::min(dma2Count, dma2EmittedBytes + std::max(512u, dma2ItemSize));
    dma2NextAudioTimer = dma2Period - std::min<uint64_t>(dma2Period,
        (uint64_t(next) * dma2Period + dma2Count - 1) / std::max(dma2Count, 1u));
    const bool streamed = dma2Active && audioCallback && dma2Dst == 0x55000010 && dma2EmittedBytes < dma2Count &&
        dma2Src >= ADDR_SDRAM_BASE && uint64_t(dma2Src - ADDR_SDRAM_BASE) + dma2Count <= ADDR_SDRAM_SIZE;
    dma2GuardBase = dma2SrcFixed ? dma2Src : dma2Src + dma2EmittedBytes;
    dma2GuardSize = !streamed ? 0 : (dma2SrcFixed ? dma2ItemSize : dma2Count - dma2EmittedBytes);
}

void Bus::protectDma2Audio() {
    // Copy what the DMA has consumed by now; later source bytes stay live.
    if (dma2Active && dma2Period) streamDma2Audio(false);
}

void Bus::streamDma2Audio(bool complete) {
    const u32 consumed = complete ? dma2Count : u32(uint64_t(dma2Count) * (dma2Period - dma2Timer) / dma2Period);
    const u32 quantum = std::max(2u, dma2ItemSize);
    const u32 end = consumed / quantum * quantum;
    if (end > dma2EmittedBytes && audioCallback && dma2Dst == 0x55000010 &&
        dma2Src >= ADDR_SDRAM_BASE && uint64_t(dma2Src - ADDR_SDRAM_BASE) + dma2Count <= ADDR_SDRAM_SIZE) {
        if (!dma2SrcFixed) {
            const auto* pcm = reinterpret_cast<const int16_t*>(sdram.data() + dma2Src - ADDR_SDRAM_BASE + dma2EmittedBytes);
            dma2PcmPending.insert(dma2PcmPending.end(), pcm, pcm + (end - dma2EmittedBytes) / 2);
        } else {
            std::vector<int16_t> pcm((end - dma2EmittedBytes) / 2);
            const auto* source = sdram.data() + dma2Src - ADDR_SDRAM_BASE;
            for (size_t i = 0; i < pcm.size(); ++i) {
                const size_t offset = ((dma2EmittedBytes + i * 2) % dma2ItemSize);
                pcm[i] = int16_t(source[offset] | (uint16_t(source[(offset + 1) % dma2ItemSize]) << 8));
            }
            dma2PcmPending.insert(dma2PcmPending.end(), pcm.begin(), pcm.end());
        }
    }
    dma2EmittedBytes = end;
    const size_t ready = complete ? (dma2PcmPending.size() & ~size_t(1))
                                  : (dma2PcmPending.size() / 256 * 256);
    if (audioCallback && ready) {
        audioCallback(dma2PcmPending.data(), ready);
        dma2PcmPending.erase(dma2PcmPending.begin(), dma2PcmPending.begin() + ready);
    }
    if (complete) dma2PcmPending.clear();
    scheduleDma2Audio();
}

void Bus::setButtonMask(u32 newMask) {
    const u32 oldF = readMmio(0x56000054, false);
    const u32 oldG = readMmio(0x56000064, false);
    buttonMask = newMask & 0x7fff;
    const u32 changedF = oldF ^ readMmio(0x56000054, false);
    const u32 changedG = oldG ^ readMmio(0x56000064, false);
    if (!changedF && !changedG) return;

    // Interrupts follow physical pin transitions, including shared host aliases.
    for (u32 bit = 0; bit < 4; ++bit)
        if (changedF & (1u << bit)) requestIrq(bit);
    mmioReg(0x560000A8) |= (changedF & 0xf0u) | ((changedG & 0xffffu) << 8);
    updateExtInterrupts();
}

void Bus::startDma2Transfer() {
    dma2Active = true;
    dma2Src = getMmioReg(0x4B000080);
    const u32 dcon = getMmioReg(0x4B000090);
    const u32 items = dcon & 0x000FFFFF;
    const u32 width = (dcon >> 20) & 3;
    dma2ItemSize = width == 1 ? 2 : (width == 2 ? 4 : 1);
    dma2Count = items * dma2ItemSize;
    dma2Dst = getMmioReg(0x4B000088);
    dma2SrcFixed = (getMmioReg(0x4B000084) & 1) != 0;
    dma2DstFixed = (getMmioReg(0x4B00008C) & 1) != 0;
    mmioReg(0x4B000098) = dma2Src;
    mmioReg(0x4B00009C) = dma2Dst;
    mmioReg(0x4B000094) = items;
    const u32 bytesPerSecond = getAudioSampleRate() * 4; // 16-bit stereo PCM
    dma2Timer = dma2Count && bytesPerSecond
        ? std::max<uint64_t>(1, uint64_t(dma2Count) * EmulatedTime::ticksPerSecond / bytesPerSecond)
        : 150000;
    dma2Period = dma2Timer;
    dma2EmittedBytes = 0;
    dma2PcmPending.clear();
    scheduleDma2Audio();
}

size_t Bus::dma2FirstItemTicks(size_t period) const {
    const u32 items = dma2Count / dma2ItemSize;
    return items ? (uint64_t(period) + items - 1) / items : 0;
}

void Bus::latchDma2Reload(size_t elapsed) {
    // Time since the previous transfer completed counts as already transferred,
    // so a late latch keeps the output gapless and at the same rate.
    dma2ReloadPending = false;
    startDma2Transfer();
    if (elapsed >= dma2Timer) {
        tickDma2();
    } else {
        dma2Timer -= elapsed;
        if (audioCallback && dma2Timer <= dma2NextAudioTimer) streamDma2Audio(false);
    }
}

void Bus::latchPendingDma2() {
    if (dma2ReloadPending) latchDma2Reload(dma2ReloadWindow - dma2Timer);
}

void Bus::tickDma2() {
    streamDma2Audio(true);
    dma2Active = false;
    dma2Timer = 0;
    mmioReg(0x4B000094) = 0; // DSTAT2: CurTC = 0
    mmioReg(0x4B000098) = dma2Src + (dma2SrcFixed ? 0 : dma2Count);
    mmioReg(0x4B00009C) = dma2Dst + (dma2DstFixed ? 0 : dma2Count);

    const u32 dcon = getMmioReg(0x4B000090);
    if (!(dcon & (1u << 22)) &&
        (getMmioReg(0x4B0000A0) & (1u << 1))) {
        // Hardware-triggered IIS DMA latches on the next FIFO request, one item
        // later; the zero count stays visible until then. Linux queues a single
        // buffer from this IRQ, which a 200 MHz CPU finishes within that item but
        // a reduced emulated CPU ratio does not. The latch therefore waits for
        // the driver to write DCON or poll DSTAT (latchPendingDma2), or at most
        // 32 items, and counts the waiting time as transferred.
        if (dma2Dst == 0x55000010 && dma2Count && (dcon & (1u << 23))) {
            dma2ReloadPending = true;
            dma2ReloadWindow = 32 * dma2FirstItemTicks(dma2Period);
            dma2Timer = dma2ReloadWindow;
        } else {
            startDma2Transfer();
        }
    } else {
        mmioReg(0x4B0000A0) &= ~(1u << 1);
    }

    // Assert INT_DMA2 (bit 19 of SRCPND)
    requestIrq(19);
}

void Bus::tickAdcI2c(size_t cycles) {
    // S3C2410 ADC Conversion Handling
    if (adcPending) {
        if (cycles >= adcTimer) {
            adcPending = false;
            adcTimer = 0;
            mmioReg(0x58000000) &= ~1;            // Clear ENABLE_START
            mmioReg(0x58000000) |= (1 << 15);      // Set ECFLG (conversion complete)
            mmioReg(0x5800000C) = 750;            // ADCDAT0 = 750
            mmioReg(0x58000010) = 750;            // ADCDAT1 = 750

            // Trigger INT_ADC (SUBSRCPND bit 10)
            mmioReg(0x4A000018) |= (1 << 10);

            // Propagate to main interrupt controller if not masked in INTSUBMSK
            const u32 submsk = getMmioReg(0x4A00001C);

            if ((submsk & (1 << 10)) == 0) {
                requestIrq(31);
            }
        } else {
            adcTimer -= cycles;
        }
    }

    // S3C2410 I2C Transfer Handling
    if (i2cPending) {
        if (cycles >= i2cTimer) {
            i2cPending = false;
            i2cTimer = 0;
            completeI2cByte();
        } else {
            i2cTimer -= cycles;
        }
    }
}

// Eight data bits and the acknowledge bit at the bus clock programmed in IICCON.
size_t Bus::i2cByteTicks(u32 iiccon) const {
    const uint64_t divider = ((iiccon & 0x40) ? 512u : 16u) * ((iiccon & 0x0f) + 1u);
    return static_cast<size_t>(9 * divider * 20000000ull / getPeripheralClock());
}

void Bus::completeI2cByte() {
    bool ack = false;
    if (i2cAddressPhase) {
        ack = eeprom.start(static_cast<u8>(getMmioReg(ADDR_IIC_BASE + 12)));
        i2cAddressPhase = false;
    } else if ((getMmioReg(ADDR_IIC_BASE + 4) & 0xc0) == 0x80) {
        mmioReg(ADDR_IIC_BASE + 12) = eeprom.read();
        ack = (getMmioReg(ADDR_IIC_BASE) & 0x80) != 0;
    } else {
        ack = eeprom.write(static_cast<u8>(getMmioReg(ADDR_IIC_BASE + 12)));
    }
    mmioReg(ADDR_IIC_BASE + 4) = (getMmioReg(ADDR_IIC_BASE + 4) & ~1u) | (ack ? 0u : 1u);
    mmioReg(ADDR_IIC_BASE) |= 0x10;
    if (getMmioReg(ADDR_IIC_BASE) & 0x20) requestIrq(27);
    if (i2cLogging)
        std::cout << "[I2C COMPLETE] ack=" << ack << " data=0x" << std::hex
                  << getMmioReg(ADDR_IIC_BASE + 12) << std::dec << '\n';
}

void Bus::flushTlb() const {
    ++mappingGeneration;
    instructionPage = UINT32_MAX;
    mmu.flushTlb();
}

u32 Bus::getAudioSampleRate() const {
    if (!iisPsrWritten) return 22050;
    u32 psr = getMmioReg(0x55000008); // S3C2410 IISPSR
    u32 psrA = (psr >> 5) & 0x1F;
    u32 mod = iisModWritten ? getMmioReg(0x55000004) : 0x99; // S3C2410 IISMOD
    u32 fsMul = (mod & (1 << 2)) ? 384 : 256;
    // Unconfigured diagnostic fixtures retain their default prescaler behavior.
    const bool prescaler = !iisConWritten || (getMmioReg(0x55000000) & 2);
    u32 div = (prescaler ? psrA + 1 : 1) * fsMul;
    if (div == 0) return 22050;
    u32 rawRate = getPeripheralClock() / div;
    return (rawRate > 0) ? rawRate : 22050;
}

void Bus::updateClockedDevices() {
    timer4.setClock(getPeripheralClock());
    const u32 con = getMmioReg(0x55000000), mod = getMmioReg(0x55000004);
    dma2Paused = (iisConWritten && ((con & 0x21) != 0x21 || (con & 8))) ||
                 (iisModWritten && !(mod & 0x80));
    if ((!dma2Active && !dma2ReloadPending) || !dma2Period) return;
    const uint64_t bytesPerSecond = uint64_t(getAudioSampleRate()) * 4;
    const size_t period = std::max<uint64_t>(1, uint64_t(dma2Count) * EmulatedTime::ticksPerSecond / bytesPerSecond);
    if (period == dma2Period) return;
    if (dma2ReloadPending) {
        const size_t previous = dma2FirstItemTicks(dma2Period);
        const size_t next = dma2FirstItemTicks(period);
        dma2Timer = (uint64_t(dma2Timer) * next + previous - 1) / previous;
        dma2ReloadWindow = (uint64_t(dma2ReloadWindow) * next + previous - 1) / previous;
        dma2Period = period;
        return;
    }
    // Preserve transfer progress when the source clock changes. Long double
    // avoids overflow for long transfers at a slow peripheral clock.
    dma2Timer = std::max<size_t>(1, size_t((static_cast<long double>(dma2Timer) / dma2Period) * period + 0.5L));
    dma2Period = period;
    scheduleDma2Audio();
}

void Bus::flushAudioClockBoundary() {
    if (dma2Active) streamDma2Audio(false); // Copy samples consumed at the old rate.
    const size_t ready = dma2PcmPending.size() & ~size_t(1);
    if (audioCallback && ready) {
        audioCallback(dma2PcmPending.data(), ready);
        dma2PcmPending.erase(dma2PcmPending.begin(), dma2PcmPending.begin() + ready);
    }
}

bool Bus::isLcd16Bpp() const {
    const u32 lcdcon1 = getMmioReg(0x4D000000); // S3C2410 LCDCON1
    if (lcdcon1 != 0) {
        u32 bppMode = (lcdcon1 >> 1) & 0x0F;
        if (bppMode == 12) return true; // TFT 16bpp (0b1100 = 64K color mode)
        if (bppMode == 4 || bppMode == 8) return false; // STN 12bpp / TFT 12bpp (0b0100)
    }
    const u32 s1 = getMmioReg(0x4D000014); // LCDSADDR1
    const u32 s2 = getMmioReg(0x4D000018); // LCDSADDR2
    if (s1 != 0 && s2 != 0) {
        u32 size = ((s2 & 0x1FFFFFFF) << 1) - ((s1 & 0x1FFFFFFF) << 1);
        if (size >= 76800) return true;
        if (size <= 57600) return false;
    }
    return isMmuEnabled(); // In Linux, default to 16bpp framebuffer unless programmed
}

size_t Bus::getFramebufferStride() const {
    const u32 s3 = getMmioReg(0x4D00001C);
    const size_t minimum = isLcd16Bpp() ? 480 : 360;
    if (s3 == 0) return minimum;
    const size_t stride = ((s3 & 0x7ff) + ((s3 >> 11) & 0x7ff)) * 2;
    return stride >= minimum ? stride : minimum;
}

void Bus::refreshHostFrameCapture() {
    const u32 address = (getMmio(0x4d000014) & 0x1fffffff) << 1;
    const size_t stride = getFramebufferStride();
    const size_t bytes = stride * getFramebufferHeight();
    const bool packedRows = stride == (isLcd16Bpp() ? 480u : 360u);
    // Observed video scanout mode. Partial-update game surfaces retain native presentation.
    const bool enabled = hostFrameEnabled && (getMmio(0x4d000000) & 1) &&
        (getFramebufferHeight() == 240 || (hostNativeVideo && getFramebufferHeight() == 160)) && packedRows && address >= ADDR_SDRAM_BASE &&
        uint64_t(address - ADDR_SDRAM_BASE) + bytes <= ADDR_SDRAM_SIZE;
    hostFrameBase = enabled ? address : 0;
    hostFrameSize = enabled ? static_cast<u32>(bytes) : 0;
    hostFrameCapture.configure(hostFrameBase, hostFrameSize);
}

unsigned Bus::getFramebufferHeight() const {
    const u32 lcdcon2 = getMmioReg(0x4D000004); // LCDCON2 LINEVAL
    if (lcdcon2 == 0) return 160;
    return ((lcdcon2 >> 14) & 0x3ff) + 1;
}

u32 Bus::getFramebufferSize() const {
    return static_cast<u32>(getFramebufferStride() * getFramebufferHeight());
}

} // namespace oceanblast
