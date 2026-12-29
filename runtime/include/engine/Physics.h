#pragma once
#include "engine/Math.h"
#include "engine/Scene.h"
#include <cstddef>

namespace engine {

// ---- Physics --------------------------------------------------------------
// Small deterministic rigid-body solver: semi-implicit Euler integration,
// sweep-and-prune broadphase, analytic narrowphase, sequential impulses
// with positional correction, Coulomb friction, restitution and sleeping.
//
// How to use: add a Collider (and usually a RigidBody) component to an
// entity that already has a Transform, then call PhysicsWorld::step once
// per frame with the frame dt. The solver writes results back into
// Transform::position and RigidBody::velocity.
//
// Conventions / limitations (v1, by design):
//  * Bodies are root entities: Transform::position is treated as the world
//    position. Parent transforms are NOT composed; do not parent physics
//    bodies to moved parents and expect the collider to follow.
//  * No angular dynamics: rotation is never changed by the solver, there is
//    no angular velocity, torque or inertia. Bodies translate only.
//  * Box colliders are axis-aligned in world space (AABBs); the entity's
//    rotation is ignored for collision. Capsules are always vertical
//    (segment along local Y). Transform::scale is ignored too: collider
//    dimensions are world units as authored.
//  * No continuous collision detection beyond substepping. A body moving
//    faster than (collider thickness / substep dt) can tunnel; raise
//    maxSubsteps / lower maxSubstepDt for fast bodies.
//  * An entity with a Collider but no RigidBody, or with
//    RigidBody::isStatic, or with mass <= 0, is static: it never moves but
//    dynamic bodies collide with it. Its RigidBody friction/restitution
//    (or the defaults, when absent) still apply to contacts.
//  * Trigger colliders report contacts in PhysicsStats but never resolve:
//    no positional correction, no impulse, no waking.
//  * Deterministic: bodies and contact pairs are processed sorted by entity
//    id, iteration counts are fixed, no hash-map iteration affects order.
//    Same scene + same dt sequence => identical results.

struct RigidBody {
    Vec3 velocity{};
    float mass = 1.0f;
    float restitution = 0.2f;  // bounciness, combined as min(a, b)
    float friction = 0.5f;     // Coulomb mu, combined as sqrt(a * b)
    float gravityScale = 1.0f; // multiplies PhysicsWorld::gravity
    bool isStatic = false;
    bool useGravity = true;
    bool sleeping = false;     // set by the solver; may be set manually
    float sleepTimer = 0.0f;   // seconds spent slow + in contact (solver-owned)
    Vec3 force{};              // accumulated force, cleared after each step

    // Accumulate a force (Newtons) applied over the next step() call.
    // Note: this does not itself wake a sleeping body, but step() wakes a
    // sleeping body that has a non-zero accumulated force.
    void applyForce(Vec3 f) { force += f; }
    // Instantaneous velocity change: velocity += j / mass. Wakes the body.
    // No-op for static bodies and non-positive mass.
    void applyImpulse(Vec3 j) {
        if (isStatic || mass <= 0.0f) return;
        velocity += j / mass;
        sleeping = false;
        sleepTimer = 0.0f;
    }
};

enum class ColliderShape { Box, Sphere, Capsule };

struct Collider {
    ColliderShape shape = ColliderShape::Box;
    Vec3 halfExtents{0.5f, 0.5f, 0.5f}; // Box only
    float radius = 0.5f;                // Sphere and Capsule
    float halfHeight = 0.5f;            // Capsule only: segment runs from
                                        // -halfHeight to +halfHeight in
                                        // local Y, swept by radius
    Vec3 offset{};                      // collider center relative to
                                        // Transform::position (world axes)
    bool isTrigger = false;
};

struct PhysicsStats {
    std::size_t bodies = 0;          // entities with Transform + Collider
    std::size_t broadphasePairs = 0; // candidate pairs, summed over substeps
    std::size_t contacts = 0;        // overlapping pairs (triggers included),
                                     // counted once per pair per substep
    std::size_t substeps = 0;        // substeps the dt was divided into
};

class PhysicsWorld {
public:
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    int maxSubsteps = 8;                 // hard cap on substeps per step
    float maxSubstepDt = 1.0f / 240.0f;  // target maximum substep length

    // Advance the simulation by dt seconds. dt is subdivided into
    // ceil(dt / maxSubstepDt) substeps, capped at maxSubsteps.
    // dt <= 0 (or non-finite) is a no-op that still reports the body count.
    // Accumulated RigidBody::force is cleared after the step.
    PhysicsStats step(Scene& scene, float dt);
    const PhysicsStats& lastStats() const { return lastStats_; }

private:
    PhysicsStats lastStats_{};
};

} // namespace engine
