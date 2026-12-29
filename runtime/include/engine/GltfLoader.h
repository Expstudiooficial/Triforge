#pragma once
#include "engine/Animation.h"
#include "engine/Scene.h"
#include <cstddef>
#include <string>
#include <vector>

namespace engine {

// Dependency-free glTF 2.0 (.gltf JSON) importer, documented subset.
//
// Supported:
// - buffers: embedded base64 data URIs and external .bin files
//   (relative to the .gltf file / given base directory)
// - bufferViews + accessors: float VEC2/VEC3/VEC4, unsigned byte/short/int
//   SCALAR indices (byteOffset, byteStride interleaving)
// - meshes: triangle primitives (mode 4 or omitted) with POSITION,
//   optional NORMAL (computed from faces when missing), optional
//   TEXCOORD_0 (float or normalized ubyte/ushort), optional indices
// - materials: pbrMetallicRoughness baseColorFactor, roughnessFactor,
//   metallicFactor, baseColorTexture (PPM/TGA images: external relative
//   URI, embedded bufferView, or base64 data URI; sRGB albedo)
// - nodes: translation/rotation(quaternion)/scale, children hierarchy,
//   mesh references; scenes: default scene node list
// - animations: node translation/rotation/scale channels, LINEAR and
//   STEP interpolation, returned as AnimationClips with target entity
//   set (one clip per animated node per glTF animation)
//
// Not supported (warned, never silently faked): .glb binary container,
// PNG/JPEG images (no decoder yet), metallicRoughness/normal/emissive
// textures, sampler wrap/filter modes (repeat+trilinear always), skins,
// CUBICSPLINE animation interpolation, morph targets, cameras,
// lights (KHR_lights_punctual), non-triangle primitive modes, sparse
// accessors, normalized integer attributes, node matrix (TRS used instead
// when present alongside; matrix-only nodes warn and use identity TRS
// with extracted translation), extensions in general.

struct GltfLoadResult {
    bool ok = false;
    std::size_t meshCount = 0;      // meshes added to the scene library
    std::size_t entityCount = 0;    // entities created (nodes + primitives)
    std::size_t triangleCount = 0;  // total imported triangles
    std::size_t textureCount = 0;   // albedo textures added to the scene
    std::vector<Entity> roots;      // top-level entities created
    std::vector<Entity> renderables; // entities that got a MeshRenderer
    std::vector<AnimationClip> animations; // target entity set per clip
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
};

// Import into an existing scene. Entities are created unparented at the
// roots; caller may reparent roots under its own entity.
GltfLoadResult loadGltfFile(const std::string& path, Scene& scene);
GltfLoadResult loadGltfJson(const std::string& jsonText,
                            const std::string& baseDirectory, Scene& scene);

} // namespace engine
