#include "X11WindowInternal.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#define XK_LATIN2
#define XK_PUBLISHING
#define XK_CURRENCY
#include <X11/keysymdef.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

// Real X11 window backend.
//
// Creates and maps an OS window, selects input, and translates X events
// into engine::Event. When libGL is present it picks a GLX FBConfig
// (RGBA8 + depth24 + double-buffered) and creates the window with that
// visual, so the OpenGL renderer can create a matching GLX context on it;
// the chosen config is exposed via nativeGraphicsConfig(). Without libGL
// it falls back to the default visual and GL rendering will report the
// missing library honestly.
//
// GLX ABI is declared locally (no GL headers needed) and libGL is dlopened,
// matching the Vulkan probe approach: no link-time GL dependency.

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace {

// Minimal GLX declarations (stable ABI values from glx.h).
using GLXFBConfig = void*;
constexpr int kGlxDoubleBuffer = 5;
constexpr int kGlxRedSize = 8;
constexpr int kGlxGreenSize = 9;
constexpr int kGlxBlueSize = 10;
constexpr int kGlxAlphaSize = 11;
constexpr int kGlxDepthSize = 12;
constexpr int kGlxStencilSize = 13;
constexpr int kGlxXRenderable = 0x8012;
constexpr int kGlxDrawableType = 0x8010;
constexpr int kGlxWindowBit = 0x00000001;
constexpr int kGlxRenderType = 0x8011;
constexpr int kGlxRgbaBit = 0x00000001;
constexpr int kGlxXVisualType = 0x8022;
constexpr int kGlxTrueColor = 0x8002;

using PFN_glXChooseFBConfig = GLXFBConfig* (*)(Display*, int, const int*, int*);
using PFN_glXGetVisualFromFBConfig = XVisualInfo* (*)(Display*, GLXFBConfig);

void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Fallback keysym -> UTF-8 when no input method (XIC) is available.
// Covers ASCII, Latin-1, Unicode keysyms (0x01000000 + code point), and
// Latin Extended letters common on Slovak/Czech/Central-European layouts
// plus common symbols. Returns empty for non-printable keys.
std::string keysymToUtf8(KeySym sym) {
    std::uint32_t cp = 0;
    if (sym >= 0x20 && sym <= 0x7E) cp = static_cast<std::uint32_t>(sym);
    else if (sym >= 0xA0 && sym <= 0xFF) cp = static_cast<std::uint32_t>(sym);
    else if ((sym & 0xFF000000) == 0x01000000)
        cp = static_cast<std::uint32_t>(sym & 0x00FFFFFF);
    else {
        switch (sym) {
            case XK_Scaron: cp = 0x0160; break;
            case XK_scaron: cp = 0x0161; break;
            case XK_Tcaron: cp = 0x0164; break;
            case XK_tcaron: cp = 0x0165; break;
            case XK_Zcaron: cp = 0x017D; break;
            case XK_zcaron: cp = 0x017E; break;
            case XK_Lacute: cp = 0x0139; break;
            case XK_lacute: cp = 0x013A; break;
            case XK_Ccaron: cp = 0x010C; break;
            case XK_ccaron: cp = 0x010D; break;
            case XK_Dcaron: cp = 0x010E; break;
            case XK_dcaron: cp = 0x010F; break;
            case XK_Ncaron: cp = 0x0147; break;
            case XK_ncaron: cp = 0x0148; break;
            case XK_Rcaron: cp = 0x0158; break;
            case XK_rcaron: cp = 0x0159; break;
            case XK_Ecaron: cp = 0x011A; break;
            case XK_ecaron: cp = 0x011B; break;
            case XK_Lcaron: cp = 0x013D; break;
            case XK_lcaron: cp = 0x013E; break;
            case XK_Aogonek: cp = 0x0104; break;
            case XK_aogonek: cp = 0x0105; break;
            case XK_Eogonek: cp = 0x0118; break;
            case XK_eogonek: cp = 0x0119; break;
            case XK_Zacute: cp = 0x0179; break;
            case XK_zacute: cp = 0x017A; break;
            case XK_Zabovedot: cp = 0x017B; break;
            case XK_zabovedot: cp = 0x017C; break;
            case XK_EuroSign: cp = 0x20AC; break;
            case XK_emdash: cp = 0x2014; break;
            case XK_endash: cp = 0x2013; break;
            case XK_ellipsis: cp = 0x2026; break;
            case XK_trademark: cp = 0x2122; break;
            case XK_enfilledcircbullet: cp = 0x2022; break;
            case XK_quoteleft: cp = 0x2018; break;
            case XK_quoteright: cp = 0x2019; break;
            case XK_guillemotleft: cp = 0x00AB; break;
            case XK_guillemotright: cp = 0x00BB; break;
            default: return {};
        }
    }
    if (cp < 0x20 || cp == 0x7F) return {};
    std::string out;
    appendUtf8(out, cp);
    return out;
}

engine::KeyCode keysymToKeyCode(KeySym sym) {
    using engine::KeyCode;
    if (sym >= XK_a && sym <= XK_z)
        return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (sym - XK_a));
    if (sym >= XK_A && sym <= XK_Z)
        return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (sym - XK_A));
    if (sym >= XK_0 && sym <= XK_9)
        return static_cast<KeyCode>(static_cast<int>(KeyCode::Num0) + (sym - XK_0));
    if (sym >= XK_F1 && sym <= XK_F12)
        return static_cast<KeyCode>(static_cast<int>(KeyCode::F1) + (sym - XK_F1));
    switch (sym) {
        case XK_Escape: return KeyCode::Escape;
        case XK_space: return KeyCode::Space;
        case XK_Return:
        case XK_KP_Enter: return KeyCode::Enter;
        case XK_Tab: return KeyCode::Tab;
        case XK_BackSpace: return KeyCode::Backspace;
        case XK_Shift_L: return KeyCode::LeftShift;
        case XK_Shift_R: return KeyCode::RightShift;
        case XK_Control_L: return KeyCode::LeftControl;
        case XK_Control_R: return KeyCode::RightControl;
        case XK_Alt_L: return KeyCode::LeftAlt;
        case XK_Alt_R: return KeyCode::RightAlt;
        case XK_Left: return KeyCode::ArrowLeft;
        case XK_Right: return KeyCode::ArrowRight;
        case XK_Up: return KeyCode::ArrowUp;
        case XK_Down: return KeyCode::ArrowDown;
        default: return KeyCode::Unknown;
    }
}

