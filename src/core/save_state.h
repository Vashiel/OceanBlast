#pragma once
#include "machine.h"
#include "state_stream.h"
#include "../display/display_profile.h"
#include <filesystem>
#include <fstream>
#include <string>

namespace oceanblast {
// State of the front end that a running game depends on.
struct FrontendState {
    CrazyJackDisplayTransition displayTransition;
    bool enteredSdram = false;
};

inline void transferMachine(StateStream& stream, Machine& machine, FrontendState& frontend) {
    uint32_t phase = static_cast<uint32_t>(machine.execution().phase());
    stream.values(machine.state(), phase, frontend);
    machine.bus().transferState(stream);
    if (stream.loading()) machine.execution().resumeRestoredState(phase);
}

// shortcut: a state is an uncompressed 16 MB file and there is one per cartridge;
// add compression and slots if players ask for more than one.
inline constexpr char kStateMagic[8] = {'O','B','S','T','A','T','E','1'};
struct StateHeader {
    char magic[8];
    uint64_t cartridgeSize, payloadSize;
    uint32_t cartridgeCrc, payloadCrc;
};

inline bool saveMachineState(const std::filesystem::path& path, Machine& machine, FrontendState& frontend,
                             uint64_t cartridgeSize, uint32_t cartridgeCrc, std::string& error) {
    StateStream stream;
    transferMachine(stream, machine, frontend);
    const auto& image = stream.image();
    StateHeader header{{}, cartridgeSize, image.size(), cartridgeCrc, cartridgeCrc32(image.data(), image.size())};
    std::memcpy(header.magic, kStateMagic, sizeof header.magic);
    // Replace the previous state only after the new one is complete on disk.
    auto temporary = path; temporary += ".tmp";
    std::error_code failure;
    std::filesystem::create_directories(path.parent_path(), failure);
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(&header), sizeof header);
        file.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
        file.close();
        if (!file) { error = "cannot write " + temporary.string(); return false; }
    }
    std::filesystem::rename(temporary, path, failure);
    if (failure) { error = failure.message(); return false; }
    return true;
}

// The running game is only touched after the whole file has been checked.
inline bool loadMachineState(const std::filesystem::path& path, Machine& machine, FrontendState& frontend,
                             uint64_t cartridgeSize, uint32_t cartridgeCrc, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = "no saved state"; return false; }
    StateHeader header{};
    file.read(reinterpret_cast<char*>(&header), sizeof header);
    if (!file || std::memcmp(header.magic, kStateMagic, sizeof header.magic)) { error = "not a state of this version"; return false; }
    if (header.cartridgeSize != cartridgeSize || header.cartridgeCrc != cartridgeCrc) { error = "state belongs to another cartridge"; return false; }
    StateStream expected;
    transferMachine(expected, machine, frontend);
    if (header.payloadSize != expected.image().size()) { error = "not a state of this version"; return false; }
    std::vector<uint8_t> image(expected.image().size());
    file.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size()));
    if (!file || file.peek() != std::ifstream::traits_type::eof() ||
        cartridgeCrc32(image.data(), image.size()) != header.payloadCrc) { error = "damaged state"; return false; }
    StateStream stream(std::move(image));
    transferMachine(stream, machine, frontend);
    return stream.complete();
}
} // namespace oceanblast
