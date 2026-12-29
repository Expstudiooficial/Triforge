#include "triforge/software_viewport.hpp"
#include "triforge/scene_presets.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        auto d=makeMaterialStudio();auto original=d.entities();SoftwareViewport view;std::string err;
        auto draft=qualityProfile(PreviewQuality::Draft);auto balanced=qualityProfile(PreviewQuality::Balanced);auto high=qualityProfile(PreviewQuality::High);
        CHECK(view.refresh(d,draft.width,draft.height,err,{},draft.rendering));auto first=view.diagnostics();
        CHECK(first.width==320&&first.height==240&&!first.shadowsRendered&&!first.cacheHit&&first.triangles>0);
        auto draftPixels=view.frame().rgba;
        CHECK(view.refresh(d,draft.width,draft.height,err,{},draft.rendering)&&view.diagnostics().cacheHit&&view.frame().revision==first.revision);
        CHECK(view.refresh(d,320,240,err,{},balanced.rendering));auto pbr=view.diagnostics();
        CHECK(pbr.shadowsRendered&&!pbr.cacheHit&&view.frame().rgba!=draftPixels&&pbr.revision>first.revision);
        auto baseline=view.frame().rgba;auto bright=balanced.rendering;bright.exposure=1.5f;
        CHECK(view.refresh(d,320,240,err,{},bright)&&view.frame().rgba!=baseline&&view.frame().revision>pbr.revision);
        CHECK(!view.pick(.5,.5,pbr.revision).valid);
        CHECK(view.refresh(d,320,240,err,{},balanced.rendering)&&view.frame().rgba==baseline);
        CHECK(view.refresh(d,high.width,high.height,err,{},high.rendering));auto h=view.diagnostics();
        CHECK(h.width==960&&h.height==720&&h.shadowsRendered&&h.renderMilliseconds>=0&&h.triangles>0);
        auto invalid=high.rendering;invalid.exposure=std::numeric_limits<float>::quiet_NaN();
        CHECK(!view.refresh(d,high.width,high.height,err,{},invalid)&&view.frame().revision==h.revision);
        CHECK(d.entities()==original);
        std::cout<<"PASS real draft "<<first.width<<"x"<<first.height<<" "<<first.renderMilliseconds<<"ms; PBR shadows; exposure/mutation cache, high "<<h.width<<"x"<<h.height<<" "<<h.renderMilliseconds<<"ms; invalid quality rejected; document unchanged\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
