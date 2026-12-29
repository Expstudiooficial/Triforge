// Included inside Tools::Tools. All registered action captures own their
// helpers by value; no callback references the temporary registration frame.
const std::string soffset="{\"type\":\"integer\",\"minimum\":0,\"maximum\":100000}";
const std::string sunit="{\"type\":\"number\",\"minimum\":0,\"maximum\":1}";
const std::string spositive="{\"type\":\"number\",\"minimum\":0.000000001}";
const std::string sids="{\"type\":\"array\",\"items\":"+sid+",\"minItems\":1,\"maxItems\":128,\"uniqueItems\":true}";
const std::string saxis="{\"type\":\"string\",\"enum\":[\"x\",\"y\",\"z\"]}";
const std::string scomponent="{\"type\":\"string\",\"enum\":[\"camera\",\"light\",\"mesh\",\"material\",\"physics\"]}";
const std::string smesh="{\"type\":\"string\",\"enum\":[\"cube\",\"plane\",\"sphere\",\"gltf\"]}";
const std::string slight="{\"type\":\"string\",\"enum\":[\"directional\",\"point\"]}";
const std::string sbody="{\"type\":\"string\",\"enum\":[\"static\",\"dynamic\"]}";
const std::string scollider="{\"type\":\"string\",\"enum\":[\"box\",\"sphere\",\"capsule\"]}";
const std::string spreset="{\"type\":\"string\",\"enum\":[\"matte_white\",\"polished_steel\",\"brushed_aluminum\",\"gold\",\"copper\",\"rubber\",\"ceramic\",\"dirt\",\"neon_cyan\",\"neon_orange\"]}";
auto boolstr=[](bool x){return x?"true":"false";};
auto offset=[](const Json& j){return static_cast<std::size_t>(num(value(j,"offset")));};
auto axis=[](const Json& j){auto v=str(value(j,"axis"));return v=="x"?0u:v=="y"?1u:2u;};
auto meshName=[](MeshKind k){switch(k){case MeshKind::Cube:return "cube";case MeshKind::Plane:return "plane";case MeshKind::Sphere:return "sphere";case MeshKind::Gltf:return "gltf";}return "unknown";};
auto bodyName=[](BodyKind k){return k==BodyKind::Static?"static":"dynamic";};
auto lightName=[](LightKind k){return k==LightKind::Directional?"directional":"point";};
auto colliderName=[](ColliderKind k){return k==ColliderKind::Box?"box":k==ColliderKind::Sphere?"sphere":"capsule";};
auto present=[](const Components& c,const std::string& k){if(k=="camera")return bool(c.camera);if(k=="light")return bool(c.light);if(k=="mesh")return bool(c.mesh);if(k=="material")return bool(c.material);return bool(c.physics);};
auto changeComponent=[](Components& c,const std::string& k,bool create){
    if(k=="camera"){if(create)c.camera=Camera{};else c.camera.reset();}
    else if(k=="light"){if(create)c.light=Light{};else c.light.reset();}
    else if(k=="mesh"){if(create)c.mesh=Mesh{};else c.mesh.reset();}
    else if(k=="material"){if(create)c.material=Material{};else c.material.reset();}
    else {if(create)c.physics=Physics{};else c.physics.reset();}
};
auto copyComponent=[](const Components& from,Components& to,const std::string& k){
    if(k=="camera")to.camera=from.camera;
    else if(k=="light")to.light=from.light;
    else if(k=="mesh"){if(from.mesh&&from.mesh->kind==MeshKind::Gltf)return false;to.mesh=from.mesh;}
    else if(k=="material")to.material=from.material;
    else to.physics=from.physics;
    return true;
};
struct Tree{
    std::unordered_map<EntityId,const Entity*> nodes;
    std::unordered_map<EntityId,std::vector<const Entity*>> children;
    std::unordered_map<EntityId,std::size_t> depth;
    std::vector<const Entity*> roots;
    explicit Tree(const Document& d){
        for(const auto& e:d.entities()){
            nodes.emplace(e.id,&e);
            if(e.parent)children[*e.parent].push_back(&e);else roots.push_back(&e);
        }
        // Document rejects missing parents/cycles. Iterative walk handles deep chains.
        std::vector<std::pair<const Entity*,std::size_t>> todo;
        for(auto* root:roots)todo.emplace_back(root,0);
        while(!todo.empty()){
            auto [e,n]=todo.back();todo.pop_back();depth.emplace(e->id,n);
            if(auto i=children.find(e->id);i!=children.end())for(auto* child:i->second)todo.emplace_back(child,n+1);
        }
    }
    std::vector<const Entity*> path(EntityId id) const{
        std::vector<const Entity*> out;
        auto found=nodes.find(id);
        if(found==nodes.end())return out;
        auto* e=found->second;
        while(e){out.push_back(e);e=e->parent?nodes.at(*e->parent):nullptr;}
        std::reverse(out.begin(),out.end());return out;
    }
    std::vector<const Entity*> descendants(EntityId id) const{
        std::vector<const Entity*> out,stack;
        auto found=children.find(id);
        if(found!=children.end())for(auto i=found->second.rbegin();i!=found->second.rend();++i)stack.push_back(*i);
        while(!stack.empty()){
            auto* e=stack.back();stack.pop_back();out.push_back(e);
            auto i=children.find(e->id);
            if(i!=children.end())for(auto p=i->second.rbegin();p!=i->second.rend();++p)stack.push_back(*p);
        }
        return out;
    }
    std::vector<const Entity*> siblings(const Entity& self)const{
        if(!self.parent)return roots;
        auto i=children.find(*self.parent);
        return i==children.end()?std::vector<const Entity*>{}:i->second;
    }
};
auto page=[](const std::vector<const Entity*>& items,std::size_t off){
    std::size_t start=std::min(off,items.size()),end=std::min(start+100,items.size());
    std::string s="{\"total\":"+std::to_string(items.size())+",\"items\":[";
    for(auto i=start;i<end;++i){if(i!=start)s+=",";s+=entity(*items[i]);}
    return good(s+"],\"nextOffset\":"+(end<items.size()?std::to_string(end):"null")+"}");
};
auto filter=[this,page,offset](const Json& j,auto predicate){
    std::vector<const Entity*> items;
    for(const auto& e:doc_.entities())if(predicate(e))items.push_back(&e);
    return page(items,offset(j));
};
auto many=[this](const Json& j){
    std::vector<Entity> out;std::unordered_set<EntityId> seen;
    const auto& a=value(j,"ids").array;
    require(!a.empty()&&a.size()<=128,"Batch requires 1–128 IDs");
    out.reserve(a.size());
    for(const auto& entry:a){
        const auto n=id(entry);auto* e=doc_.find(n);
        require(e&&seen.insert(n).second,"Invalid or duplicate batch entity");
        out.push_back(*e);
    }
    return out;
};
auto sourceEntity=[this](const Json& j)->const Entity&{auto* e=doc_.find(id(value(j,"source")));require(e!=nullptr,"Unknown source entity");return *e;};
auto sameParent=[](const std::vector<Entity>& entities){for(const auto& e:entities)require(e.parent==entities.front().parent,"Entities must share the same parent space");};
auto transformJson=[](const Transform& t){return "{\"position\":"+vecstr(t.position)+",\"rotationDegrees\":"+vecstr(t.rotationDegrees)+",\"scale\":"+vecstr(t.scale)+"}";};
auto parseTransform=[](const Json& j){Transform t;t.position=vec(value(j,"position"));t.rotationDegrees=vec(value(j,"rotationDegrees"));t.scale=vec(value(j,"scale"));return t;};
auto preset=[](const std::string& name){
    Material m;
    if(name=="matte_white"){m.albedo={.92,.92,.92};m.roughness=.9;}
    else if(name=="polished_steel"){m.albedo={.56,.59,.63};m.roughness=.14;m.metallic=1;}
    else if(name=="brushed_aluminum"){m.albedo={.78,.8,.83};m.roughness=.35;m.metallic=1;}
    else if(name=="gold"){m.albedo={1,.72,.24};m.roughness=.22;m.metallic=1;}
    else if(name=="copper"){m.albedo={.96,.5,.3};m.roughness=.26;m.metallic=1;}
    else if(name=="rubber"){m.albedo={.035,.035,.04};m.roughness=.94;}
    else if(name=="ceramic"){m.albedo={.88,.9,.95};m.roughness=.12;}
    else if(name=="dirt"){m.albedo={.24,.15,.075};m.roughness=.98;}
    else if(name=="neon_cyan"){m.albedo={.01,.36,.4};m.roughness=.25;m.emissive={.02,.85,1};m.emissiveIntensity=5;}
    else if(name=="neon_orange"){m.albedo={.65,.16,.01};m.roughness=.25;m.emissive={1,.15,.01};m.emissiveIntensity=5;}
    else throw std::invalid_argument("Unknown material preset");
    return m;
};
auto matJson=[](const Material& m){return "{\"albedo\":"+vecstr(m.albedo)+",\"roughness\":"+number(m.roughness)+",\"metallic\":"+number(m.metallic)+",\"emissive\":"+vecstr(m.emissive)+",\"emissiveIntensity\":"+number(m.emissiveIntensity)+"}";};
auto pbr=[](Material& m,const Json& j){m.albedo=vec(value(j,"albedo"));m.roughness=num(value(j,"roughness"));m.metallic=num(value(j,"metallic"));};
auto settingsBody=[](Physics& p,const Json& j){p.body=str(value(j,"body"))=="static"?BodyKind::Static:BodyKind::Dynamic;p.mass=num(value(j,"mass"));p.friction=num(value(j,"friction"));p.restitution=num(value(j,"restitution"));p.gravityScale=num(value(j,"gravityScale"));p.useGravity=boolean(value(j,"useGravity"));};
auto settingsLight=[](Light& l,const Json& j){l.kind=str(value(j,"kind"))=="point"?LightKind::Point:LightKind::Directional;l.color=vec(value(j,"color"));l.intensity=num(value(j,"intensity"));l.range=num(value(j,"range"));};
auto settingsCamera=[](Camera& c,const Json& j){c.fovY=num(value(j,"fovY"));c.nearPlane=num(value(j,"near"));c.farPlane=num(value(j,"far"));};

