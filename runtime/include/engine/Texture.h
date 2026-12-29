#pragma once
#include "engine/Math.h"
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

// ---- Texture system (v0.5) -------------------------------------------------
// Dependency-free image loading + CPU mip chain + bilinear sampling.
//
// Supported formats (honest subset, everything else errors with a reason):
//  - PPM: binary P6 and ASCII P3, maxval scaled to 8-bit, '#' comments.
//  - TGA: uncompressed (type 2 truecolor, 3 grayscale) and RLE
//    (type 10 truecolor, 11 grayscale), 24/32-bit color, 8-bit gray,
//    both origin orientations. Colormapped TGA is rejected.
// PNG/JPEG are NOT supported yet (no decoder); loaders say so explicitly.
//
// Color space: albedo textures are sRGB by default (`srgb = true`).
// PBR shading decodes sRGB -> linear before lighting (software renderer
// and GLSL use the exact piecewise sRGB curve). The Lambert fallback is
// display-space and uses texels as-is. Set srgb=false for data textures
// that are already linear. GL upload uses RGBA8 + manual decode in the
// shader (not SRGB8_ALPHA8) so both renderers match exactly.
//
// UV convention: v=0 is the TOP row of the image (image row 0), matching
// glTF TEXCOORD_0. Sampling wraps (repeat) on both axes. The GL upload
// flips rows so GL's v=0-at-bottom addressing samples the same texels.

float srgbToLinear(float c);
float linearToSrgb(float c);

struct TextureImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // tightly packed RGBA8, row 0 = top
    bool valid() const {
        return width > 0 && height > 0 &&
               rgba.size() == static_cast<std::size_t>(width) * height * 4;
    }
};

struct ImageLoadResult {
    bool ok = false;
    TextureImage image;
    std::string error; // honest reason when !ok
};

// Decode from memory (format sniffed by magic bytes, not extension).
ImageLoadResult decodeImage(const std::uint8_t* data, std::size_t size,
                            const std::string& sourceName = "memory");
// Load from a file path (.ppm/.tga; other extensions error honestly).
ImageLoadResult loadImageFile(const std::string& path);

struct Texture {
    std::string name;
    bool srgb = true;
    std::uint64_t uid = 0;     // assigned by Scene::addTexture when 0
    std::uint64_t version = 1; // bump when pixels change (GL cache key)
    std::vector<TextureImage> mips; // mips[0] = base level

    bool valid() const { return !mips.empty() && mips[0].valid(); }
    int width() const { return valid() ? mips[0].width : 0; }
    int height() const { return valid() ? mips[0].height : 0; }
    int mipCount() const { return static_cast<int>(mips.size()); }

    // Bilinear sample with repeat wrap. `lod` selects/blends mip levels
    // (trilinear). Returns raw texel values in [0,1] (still sRGB-encoded
    // when srgb=true); use sampleLinear for shading.
    Vec3 sample(float u, float v, float lod = 0.0f) const;
    // Sample decoded to linear space (identity when srgb=false).
    Vec3 sampleLinear(float u, float v, float lod = 0.0f) const;
};

// Build a texture from a base image, generating the full mip chain
// (box filter averaged in linear space, re-encoded when srgb).
Texture makeTexture(TextureImage base, std::string name = {}, bool srgb = true);

// Procedural textures for demos/tests (sRGB albedo).
Texture makeCheckerTexture(int size = 256, int cells = 8,
                           Vec3 colorA = {0.9f, 0.9f, 0.9f},
                           Vec3 colorB = {0.15f, 0.35f, 0.65f},
                           std::string name = "checker");
Texture makeGradientTexture(int width = 256, int height = 256,
                            Vec3 top = {0.9f, 0.55f, 0.2f},
                            Vec3 bottom = {0.2f, 0.3f, 0.8f},
                            std::string name = "gradient");

} // namespace engine
