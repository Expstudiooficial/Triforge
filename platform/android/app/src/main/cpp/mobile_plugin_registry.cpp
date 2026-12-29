#include "mobile_plugin_registry.hpp"
#include "triforge/agent_tools.hpp"
#include "engine/Json.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <set>
#include <utility>
namespace triforge::mobile {
namespace {
using engine::Json;
using triforge::agent::jsonString;
using triforge::agent::jsonEncode;
constexpr std::size_t kMaxManifest=32u*1024u,kMaxCommands=12,kMaxEntities=1024;
void require(bool v,const char* message){if(!v)throw std::invalid_argument(message);}
const Json& at(const Json& j,const char* k){auto p=j.find(k);require(p!=nullptr,"Missing required manifest field");return *p;}
void keys(const Json& j,std::initializer_list<const char*> names){
    require(j.isObject()&&j.object.size()==names.size(),"Unexpected or missing manifest fields");
    for(auto k:names)require(j.find(k)!=nullptr,"Missing manifest field");
}
bool utf8(std::string_view s){
    for(std::size_t i=0;i<s.size();){
        unsigned c=static_cast<unsigned char>(s[i++]);if(c<128)continue;
        unsigned n=0,value=0,minimum=0;
        if(c>=0xc2&&c<=0xdf){n=1;value=c&31;minimum=0x80;}
        else if(c>=0xe0&&c<=0xef){n=2;value=c&15;minimum=0x800;}
        else if(c>=0xf0&&c<=0xf4){n=3;value=c&7;minimum=0x10000;}
        else return false;
        if(i+n>s.size())return false;
        for(unsigned j=0;j<n;++j){unsigned b=static_cast<unsigned char>(s[i++]);if((b&0xc0)!=0x80)return false;value=(value<<6)|(b&63);}
        if(value<minimum||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
    }
    return true;
}
bool white(char c){return c==' '||c=='\n'||c=='\r'||c=='\t';}
bool digit(char c){return c>='0'&&c<='9';}
// Runtime scene parser is reused, but the plugin admission adds strict raw
// number/string checks and denies ambiguous escaped surrogate text.
bool lexical(std::string_view s){
    for(std::size_t i=0;i<s.size();){
        char c=s[i++];
        if(c=='"'){
            bool closed=false;
            while(i<s.size()){
                unsigned char p=static_cast<unsigned char>(s[i++]);
                if(p=='"'){closed=true;break;}
                if(p<32)return false;
                if(p=='\\'){
                    if(i>=s.size())return false;
                    char esc=s[i++];
                    if(esc=='u'){
                        if(i+4>s.size())return false;
                        unsigned cp=0;for(int j=0;j<4;++j){char h=s[i++];cp<<=4;if(digit(h))cp+=unsigned(h-'0');else if(h>='a'&&h<='f')cp+=unsigned(h-'a'+10);else if(h>='A'&&h<='F')cp+=unsigned(h-'A'+10);else return false;}
                        if(cp>=0xd800&&cp<=0xdfff)return false;
                    }else if(std::string_view("\"\\/bfnrt").find(esc)==std::string_view::npos)return false;
                }
            }
            if(!closed)return false;
        }else if(c=='-'||digit(c)){
            --i;if(s[i]=='-')++i;
            if(i>=s.size()||!digit(s[i]))return false;
            if(s[i]=='0'){++i;if(i<s.size()&&digit(s[i]))return false;}
            else while(i<s.size()&&digit(s[i]))++i;
            if(i<s.size()&&s[i]=='.'){++i;if(i>=s.size()||!digit(s[i]))return false;while(i<s.size()&&digit(s[i]))++i;}
            if(i<s.size()&&(s[i]=='e'||s[i]=='E')){++i;if(i<s.size()&&(s[i]=='+'||s[i]=='-'))++i;if(i>=s.size()||!digit(s[i]))return false;while(i<s.size()&&digit(s[i]))++i;}
            if(i<s.size()&&!white(s[i])&&s[i]!=','&&s[i]!='}'&&s[i]!=']')return false;
        }else if(c=='+'||c=='.'||(static_cast<unsigned char>(c)<32&&!white(c)))return false;
    }
    return true;
}
std::string text(const Json& j,std::size_t limit,bool empty=false){
    require(j.isString()&&j.str.size()<=limit&&(empty||!j.str.empty()),"Invalid manifest text");
    require(utf8(j.str)&&std::none_of(j.str.begin(),j.str.end(),[](unsigned char c){return c<32||c==127;}),"Invalid control character in manifest text");
    // Exclude bidi embedding/override/isolate and zero-width markup
    // controls from labels shown in a trust dialog.
    for(const char* sequence:{"\xe2\x80\x8b","\xe2\x80\x8e","\xe2\x80\x8f","\xe2\x80\xaa","\xe2\x80\xab","\xe2\x80\xac","\xe2\x80\xad","\xe2\x80\xae","\xe2\x81\xa6","\xe2\x81\xa7","\xe2\x81\xa8","\xe2\x81\xa9","\xef\xbb\xbf"})
        require(j.str.find(sequence)==std::string::npos,"Ambiguous formatting control in manifest text");
    return j.str;
}
std::string ident(const Json& j,std::size_t max){
    auto s=text(j,max);
    auto alnum=[](char c){return (c>='a'&&c<='z')||digit(c);};
    require(alnum(s.front())&&s.find("..")==std::string::npos,"Invalid plugin identifier");
    for(char c:s)require(alnum(c)||c=='.'||c=='_'||c=='-',"Invalid plugin identifier");
    return s;
}
double num(const Json& j,double lo,double hi){require(j.isNumber()&&std::isfinite(j.number)&&j.number>=lo&&j.number<=hi,"Numeric plugin argument outside admitted range");return j.number;}
bool flag(const Json& j){require(j.isBool(),"Expected boolean plugin argument");return j.boolean;}
std::array<double,3> vec(const Json& j,double lo,double hi){
    require(j.isArray()&&j.array.size()==3,"Expected exactly three coordinates");
    return {num(j.array[0],lo,hi),num(j.array[1],lo,hi),num(j.array[2],lo,hi)};
}
ed::Material material(const Json& a){
    keys(a,{"albedo","roughness","metallic","emissive","emissiveIntensity"});
    ed::Material m;m.albedo=vec(at(a,"albedo"),0,1);m.roughness=num(at(a,"roughness"),0,1);m.metallic=num(at(a,"metallic"),0,1);
    m.emissive=vec(at(a,"emissive"),0,100);m.emissiveIntensity=num(at(a,"emissiveIntensity"),0,100);
    return m;
}
bool bounded(const ed::Transform& t){
    auto within=[](const auto& a,double bound){return std::all_of(a.begin(),a.end(),[&](double v){return std::isfinite(v)&&std::abs(v)<=bound;});};
    return within(t.position,10000)&&within(t.rotationDegrees,36000)&&within(t.scale,1000)&&
        std::all_of(t.scale.begin(),t.scale.end(),[](double v){return std::abs(v)>=.0001;});
}
PluginCommand command(const Json& j){
    keys(j,{"id","name","description","action","args"});
    PluginCommand c;c.id=ident(at(j,"id"),48);c.name=text(at(j,"name"),80);c.description=text(at(j,"description"),240,true);
    auto action=text(at(j,"action"),40);const auto& a=at(j,"args");c.argumentsJson=jsonEncode(a);
    if(action=="spawn_primitive"){
        c.action=PluginAction::SpawnPrimitive;keys(a,{"kind","name","position","rotationDegrees","scale","material"});
        c.entityName=text(at(a,"name"),96);c.transform.position=vec(at(a,"position"),-10000,10000);
        c.transform.rotationDegrees=vec(at(a,"rotationDegrees"),-36000,36000);c.transform.scale=vec(at(a,"scale"),-1000,1000);
        require(bounded(c.transform),"Invalid primitive transform");auto kind=text(at(a,"kind"),24);
        if(kind=="cube"||kind=="sphere"||kind=="plane"){
            c.components.mesh=ed::Mesh{kind=="cube"?ed::MeshKind::Cube:kind=="sphere"?ed::MeshKind::Sphere:ed::MeshKind::Plane,{}};
            const auto& m=at(a,"material");c.components.material=m.type==Json::Type::Null?ed::Material{}:material(m);
        }else{
            require(at(a,"material").type==Json::Type::Null,"Only mesh primitives admit material");
            if(kind=="point_light")c.components.light=ed::Light{ed::LightKind::Point,{1,.85,.65},4,10};
            else if(kind=="camera")c.components.camera=ed::Camera{};
            else require(kind=="empty","Unsupported primitive kind");
        }
    }else if(action=="apply_material"){
        c.action=PluginAction::ApplyMaterial;c.components.material=material(a);
    }else if(action=="transform_delta"){
        c.action=PluginAction::TransformDelta;keys(a,{"translation","rotationDegrees","scaleFactor"});
        c.transform.position=vec(at(a,"translation"),-1000,1000);c.transform.rotationDegrees=vec(at(a,"rotationDegrees"),-360,360);
        c.transform.scale=vec(at(a,"scaleFactor"),.001,100);
    }else if(action=="configure_light"){
        c.action=PluginAction::ConfigureLight;keys(a,{"kind","color","intensity","range"});
        auto kind=text(at(a,"kind"),20);require(kind=="point"||kind=="directional","Unsupported light kind");
        c.components.light=ed::Light{kind=="point"?ed::LightKind::Point:ed::LightKind::Directional,
            vec(at(a,"color"),0,1),num(at(a,"intensity"),0,1000),num(at(a,"range"),.01,10000)};
    }else if(action=="configure_camera"){
        c.action=PluginAction::ConfigureCamera;keys(a,{"fovY","near","far"});
        c.components.camera=ed::Camera{num(at(a,"fovY"),2,178),num(at(a,"near"),.001,10000),num(at(a,"far"),.002,100000)};
    }else if(action=="configure_physics"){
        c.action=PluginAction::ConfigurePhysics;keys(a,{"body","mass","friction","restitution","gravityScale","useGravity","collider","halfExtents","radius","halfHeight","offset","isTrigger"});
        ed::Physics p;auto body=text(at(a,"body"),16),shape=text(at(a,"collider"),16);
        require(body=="static"||body=="dynamic","Unsupported body type");p.body=body=="static"?ed::BodyKind::Static:ed::BodyKind::Dynamic;
        require(shape=="box"||shape=="sphere"||shape=="capsule","Unsupported collider");p.collider=shape=="box"?ed::ColliderKind::Box:shape=="sphere"?ed::ColliderKind::Sphere:ed::ColliderKind::Capsule;
        p.mass=num(at(a,"mass"),p.body==ed::BodyKind::Dynamic?.001:0,100000);p.friction=num(at(a,"friction"),0,100);
        p.restitution=num(at(a,"restitution"),0,1);p.gravityScale=num(at(a,"gravityScale"),-10,10);p.useGravity=flag(at(a,"useGravity"));
        p.halfExtents=vec(at(a,"halfExtents"),.001,1000);p.radius=num(at(a,"radius"),.001,1000);p.halfHeight=num(at(a,"halfHeight"),0,1000);
        p.offset=vec(at(a,"offset"),-1000,1000);p.isTrigger=flag(at(a,"isTrigger"));c.components.physics=p;
    }else if(action=="rename_entity"){
        c.action=PluginAction::RenameEntity;keys(a,{"name"});c.entityName=text(at(a,"name"),96);
    }else throw std::invalid_argument("Unknown or executable plugin action");
    require(!ed::validateComponents(c.components),"Plugin component properties rejected");
    return c;
}
const char* actionName(PluginAction a){
    switch(a){case PluginAction::SpawnPrimitive:return "spawn_primitive";case PluginAction::ApplyMaterial:return "apply_material";
    case PluginAction::TransformDelta:return "transform_delta";case PluginAction::ConfigureLight:return "configure_light";
    case PluginAction::ConfigureCamera:return "configure_camera";case PluginAction::ConfigurePhysics:return "configure_physics";case PluginAction::RenameEntity:return "rename_entity";}
    return "unknown";
}
}
PluginInspection inspectPluginManifest(std::string_view bytes){
    try{
        require(!bytes.empty()&&bytes.size()<=kMaxManifest&&utf8(bytes)&&lexical(bytes),"Manifest must be valid UTF-8 JSON, 1–32 KiB");
        auto parsed=engine::parseJson(std::string(bytes));
        require(parsed.ok&&triforge::agent::uniqueKeys(parsed.value),"Malformed or duplicate-key plugin manifest");
        const auto& root=parsed.value;keys(root,{"format","version","id","name","release","description","commands"});
        require(text(at(root,"format"),40)=="triforge-mobile-plugin"&&num(at(root,"version"),1,1)==1,"Unsupported plugin format");
        PluginManifest m;m.id=ident(at(root,"id"),64);m.name=text(at(root,"name"),80);m.release=text(at(root,"release"),32);m.description=text(at(root,"description"),320,true);
        const auto& cs=at(root,"commands");require(cs.isArray()&&!cs.array.empty()&&cs.array.size()<=kMaxCommands,"Manifest must contain 1–12 commands");
        std::set<std::string> ids;
        for(const auto& item:cs.array){auto c=command(item);require(ids.insert(c.id).second,"Duplicate command identifier");m.commands.push_back(std::move(c));}
        return {true,std::move(m),{}};
    }catch(const std::invalid_argument& e){return {false,{},e.what()};}catch(...){return {false,{},"Plugin inspection failed"};}
}
std::string pluginInspectionJson(const PluginInspection& x){
    if(!x.ok)return "{\"ok\":false,\"error\":"+jsonString(x.error)+"}";
    const auto& m=x.manifest;std::string s="{\"ok\":true,\"id\":"+jsonString(m.id)+",\"name\":"+jsonString(m.name)+",\"release\":"+jsonString(m.release)+",\"description\":"+jsonString(m.description)+",\"commands\":[";
    bool first=true;
    for(const auto& c:m.commands){
        if(!first)s+=",";
        first=false;
        s+="{\"id\":"+jsonString(c.id)+",\"name\":"+jsonString(c.name)+",\"description\":"+jsonString(c.description)+",\"action\":"+jsonString(actionName(c.action))+",\"selectedEntity\":"+(c.action==PluginAction::SpawnPrimitive?"false":"true")+",\"args\":"+c.argumentsJson+"}";
    }
    return s+"]}";
}
PluginResult invokePluginCommand(ed::Document& doc,std::string_view bytes,std::string_view id,bool trustedEnabled){
    if(!trustedEnabled)return {false,"Plugin is not trusted and enabled"};
    auto m=inspectPluginManifest(bytes);if(!m.ok)return {false,m.error};
    auto it=std::find_if(m.manifest.commands.begin(),m.manifest.commands.end(),[&](const auto& c){return c.id==id;});
    if(it==m.manifest.commands.end())return {false,"Unknown plugin command"};
    const auto& cmd=*it;
    try{
        bool ok=false;
        if(cmd.action==PluginAction::SpawnPrimitive){
            if(doc.entities().size()>=kMaxEntities)return {false,"Mobile entity limit reached"};
            ok=bool(doc.create(cmd.entityName,{},cmd.transform,cmd.components));
        }else{
            const auto id=doc.selection();const auto* e=id?doc.find(*id):nullptr;
            if(!e)return {false,"Select an entity first"};
            auto c=e->components;
            switch(cmd.action){
                case PluginAction::ApplyMaterial:c.material=cmd.components.material;ok=doc.setComponents(*id,c);break;
                case PluginAction::ConfigureLight:c.light=cmd.components.light;ok=doc.setComponents(*id,c);break;
                case PluginAction::ConfigureCamera:c.camera=cmd.components.camera;ok=doc.setComponents(*id,c);break;
                case PluginAction::ConfigurePhysics:c.physics=cmd.components.physics;ok=doc.setComponents(*id,c);break;
                case PluginAction::RenameEntity:ok=doc.rename(*id,cmd.entityName);break;
                case PluginAction::TransformDelta:{
                    auto t=e->transform;for(std::size_t i=0;i<3;i++){t.position[i]+=cmd.transform.position[i];t.rotationDegrees[i]+=cmd.transform.rotationDegrees[i];t.scale[i]*=cmd.transform.scale[i];}
                    if(!bounded(t))return {false,"Resulting transform exceeds mobile bounds"};
                    ok=doc.setTransform(*id,t);break;
                }
                default:break;
            }
        }
        return ok?PluginResult{true,"Plugin command applied (undo available for changed scene)"}:PluginResult{false,"Editor validation rejected plugin command"};
    }catch(...){return {false,"Plugin editor operation failed"};}
}
std::string pluginResultJson(const PluginResult& r,bool saved){
    return std::string("{\"ok\":")+(r.ok?"true":"false")+",\"saved\":"+(saved?"true":"false")+",\"message\":"+jsonString(r.message)+"}";
}
}
