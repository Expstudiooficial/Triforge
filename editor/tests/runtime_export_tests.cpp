#include "triforge/runtime_export.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        Document d;auto e=d.create("Cube \"A\"");auto child=d.create("Child",e);
        std::map<EntityId,Components> c;c[*e].mesh=Mesh{MeshKind::Cube,{}};c[*e].material=Material{};
        std::string err;std::stringstream out;
        CHECK(exportRuntimeScene(d,c,"Sample",out,err));CHECK(err.empty());CHECK(out.str().find("\\\"A\\\"")!=std::string::npos);
        CHECK(out.str().find("\"parent\":1")!=std::string::npos);
        auto original=out.str();std::stringstream repeat;CHECK(exportRuntimeScene(d,c,"Sample",repeat,err));CHECK(original==repeat.str());
        std::stringstream invalid;c[*child].camera=Camera{60,0,10};CHECK(!exportRuntimeScene(d,c,"Sample",invalid,err));CHECK(invalid.str().empty());c[*child].camera.reset();
        c[*child].mesh=Mesh{MeshKind::Gltf,"../secret.glb"};CHECK(!exportRuntimeScene(d,c,"Sample",invalid,err));c[*child].mesh=Mesh{MeshKind::Gltf,"assets/cube.glb"};CHECK(exportRuntimeScene(d,c,"Sample",invalid,err));
        c[999]=Components{};std::stringstream missing;CHECK(!exportRuntimeScene(d,c,"Sample",missing,err));CHECK(missing.str().empty());
        CHECK(d.setComponents(*e,c[*e]));
        std::stringstream integrated;CHECK(exportRuntimeScene(d,"Document components",integrated,err));
        CHECK(integrated.str().find("\"kind\":\"cube\"")!=std::string::npos);CHECK(integrated.str().find("\"parent\":1")!=std::string::npos);
        std::cout<<"PASS deterministic export, JSON escaping, hierarchy, camera, asset paths, orphan components\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
