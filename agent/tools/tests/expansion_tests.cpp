#include "triforge/agent_tools.hpp"
#include <iostream>
#include <set>
#include <stdexcept>
using namespace triforge::agent;
using namespace triforge::editor;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
Json parse(const std::string& s){auto p=engine::parseJson(s);check(p.ok,"json parse");return p.value;}
int main(){
    Document doc;Components cube;cube.mesh=Mesh{};cube.material=Material{};
    Components camera;camera.camera=Camera{};
    Components light;light.light=Light{};
    check(doc.create("Parent",{},{{10,0,0},{},{1,1,1}},cube)==1,"parent");
    check(doc.create("Child",1,{{2,0,0},{},{1,1,1}},cube)==2,"child");
    check(doc.create("Child",1,{{4,0,0},{},{1,1,1}},cube)==3,"sibling");
    check(doc.create("Camera",3,{},camera)==4,"grandchild");
    check(doc.create("Light",{}, {},light)==5,"light");
    Tools tools(doc,Mode::FullPower);
    std::set<std::string> names;
    for(const auto& d:tools.list()){check(names.insert(d.name).second,"unique names");check(engine::parseJson(d.schema).ok,"schema parse");}
    check(names.size()>=140,"expanded catalog");
    auto call=[&](const char* n,const char* a){return tools.call(n,parse(a));};
    auto data=[&](const char* n,const char* a){auto r=call(n,a);if(!r.ok)throw std::runtime_error(std::string(n)+": "+r.text);return parse(r.text);};
    auto s=data("scene_statistics","{}");
    check(s.find("entities")->number==5&&s.find("roots")->number==2&&s.find("maxDepth")->number==2&&s.find("cubes")->number==3,"statistics");
    check(data("scene_duplicate_names","{\"offset\":0}").find("total")->number==1,"duplicates");
    check(data("scene_filter_component","{\"component\":\"mesh\",\"present\":true,\"offset\":0}").find("total")->number==3,"component query");
    check(data("scene_filter_depth","{\"depth\":2,\"offset\":0}").find("total")->number==1,"depth");
    check(data("scene_filter_mesh_kind","{\"kind\":\"cube\",\"offset\":0}").find("total")->number==3,"mesh filter");
    check(data("hierarchy_path","{\"id\":\"4\",\"offset\":0}").find("total")->number==3,"path");
    check(data("hierarchy_descendants","{\"id\":\"1\",\"offset\":0}").find("total")->number==3,"descendants");
    check(data("hierarchy_siblings","{\"id\":\"2\",\"offset\":0}").find("total")->number==1,"siblings");
    check(data("hierarchy_subtree_statistics","{\"id\":\"1\"}").find("count")->number==4,"subtree");
    check(data("hierarchy_relationship","{\"id\":\"1\",\"source\":\"4\"}").str=="ancestor","relationship");
    check(data("hierarchy_common_ancestor","{\"ids\":[\"2\",\"4\"]}").str=="1","common ancestor");
    check(data("hierarchy_common_ancestor","{\"ids\":[\"2\",\"5\"]}").type==Json::Type::Null,"different roots");
    check(doc.select(2)&&call("selection_navigate","{\"direction\":\"next_sibling\"}").ok&&doc.selection()==3,"navigation");
    check(data("transform_distance_local","{\"id\":\"2\",\"source\":\"3\"}").number==2,"distance");
    check(data("transform_local_position_bounds","{\"ids\":[\"2\",\"3\"]}").find("midpoint")->array[0].number==3,"bounds");
    check(!call("transform_local_position_bounds","{\"ids\":[\"2\",\"5\"]}").ok,"different parent spaces");
    check(call("transform_set_trs","{\"id\":\"2\",\"position\":[2,1,0],\"rotationDegrees\":[0,15,0],\"scale\":[1,2,1]}").ok&&doc.find(2)->transform.scale[1]==2,"TRS");
    check(call("transform_rotate_euler_by","{\"id\":\"2\",\"delta\":[0,10,0]}").ok&&doc.find(2)->transform.rotationDegrees[1]==25,"relative rotation");
    check(call("transform_scale_by","{\"id\":\"2\",\"factor\":[2,1,1]}").ok&&doc.find(2)->transform.scale[0]==2,"relative scale");
    auto before=doc.entities();
    check(!call("batch_transform_scale_by","{\"ids\":[\"2\",\"3\"],\"factor\":[0,1,1]}").ok&&doc.entities()==before,"invalid batch atomic");
    check(!call("batch_transform_translate","{\"ids\":[\"2\",\"2\"],\"delta\":[1,0,0]}").ok&&doc.entities()==before,"duplicate ID rejected");
    check(!call("batch_transform_translate","{\"ids\":[\"2\",\"999\"],\"delta\":[1,0,0]}").ok&&doc.entities()==before,"missing ID rejected");
    check(call("batch_transform_translate","{\"ids\":[\"2\",\"3\"],\"delta\":[1,2,0]}").ok&&doc.find(2)->transform.position[0]==3&&doc.find(3)->transform.position[0]==5,"batch edit");
    auto after=doc.entities();
    check(doc.undo()&&doc.entities()==before,"one-step undo all");
    check(doc.redo()&&doc.entities()==after,"one-step redo all");
    check(call("batch_transform_align_axis","{\"ids\":[\"2\",\"3\"],\"axis\":\"x\",\"anchor\":\"midpoint\"}").ok&&doc.find(2)->transform.position[0]==4&&doc.find(3)->transform.position[0]==4,"align");
    check(!call("batch_transform_align_axis","{\"ids\":[\"2\",\"5\"],\"axis\":\"x\",\"anchor\":\"min\"}").ok,"alignment parent gate");
    check(call("batch_rename_sequence","{\"ids\":[\"2\",\"3\"],\"base\":\"Item\"}").ok&&doc.find(3)->name=="Item 2","batch name");
    check(call("batch_rename_replace","{\"ids\":[\"2\",\"3\"],\"find\":\"Item\",\"replace\":\"Prop\"}").ok&&doc.find(2)->name=="Prop 1","replace");
    check(call("material_apply_preset","{\"id\":\"2\",\"preset\":\"gold\"}").ok&&doc.find(2)->components.material->metallic==1,"material");
    check(call("batch_apply_material_preset","{\"ids\":[\"2\",\"3\"],\"preset\":\"neon_cyan\"}").ok&&doc.find(3)->components.material->emissiveIntensity==5,"bulk material");
    check(data("scene_filter_emissive","{\"offset\":0}").find("total")->number==2,"emissive filter");
    check(call("camera_set_projection","{\"id\":\"4\",\"fovY\":50,\"near\":1200,\"far\":2000}").ok&&doc.find(4)->components.camera->nearPlane==1200,"atomic camera clip");
    before=doc.entities();
    check(!call("batch_set_camera_projection","{\"ids\":[\"4\",\"5\"],\"fovY\":60,\"near\":1,\"far\":100}").ok&&doc.entities()==before,"missing camera fails atomically");
    check(!call("batch_add_component","{\"ids\":[\"1\",\"2\"],\"component\":\"physics\"}").ok&&doc.entities()==before,"child physics invariant");
    check(call("batch_add_component","{\"ids\":[\"1\",\"5\"],\"component\":\"physics\"}").ok,"root physics");
    check(call("physics_set_body_settings","{\"id\":\"1\",\"body\":\"static\",\"mass\":0,\"friction\":0.6,\"restitution\":0.1,\"gravityScale\":1,\"useGravity\":false}").ok,"static mass valid atomic");
    check(call("physics_configure_capsule_collider","{\"id\":\"1\",\"radius\":0.5,\"halfHeight\":1,\"offset\":[0,0,0],\"isTrigger\":false}").ok&&doc.find(1)->components.physics->collider==ColliderKind::Capsule,"capsule");
    check(call("batch_set_physics_surface_response","{\"ids\":[\"1\",\"5\"],\"friction\":0.4,\"restitution\":0.7}").ok&&doc.find(5)->components.physics->restitution==.7,"physics batch");
    tools.setMode(Mode::Auto);
    before=doc.entities();
    check(!call("batch_remove_component","{\"ids\":[\"1\",\"5\"],\"component\":\"physics\"}").ok&&doc.entities()==before,"auto destructive blocked");
    tools.setMode(Mode::Ask);
    check(!call("batch_transform_translate","{\"ids\":[\"2\",\"3\"],\"delta\":[1,0,0]}").ok&&doc.entities()==before,"ask blocked");
    auto patch=*doc.find(2);patch.parent.reset();check(!doc.updatePropertiesBatch({patch})&&doc.entities()==before,"batch rejects reparent");
    std::vector<Entity> over(129,*doc.find(2));check(!doc.updatePropertiesBatch(over)&&doc.entities()==before,"batch cap");
    std::cout<<"PASS "<<names.size()<<" registered tools; hierarchy queries, atomic camera/physics/material operations, batch rollback & single-step undo/redo, permissions\n";
}
