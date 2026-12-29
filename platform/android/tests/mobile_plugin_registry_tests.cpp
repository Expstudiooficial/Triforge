#include "mobile_plugin_registry.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
using namespace triforge::mobile;
using namespace triforge::editor;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
const std::string base=R"({"format":"triforge-mobile-plugin","version":1,"id":"expstudio.test","name":"Test","release":"1.0","description":"Test declarative commands","commands":[
{"id":"spawn","name":"Spawn","description":"Create cube","action":"spawn_primitive","args":{"kind":"cube","name":"Neon cube","position":[0,1.5,0],"rotationDegrees":[0,0,0],"scale":[1,1,1],"material":{"albedo":[0.05,0.2,0.3],"roughness":0.3,"metallic":0.2,"emissive":[0.02,0.6,1],"emissiveIntensity":5}}},
{"id":"raise","name":"Raise","description":"Move selection","action":"transform_delta","args":{"translation":[0,1,0],"rotationDegrees":[0,15,0],"scaleFactor":[2,1,1]}},
{"id":"gold","name":"Gold","description":"Material","action":"apply_material","args":{"albedo":[1,0.65,0.2],"roughness":0.22,"metallic":1,"emissive":[0,0,0],"emissiveIntensity":1}},
{"id":"light","name":"Light","description":"Light settings","action":"configure_light","args":{"kind":"point","color":[1,0.6,0.2],"intensity":4,"range":10}},
{"id":"camera","name":"Camera","description":"Camera settings","action":"configure_camera","args":{"fovY":70,"near":0.1,"far":1000}},
{"id":"body","name":"Body","description":"Physics settings","action":"configure_physics","args":{"body":"dynamic","mass":2,"friction":0.5,"restitution":0.2,"gravityScale":1,"useGravity":true,"collider":"box","halfExtents":[0.5,0.5,0.5],"radius":0.5,"halfHeight":0.5,"offset":[0,0,0],"isTrigger":false}},
{"id":"rename","name":"Rename","description":"Rename entity","action":"rename_entity","args":{"name":"Plugin object"}}]})";
std::string change(std::string s,std::string from,std::string to){auto pos=s.find(from);check(pos!=std::string::npos,"fixture");s.replace(pos,from.size(),to);return s;}
int main(int argc,char** argv){
    auto inspected=inspectPluginManifest(base);
    check(inspected.ok&&inspected.manifest.commands.size()==7,"inspect");
    check(pluginInspectionJson(inspected).find("spawn_primitive")!=std::string::npos,"inspect report");
    check(!inspectPluginManifest(change(base,"\"version\":1","\"version\":01")).ok,"invalid JSON leading zero");
    check(!inspectPluginManifest(change(base,"\"version\":1","\"version\":1,\"version\":1")).ok,"duplicate root key");
    check(!inspectPluginManifest(change(base,"\"description\":\"Test declarative commands\"","\"description\":\"Test\",\"path\":\"/private\"")).ok,"unexpected path");
    check(!inspectPluginManifest(change(base,"\"action\":\"spawn_primitive\"","\"action\":\"exec_shell\"")).ok,"arbitrary code");
    check(!inspectPluginManifest(change(base,"\"kind\":\"cube\"","\"kind\":\"gltf\"")).ok,"arbitrary asset");
    check(!inspectPluginManifest(change(base,"\"scale\":[1,1,1]","\"scale\":[0,1,1]")).ok,"invalid scale");
    check(!inspectPluginManifest(change(base,"\"far\":1000","\"far\":0.01")).ok,"invalid projection");
    check(!inspectPluginManifest(change(base,"\"id\":\"raise\"","\"id\":\"spawn\"")).ok,"duplicate command");
    check(!inspectPluginManifest(std::string(33000,' ')).ok,"manifest cap");
    check(!inspectPluginManifest(change(base,"\"name\":\"Test\"","\"name\":\"Bad\\u0000Name\"")).ok,"control char");
    check(!inspectPluginManifest(change(base,"\"name\":\"Test\"","\"name\":\"Test\\u202e\"")).ok,"bidi override");
    if(argc>1){std::ifstream input(argv[1]);std::ostringstream s;s<<input.rdbuf();auto example=inspectPluginManifest(s.str());check(input&&example.ok&&example.manifest.commands.size()==3,"sample manifest");}
    Document doc;
    check(!invokePluginCommand(doc,base,"spawn",false).ok&&doc.entities().empty(),"trust gate");
    check(!invokePluginCommand(doc,base,"gold",true).ok&&doc.entities().empty(),"selection required");
    check(!invokePluginCommand(doc,base,"unknown",true).ok,"unknown command");
    check(invokePluginCommand(doc,base,"spawn",true).ok&&doc.entities().size()==1,"real create");
    auto first=*doc.find(1);check(first.components.mesh&&first.components.material->emissiveIntensity==5,"actual material");
    check(invokePluginCommand(doc,base,"raise",true).ok&&doc.find(1)->transform.position[1]==2.5&&doc.find(1)->transform.scale[0]==2,"real transform");
    check(doc.undo()&&*doc.find(1)==first,"undo changed object");
    check(invokePluginCommand(doc,base,"gold",true).ok&&doc.find(1)->components.material->metallic==1,"actual material edit");
    check(invokePluginCommand(doc,base,"light",true).ok&&doc.find(1)->components.light->intensity==4,"actual light");
    check(invokePluginCommand(doc,base,"camera",true).ok&&doc.find(1)->components.camera->fovY==70,"actual camera");
    check(invokePluginCommand(doc,base,"body",true).ok&&doc.find(1)->components.physics->mass==2,"actual physics");
    check(invokePluginCommand(doc,base,"rename",true).ok&&doc.find(1)->name=="Plugin object","real rename");
    check(doc.create("Child",1)==2,"create child");
    auto before=doc.entities();check(!invokePluginCommand(doc,base,"body",true).ok&&doc.entities()==before,"physics root invariant");
    check(!invokePluginCommand(doc,change(base,"\"name\":\"Test\"","\"name\":\"Bad\",\"code\":\"exec\""),"spawn",true).ok&&doc.entities()==before,"revalidate exact input");
    std::cout<<"PASS 7 mobile plugin actions, explicit trust, real document/undo, strict manifest/path/code rejection, editor validation\n";
}
