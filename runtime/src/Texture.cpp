#include "engine/Texture.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace engine {

float srgbToLinear(float c) {
    c = clampf(c, 0.0f, 1.0f);
    return c <= 0.04045f ? c / 12.92f
                         : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
float linearToSrgb(float c) {
    c = clampf(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f
                           : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

namespace {

bool endsWithCI(const std::string& s, const char* suffix) {
    std::size_t n = std::strlen(suffix);
    if (s.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        char a = s[s.size() - n + i], b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

// ---- PPM (P6 binary / P3 ASCII) -------------------------------------------
struct PpmReader {
    const std::uint8_t* p;
    const std::uint8_t* end;
    void skipSpaceAndComments() {
        for (;;) {
            while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
                ++p;
            if (p < end && *p == '#') {
                while (p < end && *p != '\n') ++p;
                continue;
            }
            break;
        }
    }
    bool readInt(int& out) {
        skipSpaceAndComments();
        if (p >= end || *p < '0' || *p > '9') return false;
        long v = 0;
        while (p < end && *p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
        out = static_cast<int>(v);
        return true;
    }
};

ImageLoadResult decodePpm(const std::uint8_t* data, std::size_t size, bool binary) {
    ImageLoadResult result;
    PpmReader r{data + 2, data + size};
    int w = 0, h = 0, maxVal = 0;
    if (!r.readInt(w) || !r.readInt(h) || !r.readInt(maxVal) || w <= 0 || h <= 0 ||
        maxVal <= 0 || maxVal > 65535) {
        result.error = "PPM header invalid (width/height/maxval)";
        return result;
    }
    if (w > 16384 || h > 16384) {
        result.error = "PPM dimensions unreasonably large";
        return result;
    }
    result.image.width = w;
    result.image.height = h;
    result.image.rgba.resize(static_cast<std::size_t>(w) * h * 4);
    auto scale = [maxVal](int v) {
        return static_cast<std::uint8_t>(
            std::min(255, (v * 255 + maxVal / 2) / maxVal));
    };
    std::size_t pixels = static_cast<std::size_t>(w) * h;
    if (binary) {
        // Exactly one whitespace byte separates header from raster.
        if (r.p < r.end && (*r.p == ' ' || *r.p == '\t' || *r.p == '\n' || *r.p == '\r'))
            ++r.p;
        int bytesPerSample = maxVal > 255 ? 2 : 1;
        std::size_t needed = pixels * 3 * static_cast<std::size_t>(bytesPerSample);
        if (static_cast<std::size_t>(r.end - r.p) < needed) {
            result.error = "PPM raster truncated";
            result.image = {};
            return result;
        }
        for (std::size_t i = 0; i < pixels; ++i) {
            for (int c = 0; c < 3; ++c) {
                int v;
                if (bytesPerSample == 2) { // big-endian per spec
                    v = (r.p[0] << 8) | r.p[1];
                    r.p += 2;
                } else {
                    v = *r.p++;
                }
                result.image.rgba[i * 4 + c] = scale(v);
            }
            result.image.rgba[i * 4 + 3] = 255;
        }
    } else {
        for (std::size_t i = 0; i < pixels; ++i) {
            for (int c = 0; c < 3; ++c) {
                int v = 0;
                if (!r.readInt(v)) {
                    result.error = "PPM ASCII raster truncated";
                    result.image = {};
                    return result;
                }
                result.image.rgba[i * 4 + c] = scale(v);
            }
            result.image.rgba[i * 4 + 3] = 255;
        }
    }
    result.ok = true;
    return result;
}

// ---- TGA (types 2/3 uncompressed, 10/11 RLE) -------------------------------
ImageLoadResult decodeTga(const std::uint8_t* data, std::size_t size) {
    ImageLoadResult result;
    if (size < 18) {
        result.error = "TGA file too small for header";
        return result;
    }
    int idLength = data[0];
    int colorMapType = data[1];
    int imageType = data[2];
    int w = data[12] | (data[13] << 8);
    int h = data[14] | (data[15] << 8);
    int bpp = data[16];
    int descriptor = data[17];
    if (colorMapType != 0) {
        result.error = "colormapped TGA not supported";
        return result;
    }
    bool rle = imageType == 10 || imageType == 11;
    bool gray = imageType == 3 || imageType == 11;
    if (imageType != 2 && imageType != 3 && !rle) {
        result.error = "unsupported TGA image type " + std::to_string(imageType) +
                       " (supported: 2, 3, 10, 11)";
        return result;
    }
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) {
        result.error = "TGA dimensions invalid";
        return result;
    }
    if (gray ? bpp != 8 : (bpp != 24 && bpp != 32)) {
        result.error = "unsupported TGA bits-per-pixel " + std::to_string(bpp);
        return result;
    }
    std::size_t offset = 18 + static_cast<std::size_t>(idLength);
    if (offset > size) {
        result.error = "TGA ID field truncated";
        return result;
    }
    int bytesPerPixel = bpp / 8;
    std::size_t pixels = static_cast<std::size_t>(w) * h;
    std::vector<std::uint8_t> raw(pixels * 4);
    auto storePixel = [&](std::size_t index, const std::uint8_t* src) {
        std::uint8_t* dst = &raw[index * 4];
        if (gray) {
            dst[0] = dst[1] = dst[2] = src[0];
            dst[3] = 255;
        } else {
            dst[0] = src[2]; // BGR(A) -> RGB(A)
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = bytesPerPixel == 4 ? src[3] : 255;
        }
    };
    if (!rle) {
        if (offset + pixels * static_cast<std::size_t>(bytesPerPixel) > size) {
            result.error = "TGA raster truncated";
            return result;
        }
        for (std::size_t i = 0; i < pixels; ++i)
            storePixel(i, data + offset + i * static_cast<std::size_t>(bytesPerPixel));
    } else {
        std::size_t written = 0;
        std::size_t p = offset;
        while (written < pixels) {
            if (p >= size) {
                result.error = "TGA RLE stream truncated";
                return result;
            }
            int header = data[p++];
            int count = (header & 0x7F) + 1;
            if (header & 0x80) { // run packet
                if (p + static_cast<std::size_t>(bytesPerPixel) > size) {
                    result.error = "TGA RLE run packet truncated";
                    return result;
                }
                for (int i = 0; i < count && written < pixels; ++i)
                    storePixel(written++, data + p);
                p += static_cast<std::size_t>(bytesPerPixel);
            } else { // raw packet
                if (p + static_cast<std::size_t>(count * bytesPerPixel) > size) {
                    result.error = "TGA RLE raw packet truncated";
                    return result;
                }
                for (int i = 0; i < count && written < pixels; ++i) {
                    storePixel(written++, data + p);
                    p += static_cast<std::size_t>(bytesPerPixel);
                }
            }
        }
    }
    // Descriptor bit 5: rows stored top-to-bottom; otherwise bottom-up.
    // Bit 4: right-to-left columns.
    bool topOrigin = (descriptor & 0x20) != 0;
    bool rightOrigin = (descriptor & 0x10) != 0;
    result.image.width = w;
    result.image.height = h;
    result.image.rgba.resize(pixels * 4);
    for (int y = 0; y < h; ++y) {
        int srcY = topOrigin ? y : (h - 1 - y);
        for (int x = 0; x < w; ++x) {
            int srcX = rightOrigin ? (w - 1 - x) : x;
            std::memcpy(&result.image.rgba[(static_cast<std::size_t>(y) * w + x) * 4],
                        &raw[(static_cast<std::size_t>(srcY) * w + srcX) * 4], 4);
        }
    }
    result.ok = true;
    return result;
}

} // namespace

ImageLoadResult decodeImage(const std::uint8_t* data, std::size_t size,
                            const std::string& sourceName) {
    ImageLoadResult result;
    if (!data || size < 2) {
        result.error = "image data empty: " + sourceName;
        return result;
    }
    if (data[0] == 'P' && (data[1] == '6' || data[1] == '3'))
        return decodePpm(data, size, data[1] == '6');
    if (size >= 8 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' &&
        data[3] == 'G') {
        result.error = "PNG textures not supported yet (no decoder): " + sourceName;
        return result;
    }
    if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        result.error = "JPEG textures not supported yet (no decoder): " + sourceName;
        return result;
    }
    // TGA has no magic; try it and let its validation speak.
    ImageLoadResult tga = decodeTga(data, size);
    if (!tga.ok)
        tga.error = "unrecognized image format (" + tga.error + "): " + sourceName;
    return tga;
}

ImageLoadResult loadImageFile(const std::string& path) {
    ImageLoadResult result;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        result.error = "cannot open image file: " + path;
        return result;
    }
    std::vector<std::uint8_t> bytes;
    std::uint8_t buf[16384];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
        bytes.insert(bytes.end(), buf, buf + n);
    std::fclose(f);
    if (!endsWithCI(path, ".ppm") && !endsWithCI(path, ".tga") &&
        !endsWithCI(path, ".png") && !endsWithCI(path, ".jpg") &&
        !endsWithCI(path, ".jpeg")) {
        result.error = "unsupported image extension (supported: .ppm, .tga): " + path;
        return result;
    }
    return decodeImage(bytes.data(), bytes.size(), path);
}

// ---- Texture sampling + mips ----------------------------------------------
namespace {
float wrap01(float t) { return t - std::floor(t); }

Vec3 sampleLevel(const TextureImage& img, float u, float v) {
    // Texel centers at (i+0.5)/size; v=0 is the top row.
    float x = wrap01(u) * img.width - 0.5f;
    float y = wrap01(v) * img.height - 0.5f;
    int x0 = static_cast<int>(std::floor(x));
    int y0 = static_cast<int>(std::floor(y));
    float fx = x - x0, fy = y - y0;
    auto texel = [&](int tx, int ty) {
        tx = ((tx % img.width) + img.width) % img.width;
        ty = ((ty % img.height) + img.height) % img.height;
        const std::uint8_t* p =
            &img.rgba[(static_cast<std::size_t>(ty) * img.width + tx) * 4];
        return Vec3{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f};
    };
    Vec3 top = texel(x0, y0) * (1 - fx) + texel(x0 + 1, y0) * fx;
    Vec3 bottom = texel(x0, y0 + 1) * (1 - fx) + texel(x0 + 1, y0 + 1) * fx;
    return top * (1 - fy) + bottom * fy;
}
} // namespace

Vec3 Texture::sample(float u, float v, float lod) const {
    if (!valid()) return {1, 0, 1}; // magenta = missing texture, visible bug
    float maxLod = static_cast<float>(mips.size() - 1);
    float clamped = clampf(lod, 0.0f, maxLod);
    int level = static_cast<int>(std::floor(clamped));
    float frac = clamped - level;
    Vec3 a = sampleLevel(mips[static_cast<std::size_t>(level)], u, v);
    if (frac <= 0.0f || level >= static_cast<int>(mips.size()) - 1) return a;
    Vec3 b = sampleLevel(mips[static_cast<std::size_t>(level) + 1], u, v);
    return a * (1 - frac) + b * frac;
}

Vec3 Texture::sampleLinear(float u, float v, float lod) const {
    Vec3 c = sample(u, v, lod);
    if (!srgb) return c;
    return {srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z)};
}

Texture makeTexture(TextureImage base, std::string name, bool srgb) {
    Texture tex;
    tex.name = std::move(name);
    tex.srgb = srgb;
    if (!base.valid()) return tex;
    tex.mips.push_back(std::move(base));
    while (tex.mips.back().width > 1 || tex.mips.back().height > 1) {
        const TextureImage& src = tex.mips.back();
        TextureImage dst;
        dst.width = std::max(1, src.width / 2);
        dst.height = std::max(1, src.height / 2);
        dst.rgba.resize(static_cast<std::size_t>(dst.width) * dst.height * 4);
        for (int y = 0; y < dst.height; ++y) {
            for (int x = 0; x < dst.width; ++x) {
                // Box filter over the 2x2 block, averaged in linear space.
                Vec3 sum{};
                float alpha = 0;
                int count = 0;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        int sx = std::min(src.width - 1, x * 2 + dx);
                        int sy = std::min(src.height - 1, y * 2 + dy);
                        const std::uint8_t* p =
                            &src.rgba[(static_cast<std::size_t>(sy) * src.width + sx) * 4];
                        Vec3 c{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f};
                        if (srgb)
                            c = {srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z)};
                        sum += c;
                        alpha += p[3] / 255.0f;
                        ++count;
                    }
                }
                sum = sum / static_cast<float>(count);
                if (srgb)
                    sum = {linearToSrgb(sum.x), linearToSrgb(sum.y), linearToSrgb(sum.z)};
                std::uint8_t* d =
                    &dst.rgba[(static_cast<std::size_t>(y) * dst.width + x) * 4];
                d[0] = static_cast<std::uint8_t>(clampf(sum.x, 0, 1) * 255 + 0.5f);
                d[1] = static_cast<std::uint8_t>(clampf(sum.y, 0, 1) * 255 + 0.5f);
                d[2] = static_cast<std::uint8_t>(clampf(sum.z, 0, 1) * 255 + 0.5f);
                d[3] = static_cast<std::uint8_t>(
                    clampf(alpha / count, 0, 1) * 255 + 0.5f);
            }
        }
        tex.mips.push_back(std::move(dst));
    }
    return tex;
}

