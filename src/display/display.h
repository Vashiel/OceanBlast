#ifndef OCEANBLAST_DISPLAY_H
#define OCEANBLAST_DISPLAY_H

#include <cstdint>
#include "core/button_pulses.h"
#include "display/screen_message.h"
#include <chrono>
#include <string>
#include <vector>
#include <deque>
#include <array>

namespace oceanblast {

// digiBLAST native resolution
constexpr int LCD_WIDTH = 240;
constexpr int LCD_HEIGHT = 160;

// Button flags
enum Button {
    BTN_UP      = 1 << 0,
    BTN_DOWN    = 1 << 1,
    BTN_LEFT    = 1 << 2,
    BTN_RIGHT   = 1 << 3,
    BTN_A       = 1 << 4,
    BTN_B       = 1 << 5,
    BTN_L       = 1 << 6,
    BTN_R       = 1 << 7,
    BTN_START   = 1 << 8,
    BTN_SELECT  = 1 << 9,
    BTN_C       = 1 << 10,
    BTN_REWIND  = 1 << 11,
    BTN_FORWARD = 1 << 12,
    BTN_PLAY    = 1 << 13,
    BTN_STOP    = 1 << 14
};

class Display {
public:
    Display(int scale = 3);
    ~Display();

    bool init(const char* title = "OceanBlast - Nikko digiBLAST Emulator");
    void processEvents();
    void updateFrame(const uint8_t* sdram, uint32_t fbPhysAddr, bool is16bpp = true, size_t stride = 0, unsigned sourceHeight = LCD_HEIGHT);
    void updateFrameData(const uint8_t* source, bool is16bpp, size_t stride, unsigned sourceHeight);
    // The decoded picture without a screen message.
    const std::vector<uint32_t>& framePixels() const { return m_messageShown ? m_cleanPixels : m_pixels; }
    unsigned frameSourceHeight() const { return m_sourceHeight; }
    void renderToDc(void* targetHdc);
    void configureWindow(bool skin, bool fullscreen = false) { m_skinEnabled = skin; m_startFullscreen = fullscreen; }
    void setParentWindow(uintptr_t parentHwnd) { m_parentHwnd = parentHwnd; }
    uintptr_t parentWindow() const { return m_parentHwnd; }
    void reloadUserSettings();
    unsigned configuredAudioVolume() const { return m_audioVolume; }
    bool configuredAudioEnabled() const { return m_audioEnabled; }
    uint32_t mapConfiguredKeyboardKey(unsigned key) const;
    void toggleFullscreen();
    bool fullscreen() const { return m_fullscreen; }
    void refreshLayout();
    void paintShell(void* dc);
    void mouseButton(int x, int y, bool down);
    void refreshControls();
    void keyboardButton(unsigned key, uint32_t mask, bool down);
    void gamepadButtons(uint32_t mask);
    void pulseButton(uint32_t mask, uint32_t durationMs = 180);
    void updateHostButtons();
    void onDeviceChange();
    void useGdiPresentation(bool value) { m_gdiOnly = value; }
    bool usesSyncedPresentation() const;
    uint64_t presentedFrames() const;
    bool isOpen() const { return m_open; }
    void close();
    void setTitle(const std::string& title);
    bool paused = false;
    bool singleStep = false;
    bool snapshot = false;
    bool saveState = false, loadState = false;
    bool fastForward = false; // While the key is held.

    // Short notice over the picture. The text is a literal in capital letters.
    void showMessage(const char* text, unsigned milliseconds = 2000) {
        m_messageEnd = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        if (m_message != text) { m_message = text; m_messageChanged = true; }
    }
    // True once after a notice appeared or expired: draw the same picture again.
    bool messageNeedsRedraw() {
        if (m_message && std::chrono::steady_clock::now() >= m_messageEnd) { m_message = nullptr; m_messageChanged = true; }
        const bool changed = m_messageChanged;
        m_messageChanged = false;
        return changed;
    }

    uint32_t getButtonMask() const { return m_buttonMask; }
    void setButtonState(uint32_t mask, bool down) {
        const uint32_t next = down ? m_buttonMask | mask : m_buttonMask & ~mask;
        if (next != m_buttonMask) { m_buttonMask = next; m_buttonTransitions.push_back(next); }
    }
    uint32_t consumeButtonMask() {
        if (!m_buttonTransitions.empty()) {
            m_guestButtonMask = m_buttonTransitions.front(); m_buttonTransitions.pop_front();
        }
        return m_guestButtonMask;
    }
    void synchronizeButtons() { m_buttonTransitions.clear(); m_guestButtonMask = m_buttonMask; }
    void releaseButtons() {
        fastForward = false;
        m_keyboardButtons.fill(0); m_mouseMask = 0; m_gamepadMask = 0; m_pulses.clear();
        if (m_buttonMask) { m_buttonMask = 0; m_buttonTransitions.push_back(0); }
    }

private:
    bool m_skinEnabled = false, m_startFullscreen = false, m_fullscreen = false;
    uintptr_t m_parentHwnd = 0;
    unsigned m_videoAspect = 0;
    bool m_integerScale = false;
    bool m_smoothVideo = false;
    unsigned m_audioVolume = 100;
    bool m_audioEnabled = true;
    std::array<unsigned, 12> m_keyboardKeys{0x26, 0x28, 0x25, 0x27, 'Z', 'X', 'C', 'V', 'A', 'S', 0x20, 0x0D};
    std::array<int, 12> m_padMap{200, 201, 202, 203, 0, 1, 2, 3, 4, 5, 6, 7};
    void* m_inputManager = nullptr;
    void* m_appIcon = nullptr;
    void* m_skin = nullptr;
    void* m_lcdWindow = nullptr;
    int m_outputWidth = 0, m_outputHeight = 0;
    int m_savedX = 0, m_savedY = 0, m_savedW = 0, m_savedH = 0;
    uint32_t m_mouseMask = 0;
    uint32_t m_gamepadMask = 0;
    ButtonPulses m_pulses;
    uint64_t m_lastEventPollMs = 0;
    uint64_t m_lastInputPollMs = 0;
    std::array<uint32_t, 256> m_keyboardButtons{};
    uint64_t m_previousPresented = 0;
    unsigned m_sourceHeight = LCD_HEIGHT;
    int m_scale;
    bool m_open;
    uint32_t m_buttonMask;
    uint32_t m_guestButtonMask = 0;
    std::deque<uint32_t> m_buttonTransitions;

    void* m_hwnd;
    void* m_hdc;
    void* m_bitmapInfo;
    void* m_presenter = nullptr;
    bool m_gdiOnly = false;
    std::vector<uint32_t> m_pixels; // 240x160 32-bit XRGB
    std::vector<uint32_t> m_cleanPixels;
    const char* m_message = nullptr;
    std::chrono::steady_clock::time_point m_messageEnd{};
    bool m_messageChanged = false, m_messageShown = false;
    void drawMessage() {
        m_messageShown = m_message != nullptr;
        if (!m_messageShown) return;
        m_cleanPixels = m_pixels;
        drawScreenMessage(m_pixels.data(), LCD_WIDTH, static_cast<int>(m_sourceHeight), m_message);
    }
};

} // namespace oceanblast

#endif // OCEANBLAST_DISPLAY_H