reg("scene_statistics","Count root/leaf entities, hierarchy depth, components, primitives and physics body types.",Risk::Read,{},[this](auto&){
    Tree tree(doc_);std::size_t leaves=0,maxDepth=0,empty=0,cameras=0,lights=0,meshes=0,materials=0,physics=0,dynamic=0,statics=0,cubes=0,planes=0,spheres=0,gltf=0;
    for(const auto& e:doc_.entities()){
        if(!tree.children.contains(e.id))++leaves;
        maxDepth=std::max(maxDepth,tree.depth.at(e.id));const auto& c=e.components;
        cameras+=bool(c.camera);lights+=bool(c.light);meshes+=bool(c.mesh);materials+=bool(c.material);physics+=bool(c.physics);
        empty+=!(c.camera||c.light||c.mesh||c.material||c.physics);
        if(c.physics){if(c.physics->body==BodyKind::Dynamic)++dynamic;else ++statics;}
        if(c.mesh){switch(c.mesh->kind){case MeshKind::Cube:++cubes;break;case MeshKind::Plane:++planes;break;case MeshKind::Sphere:++spheres;break;case MeshKind::Gltf:++gltf;break;}}
    }
    return good("{\"entities\":"+std::to_string(doc_.entities().size())+",\"roots\":"+std::to_string(tree.roots.size())+",\"leaves\":"+std::to_string(leaves)+",\"maxDepth\":"+std::to_string(maxDepth)+",\"empty\":"+std::to_string(empty)+",\"cameras\":"+std::to_string(cameras)+",\"lights\":"+std::to_string(lights)+",\"meshes\":"+std::to_string(meshes)+",\"materials\":"+std::to_string(materials)+",\"physics\":"+std::to_string(physics)+",\"dynamic\":"+std::to_string(dynamic)+",\"static\":"+std::to_string(statics)+",\"cubes\":"+std::to_string(cubes)+",\"planes\":"+std::to_string(planes)+",\"spheres\":"+std::to_string(spheres)+",\"gltf\":"+std::to_string(gltf)+"}");
});
reg("scene_find_exact_name","Find all exact case-sensitive names; paginated.",Risk::Read,{{"name",sname},{"offset",soffset}},[filter](auto& j){auto q=str(value(j,"name"));return filter(j,[&](auto& e){return e.name==q;});});
reg("scene_duplicate_names","Find duplicate names with occurrence count (sorted, paginated).",Risk::Read,{{"offset",soffset}},[this,offset](auto& j){
    std::map<std::string,std::size_t> counts;for(auto& e:doc_.entities())++counts[e.name];
    std::size_t total=0,n=0,off=offset(j);std::string s="[";
    for(auto& [name,c]:counts)if(c>1){if(total++>=off&&n<100){if(n++)s+=",";s+="{\"name\":"+jsonString(name)+",\"count\":"+std::to_string(c)+"}";}}
    return good("{\"total\":"+std::to_string(total)+",\"items\":"+s+"],\"nextOffset\":"+(off+n<total?std::to_string(off+n):"null")+"}");
});
reg("scene_filter_component","Find entities containing or missing a specified component, paginated.",Risk::Read,{{"component",scomponent},{"present",sbool},{"offset",soffset}},[filter,present](auto& j){auto name=str(value(j,"component"));auto wanted=boolean(value(j,"present"));return filter(j,[&](auto& e){return present(e.components,name)==wanted;});});
reg("scene_filter_mesh_kind","Find entities using a particular mesh kind; path is never exposed.",Risk::Read,{{"kind",smesh},{"offset",soffset}},[filter,meshName](auto& j){auto k=str(value(j,"kind"));return filter(j,[&](auto& e){return e.components.mesh&&meshName(e.components.mesh->kind)==k;});});
reg("scene_filter_light_kind","Find lights by kind, paginated.",Risk::Read,{{"kind",slight},{"offset",soffset}},[filter,lightName](auto& j){auto k=str(value(j,"kind"));return filter(j,[&](auto& e){return e.components.light&&lightName(e.components.light->kind)==k;});});
reg("scene_filter_physics_body","Find authored physics bodies by static/dynamic type.",Risk::Read,{{"body",sbody},{"offset",soffset}},[filter,bodyName](auto& j){auto k=str(value(j,"body"));return filter(j,[&](auto& e){return e.components.physics&&bodyName(e.components.physics->body)==k;});});
reg("scene_filter_physics_collider","Find authored colliders by shape.",Risk::Read,{{"kind",scollider},{"offset",soffset}},[filter,colliderName](auto& j){auto k=str(value(j,"kind"));return filter(j,[&](auto& e){return e.components.physics&&colliderName(e.components.physics->collider)==k;});});
reg("scene_filter_material_range","Find material entities by inclusive roughness, metallic or emissive intensity range.",Risk::Read,{{"field","{\"type\":\"string\",\"enum\":[\"roughness\",\"metallic\",\"emissiveIntensity\"]}"},{"minimum",snum},{"maximum",snum},{"offset",soffset}},[filter](auto& j){
    auto field=str(value(j,"field"));double lo=num(value(j,"minimum")),hi=num(value(j,"maximum"));require(lo<=hi,"Invalid range");
    return filter(j,[&](auto& e){if(!e.components.material)return false;auto& m=*e.components.material;double v=field=="roughness"?m.roughness:field=="metallic"?m.metallic:m.emissiveIntensity;return v>=lo&&v<=hi;});
});
reg("scene_filter_emissive","Find material entities with nonzero visible emissive RGB and intensity.",Risk::Read,{{"offset",soffset}},[filter](auto& j){return filter(j,[](auto& e){if(!e.components.material)return false;auto& m=*e.components.material;return m.emissiveIntensity>0&&std::any_of(m.emissive.begin(),m.emissive.end(),[](double x){return x>0;});});});
reg("scene_filter_depth","Find entities at a specified hierarchy depth (root=0).",Risk::Read,{{"depth",soffset},{"offset",soffset}},[this,filter](auto& j){Tree t(doc_);auto depth=static_cast<std::size_t>(num(value(j,"depth")));return filter(j,[&](auto& e){return t.depth.at(e.id)==depth;});});
reg("scene_runtime_transform_warnings","List transforms outside finite float runtime range or scale underflow; this is not full runtime validation.",Risk::Read,{{"offset",soffset}},[filter](auto& j){
    return filter(j,[](auto& e){
        for(auto* a:{&e.transform.position,&e.transform.rotationDegrees,&e.transform.scale})for(double v:*a)if(std::abs(v)>std::numeric_limits<float>::max())return true;
        for(double v:e.transform.scale)if(static_cast<float>(v)==0)return true;
        return false;
    });
});
reg("hierarchy_path","Read root-to-entity ancestry path, paginated.",Risk::Read,{{"id",sid},{"offset",soffset}},[this,get,page,offset](auto& j){Tree t(doc_);return page(t.path(get(j).id),offset(j));});
reg("hierarchy_descendants","Read descendants (preorder, excludes root), paginated.",Risk::Read,{{"id",sid},{"offset",soffset}},[this,get,page,offset](auto& j){Tree t(doc_);return page(t.descendants(get(j).id),offset(j));});
reg("hierarchy_siblings","Read other entities sharing the same parent, paginated.",Risk::Read,{{"id",sid},{"offset",soffset}},[this,get,page,offset](auto& j){Tree t(doc_);auto& e=get(j);auto out=t.siblings(e);std::erase_if(out,[&](auto* x){return x->id==e.id;});return page(out,offset(j));});
reg("hierarchy_subtree_statistics","Count a subtree, its leaves and relative maximum depth.",Risk::Read,{{"id",sid}},[this,get](auto& j){Tree t(doc_);auto& e=get(j);auto a=t.descendants(e.id);a.push_back(&e);std::size_t leaves=0,depth=0;for(auto* x:a){leaves+=!t.children.contains(x->id);depth=std::max(depth,t.depth.at(x->id)-t.depth.at(e.id));}return good("{\"count\":"+std::to_string(a.size())+",\"leaves\":"+std::to_string(leaves)+",\"relativeMaxDepth\":"+std::to_string(depth)+"}");});
reg("hierarchy_relationship","Describe target relative to source: self, ancestor, descendant, sibling, or unrelated.",Risk::Read,{{"id",sid},{"source",sid}},[this,get,sourceEntity](auto& j){Tree t(doc_);auto& target=get(j);auto& source=sourceEntity(j);std::string relation="unrelated";if(source.id==target.id)relation="self";else if(source.parent==target.parent)relation="sibling";else{auto sp=t.path(source.id),tp=t.path(target.id);if(std::find(sp.begin(),sp.end(),&target)!=sp.end())relation="ancestor";else if(std::find(tp.begin(),tp.end(),&source)!=tp.end())relation="descendant";}return good(jsonString(relation));});
reg("hierarchy_common_ancestor","Find deepest common ancestor (including each entity itself), or null for disjoint roots.",Risk::Read,{{"ids",sids}},[this,many](auto& j){Tree t(doc_);auto es=many(j);auto common=t.path(es.front().id);for(std::size_t i=1;i<es.size()&&!common.empty();++i){auto path=t.path(es[i].id);std::size_t n=0;while(n<common.size()&&n<path.size()&&common[n]==path[n])++n;common.resize(n);}return good(common.empty()?"null":idstr(common.back()->id));});
reg("selection_navigate","Navigate current selection to parent, first child, previous sibling or next sibling.",Risk::Edit,{{"direction","{\"type\":\"string\",\"enum\":[\"parent\",\"first_child\",\"previous_sibling\",\"next_sibling\"]}"}},[this](auto& j){
    auto chosen=doc_.selection();require(bool(chosen),"Nothing selected");auto* e=doc_.find(*chosen);Tree t(doc_);const auto dir=str(value(j,"direction"));std::optional<EntityId> next;
    if(dir=="parent")next=e->parent;
    else if(dir=="first_child"){auto i=t.children.find(e->id);if(i!=t.children.end()&&!i->second.empty())next=i->second.front()->id;}
    else{auto a=t.siblings(*e);auto i=std::find(a.begin(),a.end(),e);if(dir=="previous_sibling"&&i!=a.begin()&&i!=a.end())next=(*std::prev(i))->id;if(dir=="next_sibling"&&i!=a.end()&&std::next(i)!=a.end())next=(*std::next(i))->id;}
    if(!next)return bad("No entity in that direction");
    return doc_.select(next)?good(idstr(*next)):bad("Selection rejected");
});
reg("entity_create_configured","Create a primitive, camera, light or empty entity with complete local TRS in one undoable operation.",Risk::Edit,{{"name",sname},{"parent",sparent},{"kind","{\"type\":\"string\",\"enum\":[\"empty\",\"cube\",\"plane\",\"sphere\",\"camera\",\"directional_light\",\"point_light\"]}"},{"position",svec},{"rotationDegrees",svec},{"scale",svec}},[this,parseTransform](auto& j){
    Components c;const auto k=str(value(j,"kind"));
    if(k=="camera")c.camera=Camera{};
    else if(k=="directional_light"||k=="point_light"){c.light=Light{};c.light->kind=k=="point_light"?LightKind::Point:LightKind::Directional;}
    else if(k!="empty"){c.mesh=Mesh{k=="cube"?MeshKind::Cube:k=="plane"?MeshKind::Plane:MeshKind::Sphere,{}};c.material=Material{};}
    auto i=doc_.create(str(value(j,"name")),parent(value(j,"parent")),parseTransform(j),c);return i?good(created(i)):bad("Creation rejected");
});
reg("entity_copy_component","Copy a specific existing component atomically between entities; external glTF assets are excluded.",Risk::Edit,{{"id",sid},{"source",sid},{"component",scomponent}},[this,get,sourceEntity,present,copyComponent](auto& j){auto& e=get(j);auto& from=sourceEntity(j);auto k=str(value(j,"component"));if(!present(from.components,k))return bad("Source component missing");auto c=e.components;if(!copyComponent(from.components,c,k))return bad("External mesh asset copying unavailable");return doc_.setComponents(e.id,c)?good():bad("Component rejected");});
reg("entity_copy_properties","Copy transform and components together, preserving target name and parent; external meshes excluded.",Risk::Destructive,{{"id",sid},{"source",sid}},[this,get,sourceEntity](auto& j){auto& e=get(j);auto& from=sourceEntity(j);if(from.components.mesh&&from.components.mesh->kind==MeshKind::Gltf)return bad("External mesh asset copying unavailable");return doc_.updateProperties(e.id,e.name,from.transform,from.components)?good():bad("Properties rejected");});
reg("transform_get_trs","Read whole local transform in one consistent snapshot.",Risk::Read,{{"id",sid}},[get,transformJson](auto& j){return good(transformJson(get(j).transform));});
reg("transform_set_trs","Set full local TRS atomically without intermediate invalid states.",Risk::Edit,{{"id",sid},{"position",svec},{"rotationDegrees",svec},{"scale",svec}},[this,get,parseTransform](auto& j){auto& e=get(j);return doc_.setTransform(e.id,parseTransform(j))?good():bad("Invalid transform");});
reg("transform_rotate_euler_by","Add parent-relative Euler degree deltas (not quaternion composition).",Risk::Edit,{{"id",sid},{"delta",svec}},[this,get](auto& j){auto& e=get(j);auto t=e.transform;auto delta=vec(value(j,"delta"));for(std::size_t i=0;i<3;i++)t.rotationDegrees[i]+=delta[i];return doc_.setTransform(e.id,t)?good():bad("Invalid transform");});
reg("transform_scale_by","Multiply each local scale axis by a factor.",Risk::Edit,{{"id",sid},{"factor",svec}},[this,get](auto& j){auto& e=get(j);auto t=e.transform;auto factor=vec(value(j,"factor"));for(std::size_t i=0;i<3;i++)t.scale[i]*=factor[i];return doc_.setTransform(e.id,t)?good():bad("Invalid transform");});
reg("transform_copy_channels","Copy selected local TRS channel(s) from a source to target.",Risk::Edit,{{"id",sid},{"source",sid},{"channel","{\"type\":\"string\",\"enum\":[\"position\",\"rotation\",\"scale\",\"all\"]}"}},[this,get,sourceEntity](auto& j){auto& e=get(j);auto& src=sourceEntity(j);auto t=e.transform;auto k=str(value(j,"channel"));if(k=="position"||k=="all")t.position=src.transform.position;if(k=="rotation"||k=="all")t.rotationDegrees=src.transform.rotationDegrees;if(k=="scale"||k=="all")t.scale=src.transform.scale;return doc_.setTransform(e.id,t)?good():bad("Invalid transform");});
reg("transform_distance_local","Measure distance between two entities sharing the same parent coordinate system.",Risk::Read,{{"id",sid},{"source",sid}},[get,sourceEntity](auto& j){auto& e=get(j);auto& src=sourceEntity(j);require(e.parent==src.parent,"Entities have different parent spaces");auto a=e.transform.position,b=src.transform.position;auto d=std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);return std::isfinite(d)?good(number(d)):bad("Distance overflow");});
reg("transform_local_position_bounds","Measure min/max and midpoint of local pivot positions sharing one parent; not mesh bounds.",Risk::Read,{{"ids",sids}},[many,sameParent](auto& j){auto a=many(j);sameParent(a);auto lo=a.front().transform.position,hi=lo,center=lo;for(auto& e:a)for(std::size_t i=0;i<3;++i){lo[i]=std::min(lo[i],e.transform.position[i]);hi[i]=std::max(hi[i],e.transform.position[i]);}for(std::size_t i=0;i<3;++i)center[i]=std::midpoint(lo[i],hi[i]);return good("{\"min\":"+vecstr(lo)+",\"max\":"+vecstr(hi)+",\"midpoint\":"+vecstr(center)+"}");});
reg("material_get_pbr","Read complete PBR and emissive properties together.",Risk::Read,{{"id",sid}},[get,matJson](auto& j){auto& c=get(j).components.material;require(bool(c),"Material absent");return good(matJson(*c));});
reg("material_set_pbr","Set base color, roughness and metallic atomically.",Risk::Edit,{{"id",sid},{"albedo",svec},{"roughness",sunit},{"metallic",sunit}},[this,get,pbr](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.material),"Material absent");pbr(*c.material,j);return doc_.setComponents(e.id,c)?good():bad("Invalid material");});
reg("material_set_emission","Set HDR emissive color and intensity atomically.",Risk::Edit,{{"id",sid},{"color",svec},{"intensity",snum}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.material),"Material absent");c.material->emissive=vec(value(j,"color"));c.material->emissiveIntensity=num(value(j,"intensity"));return doc_.setComponents(e.id,c)?good():bad("Invalid emission");});
reg("material_preset_catalog","Read immutable authored material preset values.",Risk::Read,{},[preset,matJson](auto&){std::string s="{";bool first=true;for(auto name:{"matte_white","polished_steel","brushed_aluminum","gold","copper","rubber","ceramic","dirt","neon_cyan","neon_orange"}){if(!first)s+=",";first=false;s+=jsonString(name)+":"+matJson(preset(name));}return good(s+"}");});
reg("material_apply_preset","Apply a complete built-in material preset in one undoable action; adds a material if absent.",Risk::Edit,{{"id",sid},{"preset",spreset}},[this,get,preset](auto& j){auto& e=get(j);auto c=e.components;c.material=preset(str(value(j,"preset")));return doc_.setComponents(e.id,c)?good():bad("Material rejected");});
reg("material_blend_from","Blend material values toward another entity by factor 0–1.",Risk::Edit,{{"id",sid},{"source",sid},{"factor",sunit}},[this,get,sourceEntity](auto& j){auto& e=get(j);auto& src=sourceEntity(j);auto c=e.components;require(c.material&&src.components.material,"Both materials required");auto& a=*c.material;auto& b=*src.components.material;double t=num(value(j,"factor"));for(std::size_t i=0;i<3;++i){a.albedo[i]=std::lerp(a.albedo[i],b.albedo[i],t);a.emissive[i]=std::lerp(a.emissive[i],b.emissive[i],t);}a.roughness=std::lerp(a.roughness,b.roughness,t);a.metallic=std::lerp(a.metallic,b.metallic,t);a.emissiveIntensity=std::lerp(a.emissiveIntensity,b.emissiveIntensity,t);return doc_.setComponents(e.id,c)?good():bad("Blended material rejected");});
reg("camera_get_projection","Read consistent camera field of view and clipping planes.",Risk::Read,{{"id",sid}},[get](auto& j){auto& c=get(j).components.camera;require(bool(c),"Camera absent");return good("{\"fovY\":"+number(c->fovY)+",\"near\":"+number(c->nearPlane)+",\"far\":"+number(c->farPlane)+"}");});
reg("camera_set_projection","Set vertical FOV, near and far together; prevents invalid intermediate clip range.",Risk::Edit,{{"id",sid},{"fovY",snum},{"near",snum},{"far",snum}},[this,get,settingsCamera](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.camera),"Camera absent");settingsCamera(*c.camera,j);return doc_.setComponents(e.id,c)?good():bad("Invalid projection");});
reg("light_get_settings","Read complete light photometric settings.",Risk::Read,{{"id",sid}},[get,lightName](auto& j){auto& l=get(j).components.light;require(bool(l),"Light absent");return good("{\"kind\":"+jsonString(lightName(l->kind))+",\"color\":"+vecstr(l->color)+",\"intensity\":"+number(l->intensity)+",\"range\":"+number(l->range)+"}");});
reg("light_set_settings","Set type, color, intensity and range atomically.",Risk::Edit,{{"id",sid},{"kind",slight},{"color",svec},{"intensity",snum},{"range",snum}},[this,get,settingsLight](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.light),"Light absent");settingsLight(*c.light,j);return doc_.setComponents(e.id,c)?good():bad("Invalid light");});
reg("physics_get_body_settings","Read body mass, friction, restitution and gravity settings.",Risk::Read,{{"id",sid}},[get,bodyName,boolstr](auto& j){auto& p=get(j).components.physics;require(bool(p),"Physics absent");return good("{\"body\":"+jsonString(bodyName(p->body))+",\"mass\":"+number(p->mass)+",\"friction\":"+number(p->friction)+",\"restitution\":"+number(p->restitution)+",\"gravityScale\":"+number(p->gravityScale)+",\"useGravity\":"+boolstr(p->useGravity)+"}");});
reg("physics_set_body_settings","Set body type, mass and forces atomically, retaining collider shape.",Risk::Edit,{{"id",sid},{"body",sbody},{"mass",snum},{"friction",snum},{"restitution",sunit},{"gravityScale",snum},{"useGravity",sbool}},[this,get,settingsBody](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");settingsBody(*c.physics,j);return doc_.setComponents(e.id,c)?good():bad("Invalid body settings");});
reg("physics_get_collider_settings","Read shape, dimensions, offset and trigger in one snapshot.",Risk::Read,{{"id",sid}},[get,colliderName,boolstr](auto& j){auto& p=get(j).components.physics;require(bool(p),"Physics absent");return good("{\"kind\":"+jsonString(colliderName(p->collider))+",\"halfExtents\":"+vecstr(p->halfExtents)+",\"radius\":"+number(p->radius)+",\"halfHeight\":"+number(p->halfHeight)+",\"offset\":"+vecstr(p->offset)+",\"isTrigger\":"+boolstr(p->isTrigger)+"}");});
reg("physics_configure_box_collider","Atomically select box collider with world-unit half extents, offset and trigger.",Risk::Edit,{{"id",sid},{"halfExtents",svec},{"offset",svec},{"isTrigger",sbool}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");auto& p=*c.physics;p.collider=ColliderKind::Box;p.halfExtents=vec(value(j,"halfExtents"));p.offset=vec(value(j,"offset"));p.isTrigger=boolean(value(j,"isTrigger"));return doc_.setComponents(e.id,c)?good():bad("Invalid collider");});
reg("physics_configure_sphere_collider","Atomically select sphere collider with world-unit radius, offset and trigger.",Risk::Edit,{{"id",sid},{"radius",snum},{"offset",svec},{"isTrigger",sbool}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");auto& p=*c.physics;p.collider=ColliderKind::Sphere;p.radius=num(value(j,"radius"));p.offset=vec(value(j,"offset"));p.isTrigger=boolean(value(j,"isTrigger"));return doc_.setComponents(e.id,c)?good():bad("Invalid collider");});
reg("physics_configure_capsule_collider","Atomically select capsule collider, radius, half-height, offset and trigger.",Risk::Edit,{{"id",sid},{"radius",snum},{"halfHeight",snum},{"offset",svec},{"isTrigger",sbool}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");auto& p=*c.physics;p.collider=ColliderKind::Capsule;p.radius=num(value(j,"radius"));p.halfHeight=num(value(j,"halfHeight"));p.offset=vec(value(j,"offset"));p.isTrigger=boolean(value(j,"isTrigger"));return doc_.setComponents(e.id,c)?good():bad("Invalid collider");});
reg("physics_set_gravity","Set gravity enable flag and scale together.",Risk::Edit,{{"id",sid},{"useGravity",sbool},{"gravityScale",snum}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");c.physics->useGravity=boolean(value(j,"useGravity"));c.physics->gravityScale=num(value(j,"gravityScale"));return doc_.setComponents(e.id,c)?good():bad("Invalid gravity settings");});
reg("physics_set_surface_response","Set friction and restitution atomically.",Risk::Edit,{{"id",sid},{"friction",snum},{"restitution",sunit}},[this,get](auto& j){auto& e=get(j);auto c=e.components;require(bool(c.physics),"Physics absent");c.physics->friction=num(value(j,"friction"));c.physics->restitution=num(value(j,"restitution"));return doc_.setComponents(e.id,c)?good():bad("Invalid surface response");});

// Atomic bounded operations: document stages all property replacements before
// recording exactly one undo snapshot. A failed operation modifies nothing.
auto batch=[&](std::string name,std::string description,Risk risk,std::vector<Field> extra,auto edit){
    extra.insert(extra.begin(),{"ids",sids});
    reg(std::move(name),std::move(description),risk,std::move(extra),[this,many,edit](auto& j){auto entities=many(j);edit(entities,j);return doc_.updatePropertiesBatch(entities)?good("{\"updated\":"+std::to_string(entities.size())+"}"):bad("Batch rejected without changes");});
};
batch("batch_transform_translate","Translate 1–128 entities by the same parent-relative delta, one undo.",Risk::Edit,{{"delta",svec}},[](auto& es,auto& j){auto d=vec(value(j,"delta"));for(auto& e:es)for(std::size_t i=0;i<3;++i)e.transform.position[i]+=d[i];});
batch("batch_transform_rotate_euler_by","Add Euler degree deltas to 1–128 entities in one undo.",Risk::Edit,{{"delta",svec}},[](auto& es,auto& j){auto d=vec(value(j,"delta"));for(auto& e:es)for(std::size_t i=0;i<3;++i)e.transform.rotationDegrees[i]+=d[i];});
batch("batch_transform_scale_by","Multiply each local scale axis for 1–128 entities atomically.",Risk::Edit,{{"factor",svec}},[](auto& es,auto& j){auto d=vec(value(j,"factor"));for(auto& e:es)for(std::size_t i=0;i<3;++i)e.transform.scale[i]*=d[i];});
batch("batch_transform_set_trs","Set complete local TRS of 1–128 entities atomically.",Risk::Edit,{{"position",svec},{"rotationDegrees",svec},{"scale",svec}},[parseTransform](auto& es,auto& j){auto t=parseTransform(j);for(auto& e:es)e.transform=t;});
batch("batch_transform_snap_positions","Snap all local pivot coordinates to a positive grid spacing in one undo.",Risk::Edit,{{"spacing",spositive}},[](auto& es,auto& j){auto d=num(value(j,"spacing"));for(auto& e:es)for(auto& v:e.transform.position)v=std::round(v/d)*d;});
batch("batch_transform_align_axis","Align entity pivots to min, midpoint or max along an axis; requires same parent space.",Risk::Edit,{{"axis",saxis},{"anchor","{\"type\":\"string\",\"enum\":[\"min\",\"midpoint\",\"max\"]}"}},[axis,sameParent](auto& es,auto& j){sameParent(es);auto k=axis(j);double lo=es.front().transform.position[k],hi=lo;for(auto& e:es){lo=std::min(lo,e.transform.position[k]);hi=std::max(hi,e.transform.position[k]);}auto a=str(value(j,"anchor"));double v=a=="min"?lo:a=="max"?hi:std::midpoint(lo,hi);for(auto& e:es)e.transform.position[k]=v;});
batch("batch_transform_distribute_axis","Evenly distribute positions along an axis between endpoint pivots (same parent, 2–128 entities).",Risk::Edit,{{"axis",saxis}},[axis,sameParent](auto& es,auto& j){require(es.size()>=2,"Need at least two entities");sameParent(es);auto k=axis(j);std::sort(es.begin(),es.end(),[&](auto& a,auto& b){auto x=a.transform.position[k],y=b.transform.position[k];return x==y?a.id<b.id:x<y;});double lo=es.front().transform.position[k],hi=es.back().transform.position[k];for(std::size_t i=0;i<es.size();++i)es[i].transform.position[k]=std::lerp(lo,hi,double(i)/double(es.size()-1));});
batch("batch_rename_sequence","Rename entities in the supplied ID order with a base name and sequential 1-based suffixes.",Risk::Edit,{{"base",sname}},[](auto& es,auto& j){auto name=str(value(j,"base"));for(std::size_t i=0;i<es.size();++i)es[i].name=name+" "+std::to_string(i+1);});
batch("batch_rename_replace","Replace every exact substring occurrence in selected entity names, atomically.",Risk::Edit,{{"find",sname},{"replace","{\"type\":\"string\",\"maxLength\":128}"}},[](auto& es,auto& j){auto from=str(value(j,"find")),to=str(value(j,"replace"));for(auto& e:es){std::size_t pos=0;while((pos=e.name.find(from,pos))!=std::string::npos){e.name.replace(pos,from.size(),to);pos+=to.size();require(e.name.size()<=256,"Resulting name too long");}}});
batch("batch_add_component","Attach a specified default component to every entity; all must currently lack it.",Risk::Edit,{{"component",scomponent}},[present,changeComponent](auto& es,auto& j){auto k=str(value(j,"component"));for(auto& e:es){require(!present(e.components,k),"A component already exists");changeComponent(e.components,k,true);}});
batch("batch_remove_component","Remove a specified existing component from every entity atomically.",Risk::Destructive,{{"component",scomponent}},[present,changeComponent](auto& es,auto& j){auto k=str(value(j,"component"));for(auto& e:es){require(present(e.components,k),"A component is absent");changeComponent(e.components,k,false);}});
batch("batch_apply_material_preset","Apply complete authored material preset to all entities together.",Risk::Edit,{{"preset",spreset}},[preset](auto& es,auto& j){auto m=preset(str(value(j,"preset")));for(auto& e:es)e.components.material=m;});
batch("batch_set_material_pbr","Change base color and surface parameters of all existing materials in one undo.",Risk::Edit,{{"albedo",svec},{"roughness",sunit},{"metallic",sunit}},[pbr](auto& es,auto& j){for(auto& e:es){require(bool(e.components.material),"A material is absent");pbr(*e.components.material,j);}});
batch("batch_set_material_emission","Change all existing material HDR emission values atomically.",Risk::Edit,{{"color",svec},{"intensity",snum}},[](auto& es,auto& j){auto c=vec(value(j,"color"));auto n=num(value(j,"intensity"));for(auto& e:es){require(bool(e.components.material),"A material is absent");e.components.material->emissive=c;e.components.material->emissiveIntensity=n;}});
batch("batch_set_camera_projection","Set all existing camera projections in one undo.",Risk::Edit,{{"fovY",snum},{"near",snum},{"far",snum}},[settingsCamera](auto& es,auto& j){for(auto& e:es){require(bool(e.components.camera),"A camera is absent");settingsCamera(*e.components.camera,j);}});
batch("batch_set_light_settings","Set all existing light kinds, colors, intensities and ranges in one undo.",Risk::Edit,{{"kind",slight},{"color",svec},{"intensity",snum},{"range",snum}},[settingsLight](auto& es,auto& j){for(auto& e:es){require(bool(e.components.light),"A light is absent");settingsLight(*e.components.light,j);}});
batch("batch_set_physics_surface_response","Change friction and restitution of all authored physics bodies atomically.",Risk::Edit,{{"friction",snum},{"restitution",sunit}},[](auto& es,auto& j){for(auto& e:es){require(bool(e.components.physics),"A physics body is absent");e.components.physics->friction=num(value(j,"friction"));e.components.physics->restitution=num(value(j,"restitution"));}});
batch("batch_set_physics_gravity","Set gravity flag and multiplier across authored physics bodies atomically.",Risk::Edit,{{"useGravity",sbool},{"gravityScale",snum}},[](auto& es,auto& j){for(auto& e:es){require(bool(e.components.physics),"A physics body is absent");e.components.physics->useGravity=boolean(value(j,"useGravity"));e.components.physics->gravityScale=num(value(j,"gravityScale"));}});