class X11Window final : public engine::IWindow {
public:
    X11Window(engine::WindowDesc desc, Display* display, Window window,
              Colormap colormap, GLXFBConfig fbConfig, void* fbConfigList,
              void* glLibrary, Atom wmDelete, XIM im, XIC ic)
        : desc_(std::move(desc)), display_(display), window_(window),
          colormap_(colormap), fbConfig_(fbConfig), fbConfigList_(fbConfigList),
          glLibrary_(glLibrary), wmDelete_(wmDelete), im_(im), ic_(ic) {}

    ~X11Window() override {
        if (ic_) XDestroyIC(ic_);
        if (im_) XCloseIM(im_);
        if (display_) {
            if (window_) XDestroyWindow(display_, window_);
            if (colormap_) XFreeColormap(display_, colormap_);
            if (fbConfigList_) XFree(fbConfigList_);
            XCloseDisplay(display_);
        }
#if !defined(_WIN32)
        if (glLibrary_) dlclose(glLibrary_);
#endif
    }

    engine::WindowBackend backend() const override { return engine::WindowBackend::X11; }
    bool isOpen() const override { return open_; }
    int width() const override { return desc_.width; }
    int height() const override { return desc_.height; }
    const std::string& title() const override { return desc_.title; }
    void setTitle(const std::string& title) override {
        desc_.title = title;
        if (display_ && window_) {
            XStoreName(display_, window_, title.c_str());
            XFlush(display_);
        }
    }
    void requestClose() override {
        open_ = false;
        if (display_ && window_) {
            XUnmapWindow(display_, window_);
            XFlush(display_);
        }
    }
    void* nativeHandle() const override {
        return reinterpret_cast<void*>(static_cast<std::uintptr_t>(window_));
    }
    void* nativeDisplay() const override { return display_; }
    void* nativeGraphicsConfig() const override { return fbConfig_; }

