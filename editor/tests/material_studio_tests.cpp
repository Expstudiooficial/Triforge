#include "triforge/scene_presets.hpp"
#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
#include <algorithm>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    try{
        auto doc=makeMaterialStudio();CHECK(doc.entities().size()==15);CHECK(!doc.canUndo());CHECK(doc.selection());
        const auto* chosen=doc.find(*doc.selection());CHECK(chosen&&chosen->name=="Glazed cobalt");
        std::size_t sphereCount=0;for(const auto& e:doc.entities())if(e.components.mesh&&e.components.mesh->kind==MeshKind::Sphere)++sphereCount;
        CHECK(sphereCount==5);
        SoftwareViewport view;std::string error;CHECK(view.refresh(doc,480,320,error));
        CHECK(view.frame().entityCount==15&&view.frame().lightCount==3&&view.frame().warnings.empty());
        auto original=view.frame().rgba;auto c=chosen->components;c.material->roughness=.95;
        CHECK(doc.setComponents(chosen->id,c));CHECK(view.refresh(doc,480,320,error));auto& changed=view.frame().rgba;
        std::size_t pixels=0;for(std::size_t i=0;i<original.size();i+=4)if(original[i]!=changed[i]||original[i+1]!=changed[i+1]||original[i+2]!=changed[i+2])++pixels;
        CHECK(pixels>50);CHECK(doc.undo());CHECK(view.refresh(doc,480,320,error));CHECK(view.frame().rgba==original);
        std::cout<<"PASS material studio: five editable spheres, 3 lights, roughness edit changed "<<pixels<<" pixels; exact undo\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
