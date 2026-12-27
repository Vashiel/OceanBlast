#include "memory/bus.h"
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    // Synthetic damaged-page pattern: no cartridge or proprietary code is used.
    std::vector<oceanblast::u8> source(34603008, 0xff);
    source[60308 * 528] = 0x6d; source[60308 * 528 + 1] = 0xe0;
    source[60310 * 528] = 0x7b; source[60310 * 528 + 1] = 0xde;
    const std::filesystem::path path = "build/test-cartridge-loading.bin";
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(source.data()), source.size());
        if (!file) return 1;
    }
    oceanblast::Bus bus;
    const bool identical = bus.loadCartridge(path.string()) && bus.getCartNand() == source;
    std::filesystem::remove(path);
    std::cout << (identical ? "PASS" : "FAIL") << " Cartridge loading preserves every input NAND byte\n";

    // READ ID for each raw image size (528-byte pages): 16, 32, 64 and 128 MiB.
    bool ids = true;
    const struct { size_t size; oceanblast::u8 maker, device; } chips[] = {
        {17301504, 0x98, 0x73}, {34603008, 0x98, 0x75}, {69206016, 0x98, 0x76}, {138412032, 0xec, 0x79}};
    for (const auto& chip : chips) {
        std::ofstream(path, std::ios::binary).close();
        std::filesystem::resize_file(path, chip.size);
        oceanblast::Bus reader;
        ids = reader.loadCartridge(path.string()) && ids;
        std::filesystem::remove(path);
        reader.write32Phys(0x4e000004, 0x90);
        reader.write32Phys(0x4e000008, 0);
        ids = reader.read8Phys(0x4e00000c) == chip.maker && ids;
        ids = reader.read8Phys(0x4e00000c) == chip.device && ids;
    }
    std::cout << (ids ? "PASS" : "FAIL") << " READ ID matches the image size\n";
    return identical && ids ? 0 : 1;
}
