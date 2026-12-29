#include "triforge/runtime_export.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <ostream>
#include <sstream>
#include <string_view>

namespace triforge::editor {
namespace {
bool unit(double x){return std::isfinite(x)&&x>=0&&x<=1;}
bool color(const std::array<double,3>& a){return std::all_of(a.begin(),a.end(),unit);}
bool inRange(double x,double low,double high){return std::isfinite(x)&&x>low&&x<high;}
bool safeRelativePath(std::string_view path){
    if(path.empty()||path.size()>1024||path.front()=='/'||path.find('\\')!=path.npos||path.find(':')!=path.npos)return false;
    for(std::size_t begin=0;begin<path.size();){
        auto end=path.find('/',begin);if(end==path.npos)end=path.size();
        auto part=path.substr(begin,end-begin);
        if(part.empty()||part==".."||part=="."||std::any_of(part.begin(),part.end(),[](unsigned char c){return c<32||c==127;}))return false;
        begin=end+1;
    }
    return path.back()!='/';
}
void jsonString(std::ostream& out,std::string_view text){
    constexpr char hex[]="0123456789abcdef";
    out<<'"';
    for(unsigned char c:text){
        if(c=='"'||c=='\\')out<<'\\'<<static_cast<char>(c);
        else if(c<32)out<<"\\u00"<<hex[c>>4]<<hex[c&15];
        else out<<static_cast<char>(c);
    }
    out<<'"';
}
void vec(std::ostream& out,const std::array<double,3>& a){out<<"["<<a[0]<<","<<a[1]<<","<<a[2]<<"]";}
const char* meshName(MeshKind kind){
    switch(kind){case MeshKind::Cube:return "cube";case MeshKind::Plane:return "plane";case MeshKind::Sphere:return "sphere";case MeshKind::Gltf:return "gltf";}
    return nullptr;
}
}
std::optional<std::string> validateComponents(const Components& c){
    if(c.camera){auto v=*c.camera;if(!inRange(v.fovY,1,179)||!std::isfinite(v.nearPlane)||v.nearPlane<=0||
        !std::isfinite(v.farPlane)||v.farPlane<=v.nearPlane)return "Invalid camera";}
    if(c.light){const auto& v=*c.light;
        if((v.kind!=LightKind::Directional&&v.kind!=LightKind::Point)||!color(v.color)||
          !std::isfinite(v.intensity)||v.intensity<0||!std::isfinite(v.range)||v.range<=0)return "Invalid light";}
    if(c.mesh&&(!meshName(c.mesh->kind)||(c.mesh->kind==MeshKind::Gltf&&!safeRelativePath(c.mesh->path))||
       (c.mesh->kind!=MeshKind::Gltf&&!c.mesh->path.empty())))return "Invalid mesh or asset path";
    if(c.material){
        const auto& m=*c.material;
        if(!color(m.albedo)||!unit(m.roughness)||!unit(m.metallic)||!std::isfinite(m.emissiveIntensity)||
           m.emissiveIntensity<0||m.emissiveIntensity>std::numeric_limits<float>::max())return "Invalid material";
        for(double v:m.emissive)if(!std::isfinite(v)||v<0||v>std::numeric_limits<float>::max()||
            v*m.emissiveIntensity>std::numeric_limits<float>::max())return "Invalid material emissive";
    }
    if(c.physics){const auto& p=*c.physics;
        auto finiteFloat=[](double x){return std::isfinite(x)&&std::abs(x)<=std::numeric_limits<float>::max();};
        auto positiveFloat=[&](double x){return finiteFloat(x)&&x>0&&static_cast<float>(x)>0;};
        if((p.body!=BodyKind::Static&&p.body!=BodyKind::Dynamic)||
           (p.collider!=ColliderKind::Box&&p.collider!=ColliderKind::Sphere&&p.collider!=ColliderKind::Capsule)||
           !finiteFloat(p.mass)||(p.body==BodyKind::Dynamic&&!positiveFloat(p.mass))||
           !unit(p.restitution)||!finiteFloat(p.friction)||p.friction<0||!finiteFloat(p.gravityScale)||
           !std::all_of(p.halfExtents.begin(),p.halfExtents.end(),positiveFloat)||
           !positiveFloat(p.radius)||!finiteFloat(p.halfHeight)||p.halfHeight<0||
           !std::all_of(p.offset.begin(),p.offset.end(),finiteFloat))return "Invalid physics properties";
    }
    return std::nullopt;
}
bool exportRuntimeScene(const Document& doc,const std::string& sceneName,std::ostream& output,std::string& error){
    std::map<EntityId,Components> components;
    for(const auto& e:doc.entities())components.emplace(e.id,e.components);
    return exportRuntimeScene(doc,components,sceneName,output,error);
}
bool exportRuntimeScene(const Document& doc,const std::map<EntityId,Components>& components,
                        const std::string& sceneName,std::ostream& output,std::string& error){
    auto fail=[&](std::string message){error=std::move(message);return false;};
    if(sceneName.empty()||sceneName.size()>256)return fail("Invalid scene name");
    bool version2=false;
    for(const auto& [id,c]:components){
        auto* entity=doc.find(id);
        if(!entity)return fail("Component references missing entity");
        if(const auto problem=validateComponents(c))return fail(*problem);
        if(c.physics){if(entity->parent)return fail("Physics requires a root entity");version2=true;}
        if(c.material&&hasEmissive(*c.material))version2=true;
    }
    std::vector<const Entity*> entities;
    for(const auto& e:doc.entities())entities.push_back(&e);
    std::sort(entities.begin(),entities.end(),[](const auto* a,const auto* b){return a->id<b->id;});
    std::ostringstream data;data.imbue(std::locale::classic());data<<std::setprecision(std::numeric_limits<double>::max_digits10);
    data<<"{\n  \"format\":\"triforge-scene\",\n  \"version\":"<<(version2?2:1)<<",\n  \"name\":";
    jsonString(data,sceneName);data<<",\n  \"entities\":[";
    bool first=true;
    for(const auto* e:entities){
        if(!first)data<<",";
        first=false;
        data<<"\n    {\"id\":"<<e->id<<",\"parent\":"<<e->parent.value_or(0)<<",\"name\":";
        jsonString(data,e->name);data<<",\"transform\":{\"position\":";
        vec(data,e->transform.position);data<<",\"rotation_euler_deg\":";vec(data,e->transform.rotationDegrees);
        data<<",\"scale\":";vec(data,e->transform.scale);
        data<<"},\"components\":{";
        auto it=components.find(e->id);bool componentFirst=true;
        auto key=[&](const char* name){if(!componentFirst)data<<",";componentFirst=false;jsonString(data,name);data<<":";};
        if(it!=components.end()){
            const auto& c=it->second;
            if(c.camera){const auto& v=*c.camera;key("camera");data<<"{\"fov_y_deg\":"<<v.fovY<<",\"near\":"<<v.nearPlane<<",\"far\":"<<v.farPlane<<"}";}
            if(c.light){const auto& v=*c.light;key("light");data<<"{\"type\":\""<<(v.kind==LightKind::Directional?"directional":"point")<<"\",\"color\":";vec(data,v.color);data<<",\"intensity\":"<<v.intensity;if(v.kind==LightKind::Point)data<<",\"range\":"<<v.range;data<<"}";}
            if(c.mesh){const auto& v=*c.mesh;key("mesh");data<<"{\"kind\":\""<<meshName(v.kind)<<"\"";if(v.kind==MeshKind::Gltf){data<<",\"path\":";jsonString(data,v.path);}data<<"}";}
            if(c.material){const auto& v=*c.material;key("material");data<<"{\"albedo\":";vec(data,v.albedo);data<<",\"roughness\":"<<v.roughness<<",\"metallic\":"<<v.metallic;
                if(hasEmissive(v)){data<<",\"emissive\":";vec(data,v.emissive);data<<",\"emissive_intensity\":"<<v.emissiveIntensity;}
                data<<"}";}
            if(c.physics){const auto& p=*c.physics;key("physics");
                data<<"{\"body\":\""<<(p.body==BodyKind::Static?"static":"dynamic")<<"\",\"mass\":"<<p.mass
                    <<",\"restitution\":"<<p.restitution<<",\"friction\":"<<p.friction
                    <<",\"gravity_scale\":"<<p.gravityScale<<",\"use_gravity\":"<<(p.useGravity?"true":"false")
                    <<",\"collider\":{\"kind\":\""<<(p.collider==ColliderKind::Box?"box":p.collider==ColliderKind::Sphere?"sphere":"capsule")
                    <<"\",\"half_extents\":";vec(data,p.halfExtents);
                data<<",\"radius\":"<<p.radius<<",\"half_height\":"<<p.halfHeight<<",\"offset\":";vec(data,p.offset);
                data<<",\"is_trigger\":"<<(p.isTrigger?"true":"false")<<"}}";
            }
        }
        data<<"}}";
    }
    data<<"\n  ]\n}\n";
    output<<data.str();if(!output)return fail("Unable to write runtime scene");error.clear();return true;
}
}
