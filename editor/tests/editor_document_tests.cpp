#include "triforge/editor_document.hpp"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    int tests=0;
    auto test=[&](const char* name,auto fn){fn();++tests;std::cout<<"PASS "<<name<<"\n";};
    try {
        test("create select and reject invalid parent",[]{
            Document d;CHECK(!d.create(""));CHECK(!d.create("Missing",77));
            auto root=d.create("Root");CHECK(root);auto child=d.create("Child",root);CHECK(child);
            CHECK(d.find(*child)->parent==root);CHECK(d.selection()==child);CHECK(!d.select(42));
        });
        test("hierarchy cycle and reparent",[]{
            Document d;auto a=d.create("A"),b=d.create("B",a),c=d.create("C",b);
            CHECK(!d.reparent(*a,c));CHECK(!d.reparent(*b,b));CHECK(d.reparent(*c,{}));CHECK(!d.find(*c)->parent);
            CHECK(d.undo());CHECK(d.find(*c)->parent==b);CHECK(d.redo());CHECK(!d.find(*c)->parent);
        });
        test("transform validation and undo/redo",[]{
            Document d;auto a=d.create("Cube");Transform t;t.position={1,2,3};CHECK(d.setTransform(*a,t));
            t.scale[1]=0;CHECK(!d.setTransform(*a,t));t.scale[1]=1;t.position[2]=INFINITY;CHECK(!d.setTransform(*a,t));
            CHECK(d.undo());CHECK(d.find(*a)->transform==Transform{});CHECK(d.redo());CHECK(d.find(*a)->transform.position[2]==3);
            CHECK(d.rename(*a,"Sphere"));CHECK(d.undo());CHECK(d.find(*a)->name=="Cube");CHECK(d.rename(*a,"New name"));CHECK(!d.canRedo());
        });
        test("delete subtree and restore selection",[]{
            Document d;auto a=d.create("A"),b=d.create("B",a),c=d.create("C",b);auto k=d.create("Keep");CHECK(d.select(c));
            CHECK(d.eraseSubtree(*a));CHECK(d.entities().size()==1&&d.find(*k));CHECK(!d.selection());CHECK(d.undo());CHECK(d.entities().size()==4&&d.selection()==c);
        });
        test("duplicate reordered hierarchy",[]{
            Document d;auto c=d.create("Child"),a=d.create("Root"),b=d.create("Inner",a);
            CHECK(d.reparent(*c,b));auto dup=d.duplicateSubtree(*a);CHECK(dup);CHECK(d.entities().size()==6);
            const auto& es=d.entities();CHECK(es[4].parent==dup);CHECK(es[5].parent==es[4].id);CHECK(d.find(*dup)->name=="Root Copy");
            CHECK(d.undo());auto next=d.create("New");CHECK(*next>es[0].id);CHECK(*next>*dup);
        });
        test("stable save/load round trip",[]{
            Document d;auto root=d.create("Root with spaces and \"quotes\"");auto child=d.create("Objekt",root);
            Transform t;t.position={0.123456789,2.0,-9.0};t.scale={-1,2,3};CHECK(d.setTransform(*child,t));
            std::stringstream data;CHECK(d.save(data));Document loaded;std::string error;CHECK(loaded.load(data,error));
            CHECK(loaded.entities()==d.entities());CHECK(loaded.selection()==d.selection());CHECK(!loaded.canUndo());
        });
        test("bad load leaves previous document untouched",[]{
            Document d;auto keep=d.create("Keep");std::string err;
            std::istringstream cycle("TFSCENE 1\nNEXT 3\nSELECTION 0\nENTITIES 2\nE 1 2 \"A\" 0 0 0 0 0 0 1 1 1\nE 2 1 \"B\" 0 0 0 0 0 0 1 1 1\n");
            CHECK(!d.load(cycle,err));CHECK(!err.empty());CHECK(d.find(*keep));
            std::istringstream neg("TFSCENE 1\nNEXT -1\nSELECTION 0\nENTITIES 0\n");CHECK(!d.load(neg,err));CHECK(d.find(*keep));
            std::istringstream missing("TFSCENE 1\nNEXT 2\nSELECTION 0\nENTITIES 1\nE 1 9 \"A\" 0 0 0 0 0 0 1 1 1\n");CHECK(!d.load(missing,err));
        });
        test("bounded undo and no-op edits",[]{
            Document d;auto a=d.create("Root");for(int i=0;i<80;i++)CHECK(d.rename(*a,std::to_string(i)));
            CHECK(d.rename(*a,"79"));int count=0;while(d.undo())++count;CHECK(count==32);CHECK(d.canRedo());
        });
        test("component editing, hierarchy duplicate and history",[]{
            Document d;auto a=d.create("Camera"),b=d.create("Cube",a);
            Components camera;camera.camera=Camera{};CHECK(d.setComponents(*a,camera));
            Components geometry;geometry.mesh=Mesh{MeshKind::Cube,{}};geometry.material=Material{};
            CHECK(d.setComponents(*b,geometry));CHECK(d.find(*b)->components==geometry);
            auto copy=d.duplicateSubtree(*a);CHECK(copy);CHECK(d.find(*copy)->components==camera);
            CHECK(d.entities().back().components==geometry);CHECK(d.undo());CHECK(d.entities().size()==2);
            CHECK(d.undo());CHECK(!d.find(*b)->components.mesh);CHECK(d.redo());CHECK(d.find(*b)->components==geometry);
            Components invalid=geometry;invalid.material->roughness=2;CHECK(!d.setComponents(*b,invalid));CHECK(d.find(*b)->components==geometry);
        });
        test("component persistence and backwards compatible v1",[]{
            Document d;auto a=d.create("Object");Components c;
            c.camera=Camera{75,0.2,500};c.light=Light{LightKind::Point,{0.2,0.5,0.9},3,20};
            c.mesh=Mesh{MeshKind::Gltf,"assets/mesh with spaces.glb"};c.material=Material{{0.1,0.2,0.3},0.7,0.4};
            CHECK(d.setComponents(*a,c));std::stringstream data;CHECK(d.save(data));CHECK(data.str().starts_with("TFSCENE 2"));
            Document loaded;std::string err;CHECK(loaded.load(data,err));CHECK(loaded.entities()==d.entities());
            std::istringstream legacy("TFSCENE 1\nNEXT 2\nSELECTION 1\nENTITIES 1\nE 1 0 \"Legacy\" 0 0 0 0 0 0 1 1 1\n");
            CHECK(loaded.load(legacy,err));CHECK(loaded.find(1)->name=="Legacy");CHECK(loaded.find(1)->components==Components{});
            std::istringstream bad("TFSCENE 2\nNEXT 2\nSELECTION 0\nENTITIES 1\nE 1 0 \"Bad\" 0 0 0 0 0 0 1 1 1 1 180 0.1 100\n");
            CHECK(!loaded.load(bad,err));CHECK(loaded.find(1)->name=="Legacy");
        });
        test("atomic creation and inspector transaction",[]{
            Document d;Transform t;t.position[1]=0.5;Components c;c.mesh=Mesh{MeshKind::Cube,{}};c.material=Material{};
            auto id=d.create("Cube",{},t,c);CHECK(id);CHECK(d.find(*id)->components==c);
            CHECK(d.undo());CHECK(d.entities().empty());CHECK(d.redo());CHECK(d.find(*id)->transform==t);
            Transform t2=t;t2.position[0]=5;Components c2=c;c2.material->metallic=0.8;
            CHECK(d.updateProperties(*id,"Updated",t2,c2));CHECK(d.find(*id)->components==c2);
            CHECK(d.undo());CHECK(d.find(*id)->name=="Cube"&&d.find(*id)->transform==t&&d.find(*id)->components==c);
            t2.scale[0]=0;CHECK(!d.updateProperties(*id,"Invalid",t2,c2));CHECK(d.find(*id)->name=="Cube");
        });
        std::cout<<tests<<" test suites passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
