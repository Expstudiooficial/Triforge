#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
#include <tuple>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    try{
        Document d;SoftwareViewport view;std::string error;
        CHECK(!view.pick(.5,.5,0).valid);
        Components camera;camera.camera=Camera{};Transform ct;ct.position={0,1.6,6};CHECK(d.create("Camera",{},ct,camera));
        Components light;light.light=Light{};Transform lt;lt.rotationDegrees={-50,-30,0};CHECK(d.create("Sun",{},lt,light));
        Components red;red.mesh=Mesh{MeshKind::Cube,{}};red.material=Material{{.8,.15,.1},.5,0};
        Transform t;t.position={0,.5,0};auto redId=d.create("Front cube",{},t,red);CHECK(redId);
        Components blue=red;blue.material->albedo={.1,.2,.9};t.position[2]=-2;
        auto behind=d.create("Behind cube",{},t,blue);CHECK(behind);
        CHECK(view.refresh(d,320,240,error));
        auto revision=view.frame().revision;
        CHECK(view.pick(.02,.02,revision).valid&&!view.pick(.02,.02,revision).entity);
        CHECK(!view.pick(-.01,.5,revision).valid);CHECK(!view.pick(1,.5,revision).valid);
        CHECK(!view.pick(.5,.5,revision+1).valid);
        auto findRed=[&](){
            const auto& f=view.frame();
            // Derive coordinates from actual colored on-screen geometry, not guessed pixel location.
            for(int y=20;y<f.height-20;y++)for(int x=20;x<f.width-20;x++){
                const auto i=static_cast<std::size_t>(y*f.width+x)*4;
                if(f.rgba[i]>f.rgba[i+1]+20&&f.rgba[i]>f.rgba[i+2]+20)
                    return std::pair{(x+.5)/f.width,(y+.5)/f.height};
            }
            throw std::runtime_error("No red runtime geometry");
        };
        const auto [u,v]=findRed();auto hit=view.pick(u,v,revision);CHECK(hit.valid&&hit.entity==redId);
        Transform parentT;parentT.position={1,0,0};parentT.rotationDegrees={0,20,0};auto parent=d.create("Parent",{},parentT);
        CHECK(parent&&d.reparent(*redId,parent));CHECK(view.refresh(d,320,240,error));
        CHECK(!view.pick(u,v,revision).valid);
        const auto [u2,v2]=findRed();hit=view.pick(u2,v2,view.frame().revision);CHECK(hit.valid&&hit.entity==redId);
        CHECK(d.undo());CHECK(view.refresh(d,320,240,error));CHECK(view.pick(u,v,view.frame().revision).entity==redId);
        std::cout<<"PASS pick visible front mesh, sky background, overlapping depth, transformed parent, stale-frame rejection and undo\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
