#include "engine/Platform.h"
#include "X11WindowInternal.h"
#include <cstdlib>

namespace engine {

Event textInputEvent(std::string utf8Text) {
    Event e;
    e.type = EventType::TextInput;
    e.text = std::move(utf8Text);
    return e;
}

bool isValidUtf8(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size()) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) { ++i; continue; }
        std::uint32_t cp = 0;
        std::size_t extra = 0;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
        else return false;
        if (i + extra >= text.size()) return false;
        for (std::size_t k = 1; k <= extra; ++k) {
            unsigned char cc = static_cast<unsigned char>(text[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        // Reject overlong encodings, UTF-16 surrogates, and > U+10FFFF.
        if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) ||
            (extra == 3 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += extra + 1;
    }
    return true;
}

const char* windowBackendName(WindowBackend backend) {
    switch (backend) {
        case WindowBackend::Headless: return "headless";
        case WindowBackend::Win32: return "win32";
        case WindowBackend::X11: return "x11";
        case WindowBackend::Wayland: return "wayland";
        case WindowBackend::Android: return "android";
    }
    return "unknown";
}

PlatformCapabilities platformCapabilities() {
    PlatformCapabilities caps;
    caps.headlessAvailable = true;
    caps.touchInput = false;
    if (x11BackendCompiled()) {
        const char* disp = std::getenv("DISPLAY");
        caps.backend = WindowBackend::X11;
        // Compiled in is not the same as reachable: without DISPLAY there
        // is no X server to open a window on, and we say so.
        caps.nativeWindowAvailable = disp != nullptr && disp[0] != '\0';
        caps.status = caps.nativeWindowAvailable
                          ? std::string("X11 native window available (DISPLAY=") +
                                disp + "); headless also available"
                          : "X11 backend compiled in but DISPLAY is unset, so no "
                            "native window can be opened right now; headless available";
        return caps;
    }
    caps.backend = WindowBackend::Headless;
    caps.nativeWindowAvailable = false;
#if defined(_WIN32)
    caps.status = "headless only: Win32 backend not implemented yet (interface ready)";
#elif defined(__ANDROID__)
    caps.status = "headless only: Android backend not implemented yet (interface ready)";
#elif defined(__linux__)
    caps.status = "headless only: X11 backend not compiled in this build "
                  "(X11 not found at configure time), Wayland not implemented";
#else
    caps.status = "headless only: no native window backend implemented yet (interface ready)";
#endif
    return caps;
}

HeadlessWindow::HeadlessWindow(WindowDesc desc) : desc_(std::move(desc)) {
    if (desc_.width <= 0) desc_.width = 1;
    if (desc_.height <= 0) desc_.height = 1;
}

std::size_t HeadlessWindow::pollEvents(std::vector<Event>& out) {
    std::size_t appended = 0;
    for (const Event& e : queue_) {
        if (e.type == EventType::WindowResize) {
            desc_.width = e.width > 0 ? e.width : desc_.width;
            desc_.height = e.height > 0 ? e.height : desc_.height;
        } else if (e.type == EventType::WindowClose) {
            open_ = false;
        }
        out.push_back(e);
        ++appended;
    }
    queue_.clear();
    return appended;
}

void HeadlessWindow::injectResize(int width, int height) {
    Event e;
    e.type = EventType::WindowResize;
    e.width = width;
    e.height = height;
    injectEvent(e);
}

void HeadlessWindow::injectClose() {
    Event e;
    e.type = EventType::WindowClose;
    injectEvent(e);
}

std::unique_ptr<IWindow> createWindow(WindowBackend backend, const WindowDesc& desc,
                                      std::string* error) {
    if (backend == WindowBackend::Headless)
        return std::make_unique<HeadlessWindow>(desc);
    if (backend == WindowBackend::X11)
        return createX11Window(desc, error);
    if (error) {
        *error = std::string("window backend '") + windowBackendName(backend) +
                 "' is not implemented in this build; only headless is available";
    }
    return nullptr;
}

} // namespace engine
