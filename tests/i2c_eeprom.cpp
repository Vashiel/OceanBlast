#include "core/cartridge_nvram.h"
#include "memory/bus.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace oceanblast;

int main() {
    int failures = 0;
    auto check = [&](const char* name, bool ok) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        failures += !ok;
    };
    I2cEeprom chip;
    check("EEPROM rejects unrelated codec address", !chip.start(0x20));
    check("EEPROM rejects 24C16-only upper bank 0x57", !chip.start(0xae));
    check("EEPROM rejects 24C16-only bank 0x54", !chip.start(0xa8));
    check("EEPROM acknowledges final 24C08 bank address", chip.start(0xa6));
    chip.write(0xfe); chip.write(0x12); chip.write(0x34); chip.write(0x56); chip.stop();
    chip.start(0xa6); chip.write(0xfe); chip.start(0xa7);
    check("EEPROM random read preserves upper bank and word address", chip.read() == 0x12);
    check("EEPROM sequential read advances address", chip.read() == 0x34);
    check("EEPROM sequential read wraps entire 1 KB chip", chip.read() == 0xff);
    chip.stop(); chip.start(0xa6); chip.write(0xf0); chip.start(0xa7);
    check("EEPROM page write wraps within sixteen-byte page", chip.read() == 0x56);
    chip.stop(); chip.resetBus(); chip.start(0xa6); chip.write(0xfe); chip.start(0xa7);
    check("EEPROM bus reset preserves stored bytes", chip.read() == 0x12);
    chip.stop(); chip.start(0xa0); chip.write(0); chip.start(0xa1);
    check("EEPROM erased locations read FF", chip.read() == 0xff);

    const auto saved = chip.contents();
    I2cEeprom restored; restored.restore(saved);
    restored.start(0xa6); restored.write(0xfe); restored.start(0xa7);
    check("EEPROM image restore preserves committed bytes", restored.read() == 0x12);
    restored.stop(); restored.start(0xa0); restored.write(0); restored.write(0x42);
    restored.start(0xa0); restored.write(0); restored.start(0xa1);
    check("EEPROM repeated START discards unfinished page write", restored.read() == 0xff);

    Bus bus; bus.reset();
    constexpr u32 con = 0x54000000, stat = con + 4, ds = con + 12;
    // PCLK 12 MHz after reset; IICCON 0xe8 selects PCLK / 512 / 9, nine clocks per byte.
    constexpr size_t byteTicks = 9ull * 512 * 9 * 20000000 / 12000000;
    auto start = [&](u8 address, bool irq = true) {
        bus.write32(con, irq ? 0xe8 : 0xc8);
        bus.write32(stat, address & 1 ? 0x90 : 0xd0);
        bus.write8(ds, address);
        bus.write32(stat, address & 1 ? 0xb0 : 0xf0);
        bus.tick(byteTicks);
    };
    auto send = [&](u8 value) { bus.write8(ds, value); bus.write32(con, 0xe8); bus.tick(byteTicks); };
    auto stop = [&]() { bus.write32(stat, bus.read32(stat) & ~0x20u); bus.write32(con, 0xc8); };
    bus.write32(0x4a000008, ~(1u << 27));
    start(0x20);
    check("I2C unknown slave reports NACK and completion interrupt", (bus.read32(stat) & 1) && bus.hasPendingIrq());
    stop(); bus.write32(0x4a000000, 1u << 27); bus.write32(0x4a000010, 1u << 27);
    start(0xa0, false);
    check("I2C disabled interrupt still exposes pending byte completion", !bus.hasPendingIrq() && (bus.read32(con) & 0x10));
    stop(); start(0xa0);
    check("I2C EEPROM address phase acknowledges without receiving data", !(bus.read32(stat) & 1) && bus.read32(ds) == 0xa0);
    send(0x23); send(0x67); send(0x89); stop();
    start(0xa0); send(0x23); start(0xa1);
    check("I2C repeated START receives a separate address completion", bus.read32(ds) == 0xa1);
    bus.write32(con, 0xe8); bus.tick(byteTicks - 1);
    check("I2C next byte waits until completion time", !(bus.read32(con) & 0x10));
    bus.tick(1);
    check("I2C random read returns written data through IICDS", bus.read32(ds) == 0x67 && !(bus.read32(stat) & 1));
    bus.write32(con, 0x68); bus.tick(byteTicks);
    check("I2C final receive byte is available with master's NACK", bus.read32(ds) == 0x89 && (bus.read32(stat) & 1));
    bus.write32(con, 0xe8); stop(); bus.tick(2 * byteTicks);
    check("I2C STOP cancels the scheduled next byte", !(bus.read32(con) & 0x10));
    start(0x20); stop(); start(0xa0);
    check("I2C next ACK clears prior read-only NACK status", !(bus.read32(stat) & 1));

    {
        Bus erased; erased.reset();
        const auto valid = [&] { u8 sum = 0; for (size_t i = 0; i < 15; ++i) sum ^= erased.getEepromByte(i); return sum == erased.getEepromByte(15); };
        initializeCuccioliSave(erased);
        check("Erased Cuccioli chip starts with empty slots", erased.getEepromByte(1) == 'u' && valid());
        for (size_t i = 0; i < 16; ++i) erased.setEepromByte(i, i < 4 ? 0x7f : 0xff);
        initializeCuccioliSave(erased);
        check("Nameless unlocked Cuccioli slot is replaced", erased.getEepromByte(1) == 'u' && valid());
        erased.setEepromByte(0, 0xc1); erased.setEepromByte(1, 'A');
        initializeCuccioliSave(erased);
        check("Named Cuccioli slot is kept", erased.getEepromByte(0) == 0xc1 && erased.getEepromByte(1) == 'A');
    }
    {
        Bus atari; atari.reset();
        atari.setEepromByte(0, 9);                                        // language
        atari.setEepromByte(0x83, 0x12); atari.setEepromByte(0x84, 0xff); atari.setEepromByte(0x85, 0xff); // a used field
        atari.setEepromByte(0x86, 0x34);
        initializeAtariSave(atari);
        check("Erased Atari records start at zero, used bytes stay",
            atari.getEepromByte(0) == 9 && atari.getEepromByte(1) == 0 && atari.getEepromByte(0x82) == 0 &&
            atari.getEepromByte(0x83) == 0x12 && atari.getEepromByte(0x84) == 0xff && atari.getEepromByte(0x85) == 0xff &&
            atari.getEepromByte(0x86) == 0x34 && atari.getEepromByte(1023) == 0);
    }

    const auto tmpDir = std::filesystem::temp_directory_path();
    const auto p1024 = tmpDir / "oceanblast-test-1024.nvram";
    const auto p2048 = tmpDir / "oceanblast-test-2048.nvram";
    const auto p512  = tmpDir / "oceanblast-test-512.nvram";
    bus.setEepromByte(7, 0x5a);
    check("Bus::saveEeprom writes exact 1024-byte 24C08 image",
          bus.saveEeprom(p1024.string()) && std::filesystem::file_size(p1024) == 1024);
    {
        std::array<u8, 2048> legacy{}; legacy.fill(0xff); legacy[12] = 0x3c;
        std::ofstream f(p2048, std::ios::binary);
        f.write(reinterpret_cast<const char*>(legacy.data()), legacy.size());
    }
    {
        std::array<u8, 512> bad{}; bad.fill(0);
        std::ofstream f(p512, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bad.data()), bad.size());
    }
    Bus bus2; bus2.reset();
    check("Bus::loadEeprom accepts 1024-byte image", bus2.loadEeprom(p1024.string()) && bus2.getEepromByte(7) == 0x5a);
    check("Bus::loadEeprom accepts legacy 2048-byte image", bus2.loadEeprom(p2048.string()) && bus2.getEepromByte(12) == 0x3c);
    check("Bus::loadEeprom rejects invalid 512-byte image", !bus2.loadEeprom(p512.string()));
    std::filesystem::remove(p1024);
    std::filesystem::remove(p2048);
    std::filesystem::remove(p512);
    return failures ? 1 : 0;
}
