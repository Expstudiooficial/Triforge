#include "triforge/plugin_abi.h"
#include "example_service.h"
namespace {
const TfPluginHostV1* host=nullptr;
const TfExampleGridV1* grid=nullptr;
int sphere(void*){
    if(!host||!grid)return 0;
    TfTransformV1 transform{{grid->snap_to_grid(2.4,1),2,0},{0,0,0},{1,1,1}};
    auto id=host->create_primitive(host->host_context,"Plugin Sphere",TF_PRIMITIVE_SPHERE,&transform);
    return id?1:0;
}
int load(const TfPluginHostV1* h){
    if(!h||h->abi_version!=TF_PLUGIN_ABI_VERSION||h->struct_size<sizeof(TfPluginHostV1))return 0;
    TfServiceV1 service{};
    if(!h->query_service(h->host_context,"triforge.example/grid",1,sizeof(TfExampleGridV1),&service))return 0;
    host=h;grid=static_cast<const TfExampleGridV1*>(service.api);
    return h->register_command(h->host_context,"sphere","Create grid-snapped sphere",sphere,nullptr);
}
void unload(){host=nullptr;grid=nullptr;}
const TfPluginV1 plugin{TF_PLUGIN_ABI_VERSION,sizeof(TfPluginV1),"triforge.consumer",load,unload};
}
extern "C" TF_PLUGIN_EXPORT const TfPluginV1* tf_plugin_get_v1(){return &plugin;}
