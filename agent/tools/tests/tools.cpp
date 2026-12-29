#include "triforge/agent_tools.hpp"
#include <iostream>
#include <set>
#include <stdexcept>
using namespace triforge::agent;
using namespace triforge::editor;
void check(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
Json parse(const char* x){auto r=engine::parseJson(x);check(r.ok,"parse");return r.value;}
int main(){
    Document doc;int audits=0,calls=0;bool approve=false,requested=false;
    Tools tools(doc,Mode::Ask,[&](auto&,auto&){requested=true;return approve;},[&](auto&){audits++;});
    auto call=[&](const char* n,const char* a){++calls;return tools.call(n,parse(a));};
    std::set<std::string> names;
    for(auto& t:tools.list()){check(names.insert(t.name).second,"duplicate tool");check(engine::parseJson(t.schema).ok,"schema");}
    check(names.size()>=80,"implemented catalog");
    check(call("scene_summary","{}").ok,"read");
    check(!call("entity_create_cube","{\"name\":\"Box\",\"parent\":null}").ok&&requested&&doc.entities().empty(),"ask rejects");
    approve=true;
    check(call("entity_create_cube","{\"name\":\"Box\",\"parent\":null}").ok&&doc.entities().size()==1,"ask approval");
    tools.setMode(Mode::Auto);
    check(call("transform_set_position","{\"id\":\"1\",\"value\":[1,2,3]}").ok&&doc.find(1)->transform.position[1]==2,"edit");
    check(!call("transform_set_scale","{\"id\":\"1\",\"value\":[0,0,0]}").ok,"validation");
    check(!call("entity_rename","{\"id\":\"1\",\"name\":\"No\",\"id\":\"2\"}").ok,"duplicate keys");
    check(!call("entity_rename","{\"id\":\"1\",\"name\":\"No\",\"approved\":true}").ok,"unknown args");
    check(!call("system_shell","{}").ok,"no shell");
    check(call("component_add_physics","{\"id\":\"1\"}").ok,"physics add");
    check(call("physics_mass_set","{\"id\":\"1\",\"value\":3}").ok&&doc.find(1)->components.physics->mass==3,"physics field");
    check(call("physics_use_gravity_set","{\"id\":\"1\",\"value\":false}").ok&&!doc.find(1)->components.physics->useGravity,"physics flag");
    check(call("physics_collider_set","{\"id\":\"1\",\"value\":\"sphere\"}").ok&&doc.find(1)->components.physics->collider==ColliderKind::Sphere,"physics enum");
    check(!call("physics_collider_set","{\"id\":\"1\",\"value\":\"evil\"}").ok,"enum validation");
    check(call("material_metallic_set","{\"id\":\"1\",\"value\":0.6}").ok,"material field");
    check(!call("material_metallic_set","{\"id\":\"1\",\"value\":9}").ok,"material validation");
    check(!call("entity_delete_subtree","{\"id\":\"1\"}").ok&&doc.find(1),"auto destructive denial");
    tools.setMode(Mode::FullPower);
    check(call("entity_delete_subtree","{\"id\":\"1\"}").ok&&!doc.find(1),"full deletion");
    check(call("history_undo","{}").ok&&doc.find(1),"real undo");
    check(call("scene_export","{}").text.find("TFSCENE")!=std::string::npos,"real export");
    check(audits==calls,"audit");
    std::cout<<"PASS "<<names.size()<<" registered document tools; policies, real editor, undo, schema validation\n";
}
