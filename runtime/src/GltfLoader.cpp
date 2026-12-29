#include "engine/GltfLoader.h"
#include "engine/Json.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace engine {
namespace {

std::string readFileBytes(const std::string& path, bool& ok) {
    ok = false;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::string data;
    char buf[16384];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
    std::fclose(f);
    ok = true;
    return data;
}

std::string directoryOf(const std::string& path) {
    std::size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? std::string() : path.substr(0, pos);
}
std::string joinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    return dir + "/" + file;
}
bool isAbsolutePath(const std::string& p) {
    if (!p.empty() && (p[0] == '/' || p[0] == '\\')) return true;
    return p.size() > 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':';
}
// Percent-decode a glTF URI path segment (%20 etc.). '+' is literal in paths.
std::string percentDecode(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out += static_cast<char>(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

bool decodeBase64(const std::string& text, std::string& out) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    int acc = 0, bits = 0;
    for (char c : text) {
        if (c == '=' || c == '\n' || c == '\r' || c == ' ' || c == '\t') {
            if (c == '=') break;
            continue;
        }
        int v = value(c);
        if (v < 0) return false;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    return true;
}

float numOr(const Json* obj, const char* key, float fallback) {
    const Json* v = obj ? obj->find(key) : nullptr;
    return (v && v->isNumber()) ? static_cast<float>(v->number) : fallback;
}
int intOr(const Json* obj, const char* key, int fallback) {
    const Json* v = obj ? obj->find(key) : nullptr;
    return (v && v->isNumber()) ? static_cast<int>(v->number) : fallback;
}
bool readVec(const Json* j, float* out, std::size_t count) {
    if (!j || !j->isArray() || j->array.size() < count) return false;
    for (std::size_t i = 0; i < count; ++i) {
        if (!j->array[i].isNumber()) return false;
        out[i] = static_cast<float>(j->array[i].number);
        if (!std::isfinite(out[i])) return false;
    }
    return true;
}

struct MaterialInfo {
    Vec3 baseColor{1, 1, 1};
    float roughness = 1.0f;
    float metallic = 1.0f;
    int albedoTextureId = -1;
};

struct Importer {
    const Json& root;
    std::string baseDir;
    Scene& scene;
    GltfLoadResult& result;
    std::vector<std::string> buffers; // raw bytes per buffer index
    std::vector<MaterialInfo> materials;
    std::vector<int> imageTextures; // image index -> scene texture id (-2 = failed)
    // mesh index -> list of (scene mesh id, material) per primitive
    std::vector<std::vector<std::pair<int, MaterialInfo>>> meshPrimitives;
    std::vector<Entity> nodeEntities;
    std::set<int> visitingNodes;

    Importer(const Json& rootIn, std::string baseDirIn, Scene& sceneIn,
             GltfLoadResult& resultIn)
        : root(rootIn), baseDir(std::move(baseDirIn)), scene(sceneIn), result(resultIn) {}

    void warn(const std::string& msg) { result.warnings.push_back(msg); }
    void error(const std::string& msg) { result.errors.push_back(msg); }

    const Json* arrayAt(const char* key, std::size_t index) const {
        const Json* arr = root.find(key);
        if (!arr || !arr->isArray() || index >= arr->array.size()) return nullptr;
        return &arr->array[index];
    }
    std::size_t arraySize(const char* key) const {
        const Json* arr = root.find(key);
        return (arr && arr->isArray()) ? arr->array.size() : 0;
    }

    bool loadBuffers() {
        std::size_t count = arraySize("buffers");
        buffers.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const Json* buffer = arrayAt("buffers", i);
            std::size_t declared = static_cast<std::size_t>(numOr(buffer, "byteLength", 0));
            const Json* uri = buffer ? buffer->find("uri") : nullptr;
            if (!uri || !uri->isString()) {
                error("buffer " + std::to_string(i) +
                      " has no uri (GLB-embedded buffers are not supported)");
                return false;
            }
            const std::string& u = uri->str;
            const std::string dataPrefix = "data:";
            if (u.rfind(dataPrefix, 0) == 0) {
                std::size_t comma = u.find(',');
                if (comma == std::string::npos ||
                    u.find(";base64", 0) > comma) {
                    error("buffer " + std::to_string(i) + ": only base64 data URIs supported");
                    return false;
                }
                if (!decodeBase64(u.substr(comma + 1), buffers[i])) {
                    error("buffer " + std::to_string(i) + ": invalid base64 data");
                    return false;
                }
            } else {
                std::string rel = percentDecode(u);
                if (isAbsolutePath(rel) || rel.find("://") != std::string::npos) {
                    error("buffer " + std::to_string(i) +
                          ": absolute/remote buffer URI rejected: " + u);
                    return false;
                }
                bool ok = false;
                buffers[i] = readFileBytes(joinPath(baseDir, rel), ok);
                if (!ok) {
                    error("buffer " + std::to_string(i) + ": cannot open " +
                          joinPath(baseDir, rel));
                    return false;
                }
            }
            if (declared > 0 && buffers[i].size() < declared) {
                error("buffer " + std::to_string(i) + ": shorter than declared byteLength");
                return false;
            }
        }
        return true;
    }

    // Resolve an accessor to a byte pointer + stride + count, bounds-checked.
    struct AccessorView {
        const std::uint8_t* data = nullptr;
        std::size_t stride = 0;
        std::size_t count = 0;
        int componentType = 0;
        std::string type;
    };
    bool accessorView(int accessorIndex, AccessorView& out) {
        const Json* acc = arrayAt("accessors", static_cast<std::size_t>(accessorIndex));
        if (!acc || accessorIndex < 0) {
            error("invalid accessor index " + std::to_string(accessorIndex));
            return false;
        }
        if (acc->find("sparse")) {
            warn("sparse accessor " + std::to_string(accessorIndex) + " not supported");
            return false;
        }
        // Normalized integer accessors are accepted here; readers that
        // need floats (UVs) scale them, others reject by componentType.
        int bufferViewIndex = intOr(acc, "bufferView", -1);
        const Json* view = arrayAt("bufferViews", static_cast<std::size_t>(bufferViewIndex));
        if (!view || bufferViewIndex < 0) {
            error("accessor " + std::to_string(accessorIndex) + " has invalid bufferView");
            return false;
        }
        int bufferIndex = intOr(view, "buffer", -1);
        if (bufferIndex < 0 || static_cast<std::size_t>(bufferIndex) >= buffers.size()) {
            error("bufferView " + std::to_string(bufferViewIndex) + " has invalid buffer");
            return false;
        }
        const std::string& bytes = buffers[static_cast<std::size_t>(bufferIndex)];
        std::size_t viewOffset = static_cast<std::size_t>(numOr(view, "byteOffset", 0));
        std::size_t viewLength = static_cast<std::size_t>(numOr(view, "byteLength", 0));
        std::size_t accOffset = static_cast<std::size_t>(numOr(acc, "byteOffset", 0));
        out.count = static_cast<std::size_t>(numOr(acc, "count", 0));
        out.componentType = intOr(acc, "componentType", 0);
        if (const Json* t = acc->find("type"); t && t->isString()) out.type = t->str;

        std::size_t componentSize = 0;
        switch (out.componentType) {
            case 5120: case 5121: componentSize = 1; break; // byte / ubyte
            case 5122: case 5123: componentSize = 2; break; // short / ushort
            case 5125: case 5126: componentSize = 4; break; // uint / float
            default:
                error("accessor " + std::to_string(accessorIndex) +
                      " unsupported componentType " + std::to_string(out.componentType));
                return false;
        }
        std::size_t components = 1;
        if (out.type == "VEC2") components = 2;
        else if (out.type == "VEC3") components = 3;
        else if (out.type == "VEC4") components = 4;
        else if (out.type != "SCALAR") {
            error("accessor " + std::to_string(accessorIndex) + " unsupported type " + out.type);
            return false;
        }
        std::size_t elementSize = componentSize * components;
        std::size_t declaredStride = static_cast<std::size_t>(numOr(view, "byteStride", 0));
        out.stride = declaredStride > 0 ? declaredStride : elementSize;
        if (out.stride < elementSize) {
            error("accessor " + std::to_string(accessorIndex) + " stride smaller than element");
            return false;
        }
        std::size_t start = viewOffset + accOffset;
        if (viewOffset + viewLength > bytes.size() || start > bytes.size() ||
            (out.count > 0 && start + (out.count - 1) * out.stride + elementSize > bytes.size())) {
            error("accessor " + std::to_string(accessorIndex) + " reads past buffer end");
            return false;
        }
        out.data = reinterpret_cast<const std::uint8_t*>(bytes.data()) + start;
        return true;
    }

    bool readFloatVec3(int accessorIndex, std::vector<Vec3>& out) {
        AccessorView view;
        if (!accessorView(accessorIndex, view)) return false;
        if (view.componentType != 5126 || view.type != "VEC3") {
            error("accessor " + std::to_string(accessorIndex) + " expected float VEC3");
            return false;
        }
        out.resize(view.count);
        for (std::size_t i = 0; i < view.count; ++i) {
            float v[3];
            std::memcpy(v, view.data + i * view.stride, sizeof(v));
            if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
                error("non-finite vertex data in accessor " + std::to_string(accessorIndex));
                return false;
            }
            out[i] = {v[0], v[1], v[2]};
        }
        return true;
    }

    bool readFloatVec2(int accessorIndex, std::vector<Vec2>& out) {
        AccessorView view;
        if (!accessorView(accessorIndex, view)) return false;
        if (view.type != "VEC2") {
            error("accessor " + std::to_string(accessorIndex) + " expected VEC2");
            return false;
        }
        out.resize(view.count);
        for (std::size_t i = 0; i < view.count; ++i) {
            const std::uint8_t* p = view.data + i * view.stride;
            float v[2] = {0, 0};
            if (view.componentType == 5126) {
                std::memcpy(v, p, sizeof(v));
            } else if (view.componentType == 5121) { // normalized ubyte UVs
                v[0] = p[0] / 255.0f;
                v[1] = p[1] / 255.0f;
            } else if (view.componentType == 5123) { // normalized ushort UVs
                std::uint16_t raw[2];
                std::memcpy(raw, p, sizeof(raw));
                v[0] = raw[0] / 65535.0f;
                v[1] = raw[1] / 65535.0f;
            } else {
                error("UV accessor " + std::to_string(accessorIndex) +
                      " unsupported componentType " +
                      std::to_string(view.componentType));
                return false;
            }
            if (!std::isfinite(v[0]) || !std::isfinite(v[1])) {
                error("non-finite UV data in accessor " + std::to_string(accessorIndex));
                return false;
            }
            out[i] = {v[0], v[1]};
        }
        return true;
    }

    bool readIndices(int accessorIndex, std::vector<std::uint32_t>& out) {
        AccessorView view;
        if (!accessorView(accessorIndex, view)) return false;
        if (view.type != "SCALAR") {
            error("index accessor " + std::to_string(accessorIndex) + " expected SCALAR");
            return false;
        }
        out.resize(view.count);
        for (std::size_t i = 0; i < view.count; ++i) {
            const std::uint8_t* p = view.data + i * view.stride;
            switch (view.componentType) {
                case 5121: out[i] = *p; break;
                case 5123: { std::uint16_t v; std::memcpy(&v, p, 2); out[i] = v; break; }
                case 5125: { std::uint32_t v; std::memcpy(&v, p, 4); out[i] = v; break; }
                default:
                    error("index accessor " + std::to_string(accessorIndex) +
                          " unsupported componentType " + std::to_string(view.componentType));
                    return false;
            }
        }
        return true;
    }

    bool readFloatScalar(int accessorIndex, std::vector<float>& out) {
        AccessorView view;
        if (!accessorView(accessorIndex, view)) return false;
        if (view.componentType != 5126 || view.type != "SCALAR") {
            error("accessor " + std::to_string(accessorIndex) +
                  " expected float SCALAR");
            return false;
        }
        out.resize(view.count);
        for (std::size_t i = 0; i < view.count; ++i) {
            std::memcpy(&out[i], view.data + i * view.stride, sizeof(float));
            if (!std::isfinite(out[i])) {
                error("non-finite scalar data in accessor " +
                      std::to_string(accessorIndex));
                return false;
            }
        }
        return true;
    }
    bool readFloatVec4(int accessorIndex, std::vector<Quaternion>& out) {
        AccessorView view;
        if (!accessorView(accessorIndex, view)) return false;
        if (view.componentType != 5126 || view.type != "VEC4") {
            error("accessor " + std::to_string(accessorIndex) +
                  " expected float VEC4");
            return false;
        }
        out.resize(view.count);
        for (std::size_t i = 0; i < view.count; ++i) {
            float v[4];
            std::memcpy(v, view.data + i * view.stride, sizeof(v));
            if (!std::isfinite(v[0]) || !std::isfinite(v[1]) ||
                !std::isfinite(v[2]) || !std::isfinite(v[3])) {
                error("non-finite quaternion data in accessor " +
                      std::to_string(accessorIndex));
                return false;
            }
            out[i] = Quaternion{v[3], v[0], v[1], v[2]}.normalized(); // xyzw
        }
        return true;
    }

    // Load one glTF image into the scene texture library (cached).
    // Returns scene texture id or -1 with a warning (never fakes pixels).
    int loadImageTexture(int imageIndex) {
        if (imageIndex < 0 ||
            static_cast<std::size_t>(imageIndex) >= arraySize("images")) {
            warn("texture references invalid image " + std::to_string(imageIndex));
            return -1;
        }
        if (imageTextures.empty())
            imageTextures.assign(arraySize("images"), -2);
        int& cached = imageTextures[static_cast<std::size_t>(imageIndex)];
        if (cached != -2) return cached;
        cached = -1;
        const Json* image = arrayAt("images", static_cast<std::size_t>(imageIndex));
        std::string name = "gltf_image_" + std::to_string(imageIndex);
        if (image) {
            if (const Json* n = image->find("name"); n && n->isString()) name = n->str;
        }
        ImageLoadResult decoded;
        const Json* uri = image ? image->find("uri") : nullptr;
        int bufferViewIndex = image ? intOr(image, "bufferView", -1) : -1;
        if (uri && uri->isString()) {
            const std::string& u = uri->str;
            if (u.rfind("data:", 0) == 0) {
                std::size_t comma = u.find(',');
                std::string bytes;
                if (comma == std::string::npos || u.find(";base64") > comma ||
                    !decodeBase64(u.substr(comma + 1), bytes)) {
                    warn("image " + std::to_string(imageIndex) +
                         ": only base64 data URIs supported");
                    return -1;
                }
                decoded = decodeImage(
                    reinterpret_cast<const std::uint8_t*>(bytes.data()),
                    bytes.size(), name);
            } else {
                std::string rel = percentDecode(u);
                if (isAbsolutePath(rel) || rel.find("://") != std::string::npos) {
                    warn("image " + std::to_string(imageIndex) +
                         ": absolute/remote image URI rejected: " + u);
                    return -1;
                }
                decoded = loadImageFile(joinPath(baseDir, rel));
            }
        } else if (bufferViewIndex >= 0) {
            const Json* view =
                arrayAt("bufferViews", static_cast<std::size_t>(bufferViewIndex));
            int bufferIndex = view ? intOr(view, "buffer", -1) : -1;
            if (!view || bufferIndex < 0 ||
                static_cast<std::size_t>(bufferIndex) >= buffers.size()) {
                warn("image " + std::to_string(imageIndex) + " has invalid bufferView");
                return -1;
            }
            const std::string& bytes = buffers[static_cast<std::size_t>(bufferIndex)];
            std::size_t offset = static_cast<std::size_t>(numOr(view, "byteOffset", 0));
            std::size_t length = static_cast<std::size_t>(numOr(view, "byteLength", 0));
            if (offset + length > bytes.size()) {
                warn("image " + std::to_string(imageIndex) + " bufferView out of range");
                return -1;
            }
            decoded = decodeImage(
                reinterpret_cast<const std::uint8_t*>(bytes.data()) + offset,
                length, name);
        } else {
            warn("image " + std::to_string(imageIndex) + " has neither uri nor bufferView");
            return -1;
        }
        if (!decoded.ok) {
            warn("image " + std::to_string(imageIndex) + " (" + name +
                 ") not loaded: " + decoded.error);
            return -1;
        }
        cached = scene.addTexture(makeTexture(std::move(decoded.image), name, true));
        ++result.textureCount;
        return cached;
    }

    void loadMaterials() {
        std::size_t count = arraySize("materials");
        materials.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const Json* mat = arrayAt("materials", i);
            const Json* pbr = mat ? mat->find("pbrMetallicRoughness") : nullptr;
            if (!pbr) continue;
            float color[4] = {1, 1, 1, 1};
            if (readVec(pbr->find("baseColorFactor"), color, 4)) {
                materials[i].baseColor = {color[0], color[1], color[2]};
                if (color[3] < 1.0f)
                    warn("material " + std::to_string(i) +
                         " alpha < 1 ignored (no transparency yet)");
            }
            materials[i].roughness = clampf(numOr(pbr, "roughnessFactor", 1.0f), 0, 1);
            materials[i].metallic = clampf(numOr(pbr, "metallicFactor", 1.0f), 0, 1);
            if (const Json* baseTex = pbr->find("baseColorTexture")) {
                int texIndex = intOr(baseTex, "index", -1);
                int texCoord = intOr(baseTex, "texCoord", 0);
                if (texCoord != 0)
                    warn("material " + std::to_string(i) + " baseColorTexture texCoord " +
                         std::to_string(texCoord) + " ignored; using TEXCOORD_0");
                const Json* texture =
                    arrayAt("textures", static_cast<std::size_t>(texIndex));
                if (!texture || texIndex < 0) {
                    warn("material " + std::to_string(i) +
                         " baseColorTexture index out of range");
                } else {
                    if (texture->find("sampler"))
                        warn("material " + std::to_string(i) +
                             " sampler wrap/filter ignored (repeat + trilinear)");
                    materials[i].albedoTextureId =
                        loadImageTexture(intOr(texture, "source", -1));
                }
            }
            if (pbr->find("metallicRoughnessTexture"))
                warn("material " + std::to_string(i) +
                     " metallicRoughnessTexture ignored (not supported yet)");
            if (mat && (mat->find("normalTexture") || mat->find("emissiveTexture") ||
                        mat->find("occlusionTexture")))
                warn("material " + std::to_string(i) +
                     " normal/emissive/occlusion texture ignored (not supported yet)");
        }
    }

    bool loadMeshes() {
        std::size_t count = arraySize("meshes");
        meshPrimitives.resize(count);
        for (std::size_t mi = 0; mi < count; ++mi) {
            const Json* mesh = arrayAt("meshes", mi);
            std::string meshName = "gltf_mesh_" + std::to_string(mi);
            if (mesh) {
                if (const Json* n = mesh->find("name"); n && n->isString()) meshName = n->str;
            }
            const Json* prims = mesh ? mesh->find("primitives") : nullptr;
            if (!prims || !prims->isArray() || prims->array.empty()) {
                warn("mesh " + std::to_string(mi) + " has no primitives, skipped");
                continue;
            }
            for (std::size_t pi = 0; pi < prims->array.size(); ++pi) {
                const Json& prim = prims->array[pi];
                int mode = intOr(&prim, "mode", 4);
                if (mode != 4) {
                    warn("mesh " + std::to_string(mi) + " primitive " + std::to_string(pi) +
                         " mode " + std::to_string(mode) +
                         " not supported (only triangles), skipped");
                    continue;
                }
                const Json* attrs = prim.find("attributes");
                int posAccessor = attrs ? intOr(attrs, "POSITION", -1) : -1;
                if (posAccessor < 0) {
                    error("mesh " + std::to_string(mi) + " primitive " + std::to_string(pi) +
                          " missing POSITION attribute");
                    return false;
                }
                std::vector<Vec3> positions;
                if (!readFloatVec3(posAccessor, positions)) return false;

                std::vector<Vec3> normals;
                int normalAccessor = attrs ? intOr(attrs, "NORMAL", -1) : -1;
                if (normalAccessor >= 0) {
                    if (!readFloatVec3(normalAccessor, normals)) return false;
                    if (normals.size() != positions.size()) {
                        error("mesh " + std::to_string(mi) + " NORMAL count != POSITION count");
                        return false;
                    }
                }
                std::vector<Vec2> uvs;
                int uvAccessor = attrs ? intOr(attrs, "TEXCOORD_0", -1) : -1;
                if (uvAccessor >= 0) {
                    if (!readFloatVec2(uvAccessor, uvs)) return false;
                    if (uvs.size() != positions.size()) {
                        error("mesh " + std::to_string(mi) +
                              " TEXCOORD_0 count != POSITION count");
                        return false;
                    }
                }
                if (attrs && (attrs->find("COLOR_0") || attrs->find("TANGENT") ||
                              attrs->find("TEXCOORD_1")))
                    warn("mesh " + std::to_string(mi) +
                         " COLOR/TANGENT/TEXCOORD_1 attributes ignored");

                std::vector<std::uint32_t> indices;
                int indexAccessor = intOr(&prim, "indices", -1);
                if (indexAccessor >= 0) {
                    if (!readIndices(indexAccessor, indices)) return false;
                } else {
                    indices.resize(positions.size());
                    for (std::size_t i = 0; i < positions.size(); ++i)
                        indices[i] = static_cast<std::uint32_t>(i);
                }
                if (indices.size() % 3 != 0) {
                    warn("mesh " + std::to_string(mi) +
                         " index count not a multiple of 3, trailing indices dropped");
                    indices.resize(indices.size() - indices.size() % 3);
                }
                for (std::uint32_t idx : indices) {
                    if (idx >= positions.size()) {
                        error("mesh " + std::to_string(mi) + " index out of range");
                        return false;
                    }
                }

                Mesh out;
                out.name = meshName + (prims->array.size() > 1
                                           ? "_" + std::to_string(pi) : "");
                out.vertices.resize(positions.size());
                for (std::size_t i = 0; i < positions.size(); ++i) {
                    out.vertices[i].position = positions[i];
                    if (!uvs.empty()) out.vertices[i].uv = uvs[i];
                }
                out.indices = indices;
                if (!normals.empty()) {
                    for (std::size_t i = 0; i < normals.size(); ++i)
                        out.vertices[i].normal = normals[i].normalized();
                } else {
                    // Compute smooth normals by accumulating face normals.
                    for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
                        Vec3 a = positions[indices[t]];
                        Vec3 b = positions[indices[t + 1]];
                        Vec3 c = positions[indices[t + 2]];
                        Vec3 n = (b - a).cross(c - a);
                        out.vertices[indices[t]].normal += n;
                        out.vertices[indices[t + 1]].normal += n;
                        out.vertices[indices[t + 2]].normal += n;
                    }
                    for (auto& v : out.vertices) v.normal = v.normal.normalized();
                    warn("mesh " + std::to_string(mi) +
                         " has no NORMAL attribute; computed from faces");
                }

                MaterialInfo material;
                int materialIndex = intOr(&prim, "material", -1);
                if (materialIndex >= 0 &&
                    static_cast<std::size_t>(materialIndex) < materials.size())
                    material = materials[static_cast<std::size_t>(materialIndex)];
                else if (materialIndex >= 0)
                    warn("mesh " + std::to_string(mi) + " material index out of range");

                int sceneMeshId = scene.addMesh(std::move(out));
                meshPrimitives[mi].push_back({sceneMeshId, material});
                ++result.meshCount;
                result.triangleCount += indices.size() / 3;
            }
        }
        return true;
    }

    Entity buildNode(int nodeIndex, Entity parent) {
        if (nodeIndex < 0 || static_cast<std::size_t>(nodeIndex) >= arraySize("nodes")) {
            error("invalid node index " + std::to_string(nodeIndex));
            return kInvalidEntity;
        }
        if (!visitingNodes.insert(nodeIndex).second) {
            error("node hierarchy cycle at node " + std::to_string(nodeIndex));
            return kInvalidEntity;
        }
        const Json* node = arrayAt("nodes", static_cast<std::size_t>(nodeIndex));
        Entity entity = scene.createEntity();
        ++result.entityCount;
        if (static_cast<std::size_t>(nodeIndex) >= nodeEntities.size())
            nodeEntities.resize(arraySize("nodes"), kInvalidEntity);
        nodeEntities[static_cast<std::size_t>(nodeIndex)] = entity;
        if (parent != kInvalidEntity) scene.setParent(entity, parent);

        if (auto* t = scene.registry().get<Transform>(entity)) {
            float v[4];
            if (readVec(node->find("translation"), v, 3)) t->position = {v[0], v[1], v[2]};
            if (readVec(node->find("rotation"), v, 4))
                t->rotation = Quaternion{v[3], v[0], v[1], v[2]}.normalized(); // glTF xyzw
            if (readVec(node->find("scale"), v, 3)) t->scale = {v[0], v[1], v[2]};
            if (const Json* matrix = node->find("matrix")) {
                warn("node " + std::to_string(nodeIndex) +
                     " matrix transform not fully supported; using translation only");
                float m[16];
                if (readVec(matrix, m, 16)) t->position = {m[12], m[13], m[14]};
            }
        }
        if (node->find("camera"))
            warn("node " + std::to_string(nodeIndex) + " camera ignored (not supported yet)");
        if (node->find("skin"))
            warn("node " + std::to_string(nodeIndex) + " skin ignored (not supported yet)");
        if (node->find("weights"))
            warn("node " + std::to_string(nodeIndex) + " morph weights ignored");

        int meshIndex = intOr(node, "mesh", -1);
        if (meshIndex >= 0) {
            if (static_cast<std::size_t>(meshIndex) < meshPrimitives.size()) {
                const auto& prims = meshPrimitives[static_cast<std::size_t>(meshIndex)];
                for (std::size_t pi = 0; pi < prims.size(); ++pi) {
                    Entity target = entity;
                    if (prims.size() > 1) {
                        target = scene.createEntity();
                        ++result.entityCount;
                        scene.setParent(target, entity);
                    }
                    MeshRenderer renderer;
                    renderer.meshId = prims[pi].first;
                    renderer.baseColor = prims[pi].second.baseColor;
                    renderer.roughness = prims[pi].second.roughness;
                    renderer.metallic = prims[pi].second.metallic;
                    renderer.albedoTextureId = prims[pi].second.albedoTextureId;
                    scene.registry().add<MeshRenderer>(target, renderer);
                    result.renderables.push_back(target);
                }
            } else {
                warn("node " + std::to_string(nodeIndex) + " mesh index out of range");
            }
        }

        if (const Json* children = node->find("children");
            children && children->isArray()) {
            for (const Json& child : children->array) {
                if (child.isNumber())
                    buildNode(static_cast<int>(child.number), entity);
            }
        }
        visitingNodes.erase(nodeIndex);
        return entity;
    }

    // glTF animations -> AnimationClips, one per (animation, target node),
    // TRS channels merged. LINEAR/STEP only; CUBICSPLINE and weights warn.
    void loadAnimations() {
        for (std::size_t ai = 0; ai < arraySize("animations"); ++ai) {
            const Json* anim = arrayAt("animations", ai);
            if (!anim) continue;
            std::string baseName = "animation_" + std::to_string(ai);
            if (const Json* n = anim->find("name"); n && n->isString())
                baseName = n->str;
            const Json* samplers = anim->find("samplers");
            const Json* channels = anim->find("channels");
            if (!samplers || !samplers->isArray() || !channels ||
                !channels->isArray()) {
                warn("animation " + std::to_string(ai) +
                     " missing samplers/channels, skipped");
                continue;
            }
            std::map<int, AnimationClip> byNode;
            for (const Json& channel : channels->array) {
                int samplerIndex = intOr(&channel, "sampler", -1);
                const Json* target = channel.find("target");
                int nodeIndex = target ? intOr(target, "node", -1) : -1;
                std::string path;
                if (target) {
                    if (const Json* p = target->find("path"); p && p->isString())
                        path = p->str;
                }
                if (samplerIndex < 0 ||
                    static_cast<std::size_t>(samplerIndex) >= samplers->array.size() ||
                    nodeIndex < 0 ||
                    static_cast<std::size_t>(nodeIndex) >= nodeEntities.size() ||
                    nodeEntities[static_cast<std::size_t>(nodeIndex)] ==
                        kInvalidEntity) {
                    warn("animation " + std::to_string(ai) +
                         " channel has invalid sampler/node, skipped");
                    continue;
                }
                if (path != "translation" && path != "rotation" &&
                    path != "scale") {
                    warn("animation " + std::to_string(ai) + " channel path '" +
                         path + "' not supported (TRS only), skipped");
                    continue;
                }
                const Json& sampler =
                    samplers->array[static_cast<std::size_t>(samplerIndex)];
                std::string interp = "LINEAR";
                if (const Json* im = sampler.find("interpolation");
                    im && im->isString())
                    interp = im->str;
                Interpolation interpolation;
                if (interp == "LINEAR") interpolation = Interpolation::Linear;
                else if (interp == "STEP") interpolation = Interpolation::Step;
                else {
                    warn("animation " + std::to_string(ai) + " interpolation '" +
                         interp + "' not supported, channel skipped");
                    continue;
                }
                std::vector<float> times;
                if (!readFloatScalar(intOr(&sampler, "input", -1), times) ||
                    times.empty())
                    continue;
                AnimationClip& clip = byNode[nodeIndex];
                if (clip.name.empty()) {
                    clip.name = baseName;
                    clip.target =
                        nodeEntities[static_cast<std::size_t>(nodeIndex)];
                }
                int output = intOr(&sampler, "output", -1);
                if (path == "rotation") {
                    std::vector<Quaternion> values;
                    if (!readFloatVec4(output, values) ||
                        values.size() != times.size()) {
                        warn("animation " + std::to_string(ai) +
                             " rotation channel size mismatch, skipped");
                        continue;
                    }
                    clip.rotation.times = times;
                    clip.rotation.values = values;
                    clip.rotation.interpolation = interpolation;
                } else {
                    std::vector<Vec3> values;
                    if (!readFloatVec3(output, values) ||
                        values.size() != times.size()) {
                        warn("animation " + std::to_string(ai) + " " + path +
                             " channel size mismatch, skipped");
                        continue;
                    }
                    Vec3Track& track =
                        path == "translation" ? clip.position : clip.scale;
                    track.times = times;
                    track.values = values;
                    track.interpolation = interpolation;
                }
            }
            for (auto& [node, clip] : byNode) {
                (void)node;
                clip.duration = clip.computeDuration();
                result.animations.push_back(std::move(clip));
            }
        }
    }

    bool run() {
        if (const Json* asset = root.find("asset")) {
            const Json* version = asset->find("version");
            if (!version || !version->isString() || version->str.rfind("2", 0) != 0) {
                error("only glTF 2.x assets are supported");
                return false;
            }
        } else {
            error("missing asset object (not a glTF file?)");
            return false;
        }
        if (arraySize("skins") > 0)
            warn("skins present but not supported yet");
        if (root.find("extensionsUsed"))
            warn("glTF extensions present; unsupported extension data ignored");

        if (!loadBuffers()) return false;
        loadMaterials();
        if (!loadMeshes()) return false;

        // Roots: default scene nodes, else all nodes without a parent.
        std::vector<int> roots;
        int sceneIndex = intOr(&root, "scene", 0);
        const Json* sceneObj = arrayAt("scenes", static_cast<std::size_t>(sceneIndex));
        if (sceneObj) {
            if (const Json* nodes = sceneObj->find("nodes"); nodes && nodes->isArray()) {
                for (const Json& n : nodes->array)
                    if (n.isNumber()) roots.push_back(static_cast<int>(n.number));
            }
        }
        if (roots.empty()) {
            std::set<int> childNodes;
            for (std::size_t i = 0; i < arraySize("nodes"); ++i) {
                const Json* node = arrayAt("nodes", i);
                if (const Json* children = node ? node->find("children") : nullptr;
                    children && children->isArray())
                    for (const Json& c : children->array)
                        if (c.isNumber()) childNodes.insert(static_cast<int>(c.number));
            }
            for (std::size_t i = 0; i < arraySize("nodes"); ++i)
                if (!childNodes.count(static_cast<int>(i)))
                    roots.push_back(static_cast<int>(i));
            if (!roots.empty() && arraySize("scenes") == 0)
                warn("no scenes array; importing all root nodes");
        }
        if (roots.empty()) {
            // Mesh-only file: still expose meshes as entities so callers
            // can render something instead of silently importing nothing.
            for (std::size_t mi = 0; mi < meshPrimitives.size(); ++mi) {
                for (const auto& prim : meshPrimitives[mi]) {
                    Entity e = scene.createEntity();
                    ++result.entityCount;
                    MeshRenderer renderer;
                    renderer.meshId = prim.first;
                    renderer.baseColor = prim.second.baseColor;
                    renderer.roughness = prim.second.roughness;
                    renderer.metallic = prim.second.metallic;
                    renderer.albedoTextureId = prim.second.albedoTextureId;
                    scene.registry().add<MeshRenderer>(e, renderer);
                    result.roots.push_back(e);
                    result.renderables.push_back(e);
                }
            }
            if (result.roots.empty()) {
                error("glTF contains no nodes or meshes to import");
                return false;
            }
            warn("glTF has no scene nodes; created entities directly from meshes");
            return result.errors.empty();
        }
        for (int rootNode : roots) {
            Entity e = buildNode(rootNode, kInvalidEntity);
            if (e != kInvalidEntity) result.roots.push_back(e);
        }
        loadAnimations();
        return result.errors.empty();
    }
};

} // namespace

GltfLoadResult loadGltfJson(const std::string& jsonText,
                            const std::string& baseDirectory, Scene& scene) {
    GltfLoadResult result;
    auto parsed = parseJson(jsonText);
    if (!parsed.ok) {
        result.errors.push_back("JSON parse error: " + parsed.error);
        return result;
    }
    if (!parsed.value.isObject()) {
        result.errors.push_back("glTF root must be a JSON object");
        return result;
    }
    Importer importer{parsed.value, baseDirectory, scene, result};
    result.ok = importer.run();
    return result;
}

GltfLoadResult loadGltfFile(const std::string& path, Scene& scene) {
    GltfLoadResult result;
    if (path.size() >= 4 && path.compare(path.size() - 4, 4, ".glb") == 0) {
        result.errors.push_back(".glb binary container not supported yet; use .gltf JSON");
        return result;
    }
    bool ok = false;
    std::string text = readFileBytes(path, ok);
    if (!ok) {
        result.errors.push_back("cannot open glTF file: " + path);
        return result;
    }
    return loadGltfJson(text, directoryOf(path), scene);
}

} // namespace engine
