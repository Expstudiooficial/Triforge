#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    try{
        Document doc;SoftwareViewport view;std::string error;
        CHECK(!view.refresh(doc,320,240,error));CHECK(!error.empty());
        Components camera;camera.camera=Camera{};Transform ct;ct.position={0,1.6,6};CHECK(doc.create("Camera",{},ct,camera));
        Components light;light.light=Light{};Transform lt;lt.rotationDegrees={-50,-30,0};CHECK(doc.create("Sun",{},lt,light));
        Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{{.8,.2,.1},.5,0};Transform t;t.position={0,.5,0};auto id=doc.create("Cube",{},t,cube);CHECK(id);
        CHECK(view.refresh(doc,320,240,error));CHECK(view.frame().rgba.size()==320*240*4);
        CHECK(view.frame().entityCount==3&&view.frame().lightCount==1&&view.frame().entitiesDrawn==1&&view.frame().triangles>0);
        const auto initial=view.frame().rgba;const auto revision=view.frame().revision;
        CHECK(view.refresh(doc,320,240,error));CHECK(view.frame().revision==revision);CHECK(view.frame().rgba==initial);
        t.position[0]=1.25;t.rotationDegrees[1]=45;CHECK(doc.setTransform(*id,t));
        CHECK(view.refresh(doc,320,240,error));CHECK(view.frame().revision==revision+1);
        std::size_t changed=0;for(std::size_t i=0;i<initial.size();i+=4)if(initial[i]!=view.frame().rgba[i]||initial[i+1]!=view.frame().rgba[i+1]||initial[i+2]!=view.frame().rgba[i+2])++changed;
        CHECK(changed>100);
        CHECK(doc.undo());CHECK(view.refresh(doc,320,240,error));CHECK(view.frame().rgba==initial);
        CHECK(view.refresh(doc,640,480,error));CHECK(view.frame().rgba.size()==640*480*4);
        CHECK(!view.refresh(doc,0,480,error));CHECK(view.frame().width==640);
        cube.mesh=Mesh{MeshKind::Gltf,"assets/read.glb"};CHECK(doc.setComponents(*id,cube));CHECK(!view.refresh(doc,320,240,error));CHECK(view.frame().width==640);
        std::cout<<"PASS real runtime viewport: "<<changed<<" pixels changed after edit; undo restored exact pixels; cache, resize and validation passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
