#pragma once
#include <array>
#include <cstdint>

namespace oceanblast {
// 24C08-style EEPROM: four 256-byte banks (1 KB) and 16-byte page writes.
// Erased contents belong to the emulated cartridge, never to the console board.
class I2cEeprom {
public:
    static constexpr size_t kSize = 1024;
    static constexpr size_t kLegacySize = 2048;

    I2cEeprom() { bytes.fill(0xff); }
    const std::array<uint8_t, kSize>& contents() const { return bytes; }
    void restore(const std::array<uint8_t, kSize>& image) { bytes = image; resetBus(); }
    void setByte(size_t offset, uint8_t value) { if (offset < bytes.size()) bytes[offset] = value; }
    uint8_t getByte(size_t offset) const { return offset < bytes.size() ? bytes[offset] : 0xff; }
    bool start(uint8_t addressByte) {
        dirty = 0; // A repeated START does not commit an unfinished page write.
        selected = (addressByte >> 1) >= 0x50 && (addressByte >> 1) <= 0x53;
        reading = (addressByte & 1) != 0;
        expectWordAddress = !reading;
        if (selected) pointer = ((addressByte >> 1) & 3) * 256 + (pointer & 255);
        return selected;
    }
    bool write(uint8_t value) {
        if (!selected || reading) return false;
        if (expectWordAddress) {
            pointer = (pointer & 0x300) | value;
            pageBase = pointer & ~15u;
            expectWordAddress = false;
        } else {
            staged[pointer & 15] = value;
            dirty |= uint16_t(1u << (pointer & 15));
            pointer = pageBase | ((pointer + 1) & 15);
        }
        return true;
    }
    uint8_t read() {
        if (!selected || !reading) return 0xff;
        const auto value = bytes[pointer & 0x3ff]; // A loaded state can hold any pointer.
        pointer = (pointer + 1) & 0x3ff;
        return value;
    }
    void stop() {
        for (unsigned i = 0; i < 16; ++i)
            if (dirty & (1u << i)) bytes[(pageBase + i) & 0x3ff] = staged[i];
        dirty = 0;
        selected = false;
    }
    void resetBus() { selected = false; dirty = 0; pointer = 0; }
private:
    std::array<uint8_t, kSize> bytes;
    std::array<uint8_t, 16> staged{};
    unsigned pointer = 0, pageBase = 0;
    uint16_t dirty = 0;
    bool selected = false, reading = false, expectWordAddress = true;
};
}
