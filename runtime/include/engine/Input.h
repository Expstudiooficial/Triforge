#pragma once
#include "engine/Math.h"
#include "engine/Platform.h"
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine {

// Input state + action mapping, fed by platform Events.
//
// Frame contract:
//   input.beginFrame();            // clears pressed/released/deltas
//   window.pollEvents(events);
//   for (e : events) input.handleEvent(e);
//   ... query isDown / wasPressed / axis / mouseDelta ...
// Held state (keys/buttons/touches currently down) persists across frames;
// edge state (pressed/released this frame) and deltas do not.

enum class Action {
    MoveForward = 0,
    MoveBack,
    MoveLeft,
    MoveRight,
    MoveUp,
    MoveDown,
    Sprint,
    Jump,
    Fire,
    Orbit,  // hold to orbit camera (default: right mouse button)
    Count
};

struct TouchPoint {
    std::uint32_t id = 0;
    Vec2 position{}; // pixels
    Vec2 delta{};    // movement this frame, pixels
    bool down = false;
};

class InputSystem {
public:
    InputSystem(); // installs default bindings

    void beginFrame();
    void handleEvent(const Event& event);

    // Raw state
    bool keyDown(KeyCode key) const;
    bool keyPressed(KeyCode key) const;  // went down this frame (no repeat)
    bool keyReleased(KeyCode key) const; // went up this frame
    bool mouseButtonDown(MouseButton button) const;
    bool mouseButtonPressed(MouseButton button) const;
    Vec2 mousePosition() const { return mousePos_; }
    Vec2 mouseDelta() const { return mouseDelta_; } // this frame, pixels
    float wheelDelta() const { return wheelDelta_; } // this frame
    const std::vector<TouchPoint>& touches() const { return touches_; }
    // Delta of the first active touch this frame, or zero. For camera drag.
    Vec2 primaryTouchDelta() const;
    bool closeRequested() const { return closeRequested_; }
    bool focused() const { return focused_; }
    // UTF-8 text composed this frame (TextInput events concatenated in
    // order). Cleared by beginFrame(). Feed to ImGui IO AddInputCharactersUTF8.
    const std::string& textInput() const { return textInput_; }

    // Action mapping
    void bindKey(Action action, KeyCode key);
    void bindMouseButton(Action action, MouseButton button);
    void clearBindings(Action action);
    bool actionDown(Action action) const;
    bool actionPressed(Action action) const;
    // Signed axis in [-1, 1] from paired actions, e.g.
    // axis(MoveRight, MoveLeft), axis(MoveForward, MoveBack).
    float axis(Action positive, Action negative) const;

private:
    static std::size_t keyIndex(KeyCode k) { return static_cast<std::size_t>(k); }
    static std::size_t buttonIndex(MouseButton b) { return static_cast<std::size_t>(b); }
    static std::size_t actionIndex(Action a) { return static_cast<std::size_t>(a); }

    std::array<bool, static_cast<std::size_t>(KeyCode::Count)> keysDown_{};
    std::array<bool, static_cast<std::size_t>(KeyCode::Count)> keysPressed_{};
    std::array<bool, static_cast<std::size_t>(KeyCode::Count)> keysReleased_{};
    std::array<bool, static_cast<std::size_t>(MouseButton::Count)> buttonsDown_{};
    std::array<bool, static_cast<std::size_t>(MouseButton::Count)> buttonsPressed_{};
    Vec2 mousePos_{};
    Vec2 mouseDelta_{};
    float wheelDelta_ = 0;
    std::vector<TouchPoint> touches_;
    bool closeRequested_ = false;
    bool focused_ = true;
    std::string textInput_;

    std::array<std::vector<KeyCode>, static_cast<std::size_t>(Action::Count)> keyBindings_;
    std::array<std::vector<MouseButton>, static_cast<std::size_t>(Action::Count)> buttonBindings_;
};

const char* actionName(Action action);

} // namespace engine
