#include "triforge/software_viewport.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        Document d;Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{};
        Transform t;t.position={0,.5,0};auto id=d.create("Cube",{},t,cube);CHECK(id);
        Components light;light.light=Light{};Transform lt;lt.rotationDegrees={-50,-30,0};CHECK(d.create("Sun",{},lt,light));
        const auto original=d.entities();SoftwareViewport view;std::string error;OrbitCamera camera;
        CHECK(!view.refresh(d,320,240,error)); // no authored camera
        CHECK(view.refresh(d,320,240,error,camera));CHECK(view.frame().entityCount==2&&!view.frame().rgba.empty());
        auto initial=view.frame().rgba;auto rev=view.frame().revision;
        CHECK(view.refresh(d,320,240,error,camera)&&view.frame().revision==rev);
        auto pivot=view.worldPivot(*id,rev);CHECK(pivot&&*pivot==t.position);
        auto g=view.translationGizmo(*id,rev);CHECK(g);
        CHECK(view.pick(g->pivot.u,g->pivot.v,rev).entity==id);
        CHECK(camera.orbit(75,12)&&view.refresh(d,320,240,error,camera));CHECK(view.frame().rgba!=initial);
        CHECK(!view.pick(.5,.5,rev).valid&&!view.worldPivot(*id,rev));
        auto rotated=view.frame().rgba;CHECK(camera.pan(25,15,240)&&view.refresh(d,320,240,error,camera));CHECK(view.frame().rgba!=rotated);
        auto panned=view.frame().rgba;CHECK(camera.zoom(1)&&view.refresh(d,320,240,error,camera));CHECK(view.frame().rgba!=panned);
        CHECK(camera.focus(*pivot));CHECK(view.refresh(d,320,240,error,camera));
        CHECK(d.entities()==original);camera=OrbitCamera{};CHECK(view.refresh(d,320,240,error,camera)&&view.frame().rgba==initial);
        CHECK(camera.orbit(0,10000)&&camera.pitchDegrees==85);
        CHECK(camera.zoom(10000)&&camera.distance>=.25);
        auto invalid=camera;invalid.target[0]=std::numeric_limits<double>::quiet_NaN();auto old=view.frame().revision;
        CHECK(!view.refresh(d,320,240,error,invalid)&&view.frame().revision==old);
        std::cout<<"PASS standalone camera without authored camera, cache generation, orbit/pan/zoom/focus, picking, stale revision, exact reset and original document preserved\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
