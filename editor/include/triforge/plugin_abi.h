#ifndef TRIFORGE_PLUGIN_ABI_H
#define TRIFORGE_PLUGIN_ABI_H
#include <stddef.h>
#include <stdint.h>

#if defined(TF_BUILD_PLUGIN) && defined(_WIN32)
#define TF_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(TF_BUILD_PLUGIN)
#define TF_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define TF_PLUGIN_EXPORT
#endif
#ifdef __cplusplus
extern "C" {
#endif

#define TF_PLUGIN_ABI_VERSION 1u
/* Versioned POD ABI. All functions are synchronous on editor thread.
 * Never retain pointers after plugin unload; never throw across this ABI.
 * Native plugins are trusted code with the app's OS permissions. */
typedef struct TfTransformV1 {
    double position[3], rotation_deg[3], scale[3];
} TfTransformV1;
typedef struct TfEntityInfoV1 {
    uint64_t id,parent;
    uint32_t component_mask; /* camera=1, light=2, mesh=4, material=8, physics=16; extensible */
    char name[257];
    TfTransformV1 transform;
} TfEntityInfoV1;
typedef enum TfPrimitiveV1 { TF_PRIMITIVE_EMPTY=0, TF_PRIMITIVE_CUBE=1, TF_PRIMITIVE_PLANE=2, TF_PRIMITIVE_SPHERE=3 } TfPrimitiveV1;
typedef struct TfServiceV1 {
    uint32_t version,struct_size;
    const void* api;
} TfServiceV1;
typedef int (*TfPluginCommandV1)(void* userdata);
typedef struct TfPluginHostV1 {
    uint32_t abi_version,struct_size;
    void* host_context;
    void (*log)(void*,const char*);
    /* Register only during on_load; IDs are qualified by manifest plugin ID. */
    int (*register_command)(void*,const char* local_name,const char* label,TfPluginCommandV1,void* userdata);
    int (*register_service)(void*,const char* local_name,uint32_t version,uint32_t struct_size,const void* api);
    /* Qualified name "provider.id/service", exact version, minimum size. */
    int (*query_service)(void*,const char* qualified_name,uint32_t version,uint32_t min_size,TfServiceV1* result);
    /* Scene reads and validated undoable mutations: command callback only. */
    size_t (*entity_count)(void*);
    int (*entity_at)(void*,size_t index,TfEntityInfoV1* out);
    uint64_t (*create_primitive)(void*,const char* name,TfPrimitiveV1,const TfTransformV1*);
    int (*set_transform)(void*,uint64_t id,const TfTransformV1*);
} TfPluginHostV1;
/* Well-known service: plugin.id/preview-renderer, version 1.
 * Offscreen preview provider consumes the runtime scene JSON snapshot and
 * writes top-left RGBA8 into host-owned memory. No game RHI replacement yet.
 * No document mutations or async retention during render. */
typedef struct TfPreviewRequestV1 {
    uint32_t width,height;
    const char* scene_json;
    size_t scene_json_bytes;
    uint32_t has_editor_camera;
    double eye[3],target[3];
    uint32_t pbr,shadows,sky,shadow_map_size;
    float exposure;
} TfPreviewRequestV1;
typedef struct TfPreviewRendererV1 {
    void* userdata;
    int (*render_rgba8)(void* userdata,const TfPreviewRequestV1*,uint8_t* rgba,size_t rgba_bytes);
} TfPreviewRendererV1;
typedef struct TfPluginV1 {
    uint32_t abi_version,struct_size;
    const char* id;
    int (*on_load)(const TfPluginHostV1* host);
    void (*on_unload)(void);
} TfPluginV1;
typedef const TfPluginV1* (*TfPluginEntryV1)(void);
/* Export this exact entry point from the native module. */
TF_PLUGIN_EXPORT const TfPluginV1* tf_plugin_get_v1(void);
#ifdef __cplusplus
}
#endif
#endif
