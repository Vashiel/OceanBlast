#pragma once
#include <cstddef>
#include <cstdint>
namespace oceanblast {
struct CartridgeSettings { const char* name; size_t cpuStepsPerTick; };
// flatCrc: CRC32 of the same dump without the 16 spare bytes per page.
// languageByte: the cartridge reads its language from EEPROM byte 0. Games keep save data there.
struct CartridgeIdentity { size_t size; uint32_t crc; const char* name; size_t ratio; bool video; uint32_t flatCrc; bool languageByte; };
inline const CartridgeIdentity* identifyCartridge(size_t size, uint32_t crc) {
    // Ratios are historical legacy compatibility settings, not independently
    // measured CPU frequencies or calibrated requirements of these cartridges.
    static constexpr CartridgeIdentity known[] = {
        {17301504, 0x9bce041au, "Crazy Jack", 2, false, 0x01206456u, false},
        {69206016, 0x40a18574u, "Cuccioli Cerca Amici", 3, false, 0xfea53396u, false},
        {17301504, 0xc57e4b7cu, "DigiQUAD", 2, false, 0x3722b001u, false},
        {34603008, 0xb0b98ad1u, "Gormiti: 2 episodi (Video)", 3, true, 0x2a09894au, true},
        {69206016, 0x8bf52908u, "Gormiti: Dalle Origini all'Eclissi (Video)", 3, true, 0x2296cb1au, true},
        // Lotta Oscura: ratio 6 halts the post-intro music 1 s early (its title
        // preparation finishes first); ratio 3 decodes the intro video 17 s late.
        {34603008, 0xddeec7eau, "Gormiti: Agguato nella Valle", 5, false, 0x8a5bc110u, false},
        {34603008, 0xd11135f5u, "Gormiti: Lotta Oscura", 5, false, 0x270fa94au, false},
        {17301504, 0xf890f74cu, "Gormiti: Masters of the Gorm Island", 5, false, 0x106741e0u, false},
        {17301504, 0xd1d6118fu, "Pitfall", 3, false, 0xc9476293u, false},
        {17301504, 0xe3e1953eu, "Rayman 3", 4, false, 0x229b69d2u, false},
        {69206016, 0xc24cb643u, "Sonic X: Volume 1 (Video)", 3, true, 0x7fffca47u, true},
        {17301504, 0x142577eeu, "Spider-Man: Mysterio's Menace", 3, false, 0x8c04cbe8u, false},
        {34603008, 0x69ab74c0u, "SpongeBob + 5 Atari Games", 3, false, 0x9f308128u, true},
        {69206016, 0x56deccb3u, "SpongeBob SquarePants: Volume 1 (Video)", 3, true, 0xed63fe71u, true},
        {17301504, 0x93209877u, "Superstar Chefs", 3, false, 0xb9ae97b9u, false},
        {69206016, 0x2f88baafu, "Totally Spies!: Volume 1 (IT Video)", 3, true, 0xbefdd383u, true},
        {69206016, 0x93e46afbu, "Totally Spies!: Volume 1 (Video)", 3, true, 0xb085f691u, true},
        {17301504, 0xeba2a2c3u, "Wade Hixton's Counter Punch", 5, false, 0xfe088cecu, false},
        {17301504, 0xb048a789u, "MP3 player 256MB", 3, false, 0x4fd8ad91u, true},
        {34603008, 0x6b5ca82eu, "Winx Club + 5 Atari Games (IT ES)", 3, false, 0x727f9f05u, true},
        {34603008, 0xeb1d8fdau, "Winx Club + 5 Atari Games", 3, false, 0x85672184u, true},
        {34603008, 0x653adfebu, "Winx Club + 5 Atari Games", 3, false, 0x2750dc73u, true},
        {69206016, 0xa870766eu, "Winx Club: Volume 1 (IT ES Video)", 3, true, 0xb401b79cu, true},
        {69206016, 0xee696172u, "Winx Club: Volume 1 (Video)", 3, true, 0xe60339f8u, true},
        {69206016, 0x2494e958u, "Yu-Gi-Oh!: Volume 1 (Video)", 3, true, 0x63359ad6u, true},
    };
    for (const auto& cartridge : known)
        if ((cartridge.size == size && cartridge.crc == crc) ||
            (cartridge.size / 528 * 512 == size && cartridge.flatCrc == crc)) return &cartridge;
    return nullptr;
}
inline CartridgeSettings resolveCartridgeSettings(size_t size, uint32_t crc,
        bool automatic, bool explicitRatio, size_t ratio, bool registerTiming) {
    if (registerTiming) return {"Register clocks (experimental)", ratio};
    if (explicitRatio) return {"Manual CPU ratio", ratio};
    if (!automatic) return {"Standard", 1};
    if (const auto* cartridge = identifyCartridge(size, crc)) return {cartridge->name, cartridge->ratio};
    return {"Default (unrecognized cartridge)", 3};
}
}
