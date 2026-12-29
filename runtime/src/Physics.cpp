#include "engine/Physics.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace engine {
namespace {

// Penetration slop: contacts are detected up to this far before surfaces
// touch (so resting velocity is cancelled before sinking), and positional
// correction leaves this much overlap. 0.5 mm keeps rest heights accurate
// while avoiding jitter/wake cycles in sleeping stacks.
constexpr float kSlop = 0.0005f;
constexpr int kSolverIterations = 8;
constexpr float kRestitutionVelocityThreshold = 1.0f; // m/s impact speed
constexpr float kWakeImpactSpeed = 0.5f;              // m/s approach speed
constexpr float kWakeCorrection = 0.005f;             // m moved in one correction
constexpr float kSleepSpeed = 0.08f;                  // m/s
constexpr float kSleepTime = 0.4f;                    // s slow + in contact
constexpr float kEpsilon = 1e-8f;

float sanitizedRadius(const Collider& c) { return std::max(c.radius, 0.0f); }
float sanitizedHalfHeight(const Collider& c) { return std::max(c.halfHeight, 0.0f); }
Vec3 sanitizedHalfExtents(const Collider& c) {
    return {std::max(c.halfExtents.x, 0.0f), std::max(c.halfExtents.y, 0.0f),
            std::max(c.halfExtents.z, 0.0f)};
}
float component(Vec3 v, int axis) { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); }
Vec3 axisVector(int axis, float sign) {
    return axis == 0 ? Vec3{sign, 0.0f, 0.0f}
                     : (axis == 1 ? Vec3{0.0f, sign, 0.0f} : Vec3{0.0f, 0.0f, sign});
}
float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// One physics body for the duration of a step. Pointers into the registry
// stay valid because step() never adds/removes components.
struct Body {
    Entity entity = kInvalidEntity;
    Transform* transform = nullptr;
    RigidBody* rigidBody = nullptr; // may be null (static collider)
    Collider collider{};
    bool dynamic = false;
    float invMass = 0.0f;
    bool inContact = false;

    Vec3 center() const { return transform->position + collider.offset; }
    Vec3 velocity() const { return dynamic ? rigidBody->velocity : Vec3{}; }
    void addVelocity(Vec3 dv) {
        if (dynamic) rigidBody->velocity += dv;
    }
    float restitution() const {
        return rigidBody ? std::max(rigidBody->restitution, 0.0f) : 0.2f;
    }
    float friction() const {
        return rigidBody ? std::max(rigidBody->friction, 0.0f) : 0.5f;
    }
    bool isTrigger() const { return collider.isTrigger; }
    void wake() {
        if (dynamic && rigidBody->sleeping) {
            rigidBody->sleeping = false;
            rigidBody->sleepTimer = 0.0f;
        }
    }
};

struct Aabb {
    Vec3 min{};
    Vec3 max{};
};

Aabb worldAabb(const Body& body) {
    Vec3 extents{};
    switch (body.collider.shape) {
        case ColliderShape::Box:
            extents = sanitizedHalfExtents(body.collider);
            break;
        case ColliderShape::Sphere: {
            float r = sanitizedRadius(body.collider);
            extents = {r, r, r};
            break;
        }
        case ColliderShape::Capsule: {
            float r = sanitizedRadius(body.collider);
            extents = {r, sanitizedHalfHeight(body.collider) + r, r};
            break;
        }
    }
    Vec3 c = body.center();
    return {c - extents, c + extents};
}

// Contact normal always points from body A toward body B; penetration is
// positive when overlapping and may be slightly negative (within kSlop)
// for a speculative resting contact.
struct Contact {
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float penetration = 0.0f;
};

bool sphereSphere(Vec3 ca, float ra, Vec3 cb, float rb, Contact& out) {
    Vec3 delta = cb - ca;
    float dist = delta.length();
    float penetration = ra + rb - dist;
    if (penetration <= -kSlop) return false;
    out.normal = dist > kEpsilon ? delta / dist : Vec3{0.0f, 1.0f, 0.0f};
    out.penetration = penetration;
    return true;
}

