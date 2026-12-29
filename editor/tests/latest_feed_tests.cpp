#include "triforge/app_updates.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(int argc,char** argv){
    try{
        CHECK(argc==2);std::ifstream input(argv[1]);CHECK(input);
        std::string fixture((std::istreambuf_iterator<char>(input)),{});
        AppVersion installed{0,1,0};
        auto win=checkLatestJson(fixture,installed,"windows-x64");
        auto android=checkLatestJson(fixture,installed,"android-arm64");
        CHECK(win.state==UpdateState::Available&&win.artifact&&win.artifact->kind=="msix"&&win.artifact->versionCode==0);
        CHECK(android.state==UpdateState::Available&&android.artifact&&android.artifact->kind=="apk"&&android.artifact->versionCode==2);
        CHECK(win.artifact->url!=android.artifact->url&&win.version=="0.2.0");
        CHECK(checkLatestJson(fixture,{0,2,0},"android-arm64").state==UpdateState::Current);
        CHECK(checkLatestJson(fixture,{0,3,0},"windows-x64").state==UpdateState::Older);
        CHECK(checkLatestJson(fixture,installed,"linux-x64").state==UpdateState::Error);
        auto replace=[&](std::string from,std::string to){
            auto next=fixture;auto pos=next.find(from);CHECK(pos!=std::string::npos);next.replace(pos,from.size(),to);return next;
        };
        auto invalid=[&](std::string value){CHECK(checkLatestJson(value,installed,"windows-x64").state==UpdateState::Error);};
        invalid(replace("\"schema\": 1","\"schema\": 1, \"schema\": 1"));
        invalid(replace("\"schema\": 1","\"schema\": 2"));
        invalid(replace("https://example.invalid","http://example.invalid"));
        invalid(replace("https://example.invalid","https://user@example.invalid"));
        invalid(replace("\"package_kind\": \"msix\"","\"package_kind\": \"apk\""));
        invalid(replace("\"version_code\": 2","\"version_code\": 0"));
        invalid(replace("\"version_code\": 2,",""));
        invalid(replace(std::string(64,'0'),"invalid"));
        invalid(fixture+" {}");
        invalid(replace("EXAMPLE ONLY","bad\\uD800"));
        auto escaped=replace("EXAMPLE ONLY","Sloven\\u010dina");
        auto result=checkLatestJson(escaped,installed,"windows-x64");CHECK(result.state==UpdateState::Available&&result.notes.find("Slovenčina")!=std::string::npos);
        auto separate=fixture;auto at=separate.rfind("0.2.0");CHECK(at!=std::string::npos); // URL occurs after version; replace exact second version field
        at=separate.rfind("\"version\": \"0.2.0\"");CHECK(at!=std::string::npos);
        separate.replace(at,std::string("\"version\": \"0.2.0\"").size(),"\"version\": \"0.1.0\"");
        CHECK(checkLatestJson(separate,installed,"android-arm64").state==UpdateState::Current);
        CHECK(checkLatestJson(separate,installed,"windows-x64").state==UpdateState::Available);
        std::istringstream stream(fixture);CHECK(checkManifest(stream,installed,"android-arm64").state==UpdateState::Available);
        std::cout<<"PASS shared latest.json Windows/Android selection, independent versions, digest/scheme/package validation, duplicate/root errors, Unicode notes, JSON auto-detection\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
