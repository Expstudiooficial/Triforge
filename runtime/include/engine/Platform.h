#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace engine {

// Platform / window abstraction.
//
// M1 status, honestly: the headless backend always works (no OS window,
// synthetic events; CI/servers/tests). On Linux builds where X11 was found
// at configure time, a real X11 backend is also implemented: it creates and
// maps an OS window and translates X events into engine events. It still
// needs a reachable X server (DISPLAY); without one, createWindow(X11)
// returns nullptr with a reason. Win32 / Wayland / Android backends are not
// implemented yet and are refused the same way, never faked.
// platformCapabilities() reports exactly what this build can do right now.

enum class KeyCode {
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Escape, Space, Enter, Tab, Backspace,
    LeftShift, RightShift, LeftControl, RightControl, LeftAlt, RightAlt,
    ArrowLeft, ArrowRight, ArrowUp, ArrowDown,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Count
};

enum class MouseButton { Left = 0, Right, Middle, X1, X2, Count };

enum class EventType {
    WindowClose,
    WindowResize,
    WindowFocusGained,
    WindowFocusLost,
    KeyDown,
    KeyUp,
    MouseMove,
    MouseButtonDown,
    MouseButtonUp,
    MouseWheel,
    TouchDown,
    TouchMove,
    TouchUp,
    // Appended in v0.6 (existing values unchanged): UTF-8 text input for
    // editors/IME. Delivered in addition to KeyDown for printable keys;
    // `text` holds the composed UTF-8 bytes (may be several code points).
    TextInput,
};

// One platform event. Native backends translate OS messages into this;
// the headless backend receives them via injectEvent() (tests, replay).
struct Event {
    EventType type = EventType::WindowClose;
    KeyCode key = KeyCode::Unknown;      // KeyDown / KeyUp
    bool keyRepeat = false;              // KeyDown auto-repeat
    MouseButton button = MouseButton::Left; // MouseButtonDown / Up
    float x = 0;                         // mouse/touch position, pixels
    float y = 0;
    float deltaX = 0;                    // MouseMove delta / wheel x
    float deltaY = 0;                    // MouseMove delta / wheel y
    std::uint32_t touchId = 0;           // Touch*
    int width = 0;                       // WindowResize, pixels
    int height = 0;
    std::string text;                    // TextInput: UTF-8 bytes
};

// Build a TextInput event carrying UTF-8 text (synthetic input, tests,
// editor adapters). Text is stored verbatim; use isValidUtf8 to check.
Event textInputEvent(std::string utf8Text);
// Strict UTF-8 validation (rejects overlong forms, surrogates, > U+10FFFF).
bool isValidUtf8(const std::string& text);

struct WindowDesc {
    std::string title = "TriForge";
    int width = 1280;
    int height = 720;
    bool resizable = true;
};

enum class WindowBackend { Headless, Win32, X11, Wayland, Android };

struct PlatformCapabilities {
    WindowBackend backend = WindowBackend::Headless;
    bool nativeWindowAvailable = false; // a real OS window can be created
    bool headlessAvailable = true;
    bool touchInput = false;            // backend can deliver touch events
    std::string status;                 // human-readable, honest summary
};

// What this build/platform can actually do right now.
PlatformCapabilities platformCapabilities();
const char* windowBackendName(WindowBackend backend);

class IWindow {
public:
    virtual ~IWindow() = default;
    virtual WindowBackend backend() const = 0;
    virtual bool isOpen() const = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual const std::string& title() const = 0;
    virtual void setTitle(const std::string& title) = 0;
    virtual void requestClose() = 0;
    // Drain pending events into `out` (appended). Returns count appended.
    // Native backends pump the OS queue here; headless returns injected ones.
    virtual std::size_t pollEvents(std::vector<Event>& out) = 0;
    // Native window handle for GPU surface creation (HWND / wl_surface /
    // ANativeWindow / X11 Window id cast through uintptr_t). nullptr for
    // headless: there is no surface.
    virtual void* nativeHandle() const = 0;
    // Native display/connection handle (X11 Display*). nullptr if the
    // backend has no separate display object (headless, Win32).
    virtual void* nativeDisplay() const { return nullptr; }
    // Graphics config the window was created with, when the backend picked
    // one (GLXFBConfig on X11, chosen so a GLX context matches the window
    // visual). nullptr when not applicable.
    virtual void* nativeGraphicsConfig() const { return nullptr; }
};

// Headless window: state + synthetic event queue, no OS window.
// Used by tests and by tools that render offscreen.
class HeadlessWindow final : public IWindow {
public:
    explicit HeadlessWindow(WindowDesc desc);
    WindowBackend backend() const override { return WindowBackend::Headless; }
    bool isOpen() const override { return open_; }
    int width() const override { return desc_.width; }
    int height() const override { return desc_.height; }
    const std::string& title() const override { return desc_.title; }
    void setTitle(const std::string& title) override { desc_.title = title; }
    void requestClose() override { open_ = false; }
    std::size_t pollEvents(std::vector<Event>& out) override;
    void* nativeHandle() const override { return nullptr; }

    // Test/tool hook: queue a synthetic event as if the OS delivered it.
    // Resize/close events also update window state when polled.
    void injectEvent(const Event& event) { queue_.push_back(event); }
    void injectResize(int width, int height);
    void injectClose();
    // Queue synthetic UTF-8 text input, as if typed/composed by an IME.
    void injectText(std::string utf8Text) {
        queue_.push_back(textInputEvent(std::move(utf8Text)));
    }

private:
    WindowDesc desc_;
    bool open_ = true;
    std::vector<Event> queue_;
};

// Create a window with the requested backend. Returns nullptr and fills
// `error` when the backend is not implemented in this build (Win32,
// Wayland, Android; X11 when not compiled in) or cannot connect (X11 with
// no reachable X server / DISPLAY unset). Never returns a fake window.
std::unique_ptr<IWindow> createWindow(WindowBackend backend, const WindowDesc& desc,
                                      std::string* error = nullptr);

} // namespace engine
