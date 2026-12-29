#include "triforge/software_viewport.hpp"
#include "triforge/scene_presets.hpp"
#include <iostream>
using namespace triforge::editor;
int main(){
  auto doc=makeMaterialStudio();auto original=doc.entities();SoftwareViewport view;std::string err;
  auto high=qualityProfile(PreviewQuality::High);auto ultra=qualityProfile(PreviewQuality::Ultra);
  if(!view.refresh(doc,240,180,err,{},high.rendering)){std::cerr<<err;return 1;}auto baseline=view.frame().rgba;
  if(!view.refresh(doc,240,180,err,{},ultra.rendering)){std::cerr<<err;return 2;}
  auto d=view.diagnostics();if(d.ultraScale!=2||d.width!=240||d.height!=180||!d.shadowsRendered||!d.ambientOcclusionApplied||baseline==view.frame().rgba||doc.entities()!=original)return 3;
  if(!view.refresh(doc,240,180,err,{},ultra.rendering)||!view.diagnostics().cacheHit||view.diagnostics().revision!=d.revision)return 4;
  std::cout<<"PASS actual Ultra editor viewport with 2x SSAA, unchanged document and cache\n";
}
