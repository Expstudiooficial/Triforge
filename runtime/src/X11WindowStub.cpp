#include "X11WindowInternal.h"

// Compiled when CMake did not find X11: the backend is absent and says so.
namespace engine {
bool x11BackendCompiled() { return false; }
std::unique_ptr<IWindow> createX11Window(const WindowDesc&, std::string* error) {
    if (error)
        *error = "X11 backend not compiled in this build (X11 not found at "
                 "configure time); only headless is available";
    return nullptr;
}
} // namespace engine