    std::size_t pollEvents(std::vector<engine::Event>& out) override {
        if (!display_) return 0;
        std::size_t appended = 0;
        while (XPending(display_) > 0) {
            XEvent xev;
            XNextEvent(display_, &xev);
            // Let the input method consume compose/IME sequences first.
            if (ic_ && XFilterEvent(&xev, window_)) continue;
            engine::Event e;
            bool emit = true;
            std::string text; // UTF-8 composed by this KeyPress, if any
            switch (xev.type) {
                case KeyPress:
                case KeyRelease: {
                    KeySym sym = XLookupKeysym(&xev.xkey, 0);
                    if (xev.type == KeyPress) {
                        if (ic_) {
                            char buf[64];
                            Status status = 0;
                            int len = Xutf8LookupString(
                                ic_, &xev.xkey, buf, sizeof(buf) - 1, &sym,
                                &status);
                            if ((status == XLookupChars ||
                                 status == XLookupBoth) && len > 0)
                                text.assign(buf, static_cast<std::size_t>(len));
                        } else {
                            char buf[32];
                            KeySym lookupSym = 0;
                            int len = XLookupString(&xev.xkey, buf,
                                                    sizeof(buf) - 1,
                                                    &lookupSym, nullptr);
                            if (lookupSym) sym = lookupSym;
                            text = keysymToUtf8(sym);
                            if (text.empty() && len > 0) {
                                // Locale bytes: accept only if already
                                // valid UTF-8, never guess an encoding.
                                std::string raw(buf,
                                                static_cast<std::size_t>(len));
                                if (engine::isValidUtf8(raw)) text = raw;
                            }
                        }
                        // Control characters (Enter/Tab/Backspace/Esc)
                        // are key events, not text input. Invalid UTF-8
                        // (broken IM/keymap) is dropped, never delivered.
                        if (!text.empty() &&
                            (static_cast<unsigned char>(text[0]) < 0x20 ||
                             !engine::isValidUtf8(text)))
                            text.clear();
                    }
                    e.key = keysymToKeyCode(sym);
                    e.x = static_cast<float>(xev.xkey.x);
                    e.y = static_cast<float>(xev.xkey.y);
                    int idx = static_cast<int>(e.key);
                    if (xev.type == KeyPress) {
                        e.type = engine::EventType::KeyDown;
                        e.keyRepeat = idx >= 0 &&
                                      idx < static_cast<int>(engine::KeyCode::Count) &&
                                      keyDown_[idx];
                        if (idx >= 0 && idx < static_cast<int>(engine::KeyCode::Count))
                            keyDown_[idx] = true;
                    } else {
                        e.type = engine::EventType::KeyUp;
                        if (idx >= 0 && idx < static_cast<int>(engine::KeyCode::Count))
                            keyDown_[idx] = false;
                    }
                    break;
                }
                case ButtonPress:
                case ButtonRelease: {
                    unsigned button = xev.xbutton.button;
                    e.x = static_cast<float>(xev.xbutton.x);
                    e.y = static_cast<float>(xev.xbutton.y);
                    if (button >= 4 && button <= 7) {
                        // X11 wheel: 4 up, 5 down, 6 left, 7 right (press only).
                        if (xev.type != ButtonPress) { emit = false; break; }
                        e.type = engine::EventType::MouseWheel;
                        e.deltaY = button == 4 ? 1.0f : (button == 5 ? -1.0f : 0.0f);
                        e.deltaX = button == 6 ? -1.0f : (button == 7 ? 1.0f : 0.0f);
                        break;
                    }
                    e.type = xev.type == ButtonPress
                                 ? engine::EventType::MouseButtonDown
                                 : engine::EventType::MouseButtonUp;
                    switch (button) {
                        case 1: e.button = engine::MouseButton::Left; break;
                        case 2: e.button = engine::MouseButton::Middle; break;
                        case 3: e.button = engine::MouseButton::Right; break;
                        case 8: e.button = engine::MouseButton::X1; break;
                        case 9: e.button = engine::MouseButton::X2; break;
                        default: emit = false; break;
                    }
                    break;
                }
                case MotionNotify: {
                    e.type = engine::EventType::MouseMove;
                    e.x = static_cast<float>(xev.xmotion.x);
                    e.y = static_cast<float>(xev.xmotion.y);
                    e.deltaX = haveMouse_ ? e.x - lastMouseX_ : 0.0f;
                    e.deltaY = haveMouse_ ? e.y - lastMouseY_ : 0.0f;
                    lastMouseX_ = e.x;
                    lastMouseY_ = e.y;
                    haveMouse_ = true;
                    break;
                }
                case ConfigureNotify: {
                    int w = xev.xconfigure.width;
                    int h = xev.xconfigure.height;
                    if (w == desc_.width && h == desc_.height) { emit = false; break; }
                    desc_.width = w;
                    desc_.height = h;
                    e.type = engine::EventType::WindowResize;
                    e.width = w;
                    e.height = h;
                    break;
                }
                case FocusIn:
                    e.type = engine::EventType::WindowFocusGained;
                    if (ic_) XSetICFocus(ic_);
                    break;
                case FocusOut:
                    e.type = engine::EventType::WindowFocusLost;
                    if (ic_) XUnsetICFocus(ic_);
                    break;
                case ClientMessage:
                    if (static_cast<Atom>(xev.xclient.data.l[0]) == wmDelete_) {
                        e.type = engine::EventType::WindowClose;
                        open_ = false;
                    } else {
                        emit = false;
                    }
                    break;
                case DestroyNotify:
                    e.type = engine::EventType::WindowClose;
                    open_ = false;
                    break;
                default:
                    emit = false; // Expose/MapNotify/etc: no engine event.
                    break;
            }
            if (emit) {
                out.push_back(e);
                ++appended;
            }
            if (!text.empty()) {
                out.push_back(engine::textInputEvent(text));
                ++appended;
            }
        }
        return appended;
    }

private:
    engine::WindowDesc desc_;
    Display* display_ = nullptr;
    Window window_ = 0;
    Colormap colormap_ = 0;
    GLXFBConfig fbConfig_ = nullptr;
    void* fbConfigList_ = nullptr;
    void* glLibrary_ = nullptr;
    Atom wmDelete_ = 0;
    XIM im_ = nullptr;
    XIC ic_ = nullptr;
    bool open_ = true;
    bool keyDown_[static_cast<int>(engine::KeyCode::Count)] = {};
    bool haveMouse_ = false;
    float lastMouseX_ = 0;
    float lastMouseY_ = 0;
};

} // namespace

