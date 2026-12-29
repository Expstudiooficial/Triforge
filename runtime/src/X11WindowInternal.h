#pragma once
#include "engine/Platform.h"
#include <memory>
#include <string>

namespace engine {
// Implemented by X11Window.cpp when X11 was found at configure time,
// otherwise by X11WindowStub.cpp (honest refusal, no fake window).
bool x11BackendCompiled();
std::unique_ptr<IWindow> createX11Window(const WindowDesc& desc, std::string* error);
} // namespace engine
