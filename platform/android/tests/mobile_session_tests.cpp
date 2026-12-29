#include "mobile_session.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
int main(int argc,char** argv){
    namespace fs=std::filesystem;
    using triforge::mobile::Session;
    assert(argc==2);
    fs::path dir=argv[1];fs::create_directories(dir);
    auto file=dir/"working.tfproj";
    assert(!fs::exists(file));
    Session s(file);assert(fs::exists(file)&&s.canAutosave());
    auto count=s.document().entities().size();
    assert(count>5&&s.refresh(240,180,1));
    auto initial=s.frame().rgba;auto rev=s.frameRevision();
    assert(initial.size()==240*180*4&&rev);
    assert(s.refresh(240,180,1)&&s.frameRevision()==rev);
    assert(s.create(0)&&s.document().entities().size()==count+1);
    auto id=s.document().selection();assert(id);
    assert(s.rename("Červená kocka"));
    auto transform=s.document().find(*id)->transform;transform.position[0]=1.25;
    assert(s.applyTransform(transform));assert(s.refresh(240,180,1));
    assert(s.frame().rgba!=initial&&s.frameRevision()>rev);
    assert(!s.pick(.5,.5,rev));
    auto rendered=s.frame().rgba;
    assert(s.orbit(15,9)&&s.refresh(240,180,1)&&s.frame().rgba!=rendered);
    auto invalid=transform;invalid.scale[0]=std::numeric_limits<double>::quiet_NaN();
    assert(!s.applyTransform(invalid));assert(s.document().find(*id)->transform==transform);
    assert(s.undo());assert(s.document().find(*id)->transform!=transform);
    assert(s.redo());assert(s.document().find(*id)->transform==transform);
    auto before=s.exportProject();assert(before);
    Session restored(file);assert(restored.document().find(*id));assert(restored.document().find(*id)->name=="Červená kocka");
    assert(restored.document().find(*id)->transform==transform);
    assert(!restored.importProject("invalid project")&&restored.exportProject()==before);
    assert(restored.preset(1)&&restored.importProject(*before)&&restored.exportProject()==before);
    assert(restored.refresh(240,180,2));
    auto high=restored.frame().rgba;rev=restored.frameRevision();
    assert(restored.refresh(240,180,3)&&restored.renderScale()==2);
    assert(restored.frame().rgba.size()==high.size()&&restored.frame().rgba!=high);
    assert(restored.frameRevision()>rev);
    assert(!restored.pick(.5,.5,rev));
    rev=restored.frameRevision();
    assert(restored.refresh(240,180,3)&&restored.frameRevision()==rev);
    assert(restored.refresh(240,180,2)&&restored.frameRevision()>rev);
    std::cout<<"High/Ultra pixels differ; 2x SSAA used, cached valid revision preserved\n";
    auto broken=dir/"corrupt.tfproj";{std::ofstream o(broken);o<<"broken";}
    Session recovery(broken);assert(!recovery.canAutosave());
    assert(recovery.create(1));assert(!recovery.save());
    std::ifstream old(broken);std::string value;old>>value;assert(value=="broken");old.close();
    assert(recovery.preset(0)&&recovery.canAutosave());
    std::ifstream backup(broken.string()+".recovery-0");backup>>value;assert(value=="broken");
    assert(recovery.duplicateSelection());assert(recovery.removeSelection());
    std::cout<<"Mobile session tests passed: native edit/undo/render/pick/Ultra/restore/import/corrupt recovery\n";
}
