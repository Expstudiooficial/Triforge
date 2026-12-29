#include "triforge/runtime_export.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace triforge::editor;
int main(int argc,char** argv){
    if(argc!=3&&argc!=4){std::cerr<<"Usage: triforge_export_demo <initial.tfscene.json> <moved.tfscene.json> [--parented]\n";return 2;}
    try{
        Document d;std::map<EntityId,Components> c;
        auto make=[&](std::string name,Transform t){auto id=d.create(std::move(name));if(!id||!d.setTransform(*id,t))throw std::runtime_error("entity setup");return *id;};
        Transform camera;camera.position={0,1.6,6};auto cameraId=make("MainCamera",camera);c[cameraId].camera=Camera{};
        Transform sun;sun.position={0,10,0};sun.rotationDegrees={-50,-30,0};auto sunId=make("Sun",sun);c[sunId].light=Light{LightKind::Directional,{1,0.95,0.9},3,10};
        Transform cube;cube.position={0,0.5,0};cube.rotationDegrees={0,30,0};auto cubeId=make("Cube",cube);c[cubeId].mesh=Mesh{MeshKind::Cube,{}};c[cubeId].material=Material{{0.8,0.2,0.15},0.5,0};
        Transform ground;ground.scale={8,1,8};auto groundId=make("Ground",ground);c[groundId].mesh=Mesh{MeshKind::Plane,{}};c[groundId].material=Material{{0.28,0.3,0.32},0.9,0};
        for(const auto& [id,components]:c)if(!d.setComponents(id,components))throw std::runtime_error("invalid components");
        const bool parented=argc==4&&std::string(argv[3])=="--parented";
        if(argc==4&&!parented)return 2;
        if(parented){Transform pivot;pivot.position={-0.7,0,0};pivot.rotationDegrees={0,20,0};auto group=make("CubeParent",pivot);if(!d.reparent(cubeId,group))return 1;}
        auto write=[&](const char* path){std::ofstream f(path);std::string error;if(!f||!exportRuntimeScene(d,parented?"M1 parented sample scene":"M0 sample scene",f,error))throw std::runtime_error(error.empty()?"Unable to write":error);};
        write(argv[1]);cube.position[0]=1.25;cube.rotationDegrees[1]=65;if(!d.setTransform(cubeId,cube))return 1;write(argv[2]);
        std::cout<<"Exported two v1 scenes with "<<d.entities().size()<<" entities; cube ID "<<cubeId<<" unchanged.\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