namespace engine {

bool x11BackendCompiled() { return true; }

std::unique_ptr<IWindow> createX11Window(const WindowDesc& descIn, std::string* error) {
    WindowDesc desc = descIn;
    if (desc.width <= 0) desc.width = 1;
    if (desc.height <= 0) desc.height = 1;

    Display* display = XOpenDisplay(nullptr);
    if (!display) {
        if (error) {
            const char* disp = std::getenv("DISPLAY");
            *error = std::string("X11: cannot open display (DISPLAY=") +
                     (disp ? disp : "<unset>") +
                     "); no reachable X server";
        }
        return nullptr;
    }
    int screen = DefaultScreen(display);
    Window root = RootWindow(display, screen);

    // Prefer a GLX FBConfig visual so GL rendering matches the window.
    void* glLibrary = nullptr;
    GLXFBConfig fbConfig = nullptr;
    void* fbConfigList = nullptr;
    XVisualInfo* visualInfo = nullptr;
#if !defined(_WIN32)
    glLibrary = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (glLibrary) {
        auto choose = reinterpret_cast<PFN_glXChooseFBConfig>(
            dlsym(glLibrary, "glXChooseFBConfig"));
        auto getVisual = reinterpret_cast<PFN_glXGetVisualFromFBConfig>(
            dlsym(glLibrary, "glXGetVisualFromFBConfig"));
        if (choose && getVisual) {
            static const int attribs[] = {
                kGlxXRenderable, True,
                kGlxDrawableType, kGlxWindowBit,
                kGlxRenderType, kGlxRgbaBit,
                kGlxXVisualType, kGlxTrueColor,
                kGlxRedSize, 8, kGlxGreenSize, 8, kGlxBlueSize, 8,
                kGlxAlphaSize, 8, kGlxDepthSize, 24, kGlxStencilSize, 8,
                kGlxDoubleBuffer, True,
                None};
            int count = 0;
            GLXFBConfig* configs = choose(display, screen, attribs, &count);
            if (configs && count > 0) {
                fbConfig = configs[0];
                fbConfigList = configs;
                visualInfo = getVisual(display, fbConfig);
            } else if (configs) {
                XFree(configs);
            }
        }
    }
#endif

    Visual* visual = visualInfo ? visualInfo->visual : DefaultVisual(display, screen);
    int depth = visualInfo ? visualInfo->depth : DefaultDepth(display, screen);
    Colormap colormap = XCreateColormap(display, root, visual, AllocNone);

    XSetWindowAttributes attrs{};
    attrs.colormap = colormap;
    attrs.background_pixel = 0;
    attrs.border_pixel = 0;
    attrs.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask |
                       ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                       StructureNotifyMask | FocusChangeMask;
    Window window = XCreateWindow(
        display, root, 0, 0, static_cast<unsigned>(desc.width),
        static_cast<unsigned>(desc.height), 0, depth, InputOutput, visual,
        CWColormap | CWBackPixel | CWBorderPixel | CWEventMask, &attrs);
    if (visualInfo) XFree(visualInfo);
    if (!window) {
        if (error) *error = "X11: XCreateWindow failed";
        XFreeColormap(display, colormap);
        if (fbConfigList) XFree(fbConfigList);
        XCloseDisplay(display);
#if !defined(_WIN32)
        if (glLibrary) dlclose(glLibrary);
#endif
        return nullptr;
    }

    XStoreName(display, window, desc.title.c_str());
    Atom wmDelete = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display, window, &wmDelete, 1);
    if (!desc.resizable) {
        XSizeHints hints{};
        hints.flags = PMinSize | PMaxSize;
        hints.min_width = hints.max_width = desc.width;
        hints.min_height = hints.max_height = desc.height;
        XSetWMNormalHints(display, window, &hints);
    }
    XMapWindow(display, window);
    XFlush(display);

    // Input method for UTF-8 text (compose/IME). Optional: without it the
    // keysym-to-UTF8 fallback in pollEvents still delivers Latin text.
    XSetLocaleModifiers("");
    XIM im = XOpenIM(display, nullptr, nullptr, nullptr);
    XIC ic = nullptr;
    if (im) {
        ic = XCreateIC(im, XNInputStyle,
                       XIMPreeditNothing | XIMStatusNothing, XNClientWindow,
                       window, XNFocusWindow, window, nullptr);
        if (!ic) {
            XCloseIM(im);
            im = nullptr;
        }
    }

    return std::make_unique<X11Window>(desc, display, window, colormap, fbConfig,
                                       fbConfigList, glLibrary, wmDelete, im, ic);
}

} // namespace engine
