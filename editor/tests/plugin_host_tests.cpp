#include "triforge/plugin_host.hpp"
#include <iostream>
#include <stdexcept>
#include <fstream>
#include <chrono>
using namespace triforge::editor;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(int argc,char** argv){
    try{
        CHECK(argc==3);Document doc;PluginHost host(doc);std::string error;
        auto provider=inspectPlugin(argv[1],error);CHECK(provider);
        auto consumer=inspectPlugin(argv[2],error);CHECK(consumer);
        CHECK(!host.load(*provider,false,error)&&host.plugins().empty()&&doc.entities().empty());
        auto tampered=*provider;tampered.version="9.9.9";CHECK(!host.load(tampered,true,error)&&host.plugins().empty());
        CHECK(!host.load(*consumer,true,error)&&host.plugins().empty()&&host.commands().empty());
        CHECK(host.load(*provider,true,error)&&host.plugins().size()==1&&host.commands().size()==1);
        CHECK(!host.load(*provider,true,error)&&host.plugins().size()==1);
        CHECK(host.load(*consumer,true,error)&&host.plugins().size()==2&&host.commands().size()==2);
        CHECK(host.previewRenderers()==std::vector<std::string>{"triforge.example/preview-renderer"});
        const auto providerId=host.previewRenderers().front();
        OrbitCamera camera;PreviewRenderOptions options;
        auto frame=host.renderPreview(providerId,doc,128,96,camera,options,error);CHECK(frame&&frame->rgba.size()==128*96*4);
        const auto revision=frame->revision;const auto pixels=frame->rgba;
        CHECK(frame->rgba[3]==255&&frame->rgba[0]!=frame->rgba[4*40]);
        CHECK(host.renderPreview(providerId,doc,128,96,camera,options,error)->revision==revision);
        CHECK(doc.entities().empty());CHECK(host.invoke("triforge.example/cube",error));
        CHECK(doc.entities().size()==1&&doc.entities().front().name=="Plugin Cube"&&doc.entities().front().transform.position[0]==2);
        frame=host.renderPreview(providerId,doc,128,96,camera,options,error);CHECK(frame&&frame->revision>revision&&frame->rgba!=pixels);
        CHECK(host.invoke("triforge.consumer/sphere",error));
        CHECK(doc.entities().size()==2&&doc.entities().back().components.mesh->kind==MeshKind::Sphere);
        CHECK(doc.undo()&&doc.entities().size()==1);CHECK(doc.undo()&&doc.entities().empty());
        CHECK(host.unloadLast(error)&&host.commands().size()==1);
        CHECK(!host.invoke("triforge.consumer/sphere",error));
        CHECK(host.unloadLast(error)&&host.plugins().empty()&&host.commands().empty());
        CHECK(!host.invoke("triforge.example/cube",error));CHECK(!host.renderPreview(providerId,doc,128,96,camera,options,error));
        auto temp=fs::temp_directory_path()/("triforge-plugin-invalid-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::ofstream(temp)<<"TFPLUGIN 1\nid=invalid\nname=Bad\nversion=1.0.0\nabi=1\nlibrary=../evil.so\n";
        CHECK(!inspectPlugin(temp,error));fs::remove(temp);
        std::cout<<"PASS actual shared libraries: deny untrusted/changed, failed dependency rollback, service query, replaceable RGBA preview, undoable commands and reverse unload\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
