#include "triforge/plugin_abi.h"
#include "example_service.h"
#include <cmath>
namespace {
const TfPluginHostV1* host=nullptr;
double snap(double x,double spacing){return spacing>0?std::round(x/spacing)*spacing:x;}
const TfExampleGridV1 service{snap};
// Replaceable diagnostic preview: not a real 3D renderer. This proves an
// independently compiled module supplies the editor's visible framebuffer.
int render(void*,const TfPreviewRequestV1* request,uint8_t* rgba,size_t bytes){
    if(!request||!request->scene_json||!request->width||!request->height||!rgba||
       bytes!=static_cast<size_t>(request->width)*request->height*4)return 0;
    unsigned checksum=0;for(size_t i=0;i<request->scene_json_bytes;++i)checksum=(checksum+static_cast<unsigned char>(request->scene_json[i]))%128;
    for(uint32_t y=0;y<request->height;++y)for(uint32_t x=0;x<request->width;++x){
        auto at=4*(static_cast<size_t>(y)*request->width+x);bool tile=((x/32+y/32)&1)!=0;
        rgba[at]=tile?42:19;rgba[at+1]=tile?88:37;rgba[at+2]=static_cast<uint8_t>((tile?110:52)+checksum/4);rgba[at+3]=255;
    }
    return 1;
}
const TfPreviewRendererV1 renderer{nullptr,render};
int cube(void*){
    if(!host)return 0;
    TfTransformV1 transform{{snap(1.7,1),2,0},{0,0,0},{1,1,1}};
    auto id=host->create_primitive(host->host_context,"Plugin Cube",TF_PRIMITIVE_CUBE,&transform);
    if(id)host->log(host->host_context,"Example plugin created an undoable cube.");
    return id?1:0;
}
int load(const TfPluginHostV1* h){
    if(!h||h->abi_version!=TF_PLUGIN_ABI_VERSION||h->struct_size<sizeof(TfPluginHostV1))return 0;
    host=h;
    return h->register_service(h->host_context,"grid",1,sizeof(service),&service)&&
           h->register_service(h->host_context,"preview-renderer",1,sizeof(renderer),&renderer)&&
           h->register_command(h->host_context,"cube","Create plugin cube",cube,nullptr);
}
void unload(){host=nullptr;}
const TfPluginV1 plugin{TF_PLUGIN_ABI_VERSION,sizeof(TfPluginV1),"triforge.example",load,unload};
}
extern "C" TF_PLUGIN_EXPORT const TfPluginV1* tf_plugin_get_v1(){return &plugin;}
