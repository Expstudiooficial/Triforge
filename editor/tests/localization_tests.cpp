#include "triforge/localization.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(int argc,char** argv){
    try{
        if(argc==2){Localization shipped;std::string problem;std::ifstream pack(argv[1]);CHECK(pack&&shipped.addPack(pack,problem));CHECK(shipped.languages().back().translated==shipped.keyCount());CHECK(shipped.select("cs")&&std::string(shipped.text("Save"))=="Uložit");}
        Localization locale;std::string error;CHECK(locale.current()=="en"&&locale.languages().size()==2&&locale.keyCount()>100);
        CHECK(std::string(locale.text("Save"))=="Save");CHECK(locale.select("sk"));
        CHECK(std::string(locale.text("Save"))=="Uložiť");CHECK(locale.label("Save")=="Uložiť###Save");
        CHECK(locale.languages()[1].translated==locale.keyCount());CHECK(!locale.select("unknown")&&locale.current()=="sk");
        auto add=[&](const std::string& str){std::istringstream input(str);return locale.addPack(input,error);};
        CHECK(add("TFLANG 1\nid=cs\nname=Čeština\nSave=Uložit\nUndo=Zpět\n"));
        CHECK(locale.select("cs")&&std::string(locale.text("Save"))=="Uložit"&&std::string(locale.text("Delete"))=="Delete");
        CHECK(!add("TFLANG 1\nid=cs\nname=Duplicate\nSave=duplicate\n"));
        CHECK(!add("TFLANG 1\nid=xx\nname=Bad\nSave=bad###Save\n"));
        CHECK(!add("TFLANG 1\nid=xx\nname=Bad\nUnknown key=bad\n"));
        CHECK(!add("TFLANG 1\nid=xx\nname=Bad\nSave=bad\nSave=duplicate\n"));
        CHECK(!add("TFLANG 1\nid=xx\nname=Bad\nSave=\xc0\xaf\n"));
        CHECK(!add("TFLANG 1\nid=xx\nname=Bad\nSave="+std::string(131073,'x')));
        CHECK(locale.languages().size()==3&&locale.current()=="cs");
        // Exercise real catalog capacity; synthetic fixtures are not published language options.
        for(int i=0;i<128;++i)CHECK(add("TFLANG 1\nid=x-test-"+std::to_string(i)+"\nname=Fixture "+std::to_string(i)+"\nSave=Fixture\n"));
        CHECK(locale.languages().size()==131);CHECK(locale.select("x-test-127"));
        CHECK(locale.select("en")&&std::string(locale.text("Save"))=="Save");
        std::cout<<"PASS default English, full Slovak catalog, pack validation, per-key fallback and 128 additional synthetic language packs\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
