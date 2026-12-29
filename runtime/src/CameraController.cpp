#include "engine/CameraController.h"
#include <cmath>

namespace engine {
namespace {
constexpr float kMaxPitch = 89.0f;
float clampPitch(float p) { return clampf(p, -kMaxPitch, kMaxPitch); }
// Forward vector for yaw/pitch: yaw 0 -> -Z, positive yaw turns left
// (toward -X), positive pitch looks up.
Vec3 forwardFromYawPitch(float yawDegrees, float pitchDegrees) {
    float yaw = radians(yawDegrees);
    float pitch = radians(pitchDegrees);
    return {-std::sin(yaw) * std::cos(pitch), std::sin(pitch),
            -std::cos(yaw) * std::cos(pitch)};
}
} // namespace

// ---- OrbitCamera ----------------------------------------------------------

Vec3 OrbitCamera::forward() const {
    return forwardFromYawPitch(yawDegrees, pitchDegrees);
}
Vec3 OrbitCamera::position() const {
    return target - forward() * distance;
}

void OrbitCamera::update(const InputSystem& input, float dt) {
    Vec2 drag{};
    if (input.actionDown(Action::Orbit)) drag = drag + input.mouseDelta();
    drag = drag + input.primaryTouchDelta();
    if (drag.x != 0 || drag.y != 0) {
        yawDegrees -= drag.x * orbitSpeed;
        pitchDegrees = clampPitch(pitchDegrees + drag.y * orbitSpeed);
    }
    if (input.wheelDelta() != 0) {
        distance = clampf(distance - input.wheelDelta() * zoomSpeed,
                          minDistance, maxDistance);
    }
    // Pan target in camera space with movement actions.
    float strafe = input.axis(Action::MoveRight, Action::MoveLeft);
    float lift = input.axis(Action::MoveUp, Action::MoveDown);
    float dolly = input.axis(Action::MoveForward, Action::MoveBack);
    if ((strafe != 0 || lift != 0 || dolly != 0) && dt > 0) {
        Vec3 fwd = forward();
        Vec3 right = fwd.cross(Vec3{0, 1, 0}).normalized();
        float speed = panSpeed * 100.0f * dt; // ~1 unit/s at default panSpeed
        if (input.actionDown(Action::Sprint)) speed *= 3.0f;
        target += right * (strafe * speed) + Vec3{0, 1, 0} * (lift * speed) +
                  fwd * (dolly * speed);
    }
}

void OrbitCamera::applyTo(Scene& scene, Entity cameraEntity) const {
    if (auto* t = scene.registry().get<Transform>(cameraEntity))
        t->position = position();
    if (auto* c = scene.registry().get<Camera>(cameraEntity))
        c->target = target;
}

// ---- FlyCamera ------------------------------------------------------------

Vec3 FlyCamera::forward() const {
    return forwardFromYawPitch(yawDegrees, pitchDegrees);
}
Vec3 FlyCamera::right() const {
    return forward().cross(Vec3{0, 1, 0}).normalized();
}

void FlyCamera::update(const InputSystem& input, float dt) {
    Vec2 look{};
    if (!lookRequiresOrbitButton || input.actionDown(Action::Orbit))
        look = look + input.mouseDelta();
    look = look + input.primaryTouchDelta();
    if (look.x != 0 || look.y != 0) {
        yawDegrees -= look.x * lookSpeed;
        pitchDegrees = clampPitch(pitchDegrees - look.y * lookSpeed);
    }
    if (dt <= 0) return;
    float fwd = input.axis(Action::MoveForward, Action::MoveBack);
    float strafe = input.axis(Action::MoveRight, Action::MoveLeft);
    float lift = input.axis(Action::MoveUp, Action::MoveDown);
    if (fwd == 0 && strafe == 0 && lift == 0) return;
    float speed = moveSpeed * dt;
    if (input.actionDown(Action::Sprint)) speed *= sprintMultiplier;
    position += forward() * (fwd * speed) + right() * (strafe * speed) +
                Vec3{0, 1, 0} * (lift * speed);
}

void FlyCamera::applyTo(Scene& scene, Entity cameraEntity) const {
    if (auto* t = scene.registry().get<Transform>(cameraEntity))
        t->position = position;
    if (auto* c = scene.registry().get<Camera>(cameraEntity))
        c->target = target();
}

} // namespace engine
