#include "core/png_writer.h"
#include "core/save_state.h"
#include "core/utf8_path.h"
#include "display/screen_message.h"
#include <algorithm>
#include <chrono>
#include <iostream>
using namespace oceanblast;
static int failures = 0;
static void check(const char* name, bool ok) {
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    failures += !ok;
}
static std::vector<uint8_t> capture(Machine& machine, FrontendState& frontend) {
    StateStream stream;
    transferMachine(stream, machine, frontend);
    return stream.image();
}
int main() {
    // Turkish and Japanese letters, UTF-8: outside the usual Windows code pages.
    const std::string unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto temporary = std::filesystem::temp_directory_path().u8string();
    const std::string folder = std::string(temporary.begin(), temporary.end()) + "/oceanblast-\xc5\x9e\xc4\xb1\xe6\x97\xa5-" + unique;
    const auto root = utf8Path(folder), path = root / "game.state";
    std::filesystem::create_directories(root);

    Machine machine;
    FrontendState frontend;
    auto& bus = machine.bus();
    // add r0,r0,#1; str r0,[r1]; b start
    bus.write32(0x30000000, 0xe2800001); bus.write32(0x30000004, 0xe5810000); bus.write32(0x30000008, 0xeafffffc);
    machine.state().r[1] = 0x30001000;
    machine.state().r[15] = 0x30000000;
    machine.configureExecution(false, 3);
    machine.execution().run(100);
    bus.setEepromByte(7, 42);
    bus.setTvAdapter(true);
    frontend.enteredSdram = true;
    std::string error;
    check("State is written to a folder with other letters", saveMachineState(path, machine, frontend, 1000, 77, error));
    const auto saved = capture(machine, frontend);
    machine.execution().run(1000);
    const auto later = capture(machine, frontend);
    bus.setEepromByte(7, 43); bus.setTvAdapter(false); frontend.enteredSdram = false;
    check("Loading restores CPU, memory, EEPROM and front end",
        loadMachineState(path, machine, frontend, 1000, 77, error) && capture(machine, frontend) == saved &&
        bus.getEepromByte(7) == 42 && frontend.enteredSdram && machine.cpu().getReg(0) == 34);
    machine.execution().run(1000);
    check("The restored machine continues exactly like the original", capture(machine, frontend) == later && later != saved);
    check("A state of another cartridge is refused", !loadMachineState(path, machine, frontend, 1000, 78, error) &&
        !loadMachineState(path, machine, frontend, 1001, 77, error));
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekg(5000); const char old = char(file.get()); file.seekp(5000); file.put(char(old ^ 1));
    }
    check("A damaged state is refused", !loadMachineState(path, machine, frontend, 1000, 77, error) && error == "damaged state");
    std::filesystem::resize_file(path, 5000);
    check("A cut off state is refused", !loadMachineState(path, machine, frontend, 1000, 77, error));
    check("A missing state is refused", !loadMachineState(root / "none.state", machine, frontend, 1000, 77, error));
    check("Refused states leave the running game untouched", capture(machine, frontend) == later);

    {
        // A state from somebody else with impossible sound DMA values: item size 0, more bytes sent than the transfer has.
        Machine player;
        size_t samples = 0;
        player.bus().setAudioCallback([&](const int16_t*, size_t count) { samples += count; });
        player.bus().write32(0x4b000080, 0x30ffc000); player.bus().write32(0x4b000088, 0x55000010); player.bus().write32(0x4b00008c, 1);
        player.bus().write32(0x4b000090, (1u << 31) | (1u << 23) | (1u << 20) | 8192); player.bus().write32(0x4b0000a0, 2);
        auto image = capture(player, frontend);
        const uint32_t fields[3] = {0x30ffc000, 16384, 0x55000010}; // source, bytes, target as they follow each other in the state
        const auto* pattern = reinterpret_cast<const uint8_t*>(fields);
        const auto found = std::search(image.begin(), image.end(), pattern, pattern + sizeof fields);
        check("The state holds the running sound transfer", found != image.end());
        if (found != image.end()) {
            std::fill_n(found + 12, 4, uint8_t(0));       // item size
            std::fill_n(found + 18, 4, uint8_t(0xf0));    // bytes already sent
            StateStream stream(std::move(image));
            transferMachine(stream, player, frontend);
            player.bus().tick(20000000);
        }
        check("Impossible sound values in a state do no harm", samples <= 8192 * 20);
    }

    const std::string save = folder + "/save.nvram";
    Bus reader;
    check("The EEPROM file is replaced and read back in the same folder", bus.saveEeprom(save) && bus.saveEeprom(save) &&
        !std::filesystem::exists(utf8Path(save + ".tmp")) && reader.loadEeprom(save) && reader.getEepromByte(7) == 42);
    check("A save that cannot be written is reported", !bus.saveEeprom(folder + "/missing/save.nvram"));

    const std::vector<uint8_t> rgb(240 * 160 * 3, 0x55);
    const auto png = encodePng(rgb.data(), 240, 160);
    // Signature 8, IHDR 25, IDAT 12 + zlib 6 + two stored blocks 10 + rows, IEND 12
    check("PNG has the size of its stored rows", png.size() == 8 + 25 + 12 + 6 + 10 + 160 * 721 + 12 && png[19] == 240 && png[23] == 160);

    std::vector<uint32_t> pixels(240 * 160, 0x123456);
    drawScreenMessage(pixels.data(), 240, 160, "T");
    check("A message draws its letter inside its box only", pixels[7 * 240 + 8] == 0xffffff && pixels[8 * 240 + 8] == 0 &&
        pixels[13 * 240 + 10] == 0xffffff && pixels[3 * 240 + 8] == 0x123456 && pixels[17 * 240 + 8] == 0x123456 && pixels[7 * 240 + 17] == 0x123456);

    std::filesystem::remove_all(root);
    std::cout << failures << " failure(s)\n";
    return failures ? 1 : 0;
}
