#include "triforge/physics_preview.hpp"
#include "triforge/runtime_export.hpp"
#include "triforge/software_viewport.hpp"
#include "engine/SceneLoader.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(int argc,char** argv){
    try{
        Document doc;Components camera;camera.camera=Camera{};Transform ct;ct.position={0,1.8,7};CHECK(doc.create("Camera",{},ct,camera));
        Components sun;sun.light=Light{};Transform lt;lt.rotationDegrees={-50,-30,0};CHECK(doc.create("Sun",{},lt,sun));
        Components ground;ground.mesh=Mesh{MeshKind::Plane,{}};ground.physics=Physics{};ground.physics->body=BodyKind::Static;
        ground.physics->halfExtents={5,.05,5};ground.physics->offset={0,-.05,0};Transform floor;floor.scale={10,1,10};
        auto floorId=doc.create("Static ground",{},floor,ground);CHECK(floorId);
        Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{};cube.physics=Physics{};
        cube.physics->mass=2;cube.physics->restitution=.1;cube.physics->friction=.7;cube.physics->gravityScale=.5;
        Transform t;t.position={0,3,0};auto cubeId=doc.create("Authored body",{},t,cube);CHECK(cubeId);
        CHECK(!doc.reparent(*cubeId,*floorId));
        CHECK(!doc.create("Invalid child",floorId,t,cube));
        auto child=doc.create("Child",floorId);CHECK(child&&!doc.setComponents(*child,cube));
        auto invalid=cube;invalid.physics->mass=0;CHECK(!doc.setComponents(*cubeId,invalid));
        auto capsule=cube;capsule.physics->collider=ColliderKind::Capsule;capsule.physics->radius=.2;capsule.physics->halfHeight=.3;
        capsule.physics->body=BodyKind::Static;capsule.physics->isTrigger=true;Transform trigger;trigger.position={3,1,0};
        auto capId=doc.create("Capsule trigger",{},trigger,capsule);CHECK(capId);
        CHECK(doc.select(cubeId));
        auto snapshot=doc.entities();std::stringstream project;CHECK(doc.save(project)&&project.str().starts_with("TFSCENE 3\n"));
        Document reopened;std::string error;CHECK(reopened.load(project,error)&&reopened.entities()==snapshot&&reopened.selection()==cubeId);
        std::ostringstream json;CHECK(exportRuntimeScene(reopened,"Physics Authoring",json,error));
        CHECK(json.str().find("\"version\":2")!=std::string::npos);
        auto loaded=engine::loadSceneJson(json.str());CHECK(loaded.ok&&loaded.physicsBodyCount==3);
        const auto rid=loaded.idMap.at(*cubeId);auto* body=loaded.scene.registry().get<engine::RigidBody>(rid);
        CHECK(body&&!body->isStatic&&body->mass==2&&std::abs(body->gravityScale-.5f)<1e-6&&std::abs(body->friction-.7f)<1e-6);
        const auto* cap=loaded.scene.registry().get<engine::Collider>(loaded.idMap.at(*capId));
        CHECK(cap&&cap->shape==engine::ColliderShape::Capsule&&cap->isTrigger);
        if(argc==2){std::ofstream out(argv[1]);out<<json.str();CHECK(out);}
        PhysicsPreview session;CHECK(session.start(reopened,error)&&session.dynamicBodies()==1);
        for(int i=0;i<240;++i)CHECK(session.advance(1./60.,error));
        auto y=session.document()->find(*cubeId)->transform.position[1];CHECK(y>.45&&y<.56);
        CHECK(session.document()->find(*floorId)->transform==floor);
        session.stop();CHECK(reopened.entities()==snapshot);
        auto removed=cube;removed.physics.reset();CHECK(reopened.setComponents(*cubeId,removed));
        CHECK(reopened.undo()&&reopened.find(*cubeId)->components.physics==cube.physics);
        Document old;CHECK(old.create("Old scene"));std::stringstream legacy;CHECK(old.save(legacy)&&legacy.str().starts_with("TFSCENE 2\n"));
        CHECK(reopened.load(legacy,error)&&!reopened.entities().front().components.physics);
        std::ostringstream oldJson;CHECK(exportRuntimeScene(reopened,"V1",oldJson,error)&&oldJson.str().find("\"version\":1")!=std::string::npos);
        CHECK(engine::loadSceneJson(oldJson.str()).ok);
        std::cout<<"PASS TFSCENE v3 persistence and v2 runtime loader (3 bodies), root-only validation, undo, legacy v1 export, authored physics play settles y="<<y<<"\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
