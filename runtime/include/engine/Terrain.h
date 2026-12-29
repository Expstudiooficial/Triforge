#pragma once
#include "engine/Math.h"
#include "engine/Scene.h"   // Mesh, Vertex (Vertex::color, added by parent)
#include "engine/Texture.h" // TextureImage, loadImageFile
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

// ---- Terrain (heightmap) ---------------------------------------------------
// A single rectangular heightfield patch, centered on the origin in XZ:
//   x in [-sizeX/2, +sizeX/2], z in [-sizeZ/2, +sizeZ/2], y = height.
// `heights` is row-major: index = row * width + col, where col 0 is the
// -X edge, col width-1 the +X edge, row 0 the -Z edge and row depth-1 the
// +Z edge (so both grid axes increase with world X/Z). Heights are world
// units (the Y coordinate of the surface), not normalized values.
//
// Sampling outside the footprint clamps to the nearest edge (flat
// extrapolation); there is no tiling, streaming, skirt, or hole support.
// One patch only: stitching multiple patches / LOD crack fixing is the
// caller's problem (makeTerrainMesh's lodStep is a plain grid decimation).

struct Heightmap {
    int width = 0;        // grid columns (X samples)
    int depth = 0;        // grid rows (Z samples)
    float sizeX = 40.0f;  // world extent in X
    float sizeZ = 40.0f;  // world extent in Z
    std::vector<float> heights; // row-major, size == width * depth when valid

    // True when dimensions/extents are sane and heights has width*depth
    // finite entries. A 1xN / Nx1 map is "valid" for sampling (it samples
    // as a ridge/constant along the degenerate axis) but makeTerrainMesh
    // needs width >= 2 and depth >= 2 to emit triangles.
    bool valid() const;

    // Grid sample with indices clamped to the grid; 0 when invalid.
    float heightAtGrid(int x, int z) const;

    // Bilinear height at a world XZ position, clamped to the patch edges
    // outside the footprint. 0 when invalid.
    float sampleHeight(float worldX, float worldZ) const;

    // Surface normal at a world XZ position from the height gradient
    // (central differences of sampleHeight, one grid cell each way,
    // clamped at the edges). Unit length, Y >= 0. {0,1,0} when invalid
    // or far outside the footprint.
    Vec3 sampleNormal(float worldX, float worldZ) const;

    // Extremes over the grid; both 0 when invalid/empty.
    float minHeight() const;
    float maxHeight() const;
};

// Procedural terrain: seeded value-noise fBm (smoothstep-interpolated
// lattice noise, `octaves` layers, frequency x2 / amplitude x0.5 per
// octave, normalized to [0,1)) multiplied by an edge falloff that is 1
// over the inner ~55% of the patch and smoothsteps to 0 at the rim, so
// the landscape settles to height 0 at all four borders and sits inside
// the frame instead of being sliced by it. Resulting heights are in
// [0, amplitude] for amplitude >= 0 (mirrored for negative amplitude).
// Square patch: sizeX == sizeZ == size.
// Deterministic: integer lattice hashing, no rand()/time; same arguments
// give bit-identical heights on the same build.
// Guards: resolution clamped to [2, 2049], octaves to [1, 10];
// non-positive/non-finite size falls back to 40, non-finite amplitude to 0.
Heightmap makeProceduralHeightmap(int resolution = 97, float size = 40.0f,
                                  float amplitude = 4.0f,
                                  std::uint32_t seed = 1, int octaves = 4);

// Heightmap from an image: per-pixel Rec.709 luminance of the sRGB bytes
// (treated as data, NOT linearized) scaled by amplitude, so black -> 0
// and white -> amplitude. Image row 0 (top) becomes terrain row 0 (the
// -Z edge); the footprint is square (size x size), so a non-square image
// is stretched to fit. Invalid image -> invalid (empty) Heightmap.
// Non-positive/non-finite size falls back to 40; non-finite amplitude to 0.
Heightmap heightmapFromImage(const TextureImage& image, float size,
                             float amplitude);

// Load a heightmap image file (PPM/TGA via loadImageFile; PNG/JPEG are
// rejected by that loader with its own error message). On success returns
// true, fills `out`, and clears `error`. On failure returns false, sets
// `error` to the reason, and leaves `out` untouched.
bool loadHeightmapFile(const std::string& path, float size, float amplitude,
                       Heightmap& out, std::string& error);

// Triangulated grid mesh for the heightmap (name "terrain").
// Winding matches makePlane: front faces point +Y (CCW seen from above).
// Smooth vertex normals from the full-resolution height gradient (central
// differences on the grid, even when lodStep decimates the vertices).
// UVs run 0..1 across the patch: u increases with +X, v increases with
// +Z (v=0 at the -Z edge, v=1 at the +Z edge, like makePlane).
// Vertex colors (linear-space values, meant to multiply the material
// albedo) blend by normalized height (min..max of this map) and slope:
// low sand -> grass -> darker high grass -> snow near the top, with
// steep slopes overridden toward gray-brown rock (snow does not stick
// to cliffs). Because height is normalized per-map, even a low hill
// gets the full palette; scale amplitude if that is not wanted.
// lodStep >= 1 decimates the grid (1 = every sample); the last row and
// column are always included, so the footprint never shrinks. There is
// no skirt and no crack stitching between different lodSteps.
// Invalid map or width/depth < 2 -> empty mesh (name still "terrain").
Mesh makeTerrainMesh(const Heightmap& heightmap, int lodStep = 1);

// ---- Physics helpers -------------------------------------------------------
// Ground height under a world position (its Y is ignored).
// Same as heightmap.sampleHeight(position.x, position.z); 0 when invalid.
float terrainGroundHeight(const Heightmap& heightmap, Vec3 position);

// Keep a sphere/capsule resting on the terrain. `position` is the body
// center and `radius` the distance from the center to its bottom (sphere
// radius, or capsule halfHeight + radius). If the bottom is below (or
// within 1e-4 of) the terrain height sampled under the center, the body
// is pushed straight up so the bottom rests on the surface, a downward
// verticalVelocity is zeroed, and true ("grounded") is returned.
// Otherwise nothing changes and false is returned.
// Deliberately simple: a single height sample under the center, vertical
// push-out only. No slope sliding/friction, no sideways push-out (a body
// can intersect a steep uphill slope beside its center), and no tunneling
// protection for fast fallers -- integrate gravity/movement in the caller
// with small enough steps. Invalid heightmap / non-finite position ->
// false, inputs untouched. Negative radius is treated as 0.
bool resolveTerrainCollision(const Heightmap& heightmap, Vec3& position,
                             float radius, float& verticalVelocity);

} // namespace engine