// Normal points from the box toward the sphere.
bool sphereBox(Vec3 sphereCenter, float radius, Vec3 boxCenter, Vec3 halfExtents,
               Contact& out) {
    Vec3 d = sphereCenter - boxCenter;
    bool inside = std::fabs(d.x) <= halfExtents.x && std::fabs(d.y) <= halfExtents.y &&
                  std::fabs(d.z) <= halfExtents.z;
    if (inside) {
        // Push out through the nearest face.
        int axis = 0;
        float nearest = halfExtents.x - std::fabs(d.x);
        for (int i = 1; i < 3; ++i) {
            float faceDist = component(halfExtents, i) - std::fabs(component(d, i));
            if (faceDist < nearest) {
                nearest = faceDist;
                axis = i;
            }
        }
        float sign = component(d, axis) < 0.0f ? -1.0f : 1.0f;
        out.normal = axisVector(axis, sign);
        out.penetration = radius + nearest;
        return true;
    }
    Vec3 closest{boxCenter.x + clampf(d.x, -halfExtents.x, halfExtents.x),
                 boxCenter.y + clampf(d.y, -halfExtents.y, halfExtents.y),
                 boxCenter.z + clampf(d.z, -halfExtents.z, halfExtents.z)};
    Vec3 delta = sphereCenter - closest;
    float dist = delta.length();
    float penetration = radius - dist;
    if (penetration <= -kSlop) return false;
    out.normal = dist > kEpsilon ? delta / dist : Vec3{0.0f, 1.0f, 0.0f};
    out.penetration = penetration;
    return true;
}

bool boxBox(Vec3 ca, Vec3 halfA, Vec3 cb, Vec3 halfB, Contact& out) {
    Vec3 delta = cb - ca;
    float overlap[3];
    for (int i = 0; i < 3; ++i) {
        overlap[i] = component(halfA, i) + component(halfB, i) -
                     std::fabs(component(delta, i));
        if (overlap[i] <= -kSlop) return false;
    }
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (overlap[i] < overlap[axis]) axis = i;
    float sign = component(delta, axis) < 0.0f ? -1.0f : 1.0f;
    out.normal = axisVector(axis, sign);
    out.penetration = overlap[axis];
    return true;
}

void capsuleSegment(const Body& body, Vec3& bottom, Vec3& top) {
    Vec3 c = body.center();
    float h = sanitizedHalfHeight(body.collider);
    bottom = {c.x, c.y - h, c.z};
    top = {c.x, c.y + h, c.z};
}

Vec3 closestPointOnSegment(Vec3 p, Vec3 a, Vec3 b) {
    Vec3 ab = b - a;
    float lenSq = ab.dot(ab);
    float t = lenSq > kEpsilon ? clamp01((p - a).dot(ab) / lenSq) : 0.0f;
    return a + ab * t;
}

// Closest points between segments p1-q1 and p2-q2 (Ericson, RTCD 5.1.9).
void closestSegmentSegment(Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2, Vec3& c1, Vec3& c2) {
    Vec3 d1 = q1 - p1;
    Vec3 d2 = q2 - p2;
    Vec3 r = p1 - p2;
    float a = d1.dot(d1);
    float e = d2.dot(d2);
    float f = d2.dot(r);
    float s = 0.0f;
    float t = 0.0f;
    if (a <= kEpsilon && e <= kEpsilon) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= kEpsilon) {
        s = 0.0f;
        t = clamp01(f / e);
    } else {
        float c = d1.dot(r);
        if (e <= kEpsilon) {
            t = 0.0f;
            s = clamp01(-c / a);
        } else {
            float b = d1.dot(d2);
            float denom = a * e - b * b;
            s = denom > kEpsilon ? clamp01((b * f - c * e) / denom) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = clamp01(-c / a);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = clamp01((b - c) / a);
            }
        }
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

