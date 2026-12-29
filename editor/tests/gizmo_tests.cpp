#include "triforge/software_viewport.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    try{
        Document d;SoftwareViewport view;std::string error;Components camera;camera.camera=Camera{};Transform ct;ct.position={0,1.6,6};CHECK(d.create("Camera",{},ct,camera));
        Components light;light.light=Light{};CHECK(d.create("Sun",{}, {},light));
        Transform pt;pt.position={0,0,0};pt.rotationDegrees={0,35,0};pt.scale={2,1,1};auto parent=d.create("Parent",{},pt);CHECK(parent);
        Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{};
        Transform t;t.position={0,.5,0};auto id=d.create("Cube",parent,t,cube);CHECK(id);
        CHECK(view.refresh(d,640,480,error));auto revision=view.frame().revision;
        CHECK(!view.translationGizmo(*id,revision+1));auto g=view.translationGizmo(*id,revision);CHECK(g&&g->axes[0].visible);
        auto a=g->axes[0];double du=a.unitEnd.u-g->pivot.u,dv=a.unitEnd.v-g->pivot.v;
        auto amount=translationAxisDelta(*g,0,du,dv,640,480);
        CHECK(amount&&std::abs(*amount-1)<1e-6);
        // Perspective midpoint isn't necessarily 0.5 units; reconstruct projected target exactly.
        auto half=translationAxisDelta(*g,0,du*.5,dv*.5,640,480);CHECK(half);
        auto check=g->pivotW+*half*(a.unitW-g->pivotW);
        CHECK(std::abs(*half*a.unitW/check-.5)<1e-6);
        CHECK(!translationAxisDelta(*g,3,.1,.1,640,480));
        auto snapped=gizmoTransform(*g,0,TransformTool::Move,t,du*.62,dv*.62,640,480,true);
        CHECK(snapped&&std::abs(std::round(snapped->position[0]*4)-snapped->position[0]*4)<1e-8);
        const double axisLen=std::hypot(du*640,dv*480);
        CHECK(axisLen>3);
        const double du100=du*100/axisLen,dv100=dv*100/axisLen;
        auto rotate=gizmoTransform(*g,0,TransformTool::Rotate,t,du100,dv100,640,480,true);
        CHECK(rotate&&std::abs(rotate->rotationDegrees[0]-75)<1e-8&&rotate->position==t.position&&rotate->scale==t.scale);
        auto scale=gizmoTransform(*g,0,TransformTool::Scale,t,du100,dv100,640,480,false);
        CHECK(scale&&std::abs(scale->scale[0]-2)<1e-8&&scale->position==t.position&&scale->rotationDegrees==t.rotationDegrees);
        auto mirrored=t;mirrored.scale[0]=-2;
        auto mirroredScale=gizmoTransform(*g,0,TransformTool::Scale,mirrored,-du100,-dv100,640,480,false);
        CHECK(mirroredScale&&std::abs(mirroredScale->scale[0]+1)<1e-8);
        CHECK(!gizmoTransform(*g,3,TransformTool::Scale,t,du100,dv100,640,480,false));
        auto original=view.frame().rgba;auto next=t;next.position[0]+=*amount;CHECK(d.setTransform(*id,next));
        CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba!=original);
        auto moved=view.translationGizmo(*id,view.frame().revision);CHECK(moved);
        CHECK(std::abs(moved->pivot.u-a.unitEnd.u)<1e-5&&std::abs(moved->pivot.v-a.unitEnd.v)<1e-5);
        CHECK(d.undo());CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba==original);
        CHECK(d.setTransform(*id,*rotate));CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba!=original);
        auto rotatedFrame=view.frame().rgba;CHECK(d.undo());CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba==original);
        CHECK(d.setTransform(*id,*scale));CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba!=original&&view.frame().rgba!=rotatedFrame);
        CHECK(d.undo());CHECK(view.refresh(d,640,480,error));CHECK(view.frame().rgba==original);
        std::cout<<"PASS rotate/scale/snap and perspective-correct local axis drag, rotated/scaled parent, stale-frame validation, real changed frame and exact undo\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
