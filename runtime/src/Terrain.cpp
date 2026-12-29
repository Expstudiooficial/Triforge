#include "engine/Terrain.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace engine {
namespace {

bool finite(float v) { return std::isfinite(v); }

float sanitizeSize(float size) {
    return (finite(size) && size > 0.0f) ? size : 40.0f;
}
float sanitizeAmplitude(float amplitude) {
    return finite(amplitude) ? amplitude : 0.0f;
}

float smoothstep(float edge0, float edge1, float x) {
    float t = clampf((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Vec3 mixColor(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

// Deterministic integer lattice hash -> [0, 1). splitmix32-style finalizer
// over the mixed coordinates; pure uint32 arithmetic, platform-stable.
float latticeValue(int ix, int iz, std::uint32_t seed, int octave) {
    std::uint32_t h = seed + 0x9E3779B9u * static_cast<std::uint32_t>(octave + 1);
    h ^= static_cast<std::uint32_t>(ix) * 0x85EBCA6Bu;
    h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    h ^= static_cast<std::uint32_t>(iz) * 0x27D4EB2Fu;
    h = (h ^ (h >> 15)) * 0x165667B1u;
    h ^= h >> 16;
    // Top 24 bits -> [0, 1) with exact float representation.
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

// Value noise at continuous lattice coordinates, smoothstep interpolation
// (C1-continuous, so normals do not crease at lattice lines).
float valueNoise(float x, float z, std::uint32_t seed, int octave) {
    int ix = static_cast<int>(std::floor(x));
    int iz = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(ix);
    float fz = z - static_cast<float>(iz);
    float sx = fx * fx * (3.0f - 2.0f * fx);
    float sz = fz * fz * (3.0f - 2.0f * fz);
    float v00 = latticeValue(ix, iz, seed, octave);
    float v10 = latticeValue(ix + 1, iz, seed, octave);
    float v01 = latticeValue(ix, iz + 1, seed, octave);
    float v11 = latticeValue(ix + 1, iz + 1, seed, octave);
    float top = v00 + (v10 - v00) * sx;
    float bottom = v01 + (v11 - v01) * sx;
    return top + (bottom - top) * sz;
}

// Linear-space palette (roughly the sRGB colors noted, decoded).
const Vec3 kSand{0.54f, 0.45f, 0.22f};      // sRGB ~(0.76, 0.70, 0.50)
const Vec3 kGrass{0.10f, 0.26f, 0.05f};     // sRGB ~(0.35, 0.55, 0.25)
const Vec3 kHighGrass{0.03f, 0.12f, 0.03f}; // sRGB ~(0.20, 0.38, 0.18)
const Vec3 kRock{0.17f, 0.13f, 0.11f};      // sRGB ~(0.45, 0.40, 0.36)
const Vec3 kSnow{0.89f, 0.91f, 0.95f};      // sRGB ~(0.95, 0.96, 0.98)

Vec3 terrainColor(float normalizedHeight, Vec3 normal) {
    float t = clampf(normalizedHeight, 0.0f, 1.0f);
    Vec3 color = mixColor(kSand, kGrass, smoothstep(0.05f, 0.25f, t));
    color = mixColor(color, kHighGrass, smoothstep(0.45f, 0.75f, t));
    color = mixColor(color, kSnow, smoothstep(0.78f, 0.92f, t));
    // 1 - ny is 0 flat, ~0.13 at 30 degrees, ~0.29 at 45, 0.5 at 60:
    // rock starts showing around 28 degrees and fully covers ~48+.
    float rock = smoothstep(0.12f, 0.35f, 1.0f - clampf(normal.y, 0.0f, 1.0f));
    return mixColor(color, kRock, rock);
}

// Grid-gradient normal at a grid node (central differences, clamped
// indices with the denominator adjusted so ramps stay exact at borders).
Vec3 gridNormal(const Heightmap& hm, int col, int row) {
    int xl = std::max(col - 1, 0);
    int xr = std::min(col + 1, hm.width - 1);
    int zl = std::max(row - 1, 0);
    int zr = std::min(row + 1, hm.depth - 1);
    float cellX = hm.sizeX / static_cast<float>(hm.width - 1);
    float cellZ = hm.sizeZ / static_cast<float>(hm.depth - 1);
    float dhdx = (xr > xl)
                     ? (hm.heightAtGrid(xr, row) - hm.heightAtGrid(xl, row)) /
                           (static_cast<float>(xr - xl) * cellX)
                     : 0.0f;
    float dhdz = (zr > zl)
                     ? (hm.heightAtGrid(col, zr) - hm.heightAtGrid(col, zl)) /
                           (static_cast<float>(zr - zl) * cellZ)
                     : 0.0f;
    return Vec3{-dhdx, 1.0f, -dhdz}.normalized();
}

} // namespace

bool Heightmap::valid() const {
    if (width < 1 || depth < 1) return false;
    if (!finite(sizeX) || !finite(sizeZ) || sizeX <= 0.0f || sizeZ <= 0.0f)
        return false;
    if (heights.size() !=
        static_cast<std::size_t>(width) * static_cast<std::size_t>(depth))
        return false;
    for (float h : heights)
        if (!finite(h)) return false;
    return true;
}

float Heightmap::heightAtGrid(int x, int z) const {
    if (width < 1 || depth < 1 ||
        heights.size() !=
            static_cast<std::size_t>(width) * static_cast<std::size_t>(depth))
        return 0.0f;
    int cx = std::clamp(x, 0, width - 1);
    int cz = std::clamp(z, 0, depth - 1);
    return heights[static_cast<std::size_t>(cz) *
                       static_cast<std::size_t>(width) +
                   static_cast<std::size_t>(cx)];
}

float Heightmap::sampleHeight(float worldX, float worldZ) const {
    if (!valid() || !finite(worldX) || !finite(worldZ)) return 0.0f;
    // World -> fractional grid coordinates, clamped to the patch.
    float gx = (worldX + sizeX * 0.5f) / sizeX *
               static_cast<float>(width - 1);
    float gz = (worldZ + sizeZ * 0.5f) / sizeZ *
               static_cast<float>(depth - 1);
    gx = clampf(gx, 0.0f, static_cast<float>(width - 1));
    gz = clampf(gz, 0.0f, static_cast<float>(depth - 1));
    int x0 = static_cast<int>(std::floor(gx));
    int z0 = static_cast<int>(std::floor(gz));
    int x1 = std::min(x0 + 1, width - 1);
    int z1 = std::min(z0 + 1, depth - 1);
    float fx = gx - static_cast<float>(x0);
    float fz = gz - static_cast<float>(z0);
    float h00 = heightAtGrid(x0, z0);
    float h10 = heightAtGrid(x1, z0);
    float h01 = heightAtGrid(x0, z1);
    float h11 = heightAtGrid(x1, z1);
    float top = h00 + (h10 - h00) * fx;
    float bottom = h01 + (h11 - h01) * fx;
    return top + (bottom - top) * fz;
}

Vec3 Heightmap::sampleNormal(float worldX, float worldZ) const {
    if (!valid() || !finite(worldX) || !finite(worldZ)) return {0, 1, 0};
    float stepX = (width > 1) ? sizeX / static_cast<float>(width - 1) : sizeX;
    float stepZ = (depth > 1) ? sizeZ / static_cast<float>(depth - 1) : sizeZ;
    float loX = -sizeX * 0.5f, hiX = sizeX * 0.5f;
    float loZ = -sizeZ * 0.5f, hiZ = sizeZ * 0.5f;
    // Clamp the probe points into the patch and divide by the actual
    // probe distance, so edge normals keep the true slope.
    float x0 = clampf(worldX - stepX, loX, hiX);
    float x1 = clampf(worldX + stepX, loX, hiX);
    float z0 = clampf(worldZ - stepZ, loZ, hiZ);
    float z1 = clampf(worldZ + stepZ, loZ, hiZ);
    float dhdx = (x1 > x0)
                     ? (sampleHeight(x1, worldZ) - sampleHeight(x0, worldZ)) /
                           (x1 - x0)
                     : 0.0f;
    float dhdz = (z1 > z0)
                     ? (sampleHeight(worldX, z1) - sampleHeight(worldX, z0)) /
                           (z1 - z0)
                     : 0.0f;
    return Vec3{-dhdx, 1.0f, -dhdz}.normalized();
}

float Heightmap::minHeight() const {
    if (!valid()) return 0.0f;
    return *std::min_element(heights.begin(), heights.end());
}

float Heightmap::maxHeight() const {
    if (!valid()) return 0.0f;
    return *std::max_element(heights.begin(), heights.end());
}

Heightmap makeProceduralHeightmap(int resolution, float size, float amplitude,
                                  std::uint32_t seed, int octaves) {
    Heightmap hm;
    hm.width = hm.depth = std::clamp(resolution, 2, 2049);
    hm.sizeX = hm.sizeZ = sanitizeSize(size);
    amplitude = sanitizeAmplitude(amplitude);
    octaves = std::clamp(octaves, 1, 10);
    hm.heights.resize(static_cast<std::size_t>(hm.width) *
                      static_cast<std::size_t>(hm.depth));

    constexpr float kBaseCells = 4.0f; // lattice cells across at octave 0
    for (int row = 0; row < hm.depth; ++row) {
        float v = static_cast<float>(row) / static_cast<float>(hm.depth - 1);
        for (int col = 0; col < hm.width; ++col) {
            float u =
                static_cast<float>(col) / static_cast<float>(hm.width - 1);

            float sum = 0.0f, norm = 0.0f, amp = 1.0f, freq = kBaseCells;
            for (int octave = 0; octave < octaves; ++octave) {
                sum += amp * valueNoise(u * freq, v * freq, seed, octave);
                norm += amp;
                amp *= 0.5f;
                freq *= 2.0f;
            }
            float fbm = sum / norm; // [0, 1)

            // Edge falloff: 1 in the inner patch, smoothstep to 0 at the
            // rim (Chebyshev distance, so the falloff follows the square
            // border). Rim heights are exactly 0.
            float nx = std::fabs(u * 2.0f - 1.0f);
            float nz = std::fabs(v * 2.0f - 1.0f);
            float d = std::max(nx, nz); // 0 center, 1 at border
            float falloff = 1.0f - smoothstep(0.55f, 1.0f, d);

            hm.heights[static_cast<std::size_t>(row) *
                           static_cast<std::size_t>(hm.width) +
                       static_cast<std::size_t>(col)] =
                amplitude * fbm * falloff;
        }
    }
    return hm;
}

Heightmap heightmapFromImage(const TextureImage& image, float size,
                             float amplitude) {
    Heightmap hm;
    if (!image.valid()) return hm; // invalid/empty, per header contract
    hm.width = image.width;
    hm.depth = image.height;
    hm.sizeX = hm.sizeZ = sanitizeSize(size);
    amplitude = sanitizeAmplitude(amplitude);
    hm.heights.resize(static_cast<std::size_t>(hm.width) *
                      static_cast<std::size_t>(hm.depth));
    for (std::size_t i = 0; i < hm.heights.size(); ++i) {
        const std::uint8_t* px = &image.rgba[i * 4];
        float luminance = (0.2126f * static_cast<float>(px[0]) +
                           0.7152f * static_cast<float>(px[1]) +
                           0.0722f * static_cast<float>(px[2])) /
                          255.0f;
        hm.heights[i] = luminance * amplitude;
    }
    return hm;
}

bool loadHeightmapFile(const std::string& path, float size, float amplitude,
                       Heightmap& out, std::string& error) {
    if (!finite(size) || size <= 0.0f) {
        error = "heightmap size must be positive (got " +
                std::to_string(size) + ") for '" + path + "'";
        return false;
    }
    if (!finite(amplitude)) {
        error = "heightmap amplitude must be finite for '" + path + "'";
        return false;
    }
    ImageLoadResult result = loadImageFile(path);
    if (!result.ok) {
        error = result.error;
        return false;
    }
    Heightmap hm = heightmapFromImage(result.image, size, amplitude);
    if (!hm.valid()) {
        error = "heightmap image '" + path + "' produced no usable heights";
        return false;
    }
    out = std::move(hm);
    error.clear();
    return true;
}

Mesh makeTerrainMesh(const Heightmap& heightmap, int lodStep) {
    Mesh mesh;
    mesh.name = "terrain";
    if (!heightmap.valid() || heightmap.width < 2 || heightmap.depth < 2)
        return mesh;
    lodStep = std::max(lodStep, 1);

    // Sampled grid lines; the last row/column is always appended so the
    // footprint is preserved even when lodStep does not divide the grid.
    auto sampledLines = [lodStep](int count) {
        std::vector<int> lines;
        for (int i = 0; i < count; i += lodStep) lines.push_back(i);
        if (lines.back() != count - 1) lines.push_back(count - 1);
        return lines;
    };
    std::vector<int> cols = sampledLines(heightmap.width);
    std::vector<int> rows = sampledLines(heightmap.depth);

    float minH = heightmap.minHeight();
    float range = heightmap.maxHeight() - minH;

    mesh.vertices.reserve(cols.size() * rows.size());
    for (int row : rows) {
        float v = static_cast<float>(row) /
                  static_cast<float>(heightmap.depth - 1);
        float z = -heightmap.sizeZ * 0.5f + v * heightmap.sizeZ;
        for (int col : cols) {
            float u = static_cast<float>(col) /
                      static_cast<float>(heightmap.width - 1);
            float x = -heightmap.sizeX * 0.5f + u * heightmap.sizeX;
            float h = heightmap.heightAtGrid(col, row);
            Vec3 normal = gridNormal(heightmap, col, row);
            float t = (range > 0.0f) ? (h - minH) / range : 0.0f;

            Vertex vertex;
            vertex.position = {x, h, z};
            vertex.normal = normal;
            vertex.uv = {u, v};
            vertex.color = terrainColor(t, normal);
            mesh.vertices.push_back(vertex);
        }
    }

    auto stride = static_cast<std::uint32_t>(cols.size());
    mesh.indices.reserve((cols.size() - 1) * (rows.size() - 1) * 6);
    for (std::size_t r = 0; r + 1 < rows.size(); ++r) {
        for (std::size_t c = 0; c + 1 < cols.size(); ++c) {
            // a = (col, row) at (-X,-Z) corner of the cell, b = +X,
            // cIdx = +Z, d = (+X,+Z). Triangles (a, cIdx, d) and
            // (a, d, b) face +Y, matching makePlane's orientation.
            auto a = static_cast<std::uint32_t>(r) * stride +
                     static_cast<std::uint32_t>(c);
            std::uint32_t b = a + 1;
            std::uint32_t cIdx = a + stride;
            std::uint32_t d = cIdx + 1;
            mesh.indices.insert(mesh.indices.end(), {a, cIdx, d, a, d, b});
        }
    }
    return mesh;
}

float terrainGroundHeight(const Heightmap& heightmap, Vec3 position) {
    return heightmap.sampleHeight(position.x, position.z);
}

bool resolveTerrainCollision(const Heightmap& heightmap, Vec3& position,
                             float radius, float& verticalVelocity) {
    if (!heightmap.valid() || !finite(position.x) || !finite(position.y) ||
        !finite(position.z) || !finite(radius))
        return false;
    float r = std::max(radius, 0.0f);
    float ground = heightmap.sampleHeight(position.x, position.z);
    float restY = ground + r;
    constexpr float kContactEpsilon = 1e-4f;
    if (position.y > restY + kContactEpsilon) return false;
    position.y = restY;
    if (verticalVelocity < 0.0f) verticalVelocity = 0.0f;
    return true;
}

} // namespace engine
