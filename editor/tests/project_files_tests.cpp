#include "triforge/project_files.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
struct TestDir{
    fs::path path=fs::temp_directory_path()/("triforge-files-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDir(){CHECK(fs::create_directory(path));}
    ~TestDir(){std::error_code ec;fs::remove_all(path,ec);}
};
std::string read(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
int main(){
    try{
        TestDir temp;auto path=temp.path/"project.tfedit";Document doc;ProjectFiles files;std::string error;
        auto id=doc.create("Original");CHECK(id&&files.dirty(doc));CHECK(files.save(doc,path,error));CHECK(!files.dirty(doc));
        auto original=read(path);CHECK(!original.empty());CHECK(doc.select({}));CHECK(!files.dirty(doc));
        CHECK(doc.rename(*id,"Changed")&&files.dirty(doc));CHECK(doc.undo()&&!files.dirty(doc));CHECK(doc.redo()&&files.dirty(doc));
        CHECK(!writeProjectFile(path,[](auto& o){o<<"Partial data";return false;},error));CHECK(read(path)==original);
        CHECK(!files.save(doc,temp.path/"missing"/"project.tfedit",error)&&files.dirty(doc));CHECK(read(path)==original);
        CHECK(!files.save(doc,temp.path,error)&&files.dirty(doc));
        auto corrupt=temp.path/"corrupt.tfedit";std::ofstream(corrupt)<<"INVALID";
        CHECK(!files.load(doc,corrupt,error)&&files.dirty(doc)&&doc.find(*id)->name=="Changed");
        CHECK(files.save(doc,path,error)&&!files.dirty(doc)&&read(path)!=original);
        auto after=read(path);CHECK(doc.rename(*id,"Unsaved"));
        CHECK(files.load(doc,path,error)&&doc.find(*id)->name=="Changed"&&!files.dirty(doc)&&!doc.canUndo());
        CHECK(read(path)==after);
        for(auto& entry:fs::directory_iterator(temp.path))CHECK(entry.path().filename().string().find(".triforge-save-")!=0);
        std::cout<<"PASS safe replacement, failed serialization preservation, save error, dirty/undo/redo, failed-load preservation, roundtrip and cleanup\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
