#pragma once
#include <array>
#include <optional>
#include <string>

namespace triforge::editor {
struct Camera { double fovY=60, nearPlane=0.1, farPlane=1000; bool operator==(const Camera&) const = default; };
enum class LightKind { Directional, Point };
struct Light { LightKind kind=LightKind::Directional; std::array<double,3> color{1,1,1}; double intensity=1, range=10; bool operator==(const Light&) const = default; };
enum class MeshKind { Cube, Plane, Sphere, Gltf };
struct Mesh { MeshKind kind=MeshKind::Cube; std::string path; bool operator==(const Mesh&) const = default; };
struct Material { std::array<double,3> albedo{0.8,0.8,0.8}; double roughness=0.5, metallic=0; std::array<double,3> emissive{0,0,0}; double emissiveIntensity=1; bool operator==(const Material&) const = default; };
enum class BodyKind { Static, Dynamic };
enum class ColliderKind { Box, Sphere, Capsule };
struct Physics {
    BodyKind body=BodyKind::Dynamic;
    double mass=1,restitution=.2,friction=.5,gravityScale=1;
    bool useGravity=true;
    ColliderKind collider=ColliderKind::Box;
    std::array<double,3> halfExtents{.5,.5,.5};
    double radius=.5,halfHeight=.5;
    std::array<double,3> offset{0,0,0};
    bool isTrigger=false;
    bool operator==(const Physics&) const=default;
};
inline bool hasEmissive(const Material& m){return m.emissive!=std::array<double,3>{0,0,0}||m.emissiveIntensity!=1;}
struct Components {
    std::optional<Camera> camera;
    std::optional<Light> light;
    std::optional<Mesh> mesh;
    std::optional<Material> material;
    std::optional<Physics> physics;
    bool operator==(const Components&) const = default;
};
// Same validation for authoring, scene load and runtime export.
std::optional<std::string> validateComponents(const Components&);
}
