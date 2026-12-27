#pragma once
#include <filesystem>
#include <string>

namespace oceanblast {
// Program paths are UTF-8 strings. A plain std::filesystem::path(std::string) would read
// them in the system code page on Windows and miss files with other characters.
inline std::filesystem::path utf8Path(const std::string& text) {
#ifdef __cpp_lib_char8_t
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
#else
    return std::filesystem::u8path(text);
#endif
}
} // namespace oceanblast
