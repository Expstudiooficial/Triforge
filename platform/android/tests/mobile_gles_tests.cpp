#include "mobile_session.hpp"
#include "mobile_gles_resolve.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <string>
using namespace triforge::mobile;
namespace {
int checks=0;
void check(bool v,const char* why){++checks;if(!v){std::cerr<<"FAIL "<<why<<'\n';std::exit(1);}}
bool gles(const Session& s){return s.renderBackend().starts_with("OpenGL ES:");}
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const auto tick=std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path dir=std::filesystem::path(argv[1])/("egl-test-"+std::to_string(tick));
    if(!std::filesystem::create_directories(dir))return 2;
    auto project=dir/"egl-test.tfproj";
    // Real readback orientation and gamma-aware spatial resolve.
    std::vector<std::uint8_t> bytes={255,0,0,255,255,0,0,255,0,0,255,255,0,0,255,255},out;
    check(detail::resolveGlesReadback(bytes,2,2,1,out)&&out[2]==255&&out[0]==0&&out[8]==255,"bottom-up orientation");
    check(detail::resolveGlesReadback(bytes,2,2,2,out)&&out.size()==4&&out[0]>=185&&out[0]<=187&&out[2]==out[0]&&out[3]==255,"2x gamma resolve");
    check(!detail::resolveGlesReadback(bytes,2,2,3,out)&&!detail::resolveGlesReadback(bytes,3,2,1,out),"invalid resolve rejected");
    Session s(project);check(s.document().entities().size()==16,"Neon Studio fixture");
    check(s.refresh(640,480,1),"first balanced render");
    std::cout<<"First label: "<<s.renderBackend()<<" time "<<s.frame().milliseconds<<"ms\n";
    check(gles(s),"actual EGL driver active (not silent CPU fallback)");
    check(s.frame().width==640&&s.frame().height==480&&s.frame().rgba.size()==640u*480u*4u,"full requested resolution");
    check(s.frame().shadowsRendered&&s.frame().postApplied&&s.frame().triangles>100,"actual mesh/shadow/post render stats");
    auto first=s.frame().rgba;const auto revision=s.frameRevision();
    check(s.refresh(640,480,1)&&s.frameRevision()==revision&&s.frame().rgba==first,"unchanged cache preserves revision and pixels");
    std::vector<double> warm;
    for(int i=0;i<5;++i){
        check(s.orbit(2,-1)&&s.refresh(640,480,1)&&gles(s),"actual warm orbit redraw");
        warm.push_back(s.frame().milliseconds);
    }
    check(s.frame().rgba!=first&&s.frameRevision()>revision&&!s.pick(.5,.5,revision),"camera change and stale-pick safety");
    const auto revBeforeUltra=s.frameRevision();
    check(s.refresh(640,480,3)&&gles(s)&&s.renderScale()==2&&s.frame().rgba.size()==first.size(),
          "Ultra actually draws 2x then resolves RGBA8");
    check(s.frameRevision()>revBeforeUltra&&s.frame().ultraScale==2&&!s.frame().ambientOcclusionApplied,
          "Ultra diagnostics honest (GLES AO not implemented)");
    // CPU fallback for unsupported fifth point light; returning to eligible
    // scene recovers GPU and backend label, not a permanently stale CPU label.
    check(s.create(3)&&s.create(3),"five-point-light scene setup");
    check(s.refresh(240,180,1)&&!gles(s)&&s.renderBackend().find("point-light")!=std::string::npos,"unsupported scene explicitly CPU fallback");
    check(s.undo()&&s.undo()&&s.refresh(640,480,3)&&gles(s),"return to GPU scene/backend label");
    const auto prev=s.frameRevision();const auto gpuImage=s.frame().rgba;
    check(s.refresh(640,480,3)&&s.frameRevision()==prev&&s.frame().rgba==gpuImage,"cache after recovered scene");
    check(s.refresh(240,180,0)&&gles(s)&&s.frame().width==240&&!s.frame().postApplied,"Draft preserves requested no-post profile");
    std::sort(warm.begin(),warm.end());
    std::cout<<"Warm Session orbit full render/readback/resolve ms:";
    for(auto x:warm)std::cout<<" "<<x;
    std::cout<<" median="<<warm[warm.size()/2]<<"\n";
    std::cout<<"PASS "<<checks<<" mobile GLES checks\n";
    // Only the fresh isolated test directory created above is removed.
    std::filesystem::remove_all(dir);
}
