#include "triforge/agent_tools.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <sstream>
#include <stdexcept>
using namespace triforge::editor;
namespace triforge::agent {
namespace {
Result good(std::string t="{\"ok\":true}") { return {true,std::move(t)}; }
Result bad(std::string t) { return {false,std::move(t)}; }
void require(bool v,const char* m){ if(!v) throw std::invalid_argument(m); }
const Json& value(const Json& j,const std::string& k){auto p=j.find(k);require(p!=nullptr,"Missing argument");return *p;}
std::string str(const Json& j){require(j.isString(),"Expected string");return j.str;}
double num(const Json& j){require(j.isNumber()&&std::isfinite(j.number),"Expected finite number");return j.number;}
bool boolean(const Json& j){require(j.isBool(),"Expected boolean");return j.boolean;}
EntityId id(const Json& j){auto s=str(j);require(!s.empty()&&s.size()<=20&&s[0]>='1'&&s[0]<='9',"Invalid entity id");EntityId n{};auto p=std::from_chars(s.data(),s.data()+s.size(),n);require(p.ec==std::errc{}&&p.ptr==s.data()+s.size()&&n>0,"Invalid entity id");return n;}
std::string idstr(EntityId n){return jsonString(std::to_string(n));}
std::optional<EntityId> parent(const Json& j){return j.type==Json::Type::Null?std::nullopt:std::optional<EntityId>(id(j));}
std::string number(double v) {std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(17)<<v;return s.str();}
std::array<double,3> vec(const Json& j){require(j.isArray()&&j.array.size()==3,"Expected exactly three numbers");return {num(j.array[0]),num(j.array[1]),num(j.array[2])};}
std::string vecstr(const std::array<double,3>& v){return "["+number(v[0])+","+number(v[1])+","+number(v[2])+"]";}
std::string entity(const Entity& e){
    std::string out="{\"id\":"+idstr(e.id)+",\"name\":"+jsonString(e.name)+",\"parent\":"+(e.parent?idstr(*e.parent):"null")+
    ",\"position\":"+vecstr(e.transform.position)+",\"rotationDegrees\":"+vecstr(e.transform.rotationDegrees)+",\"scale\":"+vecstr(e.transform.scale)+",\"components\":[";
    bool first=true;auto comp=[&](bool present,const char* name){if(present){if(!first)out+=",";out+=jsonString(name);first=false;}};
    comp(bool(e.components.camera),"camera");comp(bool(e.components.light),"light");comp(bool(e.components.mesh),"mesh");comp(bool(e.components.material),"material");comp(bool(e.components.physics),"physics");
    return out+"]}";
}
std::string created(std::optional<EntityId> i){return "{\"id\":"+idstr(*i)+"}";}
using Field=std::pair<std::string,std::string>;
const std::string sid="{\"type\":\"string\",\"pattern\":\"^[1-9][0-9]{0,19}$\"}";
const std::string snum="{\"type\":\"number\"}";
const std::string sbool="{\"type\":\"boolean\"}";
const std::string svec="{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3}";
const std::string sname="{\"type\":\"string\",\"minLength\":1,\"maxLength\":128}";
const std::string sparent="{\"anyOf\":["+sid+",{\"type\":\"null\"}]}";
std::string schema(const std::vector<Field>& f){
    std::string out="{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{",req="[";bool first=true;
    for(const auto& [k,s]:f){if(!first){out+=",";req+=",";}first=false;out+=jsonString(k)+":"+s;req+=jsonString(k);}
    return out+"},\"required\":"+req+"]}";
}
bool match(const Json& j,const Json& s) {
    if(auto any=s.find("anyOf")){for(auto& x:any->array)if(match(j,x))return true;return false;}
    auto ty=s.find("type");if(!ty)return false;
    if(ty->str=="null")return j.type==Json::Type::Null;
    if(ty->str=="number"||ty->str=="integer"){
        if(!j.isNumber()||!std::isfinite(j.number)||(ty->str=="integer"&&std::floor(j.number)!=j.number))return false;
        if(auto p=s.find("minimum");p&&j.number<p->number)return false;
        if(auto p=s.find("maximum");p&&j.number>p->number)return false;
        return true;
    }
    if(ty->str=="boolean")return j.isBool();
    if(ty->str=="string"){
        if(!j.isString()||j.str.find('\0')!=std::string::npos)return false;
        if(auto p=s.find("minLength");p&&j.str.size()<p->number)return false;
        if(auto p=s.find("maxLength");p&&j.str.size()>p->number)return false;
        if(s.find("pattern")){try{(void)id(j);}catch(...){return false;}}
        if(auto a=s.find("enum")){for(const auto& v:a->array)if(v.str==j.str)return true;return false;}
        return true;
    }
    if(ty->str=="array"){
        if(!j.isArray()||j.array.size()>128)return false;
        if(auto p=s.find("minItems");p&&j.array.size()<p->number)return false;
        if(auto p=s.find("maxItems");p&&j.array.size()>p->number)return false;
        auto item=s.find("items");if(!item)return false;
        std::set<std::string> seen;
        for(auto& v:j.array){
            if(!match(v,*item))return false;
            if(auto u=s.find("uniqueItems");u&&u->boolean&&!seen.insert(jsonEncode(v)).second)return false;
        }
        return true;
    }
    return false;
}
bool validArgs(const Json& args,const std::string& raw){
    if(!args.isObject()||!uniqueKeys(args))return false;
    auto s=engine::parseJson(raw);
    if(!s.ok)return false;
    auto props=s.value.find("properties");
    if(!props||args.object.size()!=props->object.size())return false;
    for(auto& [key,field]:props->object){auto j=args.find(key);if(!j||!match(*j,field))return false;}
    return true;
}
}
std::string jsonString(const std::string& s){
    std::string out="\"";const char* hex="0123456789abcdef";
    for(unsigned char c:s){if(c=='"'||c=='\\'){out+='\\';out+=char(c);}else if(c<32){out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}else out+=char(c);}
    return out+"\"";
}
std::string jsonEncode(const Json& j){
    switch(j.type){
        case Json::Type::Null:return "null";
        case Json::Type::Bool:return j.boolean?"true":"false";
        case Json::Type::Number:return number(j.number);
        case Json::Type::String:return jsonString(j.str);
        case Json::Type::Array:case Json::Type::Object:{
            bool object=j.isObject();std::string s=object?"{":"[";bool first=true;
            if(object){for(auto& [k,v]:j.object){if(!first)s+=",";first=false;s+=jsonString(k)+":"+jsonEncode(v);}}
            else{for(auto& v:j.array){if(!first)s+=",";first=false;s+=jsonEncode(v);}}
            return s+(object?"}":"]");
        }
    }
    return "null";
}
bool uniqueKeys(const Json& j){
    if(j.isObject()){std::set<std::string> keys;for(auto& [k,v]:j.object)if(!keys.insert(k).second||!uniqueKeys(v))return false;}
    else if(j.isArray()){for(auto& v:j.array)if(!uniqueKeys(v))return false;}
    return true;
}
void Tools::add(Descriptor d,std::function<Result(const Json&)> f){descriptors_.push_back(d);entries_.push_back({std::move(d),std::move(f)});}
Tools::Tools(Document& d, Mode m,Approve a,Audit audit):doc_(d),mode_(m),approve_(std::move(a)),audit_(std::move(audit)){
    auto reg=[this](std::string name,std::string desc,Risk risk,std::vector<Field> fields,auto action){add({std::move(name),std::move(desc),schema(fields),risk},std::move(action));};
    auto get=[this](const Json& j)->const Entity&{auto e=doc_.find(id(value(j,"id")));require(e!=nullptr,"Unknown entity");return *e;};
    reg("scene_summary","Count entities and inspect the undo/redo state.",Risk::Read,{},[this](auto&){return good("{\"entities\":"+std::to_string(doc_.entities().size())+",\"canUndo\":"+(doc_.canUndo()?"true":"false")+",\"canRedo\":"+(doc_.canRedo()?"true":"false")+"}");});
    reg("scene_list","List up to 100 entities starting at the decimal offset.",Risk::Read,{{"offset",snum}},[this](auto& j){double n=num(value(j,"offset"));require(n>=0&&n<=100000&&std::floor(n)==n,"Invalid offset");std::size_t i=static_cast<std::size_t>(n),end=std::min(i+100,doc_.entities().size());std::string s="[";for(std::size_t k=i;k<end;k++){if(k!=i)s+=",";s+=entity(doc_.entities()[k]);}return good(s+"]");});
    reg("scene_export","Serialize an in-memory primitive-only project as TFSCENE text for explicit user saving. Limited to 1000 entities.",Risk::Read,{},[this](auto&){require(doc_.entities().size()<=1000,"Scene exceeds export limit");for(auto& e:doc_.entities())if(e.components.mesh&&e.components.mesh->kind==MeshKind::Gltf)return bad("External asset paths cannot be exported through agent tools");std::ostringstream s;if(!doc_.save(s))return bad("Export rejected");return good(jsonString(s.str()));});
    reg("scene_find","Find entities containing an exact case-sensitive name substring (up to 100).",Risk::Read,{{"query",sname}},[this](auto& j){auto q=str(value(j,"query"));std::string s="[";unsigned count=0;for(auto& e:doc_.entities())if(e.name.find(q)!=std::string::npos){if(count)s+=",";s+=entity(e);if(++count==100)break;}return good(s+"]");});
    reg("entity_get","Read entity identity, parent, transform and component names.",Risk::Read,{{"id",sid}},[get](auto& j){return good(entity(get(j)));});
    reg("entity_children","List up to 100 direct children of an entity (null for roots).",Risk::Read,{{"parent",sparent}},[this](auto& j){auto p=parent(value(j,"parent"));std::string s="[";unsigned count=0;for(auto& e:doc_.entities())if(e.parent==p){if(count)s+=",";s+=entity(e);if(++count==100)break;}return good(s+"]");});
    reg("selection_get","Read selected entity ID.",Risk::Read,{},[this](auto&){auto i=doc_.selection();return good(i?idstr(*i):"null");});
    reg("selection_set","Select an existing entity or deselect with null.",Risk::Edit,{{"id",sparent}},[this](auto& j){return doc_.select(parent(value(j,"id")))?good():bad("Selection rejected");});
    reg("entity_create","Create an empty entity at origin with an optional parent.",Risk::Edit,{{"name",sname},{"parent",sparent}},[this](auto& j){auto i=doc_.create(str(value(j,"name")),parent(value(j,"parent")));return i?good(created(i)):bad("Creation rejected");});
    for(auto [kind,suffix]:std::vector<std::pair<MeshKind,std::string>>{{MeshKind::Cube,"cube"},{MeshKind::Plane,"plane"},{MeshKind::Sphere,"sphere"}}){
        reg("entity_create_"+suffix,"Create a "+suffix+" primitive with material.",Risk::Edit,{{"name",sname},{"parent",sparent}},[this,kind](auto& j){Components c;c.mesh=Mesh{kind,{}};c.material=Material{};auto i=doc_.create(str(value(j,"name")),parent(value(j,"parent")),{},c);return i?good(created(i)):bad("Creation rejected");});
    }
    reg("entity_create_camera","Create an entity with default camera.",Risk::Edit,{{"name",sname},{"parent",sparent}},[this](auto& j){Components c;c.camera=Camera{};auto i=doc_.create(str(value(j,"name")),parent(value(j,"parent")),{},c);return i?good(created(i)):bad("Creation rejected");});
    for(auto [kind,suffix]:std::vector<std::pair<LightKind,std::string>>{{LightKind::Directional,"directional_light"},{LightKind::Point,"point_light"}})
        reg("entity_create_"+suffix,"Create a "+suffix+" entity.",Risk::Edit,{{"name",sname},{"parent",sparent}},[this,kind](auto& j){Components c;c.light=Light{};c.light->kind=kind;auto i=doc_.create(str(value(j,"name")),parent(value(j,"parent")),{},c);return i?good(created(i)):bad("Creation rejected");});
    reg("entity_rename","Rename an existing entity.",Risk::Edit,{{"id",sid},{"name",sname}},[this,get](auto& j){auto i=get(j).id;return doc_.rename(i,str(value(j,"name")))?good():bad("Rename rejected");});
    reg("entity_reparent","Set a new parent (null for root); local transform is preserved.",Risk::Edit,{{"id",sid},{"parent",sparent}},[this,get](auto& j){return doc_.reparent(get(j).id,parent(value(j,"parent")))?good():bad("Reparent rejected");});
    reg("entity_duplicate","Duplicate an entity subtree.",Risk::Edit,{{"id",sid}},[this,get](auto& j){auto i=doc_.duplicateSubtree(get(j).id);return i?good(created(i)):bad("Duplicate rejected");});
    reg("entity_delete_subtree","Delete the entity and all of its descendants (undoable).",Risk::Destructive,{{"id",sid}},[this,get](auto& j){return doc_.eraseSubtree(get(j).id)?good():bad("Delete rejected");});
    reg("history_undo","Undo the preceding document mutation.",Risk::Destructive,{},[this](auto&){return doc_.undo()?good():bad("Nothing to undo");});
    reg("history_redo","Redo the preceding undone document mutation.",Risk::Destructive,{},[this](auto&){return doc_.redo()?good():bad("Nothing to redo");});
    for(auto [member,name]:std::vector<std::pair<std::array<double,3> Transform::*,std::string>>{{&Transform::position,"position"},{&Transform::rotationDegrees,"rotation_degrees"},{&Transform::scale,"scale"}}){
        reg("transform_get_"+name,"Read local "+name+".",Risk::Read,{{"id",sid}},[get,member](auto& j){return good(vecstr(get(j).transform.*member));});
        reg("transform_set_"+name,"Set local "+name+" vector.",Risk::Edit,{{"id",sid},{"value",svec}},[this,get,member](auto& j){auto& e=get(j);auto t=e.transform;t.*member=vec(value(j,"value"));return doc_.setTransform(e.id,t)?good():bad("Invalid transform");});
    }
    reg("transform_translate","Move an entity by a local position delta.",Risk::Edit,{{"id",sid},{"delta",svec}},[this,get](auto& j){auto& e=get(j);auto t=e.transform;auto delta=vec(value(j,"delta"));for(std::size_t k=0;k<3;k++)t.position[k]+=delta[k];return doc_.setTransform(e.id,t)?good():bad("Invalid transform");});
    reg("transform_reset","Reset position, rotation and scale together.",Risk::Edit,{{"id",sid}},[this,get](auto& j){return doc_.setTransform(get(j).id,{})?good():bad("Transform rejected");});
    // Each component is directly backed by the validated Editor Document, not a mock.
    auto component=[&]<typename T>(std::optional<T> Components::* member,const std::string& name){
        reg("component_add_"+name,"Attach default "+name+" if absent.",Risk::Edit,{{"id",sid}},[this,get,member](auto& j){auto& e=get(j);auto c=e.components;if(c.*member)return bad("Component already exists");c.*member=T{};return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
        reg("component_remove_"+name,"Remove "+name+" component.",Risk::Destructive,{{"id",sid}},[this,get,member](auto& j){auto& e=get(j);auto c=e.components;if(!(c.*member))return bad("Component absent");(c.*member).reset();return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
    };
    component(&Components::camera,"camera");component(&Components::light,"light");component(&Components::mesh,"mesh");component(&Components::material,"material");component(&Components::physics,"physics");
    auto scalar=[&]<typename T>(std::optional<T> Components::* comp,double T::* member,const std::string& name){
        reg(name+"_get","Read "+name+".",Risk::Read,{{"id",sid}},[get,comp,member](auto& j){auto& c=get(j).components.*comp;require(bool(c),"Component absent");return good(number((*c).*member));});
        reg(name+"_set","Set "+name+" (validated against the component).",Risk::Edit,{{"id",sid},{"value",snum}},[this,get,comp,member](auto& j){auto& e=get(j);auto c=e.components;auto& v=c.*comp;require(bool(v),"Component absent");(*v).*member=num(value(j,"value"));return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
    };
    auto vector=[&]<typename T>(std::optional<T> Components::* comp,std::array<double,3> T::* member,const std::string& name){
        reg(name+"_get","Read "+name+".",Risk::Read,{{"id",sid}},[get,comp,member](auto& j){auto& c=get(j).components.*comp;require(bool(c),"Component absent");return good(vecstr((*c).*member));});
        reg(name+"_set","Set "+name+" vector.",Risk::Edit,{{"id",sid},{"value",svec}},[this,get,comp,member](auto& j){auto& e=get(j);auto c=e.components;auto& v=c.*comp;require(bool(v),"Component absent");(*v).*member=vec(value(j,"value"));return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
    };
    auto flag=[&]<typename T>(std::optional<T> Components::* comp,bool T::* member,const std::string& name){
        reg(name+"_get","Read "+name+".",Risk::Read,{{"id",sid}},[get,comp,member](auto& j){auto& c=get(j).components.*comp;require(bool(c),"Component absent");return good(((*c).*member)?"true":"false");});
        reg(name+"_set","Set "+name+".",Risk::Edit,{{"id",sid},{"value",sbool}},[this,get,comp,member](auto& j){auto& e=get(j);auto c=e.components;auto& v=c.*comp;require(bool(v),"Component absent");(*v).*member=boolean(value(j,"value"));return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
    };
    scalar(&Components::camera,&Camera::fovY,"camera_fov_y");scalar(&Components::camera,&Camera::nearPlane,"camera_near");scalar(&Components::camera,&Camera::farPlane,"camera_far");
    vector(&Components::light,&Light::color,"light_color");scalar(&Components::light,&Light::intensity,"light_intensity");scalar(&Components::light,&Light::range,"light_range");
    vector(&Components::material,&Material::albedo,"material_albedo");scalar(&Components::material,&Material::roughness,"material_roughness");scalar(&Components::material,&Material::metallic,"material_metallic");vector(&Components::material,&Material::emissive,"material_emissive");scalar(&Components::material,&Material::emissiveIntensity,"material_emissive_intensity");
    scalar(&Components::physics,&Physics::mass,"physics_mass");scalar(&Components::physics,&Physics::restitution,"physics_restitution");scalar(&Components::physics,&Physics::friction,"physics_friction");scalar(&Components::physics,&Physics::gravityScale,"physics_gravity_scale");flag(&Components::physics,&Physics::useGravity,"physics_use_gravity");vector(&Components::physics,&Physics::halfExtents,"physics_half_extents");scalar(&Components::physics,&Physics::radius,"physics_radius");scalar(&Components::physics,&Physics::halfHeight,"physics_half_height");vector(&Components::physics,&Physics::offset,"physics_offset");flag(&Components::physics,&Physics::isTrigger,"physics_is_trigger");
    auto enumField=[&]<typename T,typename E>(std::optional<T> Components::* comp,E T::* member,const std::string& name,std::vector<std::pair<E,std::string>> choices){
        std::string options="{\"type\":\"string\",\"enum\":[";bool first=true;for(auto& c:choices){if(!first)options+=",";options+=jsonString(c.second);first=false;}options+="]}";
        reg(name+"_get","Read "+name+".",Risk::Read,{{"id",sid}},[get,comp,member,choices](auto& j){auto& c=get(j).components.*comp;require(bool(c),"Component absent");for(auto& option:choices)if(option.first==(*c).*member)return good(jsonString(option.second));return bad("Unsupported value");});
        reg(name+"_set","Set "+name+".",Risk::Edit,{{"id",sid},{"value",options}},[this,get,comp,member,choices](auto& j){auto& e=get(j);auto c=e.components;auto& v=c.*comp;require(bool(v),"Component absent");for(auto& option:choices)if(option.second==str(value(j,"value"))){(*v).*member=option.first;return doc_.setComponents(e.id,c)?good():bad("Component rejected");}return bad("Unsupported value");});
    };
    enumField(&Components::light,&Light::kind,"light_kind",{{LightKind::Directional,"directional"},{LightKind::Point,"point"}});
    enumField(&Components::physics,&Physics::body,"physics_body",{{BodyKind::Static,"static"},{BodyKind::Dynamic,"dynamic"}});
    enumField(&Components::physics,&Physics::collider,"physics_collider",{{ColliderKind::Box,"box"},{ColliderKind::Sphere,"sphere"},{ColliderKind::Capsule,"capsule"}});
    reg("mesh_kind_get","Read mesh kind without exposing its file path.",Risk::Read,{{"id",sid}},[get](auto& j){auto& mesh=get(j).components.mesh;require(bool(mesh),"Mesh absent");switch(mesh->kind){case MeshKind::Cube:return good("\"cube\"");case MeshKind::Plane:return good("\"plane\"");case MeshKind::Sphere:return good("\"sphere\"");case MeshKind::Gltf:return good("\"gltf\"");}return bad("Unknown mesh");});
    reg("mesh_primitive_set","Set mesh to a built-in primitive; never reads an arbitrary path.",Risk::Edit,{{"id",sid},{"value","{\"type\":\"string\",\"enum\":[\"cube\",\"plane\",\"sphere\"]}"}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.mesh),"Mesh absent");auto s=str(value(j,"value"));c.mesh=Mesh{s=="cube"?MeshKind::Cube:s=="plane"?MeshKind::Plane:MeshKind::Sphere,{}};return doc_.setComponents(e.id,c)?good():bad("Mesh rejected");});
#include "agent_tools_expansion.inc"
}
Result Tools::call(const std::string& name,const Json& args){
    auto it=std::find_if(entries_.begin(),entries_.end(),[&](const Entry& e){return e.desc.name==name;});
    Result r=bad("Unknown tool");
    try {
        if(it!=entries_.end()){
            if(!validArgs(args,it->desc.schema))r=bad("Invalid arguments");
            else if(it->desc.risk!=Risk::Read&&mode_==Mode::Ask&&(!approve_||!approve_(it->desc,args)))r=bad("User approval required");
            else if(it->desc.risk==Risk::Destructive&&mode_==Mode::Auto)r=bad("Auto mode blocks destructive operations");
            else r=it->action(args);
        }
    }catch(const std::invalid_argument& e){r=bad(e.what());}catch(...){r=bad("Operation failed");}
    if(audit_){try{audit_({it==entries_.end()?"<unknown>":name,r.ok,r.ok?"success":"rejected"});}catch(...){}}
    return r;
}
}
