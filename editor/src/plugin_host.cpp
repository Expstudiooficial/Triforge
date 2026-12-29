#include "triforge/plugin_host.hpp"
#include "triforge/plugin_abi.h"
#include "triforge/runtime_export.hpp"
#include <chrono>
#include "triforge/app_updates.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <cstring>
#include <cmath>
#include <utility>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif !defined(__ANDROID__)
#include <dlfcn.h>
#endif
namespace triforge::editor {
namespace fs=std::filesystem;
namespace {
bool identifier(std::string_view s){
    return !s.empty()&&s.size()<=80&&std::all_of(s.begin(),s.end(),[](char c){return(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_';});
}
bool textOk(std::string_view s,std::size_t limit){
    return !s.empty()&&s.size()<=limit&&s.find("##")==s.npos&&
        std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32||c==127;});
}
std::string bounded(const char* p,std::size_t max){
    if(!p)return {};
    std::size_t n=0;while(n<=max&&p[n])++n;
    if(n>max)return {};
    return std::string(p,n);
}
bool realFile(const fs::path& p){std::error_code ec;return fs::is_regular_file(fs::symlink_status(p,ec))&&!ec;}
bool libraryName(std::string_view s){
    if(s.empty()||s.size()>180||s=="."||s==".."||s.find('/')!=s.npos||s.find('\\')!=s.npos||s.find(':')!=s.npos||!textOk(s,180))return false;
#if defined(_WIN32)
    return s.ends_with(".dll");
#elif defined(__APPLE__)
    return s.ends_with(".dylib");
#else
    return s.ends_with(".so");
#endif
}
Transform fromAbi(const TfTransformV1& t){
    Transform v;for(unsigned i=0;i<3;++i){v.position[i]=t.position[i];v.rotationDegrees[i]=t.rotation_deg[i];v.scale[i]=t.scale[i];}return v;
}
TfTransformV1 toAbi(const Transform& t){
    TfTransformV1 v{};for(unsigned i=0;i<3;++i){v.position[i]=t.position[i];v.rotation_deg[i]=t.rotationDegrees[i];v.scale[i]=t.scale[i];}return v;
}
}
std::optional<PluginManifest> inspectPlugin(const fs::path& path,std::string& error){
    error.clear();auto fail=[&](const char* msg)->std::optional<PluginManifest>{error=msg;return {};};
    if(!realFile(path))return fail("Plugin manifest must be a regular file, not a symlink");
    std::error_code ec;auto canonical=fs::canonical(path,ec);if(ec)return fail("Cannot resolve plugin manifest");
    std::ifstream in(canonical,std::ios::binary);if(!in)return fail("Cannot open plugin manifest");
    std::string data;char c;while(in.get(c)){if(data.size()>=16384)return fail("Plugin manifest too large");data+=c;}
    if(in.bad())return fail("Cannot read plugin manifest");
    std::istringstream lines(data);std::string line;
    auto read=[&](){if(!std::getline(lines,line))return false;if(!line.empty()&&line.back()=='\r')line.pop_back();return true;};
    if(!read()||line!="TFPLUGIN 1")return fail("Unsupported plugin manifest");
    std::unordered_map<std::string,std::string> fields;
    while(read()){
        if(line.empty()||line[0]=='#')continue;
        auto at=line.find('=');if(at==line.npos)return fail("Malformed plugin manifest");
        auto key=line.substr(0,at),val=line.substr(at+1);
        if(key!="id"&&key!="name"&&key!="version"&&key!="abi"&&key!="library")return fail("Unknown plugin field");
        if(!fields.emplace(key,val).second)return fail("Duplicate plugin manifest key");
    }
    if(!identifier(fields["id"])||!textOk(fields["name"],120)||!AppVersion::parse(fields["version"])||
       fields["abi"]!="1"||!libraryName(fields["library"]))return fail("Invalid plugin ID, name, version, ABI or library");
    auto lib=canonical.parent_path()/fields["library"];if(!realFile(lib))return fail("Plugin library must be a regular file, not a symlink");
    auto size=fs::file_size(lib,ec);if(ec||!size||size>256*1024*1024)return fail("Invalid plugin library size");
    auto stamp=fs::last_write_time(lib,ec);if(ec)return fail("Cannot inspect plugin library timestamp");
    return PluginManifest{fields["id"],fields["name"],fields["version"],canonical,lib,size,stamp};
}
struct PluginHost::Impl {
    enum class Phase {Idle,Loading,Command,Rendering,Unloading};
    struct Command {std::string id,label;TfPluginCommandV1 callback;void* data;};
    struct Service {std::string id;TfServiceV1 ref;};
    struct Instance {
        Impl* owner=nullptr;PluginManifest manifest;
        void* module=nullptr;const TfPluginV1* api=nullptr;TfPluginHostV1 host{};
        std::vector<Command> commands;std::vector<Service> services;Phase phase=Phase::Idle;
    };
    Document& document;std::vector<std::unique_ptr<Instance>> loaded;std::string log;bool busy=false;
    PluginPreviewFrame frame;std::string frameProvider,frameScene;
    std::optional<OrbitCamera> frameCamera;PreviewRenderOptions frameOptions;
    void invalidate(){frameProvider.clear();}
    explicit Impl(Document& doc):document(doc){loaded.reserve(64);}
    static Instance* self(void* p){return static_cast<Instance*>(p);}
    static void report(void* p,const char* message){
        try{if(auto* i=self(p);i&&i->phase!=Phase::Idle)i->owner->log=bounded(message,500);}catch(...){}
    }
    static int registerCommand(void* p,const char* id,const char* label,TfPluginCommandV1 fn,void* data){
        try{
            auto* i=self(p);if(!i||i->phase!=Phase::Loading||!fn||i->commands.size()>=128)return 0;
            auto local=bounded(id,80),title=bounded(label,120);if(!identifier(local)||!textOk(title,120))return 0;
            auto name=i->manifest.id+"/"+local;
            if(std::any_of(i->commands.begin(),i->commands.end(),[&](const auto& c){return c.id==name;}))return 0;
            i->commands.push_back({std::move(name),std::move(title),fn,data});return 1;
        }catch(...){return 0;}
    }
    static int registerService(void* p,const char* id,uint32_t version,uint32_t size,const void* api){
        try{
            auto* i=self(p);if(!i||i->phase!=Phase::Loading||!api||!version||!size||size>1024*1024||i->services.size()>=128)return 0;
            auto local=bounded(id,80);if(!identifier(local))return 0;
            auto name=i->manifest.id+"/"+local;
            if(std::any_of(i->services.begin(),i->services.end(),[&](const auto& s){return s.id==name;}))return 0;
            i->services.push_back({std::move(name),{version,size,api}});return 1;
        }catch(...){return 0;}
    }
    static int queryService(void* p,const char* id,uint32_t version,uint32_t size,TfServiceV1* out){
        try{
            auto* i=self(p);if(!i||!out||(i->phase!=Phase::Loading&&i->phase!=Phase::Command))return 0;
            auto name=bounded(id,161);if(name.empty())return 0;
            auto scan=[&](const Instance& instance){
                for(const auto& s:instance.services)if(s.id==name&&s.ref.version==version&&s.ref.struct_size>=size){*out=s.ref;return true;}
                return false;
            };
            if(scan(*i))return 1;
            for(const auto& v:i->owner->loaded){if(v.get()==i)break;if(scan(*v))return 1;}
            return 0;
        }catch(...){return 0;}
    }
    static size_t entityCount(void* p){
        auto* i=self(p);return i&&i->phase==Phase::Command?i->owner->document.entities().size():0;
    }
    static int entityAt(void* p,size_t index,TfEntityInfoV1* out){
        auto* i=self(p);if(!i||i->phase!=Phase::Command||!out||index>=i->owner->document.entities().size())return 0;
        const auto& e=i->owner->document.entities()[index];*out={};out->id=e.id;out->parent=e.parent.value_or(0);
        out->component_mask=(e.components.camera?1U:0U)|(e.components.light?2U:0U)|(e.components.mesh?4U:0U)|(e.components.material?8U:0U)|(e.components.physics?16U:0U);
        std::memcpy(out->name,e.name.data(),std::min(e.name.size(),sizeof(out->name)-1));out->transform=toAbi(e.transform);return 1;
    }
    static uint64_t createPrimitive(void* p,const char* name,TfPrimitiveV1 kind,const TfTransformV1* t){
        try{
            auto* i=self(p);if(!i||i->phase!=Phase::Command||!t)return 0;
            Components c;
            switch(kind){case TF_PRIMITIVE_EMPTY:break;
                case TF_PRIMITIVE_CUBE:c.mesh=Mesh{MeshKind::Cube,{}};break;
                case TF_PRIMITIVE_PLANE:c.mesh=Mesh{MeshKind::Plane,{}};break;
                case TF_PRIMITIVE_SPHERE:c.mesh=Mesh{MeshKind::Sphere,{}};break;
                default:return 0;}
            if(c.mesh)c.material=Material{};
            return i->owner->document.create(bounded(name,256),{},fromAbi(*t),c).value_or(0);
        }catch(...){return 0;}
    }
    static int setTransform(void* p,uint64_t id,const TfTransformV1* t){
        try{auto* i=self(p);return i&&i->phase==Phase::Command&&t&&i->owner->document.setTransform(id,fromAbi(*t));}catch(...){return 0;}
    }
    static void closeModule(Instance& i){
        if(!i.module)return;
#if defined(_WIN32)
        FreeLibrary(static_cast<HMODULE>(i.module));
#elif !defined(__ANDROID__)
        dlclose(i.module);
#endif
        i.module=nullptr;
    }
    static void shutdown(Instance& i){
        i.phase=Phase::Unloading;
        try{if(i.api&&i.api->on_unload)i.api->on_unload();}catch(...){}
        i.phase=Phase::Idle;i.commands.clear();i.services.clear();closeModule(i);
    }
};
PluginHost::PluginHost(Document& doc):impl_(std::make_unique<Impl>(doc)){}
PluginHost::~PluginHost(){while(!impl_->loaded.empty()){Impl::shutdown(*impl_->loaded.back());impl_->loaded.pop_back();}}
bool PluginHost::load(const PluginManifest& manifest,bool explicitlyTrusted,std::string& error){
    error.clear();auto fail=[&](const char* msg){error=msg;return false;};
    if(!explicitlyTrusted)return fail("Native plugin must be explicitly trusted");
    if(impl_->busy||impl_->loaded.size()>=64)return fail("Plugin host busy or module limit reached");
    auto now=inspectPlugin(manifest.manifest,error);if(!now||*now!=manifest)return fail("Plugin changed since inspection; inspect again");
    for(const auto& i:impl_->loaded)if(i->manifest.id==manifest.id)return fail("Plugin ID already loaded");
    auto i=std::make_unique<Impl::Instance>();i->owner=impl_.get();i->manifest=manifest;
    TfPluginEntryV1 entry=nullptr;
#if defined(_WIN32)
    auto mod=LoadLibraryExW(manifest.library.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    i->module=mod;if(mod)entry=reinterpret_cast<TfPluginEntryV1>(GetProcAddress(mod,"tf_plugin_get_v1"));
#elif defined(__ANDROID__)
    return fail("Native plugin loading is not enabled on Android");
#else
    i->module=dlopen(manifest.library.c_str(),RTLD_NOW|RTLD_LOCAL);
    if(i->module)entry=reinterpret_cast<TfPluginEntryV1>(dlsym(i->module,"tf_plugin_get_v1"));
#endif
    if(!entry){Impl::closeModule(*i);return fail("Cannot load native plugin or missing entry point");}
    try{i->api=entry();}catch(...){Impl::closeModule(*i);return fail("Plugin entry threw an exception");}
    if(!i->api||i->api->abi_version!=TF_PLUGIN_ABI_VERSION||i->api->struct_size<sizeof(TfPluginV1)||
       bounded(i->api->id,80)!=manifest.id||!i->api->on_load){Impl::closeModule(*i);return fail("Plugin ABI or identity mismatch");}
    i->host={TF_PLUGIN_ABI_VERSION,sizeof(TfPluginHostV1),i.get(),Impl::report,Impl::registerCommand,Impl::registerService,Impl::queryService,
             Impl::entityCount,Impl::entityAt,Impl::createPrimitive,Impl::setTransform};
    impl_->busy=true;i->phase=Impl::Phase::Loading;bool result=false;
    try{result=i->api->on_load(&i->host)!=0;}catch(...){}
    i->phase=Impl::Phase::Idle;impl_->busy=false;
    if(!result){Impl::shutdown(*i);return fail("Plugin initialization failed; registrations rolled back");}
    impl_->loaded.push_back(std::move(i));impl_->invalidate();return true;
}
bool PluginHost::unloadLast(std::string& error){
    error.clear();if(impl_->busy||impl_->loaded.empty()){error="No unloadable plugin";return false;}
    impl_->busy=true;Impl::shutdown(*impl_->loaded.back());impl_->loaded.pop_back();impl_->busy=false;impl_->invalidate();return true;
}
bool PluginHost::invoke(const std::string& id,std::string& error){
    error.clear();if(impl_->busy){error="Plugin host busy";return false;}
    for(auto& i:impl_->loaded)for(auto& command:i->commands)if(command.id==id){
        impl_->busy=true;i->phase=Impl::Phase::Command;bool ok=false;
        try{ok=command.callback(command.data)!=0;}catch(...){}
        i->phase=Impl::Phase::Idle;impl_->busy=false;impl_->invalidate();
        if(!ok)error="Plugin command reported failure";
        return ok;
    }
    error="Unknown plugin command";return false;
}
std::vector<PluginManifest> PluginHost::plugins() const{std::vector<PluginManifest> out;for(const auto& i:impl_->loaded)out.push_back(i->manifest);return out;}
std::vector<PluginCommand> PluginHost::commands() const{std::vector<PluginCommand> out;for(const auto& i:impl_->loaded)for(const auto& c:i->commands)out.push_back({c.id,c.label});return out;}
const std::string& PluginHost::lastLog() const{return impl_->log;}
std::vector<std::string> PluginHost::previewRenderers() const{
    std::vector<std::string> out;
    for(const auto& instance:impl_->loaded)for(const auto& service:instance->services)
        if(service.id==instance->manifest.id+"/preview-renderer"&&service.ref.version==1&&service.ref.struct_size>=sizeof(TfPreviewRendererV1))
            out.push_back(service.id);
    return out;
}
const PluginPreviewFrame* PluginHost::renderPreview(const std::string& provider,const Document& scene,
        int width,int height,const std::optional<OrbitCamera>& camera,const PreviewRenderOptions& options,std::string& error){
    error.clear();
    auto fail=[&](const char* msg)->const PluginPreviewFrame*{error=msg;return nullptr;};
    if(impl_->busy||width<1||height<1||width>2048||height>2048||!options.valid()||(camera&&!camera->valid()))return fail("Invalid or busy plugin preview");
    Impl::Instance* owner=nullptr;const TfPreviewRendererV1* renderer=nullptr;
    for(auto& instance:impl_->loaded)for(const auto& service:instance->services)
        if(service.id==provider&&service.id==instance->manifest.id+"/preview-renderer"&&service.ref.version==1&&service.ref.struct_size>=sizeof(TfPreviewRendererV1)){
            owner=instance.get();renderer=static_cast<const TfPreviewRendererV1*>(service.ref.api);
        }
    if(!owner||!renderer||!renderer->render_rgba8)return fail("Plugin preview renderer unavailable");
    std::ostringstream stream;if(!exportRuntimeScene(scene,"Plugin preview",stream,error))return nullptr;
    auto serialized=stream.str();if(serialized.size()>8*1024*1024)return fail("Plugin scene snapshot too large");
    if(impl_->frameProvider==provider&&impl_->frameScene==serialized&&impl_->frame.width==width&&impl_->frame.height==height&&
       impl_->frameCamera==camera&&impl_->frameOptions==options&&!impl_->frame.rgba.empty())return &impl_->frame;
    TfPreviewRequestV1 request{};request.width=width;request.height=height;request.scene_json=serialized.data();request.scene_json_bytes=serialized.size();
    if(camera){request.has_editor_camera=1;auto eye=camera->eye();for(unsigned i=0;i<3;++i){request.eye[i]=eye[i];request.target[i]=camera->target[i];}}
    request.pbr=options.pbr;request.shadows=options.shadows;request.sky=options.sky;request.shadow_map_size=options.shadowMapSize;request.exposure=options.exposure;
    PluginPreviewFrame frame;frame.width=width;frame.height=height;frame.rgba.resize(static_cast<std::size_t>(width)*height*4,0);
    const auto start=std::chrono::steady_clock::now();impl_->busy=true;owner->phase=Impl::Phase::Rendering;bool ok=false;
    try{ok=renderer->render_rgba8(renderer->userdata,&request,frame.rgba.data(),frame.rgba.size())!=0;}catch(...){}
    owner->phase=Impl::Phase::Idle;impl_->busy=false;
    if(!ok)return fail("Plugin renderer reported failure");
    frame.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    frame.revision=impl_->frame.revision+1;impl_->frame=std::move(frame);impl_->frameProvider=provider;
    impl_->frameScene=std::move(serialized);impl_->frameCamera=camera;impl_->frameOptions=options;return &impl_->frame;
}

}
