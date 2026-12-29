#include "triforge/editor_document.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>
#include <iterator>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace triforge::editor {
const Entity* Document::find(EntityId id) const noexcept {
    const auto it=std::find_if(entities_.begin(),entities_.end(),[id](const Entity& e){return e.id==id;});
    return it==entities_.end()?nullptr:&*it;
}
Entity* Document::mutableFind(EntityId id) noexcept {
    const auto it=std::find_if(entities_.begin(),entities_.end(),[id](const Entity& e){return e.id==id;});
    return it==entities_.end()?nullptr:&*it;
}
bool Document::validName(const std::string& name){
    return !name.empty()&&name.size()<=256&&std::none_of(name.begin(),name.end(),[](unsigned char c){return c<32||c==127;});
}
bool Document::validTransform(const Transform& t){
    auto finite=[](const auto& a){return std::all_of(a.begin(),a.end(),[](double x){return std::isfinite(x);});};
    return finite(t.position)&&finite(t.rotationDegrees)&&finite(t.scale)
        &&std::none_of(t.scale.begin(),t.scale.end(),[](double x){return x==0.0;});
}
Document::Snapshot Document::snapshot() const {return {entities_,selection_};}
void Document::restore(Snapshot&& s){entities_=std::move(s.entities);selection_=s.selection;}
void Document::record(){
    undo_.push_back(snapshot());
    if(undo_.size()>historyLimit) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Document::select(std::optional<EntityId> id){
    if(id&&!owns(*id))return false;
    selection_=id;return true;
}
std::optional<EntityId> Document::create(std::string name,std::optional<EntityId> parent,const Transform& transform,const Components& components){
    if(!validName(name)||!validTransform(transform)||validateComponents(components)||(parent&&components.physics)||(parent&&!owns(*parent))||entities_.size()>=entityLimit||
       nextId_==std::numeric_limits<EntityId>::max())return {};
    record();
    const auto id=nextId_++;
    entities_.push_back({id,parent,std::move(name),transform,components});
    selection_=id;return id;
}
bool Document::rename(EntityId id,std::string name){
    auto* e=mutableFind(id);if(!e||!validName(name))return false;
    if(e->name==name)return true;
    record();e->name=std::move(name);return true;
}
bool Document::setTransform(EntityId id,const Transform& t){
    auto* e=mutableFind(id);if(!e||!validTransform(t))return false;
    if(e->transform==t)return true;
    record();e->transform=t;return true;
}
bool Document::setComponents(EntityId id,const Components& components){
    auto* e=mutableFind(id);if(!e||validateComponents(components)||(e->parent&&components.physics))return false;
    if(e->components==components)return true;
    record();e->components=components;return true;
}
bool Document::updateProperties(EntityId id,std::string name,const Transform& t,const Components& c){
    auto* e=mutableFind(id);if(!e||!validName(name)||!validTransform(t)||validateComponents(c)||(e->parent&&c.physics))return false;
    if(e->name==name&&e->transform==t&&e->components==c)return true;
    record();e->name=std::move(name);e->transform=t;e->components=c;return true;
}
bool Document::updatePropertiesBatch(const std::vector<Entity>& changes){
    if(changes.empty()||changes.size()>128)return false;
    std::unordered_set<EntityId> seen;
    std::vector<std::pair<std::size_t,const Entity*>> edits;
    edits.reserve(changes.size());
    for(const auto& change:changes){
        const auto* old=find(change.id);
        if(!old||!seen.insert(change.id).second||old->parent!=change.parent||
           !validName(change.name)||!validTransform(change.transform)||validateComponents(change.components)||
           (change.parent&&change.components.physics))return false;
        if(*old!=change)edits.emplace_back(static_cast<std::size_t>(old-entities_.data()),&change);
    }
    if(edits.empty())return true;
    // Stage replacements before recording history: allocation/copy failures
    // cannot leave an only partly replaced document.
    auto staged=entities_;
    for(auto [index,change]:edits)staged[index]=*change;
    record();
    entities_.swap(staged);
    return true;
}
bool Document::reparent(EntityId id,std::optional<EntityId> parent){
    auto* e=mutableFind(id);if(!e||(parent&&e->components.physics)||(parent&&!owns(*parent)))return false;
    for(auto cursor=parent;cursor;cursor=find(*cursor)->parent){if(*cursor==id)return false;}
    if(e->parent==parent)return true;
    record();e->parent=parent;return true;
}
std::vector<EntityId> Document::subtree(EntityId root) const {
    // Preorder guarantees parents precede children, independent of insertion order.
    std::unordered_map<EntityId,std::vector<EntityId>> children;
    for(const auto& e:entities_) if(e.parent)children[*e.parent].push_back(e.id);
    std::vector<EntityId> result, stack{root};
    while(!stack.empty()){
        auto id=stack.back();stack.pop_back();result.push_back(id);
        const auto it=children.find(id);
        if(it!=children.end())for(auto child=it->second.rbegin();child!=it->second.rend();++child)stack.push_back(*child);
    }
    return result;
}
bool Document::eraseSubtree(EntityId root){
    if(!owns(root))return false;
    const auto ids=subtree(root);
    const std::unordered_set<EntityId> remove(ids.begin(),ids.end());
    record();
    std::erase_if(entities_,[&](const Entity& e){return remove.contains(e.id);});
    if(selection_&&remove.contains(*selection_))selection_.reset();
    return true;
}
std::optional<EntityId> Document::duplicateSubtree(EntityId root){
    if(!owns(root))return {};
    const auto ids=subtree(root);
    if(ids.size()>entityLimit-entities_.size()||ids.size()>std::numeric_limits<EntityId>::max()-nextId_)return {};
    std::unordered_map<EntityId,EntityId> remap;
    std::vector<Entity> copies;
    auto newId=nextId_;
    for(auto id:ids){
        auto copy=*find(id);
        const auto oldId=copy.id;
        copy.id=newId++;remap.emplace(oldId,copy.id);
        if(id==root){
            constexpr std::string_view suffix=" Copy";
            if(copy.name.size()+suffix.size()<=256)copy.name+=suffix;
        }else if(copy.parent)copy.parent=remap.at(*copy.parent);
        copies.push_back(std::move(copy));
    }
    record();
    entities_.insert(entities_.end(),std::make_move_iterator(copies.begin()),std::make_move_iterator(copies.end()));
    nextId_=newId;selection_=remap.at(root);return selection_;
}
bool Document::undo(){
    if(undo_.empty())return false;
    redo_.push_back(snapshot());auto s=std::move(undo_.back());undo_.pop_back();restore(std::move(s));return true;
}
bool Document::redo(){
    if(redo_.empty())return false;
    undo_.push_back(snapshot());auto s=std::move(redo_.back());redo_.pop_back();restore(std::move(s));return true;
}
std::optional<Document> Document::simulationCopy(const std::vector<std::pair<EntityId,Transform>>& overrides) const{
    Document copy;copy.entities_=entities_;copy.selection_=selection_;copy.nextId_=nextId_;
    for(const auto& [id,transform]:overrides){
        auto* entity=copy.mutableFind(id);if(!entity||!validTransform(transform))return {};
        entity->transform=transform;
    }
    return copy;
}
bool Document::save(std::ostream& out) const {
    std::ostringstream data;data.imbue(std::locale::classic());
    const bool version3=std::any_of(entities_.begin(),entities_.end(),[](const auto& e){return e.components.physics.has_value();});
    const bool version4=std::any_of(entities_.begin(),entities_.end(),[](const auto& e){return e.components.material&&hasEmissive(*e.components.material);});
    data<<"TFSCENE "<<(version4?4:version3?3:2)<<"\n"<<"NEXT "<<nextId_<<"\n"<<"SELECTION "<<selection_.value_or(0)<<"\n"<<"ENTITIES "<<entities_.size()<<"\n";
    data<<std::setprecision(std::numeric_limits<double>::max_digits10);
    for(const auto& e:entities_){
        data<<"E "<<e.id<<" "<<e.parent.value_or(0)<<" "<<std::quoted(e.name);
        for(const auto& a:{e.transform.position,e.transform.rotationDegrees,e.transform.scale})for(double v:a)data<<" "<<v;
        const auto& c=e.components;
        unsigned flags=(c.camera?1U:0U)|(c.light?2U:0U)|(c.mesh?4U:0U)|(c.material?8U:0U)|(c.physics?16U:0U);
        data<<" "<<flags;
        if(c.camera){const auto& v=*c.camera;data<<" "<<v.fovY<<" "<<v.nearPlane<<" "<<v.farPlane;}
        if(c.light){const auto& v=*c.light;data<<" "<<static_cast<int>(v.kind);for(double x:v.color)data<<" "<<x;data<<" "<<v.intensity<<" "<<v.range;}
        if(c.mesh){const auto& v=*c.mesh;data<<" "<<static_cast<int>(v.kind)<<" "<<std::quoted(v.path);}
        if(c.material){const auto& v=*c.material;for(double x:v.albedo)data<<" "<<x;data<<" "<<v.roughness<<" "<<v.metallic;
            if(version4){for(double x:v.emissive)data<<" "<<x;data<<" "<<v.emissiveIntensity;}
        }
        if(c.physics){const auto& p=*c.physics;data<<" "<<static_cast<int>(p.body)<<" "<<p.mass<<" "<<p.restitution<<" "<<p.friction<<" "<<p.gravityScale<<" "<<int(p.useGravity)<<" "<<static_cast<int>(p.collider);
            for(double x:p.halfExtents)data<<" "<<x;
            data<<" "<<p.radius<<" "<<p.halfHeight;
            for(double x:p.offset)data<<" "<<x;
            data<<" "<<int(p.isTrigger);
        }
        data<<"\n";
    }
    out<<data.str();return static_cast<bool>(out);
}
bool Document::load(std::istream& source,std::string& error){
    auto fail=[&](std::string message){error=std::move(message);return false;};
    std::string line, tag;
    unsigned version=0;EntityId next=0,selected=0;std::size_t count=0;
    auto readLine=[&](auto& value,const char* expected){
        if(!std::getline(source,line)||line.size()>4096)return false;
        std::istringstream row(line);row.imbue(std::locale::classic());
        // Negative values must not parse as unsigned wraparound.
        std::string raw; if(!(row>>tag>>raw)||tag!=expected||raw.empty()||
            !std::all_of(raw.begin(),raw.end(),[](char c){return c>='0'&&c<='9';}))return false;
        std::istringstream number(raw);number.imbue(std::locale::classic());
        if(!(number>>value))return false;
        row>>std::ws;return row.eof();
    };
    if(!readLine(version,"TFSCENE")||(version!=1&&version!=2&&version!=3&&version!=4))return fail("Unsupported scene format");
    if(!readLine(next,"NEXT")||next==0)return fail("Invalid ID counter");
    if(!readLine(selected,"SELECTION"))return fail("Invalid selection");
    if(!readLine(count,"ENTITIES")||count>entityLimit)return fail("Invalid entity count");
    std::vector<Entity> loaded;loaded.reserve(count);
    std::unordered_map<EntityId,std::optional<EntityId>> parents;
    EntityId largest=0;
    for(std::size_t i=0;i<count;++i){
        if(!std::getline(source,line)||line.size()>4096)return fail("Invalid entity row");
        std::istringstream row(line);row.imbue(std::locale::classic());Entity e;EntityId parent=0;
        std::string idText,parentText;
        if(!(row>>tag>>idText>>parentText)||tag!="E")return fail("Invalid entity");
        auto parseId=[](const std::string& t,EntityId& value){
            if(t.empty()||!std::all_of(t.begin(),t.end(),[](char c){return c>='0'&&c<='9';}))return false;
            std::istringstream n(t);n.imbue(std::locale::classic());return static_cast<bool>(n>>value);
        };
        if(!parseId(idText,e.id)||e.id==0||!parseId(parentText,parent)||!(row>>std::quoted(e.name))||!validName(e.name))return fail("Invalid ID or name");
        if(parent)e.parent=parent;
        for(auto* a:{&e.transform.position,&e.transform.rotationDegrees,&e.transform.scale})
            for(auto& v:*a)if(!(row>>v))return fail("Invalid transform");
        if(version>=2){
            unsigned flags=0;if(!(row>>flags)||flags>(version>=3?31U:15U))return fail("Invalid components mask");
            if(flags&1){Camera v;if(!(row>>v.fovY>>v.nearPlane>>v.farPlane))return fail("Invalid camera");e.components.camera=v;}
            if(flags&2){Light v;int kind;if(!(row>>kind)||kind<0||kind>1)return fail("Invalid light kind");v.kind=static_cast<LightKind>(kind);for(double& x:v.color)if(!(row>>x))return fail("Invalid light color");if(!(row>>v.intensity>>v.range))return fail("Invalid light properties");e.components.light=v;}
            if(flags&4){Mesh v;int kind;if(!(row>>kind>>std::quoted(v.path))||kind<0||kind>3)return fail("Invalid mesh");v.kind=static_cast<MeshKind>(kind);e.components.mesh=std::move(v);}
            if(flags&8){Material v;for(double& x:v.albedo)if(!(row>>x))return fail("Invalid material color");if(!(row>>v.roughness>>v.metallic))return fail("Invalid material properties");if(version>=4){for(double& x:v.emissive)if(!(row>>x))return fail("Invalid emissive color");if(!(row>>v.emissiveIntensity))return fail("Invalid emissive intensity");}e.components.material=v;}
            if(flags&16){
                Physics p;int body=0,gravity=0,shape=0,trigger=0;
                if(!(row>>body>>p.mass>>p.restitution>>p.friction>>p.gravityScale>>gravity>>shape)||body<0||body>1||gravity<0||gravity>1||shape<0||shape>2)return fail("Invalid physics body");
                p.body=static_cast<BodyKind>(body);p.useGravity=gravity!=0;p.collider=static_cast<ColliderKind>(shape);
                for(double& x:p.halfExtents)if(!(row>>x))return fail("Invalid collider extents");
                if(!(row>>p.radius>>p.halfHeight))return fail("Invalid collider dimensions");
                for(double& x:p.offset)if(!(row>>x))return fail("Invalid collider offset");
                if(!(row>>trigger)||trigger<0||trigger>1||e.parent)return fail("Invalid physics trigger or parent");
                p.isTrigger=trigger!=0;e.components.physics=p;
            }
            if(const auto problem=validateComponents(e.components))return fail(*problem);
        }
        row>>std::ws;
        if(!row.eof()||!validTransform(e.transform)||!parents.emplace(e.id,e.parent).second)return fail("Malformed or duplicate entity");
        largest=std::max(largest,e.id);loaded.push_back(std::move(e));
    }
    source>>std::ws;if(!source.eof())return fail("Unexpected trailing content");
    if(next<=largest||(selected&&!parents.contains(selected)))return fail("Invalid ID counter or selection");
    // O(n) parent-chain cycle detection, avoiding recursive stack overflow.
    std::unordered_map<EntityId,unsigned char> marks;
    for(const auto& e:loaded){
        if(e.parent&&!parents.contains(*e.parent))return fail("Missing parent");
        if(marks[e.id]==2)continue;
        std::vector<EntityId> chain;std::optional<EntityId> cursor=e.id;
        while(cursor){
            if(!parents.contains(*cursor))return fail("Missing parent");
            auto& mark=marks[*cursor];
            if(mark==1)return fail("Hierarchy cycle");
            if(mark==2)break;
            mark=1;chain.push_back(*cursor);cursor=parents.at(*cursor);
        }
        for(auto id:chain)marks[id]=2;
    }
    entities_=std::move(loaded);selection_=selected?std::optional<EntityId>{selected}:std::nullopt;
    nextId_=std::max(nextId_,next);undo_.clear();redo_.clear();error.clear();return true;
}
}
