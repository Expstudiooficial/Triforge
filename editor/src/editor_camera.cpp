#include "triforge/editor_camera.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace triforge::editor {
namespace {
constexpr double rad=std::numbers::pi/180.;
bool finite3(const std::array<double,3>& p){
    return std::all_of(p.begin(),p.end(),[](double x){return std::isfinite(x)&&std::abs(x)<1e6;});
}
}
bool OrbitCamera::valid() const{
    return finite3(target)&&std::isfinite(yawDegrees)&&std::abs(yawDegrees)<=360&&std::isfinite(pitchDegrees)&&
        std::abs(pitchDegrees)<=85&&std::isfinite(distance)&&distance>=.25&&distance<=500;
}
std::array<double,3> OrbitCamera::eye() const{
    double y=yawDegrees*rad,p=pitchDegrees*rad;
    return {target[0]+distance*std::cos(p)*std::sin(y),target[1]+distance*std::sin(p),target[2]+distance*std::cos(p)*std::cos(y)};
}
bool OrbitCamera::orbit(double dx,double dy){
    if(!valid()||!std::isfinite(dx)||!std::isfinite(dy))return false;
    yawDegrees=std::remainder(yawDegrees-std::clamp(dx,-2000.,2000.)*.35,360.);
    pitchDegrees=std::clamp(pitchDegrees+std::clamp(dy,-2000.,2000.)*.35,-85.,85.);
    return true;
}
bool OrbitCamera::pan(double dx,double dy,double h){
    if(!valid()||!std::isfinite(dx)||!std::isfinite(dy)||!std::isfinite(h)||h<1)return false;
    const auto y=yawDegrees*rad,p=pitchDegrees*rad;
    const std::array<double,3> right{std::cos(y),0,-std::sin(y)};
    const std::array<double,3> up{-std::sin(p)*std::sin(y),std::cos(p),-std::sin(p)*std::cos(y)};
    const double units=2*distance*std::tan(30*rad)/h;
    auto next=target;
    for(unsigned i=0;i<3;++i)next[i]+=units*(-dx*right[i]+dy*up[i]);
    if(!finite3(next))return false;
    target=next;return true;
}
bool OrbitCamera::zoom(double wheel){
    if(!valid()||!std::isfinite(wheel))return false;
    distance=std::clamp(distance*std::exp(-std::clamp(wheel,-50.,50.)*.18),.25,500.);return true;
}
bool OrbitCamera::focus(const std::array<double,3>& point){
    if(!valid()||!finite3(point))return false;
    target=point;distance=std::clamp(distance,2.,8.);return true;
}
}
