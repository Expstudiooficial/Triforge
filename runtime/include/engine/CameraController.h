#pragma once
#include "engine/Input.h"
#include "engine/Math.h"
#include "engine/Scene.h"

namespace engine {

// Camera controllers driven by InputSystem actions/events.
// Both write into a scene entity's Transform + Camera.target, which is
// what the software renderer (and later GPU renderer) consumes:
// eye = entity world position, looking at Camera.target.
// Angles: yaw around Y (0 = looking along -Z), pitch around X
// (positive = looking up). Pitch is clamped away from the poles.

class OrbitCamera {
public:
    Vec3 target{0, 0, 0};
    float yawDegrees = 0;
    float pitchDegrees = 20;
    float distance = 6.5f;
    float orbitSpeed = 0.35f;  // degrees per pixel of drag
    float zoomSpeed = 0.6f;    // distance units per wheel notch
    float minDistance = 0.5f;
    float maxDistance = 200.0f;
    float panSpeed = 0.01f;    // world units per pixel (MoveLeft/Right/Up/Down keys pan too)

    // Drag with Orbit action held (default right mouse) or one-finger
    // touch drag orbits; wheel zooms; WASD-style actions pan the target
    // in camera space. dt in seconds.
    void update(const InputSystem& input, float dt);

    Vec3 position() const;
    Vec3 forward() const; // from position toward target
    void applyTo(Scene& scene, Entity cameraEntity) const;
};

class FlyCamera {
public:
    Vec3 position{0, 2.2f, 6.5f};
    float yawDegrees = 0;   // 0 = looking along -Z
    float pitchDegrees = 0; // positive = looking up
    float moveSpeed = 5.0f;       // units per second
    float sprintMultiplier = 3.0f;
    float lookSpeed = 0.15f;      // degrees per pixel of mouse movement
    bool lookRequiresOrbitButton = true; // hold Orbit (right mouse) to look

    // MoveForward/Back/Left/Right/Up/Down actions move in camera space
    // (Up/Down are world-Y), Sprint multiplies speed, mouse movement
    // (with Orbit held, or always if lookRequiresOrbitButton is false)
    // and one-finger touch drag rotate the view. dt in seconds.
    void update(const InputSystem& input, float dt);

    Vec3 forward() const;
    Vec3 right() const;
    Vec3 target() const { return position + forward(); }
    void applyTo(Scene& scene, Entity cameraEntity) const;
};

} // namespace engine
