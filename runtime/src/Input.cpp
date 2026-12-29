#include "engine/Input.h"
#include <algorithm>

namespace engine {

InputSystem::InputSystem() {
    bindKey(Action::MoveForward, KeyCode::W);
    bindKey(Action::MoveForward, KeyCode::ArrowUp);
    bindKey(Action::MoveBack, KeyCode::S);
    bindKey(Action::MoveBack, KeyCode::ArrowDown);
    bindKey(Action::MoveLeft, KeyCode::A);
    bindKey(Action::MoveLeft, KeyCode::ArrowLeft);
    bindKey(Action::MoveRight, KeyCode::D);
    bindKey(Action::MoveRight, KeyCode::ArrowRight);
    bindKey(Action::MoveUp, KeyCode::E);
    bindKey(Action::MoveUp, KeyCode::Space);
    bindKey(Action::MoveDown, KeyCode::Q);
    bindKey(Action::MoveDown, KeyCode::LeftControl);
    bindKey(Action::Sprint, KeyCode::LeftShift);
    bindKey(Action::Sprint, KeyCode::RightShift);
    bindKey(Action::Jump, KeyCode::Space);
    bindMouseButton(Action::Fire, MouseButton::Left);
    bindMouseButton(Action::Orbit, MouseButton::Right);
}

void InputSystem::beginFrame() {
    keysPressed_.fill(false);
    keysReleased_.fill(false);
    buttonsPressed_.fill(false);
    mouseDelta_ = {};
    wheelDelta_ = 0;
    textInput_.clear();
    for (auto& t : touches_) t.delta = {};
}

void InputSystem::handleEvent(const Event& e) {
    switch (e.type) {
        case EventType::WindowClose:
            closeRequested_ = true;
            break;
        case EventType::WindowFocusGained:
            focused_ = true;
            break;
        case EventType::WindowFocusLost:
            focused_ = false;
            // Avoid stuck keys when focus is lost mid-press.
            keysDown_.fill(false);
            buttonsDown_.fill(false);
            touches_.clear();
            break;
        case EventType::KeyDown: {
            std::size_t i = keyIndex(e.key);
            if (i < keysDown_.size()) {
                if (!keysDown_[i] && !e.keyRepeat) keysPressed_[i] = true;
                keysDown_[i] = true;
            }
            break;
        }
        case EventType::KeyUp: {
            std::size_t i = keyIndex(e.key);
            if (i < keysDown_.size()) {
                if (keysDown_[i]) keysReleased_[i] = true;
                keysDown_[i] = false;
            }
            break;
        }
        case EventType::MouseMove:
            mouseDelta_.x += e.deltaX;
            mouseDelta_.y += e.deltaY;
            mousePos_ = {e.x, e.y};
            break;
        case EventType::MouseButtonDown: {
            std::size_t i = buttonIndex(e.button);
            if (i < buttonsDown_.size()) {
                if (!buttonsDown_[i]) buttonsPressed_[i] = true;
                buttonsDown_[i] = true;
            }
            mousePos_ = {e.x, e.y};
            break;
        }
        case EventType::MouseButtonUp: {
            std::size_t i = buttonIndex(e.button);
            if (i < buttonsDown_.size()) buttonsDown_[i] = false;
            mousePos_ = {e.x, e.y};
            break;
        }
        case EventType::MouseWheel:
            wheelDelta_ += e.deltaY;
            break;
        case EventType::TouchDown: {
            auto it = std::find_if(touches_.begin(), touches_.end(),
                                   [&](const TouchPoint& t) { return t.id == e.touchId; });
            if (it == touches_.end()) {
                touches_.push_back({e.touchId, {e.x, e.y}, {}, true});
            } else {
                it->position = {e.x, e.y};
                it->down = true;
            }
            break;
        }
        case EventType::TouchMove: {
            auto it = std::find_if(touches_.begin(), touches_.end(),
                                   [&](const TouchPoint& t) { return t.id == e.touchId; });
            if (it != touches_.end()) {
                it->delta.x += e.x - it->position.x;
                it->delta.y += e.y - it->position.y;
                it->position = {e.x, e.y};
            }
            break;
        }
        case EventType::TouchUp: {
            touches_.erase(std::remove_if(touches_.begin(), touches_.end(),
                                           [&](const TouchPoint& t) { return t.id == e.touchId; }),
                           touches_.end());
            break;
        }
        case EventType::TextInput:
            textInput_ += e.text;
            break;
        case EventType::WindowResize:
            break; // window state, not input state
    }
}

bool InputSystem::keyDown(KeyCode key) const {
    std::size_t i = keyIndex(key);
    return i < keysDown_.size() && keysDown_[i];
}
bool InputSystem::keyPressed(KeyCode key) const {
    std::size_t i = keyIndex(key);
    return i < keysPressed_.size() && keysPressed_[i];
}
bool InputSystem::keyReleased(KeyCode key) const {
    std::size_t i = keyIndex(key);
    return i < keysReleased_.size() && keysReleased_[i];
}
bool InputSystem::mouseButtonDown(MouseButton button) const {
    std::size_t i = buttonIndex(button);
    return i < buttonsDown_.size() && buttonsDown_[i];
}
bool InputSystem::mouseButtonPressed(MouseButton button) const {
    std::size_t i = buttonIndex(button);
    return i < buttonsPressed_.size() && buttonsPressed_[i];
}
Vec2 InputSystem::primaryTouchDelta() const {
    return touches_.empty() ? Vec2{} : touches_.front().delta;
}

void InputSystem::bindKey(Action action, KeyCode key) {
    auto& v = keyBindings_[actionIndex(action)];
    if (std::find(v.begin(), v.end(), key) == v.end()) v.push_back(key);
}
void InputSystem::bindMouseButton(Action action, MouseButton button) {
    auto& v = buttonBindings_[actionIndex(action)];
    if (std::find(v.begin(), v.end(), button) == v.end()) v.push_back(button);
}
void InputSystem::clearBindings(Action action) {
    keyBindings_[actionIndex(action)].clear();
    buttonBindings_[actionIndex(action)].clear();
}
bool InputSystem::actionDown(Action action) const {
    for (KeyCode k : keyBindings_[actionIndex(action)])
        if (keyDown(k)) return true;
    for (MouseButton b : buttonBindings_[actionIndex(action)])
        if (mouseButtonDown(b)) return true;
    return false;
}
bool InputSystem::actionPressed(Action action) const {
    for (KeyCode k : keyBindings_[actionIndex(action)])
        if (keyPressed(k)) return true;
    for (MouseButton b : buttonBindings_[actionIndex(action)])
        if (mouseButtonPressed(b)) return true;
    return false;
}
float InputSystem::axis(Action positive, Action negative) const {
    float v = 0;
    if (actionDown(positive)) v += 1.0f;
    if (actionDown(negative)) v -= 1.0f;
    return v;
}

const char* actionName(Action action) {
    switch (action) {
        case Action::MoveForward: return "MoveForward";
        case Action::MoveBack: return "MoveBack";
        case Action::MoveLeft: return "MoveLeft";
        case Action::MoveRight: return "MoveRight";
        case Action::MoveUp: return "MoveUp";
        case Action::MoveDown: return "MoveDown";
        case Action::Sprint: return "Sprint";
        case Action::Jump: return "Jump";
        case Action::Fire: return "Fire";
        case Action::Orbit: return "Orbit";
        case Action::Count: return "Count";
    }
    return "Unknown";
}

} // namespace engine
