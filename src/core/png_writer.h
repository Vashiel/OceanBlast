#pragma once
#include "../display/display_profile.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace oceanblast {
// RGB24 to PNG with stored (uncompressed) deflate blocks; an LCD picture takes 115 KB.
inline std::vector<uint8_t> encodePng(const uint8_t* rgb, uint32_t width, uint32_t height) {
    std::vector<uint8_t> png{0x89,'P','N','G','\r','\n',0x1a,'\n'};
    auto word = [](std::vector<uint8_t>& out, uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(value >> shift));
    };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& body) {
        word(png, uint32_t(body.size()));
        const size_t start = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), body.begin(), body.end());
        word(png, cartridgeCrc32(png.data() + start, png.size() - start));
    };
    std::vector<uint8_t> header;
    word(header, width); word(header, height);
    header.insert(header.end(), {8, 2, 0, 0, 0}); // 8 bits, RGB, no interlacing
    chunk("IHDR", header);
    std::vector<uint8_t> rows;
    for (uint32_t y = 0; y < height; ++y) {
        rows.push_back(0); // no row filter
        rows.insert(rows.end(), rgb + size_t(y) * width * 3, rgb + size_t(y + 1) * width * 3);
    }
    std::vector<uint8_t> body{0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (size_t offset = 0; offset < rows.size();) {
        const size_t count = std::min<size_t>(65535, rows.size() - offset);
        const bool last = offset + count == rows.size();
        body.insert(body.end(), {uint8_t(last), uint8_t(count), uint8_t(count >> 8), uint8_t(~count), uint8_t(~count >> 8)});
        for (size_t i = 0; i < count; ++i) { a = (a + rows[offset + i]) % 65521; b = (b + a) % 65521; }
        body.insert(body.end(), rows.begin() + offset, rows.begin() + offset + count);
        offset += count;
    }
    word(body, (b << 16) | a);
    chunk("IDAT", body);
    chunk("IEND", {});
    return png;
}
inline bool writePng(const std::filesystem::path& path, const std::vector<uint8_t>& rgb, uint32_t width, uint32_t height) {
    const auto png = encodePng(rgb.data(), width, height);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    file.close();
    return bool(file);
}
} // namespace oceanblast