// Normal points from the box toward the capsule.
bool capsuleBox(const Body& capsule, Vec3 boxCenter, Vec3 halfExtents, Contact& out) {
    Vec3 bottom, top;
    capsuleSegment(capsule, bottom, top);
    float radius = sanitizedRadius(capsule.collider);
    // Distance from a point on the segment to the (convex) box is a convex
    // function of the segment parameter, so ternary search finds the
    // closest segment point deterministically.
    auto distSqToBox = [&](float t) {
        Vec3 p = bottom + (top - bottom) * t;
        Vec3 d = p - boxCenter;
        Vec3 outside{std::max(std::fabs(d.x) - halfExtents.x, 0.0f),
                     std::max(std::fabs(d.y) - halfExtents.y, 0.0f),
                     std::max(std::fabs(d.z) - halfExtents.z, 0.0f)};
        return outside.dot(outside);
    };
    float lo = 0.0f;
    float hi = 1.0f;
    for (int i = 0; i < 48; ++i) {
        float m1 = lo + (hi - lo) / 3.0f;
        float m2 = hi - (hi - lo) / 3.0f;
        if (distSqToBox(m1) < distSqToBox(m2))
            hi = m2;
        else
            lo = m1;
    }
    Vec3 closest = bottom + (top - bottom) * ((lo + hi) * 0.5f);
    Vec3 d = closest - boxCenter;
    bool inside = std::fabs(d.x) <= halfExtents.x && std::fabs(d.y) <= halfExtents.y &&
                  std::fabs(d.z) <= halfExtents.z;
    if (!inside) return sphereBox(closest, radius, boxCenter, halfExtents, out);
    // Segment reaches inside the box (deep overlap / spawned inside): the
    // ternary point is arbitrary within the inside range, so evaluate the
    // endpoints and midpoint as spheres and keep the deepest push-out.
    bool found = false;
    Contact best{};
    const Vec3 candidates[3] = {bottom, (bottom + top) * 0.5f, top};
    for (Vec3 p : candidates) {
        Contact candidate{};
        if (sphereBox(p, radius, boxCenter, halfExtents, candidate) &&
            (!found || candidate.penetration > best.penetration)) {
            best = candidate;
            found = true;
        }
    }
    if (found) out = best;
    return found;
}

bool narrowphase(const Body& a, const Body& b, Contact& out) {
    const ColliderShape shapeA = a.collider.shape;
    const ColliderShape shapeB = b.collider.shape;
    if (shapeA == ColliderShape::Sphere && shapeB == ColliderShape::Sphere) {
        return sphereSphere(a.center(), sanitizedRadius(a.collider), b.center(),
                            sanitizedRadius(b.collider), out);
    }
    if (shapeA == ColliderShape::Box && shapeB == ColliderShape::Box) {
        return boxBox(a.center(), sanitizedHalfExtents(a.collider), b.center(),
                      sanitizedHalfExtents(b.collider), out);
    }
    if (shapeA == ColliderShape::Sphere && shapeB == ColliderShape::Box) {
        bool hit = sphereBox(a.center(), sanitizedRadius(a.collider), b.center(),
                             sanitizedHalfExtents(b.collider), out);
        out.normal = -out.normal; // box->sphere becomes A->B
        return hit;
    }
    if (shapeA == ColliderShape::Box && shapeB == ColliderShape::Sphere) {
        return sphereBox(b.center(), sanitizedRadius(b.collider), a.center(),
                         sanitizedHalfExtents(a.collider), out);
    }
    if (shapeA == ColliderShape::Capsule && shapeB == ColliderShape::Sphere) {
        Vec3 bottom, top;
        capsuleSegment(a, bottom, top);
        Vec3 closest = closestPointOnSegment(b.center(), bottom, top);
        return sphereSphere(closest, sanitizedRadius(a.collider), b.center(),
                            sanitizedRadius(b.collider), out);
    }
    if (shapeA == ColliderShape::Sphere && shapeB == ColliderShape::Capsule) {
        Vec3 bottom, top;
        capsuleSegment(b, bottom, top);
        Vec3 closest = closestPointOnSegment(a.center(), bottom, top);
        bool hit = sphereSphere(closest, sanitizedRadius(b.collider), a.center(),
                                sanitizedRadius(a.collider), out);
        out.normal = -out.normal;
        return hit;
    }
    if (shapeA == ColliderShape::Capsule && shapeB == ColliderShape::Box) {
        bool hit = capsuleBox(a, b.center(), sanitizedHalfExtents(b.collider), out);
        out.normal = -out.normal; // box->capsule becomes A->B
        return hit;
    }
    if (shapeA == ColliderShape::Box && shapeB == ColliderShape::Capsule) {
        return capsuleBox(b, a.center(), sanitizedHalfExtents(a.collider), out);
    }
    // Capsule vs capsule.
    Vec3 aBottom, aTop, bBottom, bTop;
    capsuleSegment(a, aBottom, aTop);
    capsuleSegment(b, bBottom, bTop);
    Vec3 closestA, closestB;
    closestSegmentSegment(aBottom, aTop, bBottom, bTop, closestA, closestB);
    bool hit = sphereSphere(closestA, sanitizedRadius(a.collider), closestB,
                            sanitizedRadius(b.collider), out);
    if (hit && (closestB - closestA).length() <= kEpsilon) {
        // Coincident segments: separate horizontally (segments are vertical).
        out.normal = {1.0f, 0.0f, 0.0f};
    }
    return hit;
}

