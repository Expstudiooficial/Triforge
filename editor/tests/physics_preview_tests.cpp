#include "triforge/physics_preview.hpp"
#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
#include <sstream>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        Document original;Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{};
        Transform t;t.position={0,3,0};auto id=original.create("Drop cube",{},t,cube);CHECK(id);
        Components plane;plane.mesh=Mesh{MeshKind::Plane,{}};Transform floor;floor.scale={10,1,10};CHECK(original.create("Floor",{},floor,plane));
        Components light;light.light=Light{};CHECK(original.create("Sun",{}, {},light));CHECK(original.select(id));
        std::ostringstream saved;CHECK(original.save(saved));
        PhysicsPreview session;std::string err;CHECK(session.start(original,err)&&session.active()&&session.dynamicBodies()==1&&!session.document()->canUndo());
        SoftwareViewport view;OrbitCamera camera;camera.target={0,1.5,0};
        CHECK(view.refresh(*session.document(),320,240,err,camera));auto before=view.frame().rgba;
        CHECK(session.advance(.1,err)&&session.steps()==6);CHECK(session.document()->find(*id)->transform.position[1]<3);
        CHECK(view.refresh(*session.document(),320,240,err,camera)&&view.frame().rgba!=before);
        session.pause(true);auto steps=session.steps();auto pos=session.document()->find(*id)->transform.position;
        CHECK(session.advance(1,err)&&session.steps()==steps&&session.document()->find(*id)->transform.position==pos);
        CHECK(session.singleStep(err)&&session.steps()==steps+1&&session.document()->find(*id)->transform.position[1]<pos[1]);
        session.pause(false);CHECK(!session.singleStep(err));
        for(int i=0;i<180;++i)CHECK(session.advance(1./60.,err));
        auto y=session.document()->find(*id)->transform.position[1];CHECK(y>.45&&y<.56);
        CHECK(session.contacts()>0);
        session.stop();CHECK(!session.active()&&!session.document());
        std::ostringstream after;CHECK(original.save(after)&&after.str()==saved.str());
        CHECK(view.refresh(original,320,240,err,camera)&&view.frame().rgba==before);
        Document empty;CHECK(!session.start(empty,err)&&!session.active());
        std::cout<<"PASS real gravity, floor collision y="<<y<<", pause/single-step/resume/stop, exact authored file and rendered restore\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
