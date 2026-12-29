#pragma once
#include "engine/Platform.h"
#include <imgui.h>
#include <optional>

namespace triforge::editor {
// Platform-neutral translation from Muse's Event stream to ImGui IO.
// Requires Muse v0.6: composed UTF-8 TextInput is independent of KeyDown.
class NativeInputAdapter {
public:
    void feed(const engine::Event&, ImGuiIO&);
private:
    bool shiftLeft_=false,shiftRight_=false,ctrlLeft_=false,ctrlRight_=false,altLeft_=false,altRight_=false;
    std::optional<std::uint32_t> touch_;
};
}
