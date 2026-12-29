#include "triforge/app_updates.hpp"
#include "triforge/project_files.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using namespace triforge::editor;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
struct TestDir{
    fs::path path=fs::temp_directory_path()/("triforge-updates-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDir(){CHECK(fs::create_directory(path));}
    ~TestDir(){std::error_code e;fs::remove_all(path,e);}
};
int main(){
    try{
        const auto installed=AppVersion::parse(editorVersion).value();CHECK(installed.str()=="0.1.0");
        CHECK(*AppVersion::parse("1.10.0")>*AppVersion::parse("1.2.9"));
        CHECK(!AppVersion::parse("01.1.0")&&!AppVersion::parse("1.2")&&!AppVersion::parse("1.2.3-beta"));
        const auto platform=currentPlatform();
        auto manifest=[&](std::string ver){return "TFUPDATE 1\nproduct=triforge-editor\nplatform="+platform+"\nchannel=stable\nversion="+ver+"\nnotes=Local test release\n";};
        auto check=[&](std::string text){std::istringstream input(text);return checkManifest(input,installed,platform);};
        CHECK(check(manifest("0.2.0")).state==UpdateState::Available);
        CHECK(check(manifest("0.1.0")).state==UpdateState::Current);
        CHECK(check(manifest("0.0.9")).state==UpdateState::Older);
        CHECK(check(manifest("0.2.0")+"version=0.9.9\n").state==UpdateState::Error);
        CHECK(check(manifest("0.2.0")+"installer=run.exe\n").state==UpdateState::Error);
        CHECK(check(manifest("0.2.0")+std::string(33000,'x')).state==UpdateState::Error);
        CHECK(check("TFUPDATE 1\nproduct=other\n").state==UpdateState::Error);
        CHECK(validHttpsFeed("https://updates.example.org/manifest"));
        CHECK(!validHttpsFeed("http://updates.example.org/manifest")&&!validHttpsFeed("file:///tmp/x")&&!validHttpsFeed("https://user@updates.example.org/x"));
        TestDir temp;std::string error;auto data=prepareDataPaths(temp.path/"user-data",error);CHECK(data);
        CHECK(!prepareDataPaths("relative-data",error));
        auto install=temp.path/"install";CHECK(fs::create_directory(install));
        auto binary=install/"editor";std::ofstream(binary)<<"version1";
        Document d;CHECK(d.create("Keep this scene"));ProjectFiles files;auto project=data->projects/"important.tfedit";
        CHECK(files.save(d,project,error));std::ifstream original(project,std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(original)),{});original.close();
        // Simulate replacing program files in place; user data path is outside installation.
        fs::remove(binary);std::ofstream(binary)<<"version2";
        auto again=prepareDataPaths(temp.path/"user-data",error);CHECK(again&&again->projects==data->projects);
        Document restored;CHECK(files.load(restored,project,error)&&restored.entities()==d.entities());
        std::ifstream kept(project,std::ios::binary);CHECK(std::string((std::istreambuf_iterator<char>(kept)),{})==bytes);
        auto feed=data->updates/"manifest.txt";std::ofstream(feed)<<manifest("0.2.0");
        UpdateChecker checker;CHECK(checker.start({{},feed})&&checker.result().state==UpdateState::Checking);
        CHECK(!checker.start({{},feed}));bool done=false;
        for(int i=0;i<200&&!done;++i){done=checker.poll();if(!done)std::this_thread::sleep_for(std::chrono::milliseconds(2));}
        CHECK(done&&checker.result().state==UpdateState::Available&&checker.result().version=="0.2.0");
        CHECK(checker.start({{},feed}));done=false;for(int i=0;i<200&&!done;++i){done=checker.poll();if(!done)std::this_thread::sleep_for(std::chrono::milliseconds(2));}
        CHECK(done);CHECK(!checker.start({})&&checker.result().state==UpdateState::NotConfigured);
        std::cout<<"PASS version ordering, invalid/downgrade feed rejection, configured async local check, in-place program replacement preserving project bytes\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