// Sweep-and-prune on AABB min.x, then a y/z overlap filter. Bodies are
// sorted by entity id, so index order is entity order; returned pairs are
// sorted by (entityA, entityB) for deterministic solving.
std::vector<std::pair<std::size_t, std::size_t>> broadphase(
    const std::vector<Body>& bodies, const std::vector<Aabb>& aabbs) {
    std::vector<std::size_t> order(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t i, std::size_t j) {
        if (aabbs[i].min.x != aabbs[j].min.x) return aabbs[i].min.x < aabbs[j].min.x;
        return bodies[i].entity < bodies[j].entity;
    });
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    std::vector<std::size_t> active;
    for (std::size_t idx : order) {
        active.erase(std::remove_if(active.begin(), active.end(),
                                    [&](std::size_t other) {
                                        return aabbs[other].max.x <
                                               aabbs[idx].min.x - kSlop;
                                    }),
                     active.end());
        for (std::size_t other : active) {
            bool overlapY = aabbs[other].min.y <= aabbs[idx].max.y + kSlop &&
                            aabbs[idx].min.y <= aabbs[other].max.y + kSlop;
            bool overlapZ = aabbs[other].min.z <= aabbs[idx].max.z + kSlop &&
                            aabbs[idx].min.z <= aabbs[other].max.z + kSlop;
            if (overlapY && overlapZ) {
                pairs.emplace_back(std::min(other, idx), std::max(other, idx));
            }
        }
        active.push_back(idx);
    }
    std::sort(pairs.begin(), pairs.end());
    pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
    return pairs;
}

void resolveContact(Body& a, Body& b, const Contact& contact) {
    Vec3 relativeVelocity = b.velocity() - a.velocity();
    float vn = relativeVelocity.dot(contact.normal);
    float impactSpeed = -vn;
    if (impactSpeed > kWakeImpactSpeed) {
        a.wake();
        b.wake();
    }
    float invMassSum = a.invMass + b.invMass;
    if (invMassSum <= 0.0f) return; // both static: nothing to resolve

    // Positional correction split by inverse mass (a dynamic body against a
    // static one takes the full correction).
    float correction = std::max(contact.penetration - kSlop, 0.0f);
    if (correction > 0.0f) {
        float moveA = correction * (a.invMass / invMassSum);
        float moveB = correction * (b.invMass / invMassSum);
        a.transform->position += -contact.normal * moveA;
        b.transform->position += contact.normal * moveB;
        if (moveA > kWakeCorrection) a.wake();
        if (moveB > kWakeCorrection) b.wake();
    }

    // Normal impulse. Restitution only for impacts faster than 1 m/s so
    // resting contacts do not micro-bounce.
    float normalImpulse = 0.0f;
    if (vn < 0.0f) {
        float restitution = impactSpeed > kRestitutionVelocityThreshold
                                ? std::min(a.restitution(), b.restitution())
                                : 0.0f;
        normalImpulse = -(1.0f + restitution) * vn / invMassSum;
        Vec3 impulse = contact.normal * normalImpulse;
        a.addVelocity(-impulse * a.invMass);
        b.addVelocity(impulse * b.invMass);
    }

    // Coulomb friction: tangential impulse that would cancel the relative
    // tangential velocity, clamped to mu * normal impulse.
    if (normalImpulse > 0.0f) {
        Vec3 rv = b.velocity() - a.velocity();
        Vec3 tangentVelocity = rv - contact.normal * rv.dot(contact.normal);
        float tangentSpeed = tangentVelocity.length();
        if (tangentSpeed > 1e-6f) {
            float mu = std::sqrt(a.friction() * b.friction());
            float frictionImpulse =
                std::min(tangentSpeed / invMassSum, mu * normalImpulse);
            Vec3 impulse = tangentVelocity / tangentSpeed * (-frictionImpulse);
            a.addVelocity(-impulse * a.invMass);
            b.addVelocity(impulse * b.invMass);
        }
    }
}

} // namespace