Texture makeCheckerTexture(int size, int cells, Vec3 colorA, Vec3 colorB,
                           std::string name) {
    TextureImage img;
    img.width = img.height = std::max(1, size);
    img.rgba.resize(static_cast<std::size_t>(img.width) * img.height * 4);
    int cellPx = std::max(1, img.width / std::max(1, cells));
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            Vec3 c = ((x / cellPx) + (y / cellPx)) % 2 == 0 ? colorA : colorB;
            std::uint8_t* p =
                &img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4];
            p[0] = static_cast<std::uint8_t>(clampf(c.x, 0, 1) * 255 + 0.5f);
            p[1] = static_cast<std::uint8_t>(clampf(c.y, 0, 1) * 255 + 0.5f);
            p[2] = static_cast<std::uint8_t>(clampf(c.z, 0, 1) * 255 + 0.5f);
            p[3] = 255;
        }
    }
    return makeTexture(std::move(img), std::move(name), true);
}

Texture makeGradientTexture(int width, int height, Vec3 top, Vec3 bottom,
                            std::string name) {
    TextureImage img;
    img.width = std::max(1, width);
    img.height = std::max(1, height);
    img.rgba.resize(static_cast<std::size_t>(img.width) * img.height * 4);
    for (int y = 0; y < img.height; ++y) {
        float t = img.height > 1 ? static_cast<float>(y) / (img.height - 1) : 0;
        Vec3 c = top * (1 - t) + bottom * t;
        for (int x = 0; x < img.width; ++x) {
            std::uint8_t* p =
                &img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4];
            p[0] = static_cast<std::uint8_t>(clampf(c.x, 0, 1) * 255 + 0.5f);
            p[1] = static_cast<std::uint8_t>(clampf(c.y, 0, 1) * 255 + 0.5f);
            p[2] = static_cast<std::uint8_t>(clampf(c.z, 0, 1) * 255 + 0.5f);
            p[3] = 255;
        }
    }
    return makeTexture(std::move(img), std::move(name), true);
}

} // namespace engine
