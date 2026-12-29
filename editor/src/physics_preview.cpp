#include "triforge/physics_preview.hpp"
#include "triforge/runtime_export.hpp"
#include <sstream>
#include "engine/SceneLoader.h"
#include <algorithm>
#include <cmath>
namespace triforge::editor {
namespace {
constexpr double fixedDt=1./60.;
bool bounded(const Transform& t){
    for(auto x:t.position)if(!std::isfinite(x)||std::abs(x)>10000)return false;
    for(auto x:t.rotationDegrees)if(!std::isfinite(x)||std::abs(x)>36000)return false;
    for(auto x:t.scale)if(!std::isfinite(x)||std::abs(x)<.01||std::abs(x)>1000)return false;
    return true;
}
engine::Vec3 vec(const std::array<double,3>& v){return {float(v[0]),float(v[1]),float(v[2])};}
engine::Vec3 boxExtents(const Transform& t){
    const auto q=engine::eulerXYZDegrees(vec(t.rotationDegrees));
    const auto r=engine::Mat4::rotation(q);
    const auto x=r.transformDirection({float(std::abs(t.scale[0])*.5),0,0});
    const auto y=r.transformDirection({0,float(std::abs(t.scale[1])*.5),0});
    const auto z=r.transformDirection({0,0,float(std::abs(t.scale[2])*.5)});
    return {std::abs(x.x)+std::abs(y.x)+std::abs(z.x),std::abs(x.y)+std::abs(y.y)+std::abs(z.y),std::abs(x.z)+std::abs(y.z)+std::abs(z.z)};
}
}
bool PhysicsPreview::start(const Document& source,std::string& error){
    if(active()){error="Physics preview already active";return false;}
    if(source.entities().size()>10000){error="Scene too large for physics preview";return false;}
    engine::Scene candidate;std::vector<Body> bodies;
    const auto authored=std::count_if(source.entities().begin(),source.entities().end(),[](const auto& e){return e.components.physics.has_value();});
    if(authored){
        if(authored>512){error="Physics preview body limit reached";return false;}
        for(const auto& e:source.entities()){
            if(e.components.mesh&&e.components.mesh->kind==MeshKind::Gltf){error="External asset preview requires a project asset root";return false;}
            if(e.components.physics&&!bounded(e.transform)){error="Physics preview transform outside supported bounds";return false;}
        }
        // Use the same actual v2 scene loader that the exported game uses:
        // no duplicate field-to-runtime mapping in the editor play path.
        std::ostringstream json;if(!exportRuntimeScene(source,"Physics preview",json,error))return false;
        auto loaded=engine::loadSceneJson(json.str());
        if(!loaded.ok||loaded.physicsBodyCount!=static_cast<std::size_t>(authored)){error=loaded.errors.empty()?"Physics scene body count mismatch":loaded.errors.front();return false;}
        for(const auto& e:source.entities())if(e.components.physics&&e.components.physics->body==BodyKind::Dynamic){
            auto it=loaded.idMap.find(e.id);if(it==loaded.idMap.end()){error="Physics preview entity missing";return false;}
            bodies.push_back({e.id,it->second,e.transform});
        }
        candidate=std::move(loaded.scene);
    }else for(const auto& e:source.entities()){
        if(e.parent||!e.components.mesh||e.components.mesh->kind==MeshKind::Gltf)continue;
        const auto kind=e.components.mesh->kind;
        if(!bounded(e.transform)){error="Physics preview transform outside supported bounds";return false;}
        if(candidate.registry().entityCount()>=512){error="Physics preview body limit reached";return false;}
        const auto& t=e.transform;engine::Collider collider;
        if(kind==MeshKind::Plane){
            // Preview supports horizontal static planes only. Collider top matches plane height.
            if(std::abs(std::remainder(t.rotationDegrees[0],360.))>1e-4||std::abs(std::remainder(t.rotationDegrees[2],360.))>1e-4||
               std::abs(std::remainder(t.rotationDegrees[1],360.))>1e-4)continue;
            collider.halfExtents={float(std::abs(t.scale[0])*.5),.05f,float(std::abs(t.scale[2])*.5)};
            collider.offset={0,-.05f,0};auto id=candidate.createEntity(vec(t.position));candidate.registry().add<engine::Collider>(id,collider);
        }else if(kind==MeshKind::Sphere||kind==MeshKind::Cube){
            if(kind==MeshKind::Sphere){collider.shape=engine::ColliderShape::Sphere;collider.radius=float(std::max({std::abs(t.scale[0]),std::abs(t.scale[1]),std::abs(t.scale[2])})*.5);}
            else collider.halfExtents=boxExtents(t);
            const auto id=candidate.createEntity(vec(t.position));
            candidate.registry().add<engine::Collider>(id,collider);candidate.registry().add<engine::RigidBody>(id,{});
            bodies.push_back({e.id,id,t});
        }
    }
    if(bodies.empty()){error=authored?"Physics preview needs a dynamic body":"Physics preview needs a root cube or sphere";return false;}
    auto copy=source.simulationCopy({});if(!copy){error="Cannot clone scene";return false;}
    scene_=std::move(candidate);dynamic_=std::move(bodies);preview_=std::move(copy);
    paused_=false;accumulator_=0;steps_=0;world_=engine::PhysicsWorld{};error.clear();return true;
}
void PhysicsPreview::stop(){preview_.reset();dynamic_.clear();scene_=engine::Scene{};world_=engine::PhysicsWorld{};paused_=false;accumulator_=0;steps_=0;}
bool PhysicsPreview::step(std::string& error){
    if(!active()){error="Physics preview is not running";return false;}
    world_.step(scene_,float(fixedDt));std::vector<std::pair<EntityId,Transform>> next;next.reserve(dynamic_.size());
    for(const auto& b:dynamic_){
        auto* t=scene_.registry().get<engine::Transform>(b.runtime);
        if(!t){error="Physics body missing";stop();return false;}
        auto tr=b.original;tr.position={t->position.x,t->position.y,t->position.z};
        if(!bounded(tr)){error="Physics preview exceeded scene bounds";stop();return false;}
        next.emplace_back(b.id,tr);
    }
    auto copy=preview_->simulationCopy(next);
    if(!copy){error="Invalid physics preview transform";stop();return false;}
    preview_=std::move(copy);++steps_;error.clear();return true;
}
bool PhysicsPreview::advance(double seconds,std::string& error){
    error.clear();if(!active()||paused_)return true;
    if(!std::isfinite(seconds)||seconds<0){error="Invalid preview time delta";return false;}
    accumulator_+=std::min(seconds,8*fixedDt);
    for(int i=0;i<8&&accumulator_+1e-9>=fixedDt;++i){accumulator_=std::max(0.,accumulator_-fixedDt);if(!step(error))return false;}
    return true;
}
bool PhysicsPreview::singleStep(std::string& error){
    if(!active()||!paused_){error="Pause preview before stepping";return false;}
    return step(error);
}
}