PhysicsStats PhysicsWorld::step(Scene& scene, float dt) {
    Registry& registry = scene.registry();

    // Collect bodies sorted by entity id (registry iteration order is
    // hash-map order and must not affect the simulation).
    std::vector<Entity> entities = registry.entities();
    std::sort(entities.begin(), entities.end());
    std::vector<Body> bodies;
    bodies.reserve(entities.size());
    for (Entity entity : entities) {
        Transform* transform = registry.get<Transform>(entity);
        Collider* collider = registry.get<Collider>(entity);
        if (!transform || !collider) continue;
        Body body;
        body.entity = entity;
        body.transform = transform;
        body.rigidBody = registry.get<RigidBody>(entity);
        body.collider = *collider;
        body.dynamic = body.rigidBody && !body.rigidBody->isStatic &&
                       body.rigidBody->mass > 0.0f;
        body.invMass = body.dynamic ? 1.0f / body.rigidBody->mass : 0.0f;
        bodies.push_back(body);
    }

    PhysicsStats stats{};
    stats.bodies = bodies.size();
    if (!(dt > 0.0f) || !std::isfinite(dt)) {
        lastStats_ = stats;
        return stats;
    }

    int substeps = 1;
    if (maxSubstepDt > 0.0f && std::isfinite(maxSubstepDt)) {
        double wanted = std::ceil(static_cast<double>(dt) /
                                  static_cast<double>(maxSubstepDt));
        int cap = std::max(maxSubsteps, 1);
        substeps = static_cast<int>(std::min(std::max(wanted, 1.0),
                                             static_cast<double>(cap)));
    }
    const float h = dt / static_cast<float>(substeps);
    stats.substeps = static_cast<std::size_t>(substeps);

    // A non-zero accumulated force wakes a sleeping body for this step.
    for (Body& body : bodies) {
        if (body.dynamic && body.rigidBody->sleeping &&
            body.rigidBody->force.dot(body.rigidBody->force) > 0.0f) {
            body.wake();
        }
    }

    for (int substep = 0; substep < substeps; ++substep) {
        // Semi-implicit Euler: update velocity, then position.
        for (Body& body : bodies) {
            if (!body.dynamic || body.rigidBody->sleeping) continue;
            RigidBody& rb = *body.rigidBody;
            Vec3 acceleration = rb.force / rb.mass;
            if (rb.useGravity) acceleration += gravity * rb.gravityScale;
            rb.velocity += acceleration * h;
            body.transform->position += rb.velocity * h;
        }

        std::vector<Aabb> aabbs;
        aabbs.reserve(bodies.size());
        for (const Body& body : bodies) aabbs.push_back(worldAabb(body));
        std::vector<std::pair<std::size_t, std::size_t>> pairs =
            broadphase(bodies, aabbs);
        stats.broadphasePairs += pairs.size();

        std::vector<char> pairCounted(pairs.size(), 0);
        for (int iteration = 0; iteration < kSolverIterations; ++iteration) {
            for (std::size_t p = 0; p < pairs.size(); ++p) {
                Body& a = bodies[pairs[p].first];
                Body& b = bodies[pairs[p].second];
                Contact contact{};
                if (!narrowphase(a, b, contact)) continue;
                a.inContact = true;
                b.inContact = true;
                if (!pairCounted[p]) {
                    pairCounted[p] = 1;
                    ++stats.contacts;
                }
                if (a.isTrigger() || b.isTrigger()) continue;
                resolveContact(a, b, contact);
            }
        }
    }

    // Sleeping: slow + in contact for long enough => sleep with zero
    // velocity. Sleeping bodies skip integration but still collide with
    // their normal inverse mass; impacts and large corrections wake them.
    for (Body& body : bodies) {
        if (!body.dynamic || body.rigidBody->sleeping) continue;
        RigidBody& rb = *body.rigidBody;
        if (body.inContact && rb.velocity.length() < kSleepSpeed) {
            rb.sleepTimer += dt;
            if (rb.sleepTimer > kSleepTime) {
                rb.sleeping = true;
                rb.velocity = {};
                rb.sleepTimer = 0.0f;
            }
        } else {
            rb.sleepTimer = 0.0f;
        }
    }

    for (Body& body : bodies) {
        if (body.rigidBody) body.rigidBody->force = {};
    }

    lastStats_ = stats;
    return stats;
}

} // namespace engine
