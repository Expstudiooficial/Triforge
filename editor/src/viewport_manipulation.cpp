#include "triforge/viewport_selection.hpp"
#include <cmath>
#include <algorithm>

namespace triforge::editor {
std::optional<double> translationAxisDelta(const TranslationGizmo& g,unsigned axis,double du,double dv,double width,double height){
    if(axis>=g.axes.size()||!g.axes[axis].visible||!std::isfinite(du)||!std::isfinite(dv)||
       !std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0)return {};
    const auto& a=g.axes[axis];
    // Dot product in display-pixel space, not normalized space (aspect ratio matters).
    const double ax=(a.unitEnd.u-g.pivot.u)*width,ay=(a.unitEnd.v-g.pivot.v)*height;
    const double length2=ax*ax+ay*ay;
    if(!std::isfinite(length2)||length2<9)return {};
    const double s=(du*width*ax+dv*height*ay)/length2;
    // Perspective projection: s = t*unitW / (pivotW+t*(unitW-pivotW)).
    const double bw=a.unitW-g.pivotW,denominator=a.unitW-s*bw;
    if(!std::isfinite(denominator)||std::abs(denominator)<1e-8)return {};
    const double t=s*g.pivotW/denominator, cameraW=g.pivotW+t*bw;
    if(!std::isfinite(t)||std::abs(t)>1000||!std::isfinite(cameraW)||cameraW<=g.nearPlane)return {};
    return t;
}
std::optional<Transform> gizmoTransform(const TranslationGizmo& g,unsigned axis,TransformTool tool,
                                       const Transform& original,double du,double dv,double width,double height,bool snap){
    if(axis>=g.axes.size()||!g.axes[axis].visible||!std::isfinite(du)||!std::isfinite(dv)||
       !std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0)return {};
    auto next=original;
    if(tool==TransformTool::Move){
        auto delta=translationAxisDelta(g,axis,du,dv,width,height);if(!delta)return {};
        double amount=snap?std::round(*delta/.25)*.25:*delta;
        next.position[axis]+=amount;
        if(!std::isfinite(next.position[axis]))return {};
        const auto w=g.pivotW+amount*(g.axes[axis].unitW-g.pivotW);
        if(!std::isfinite(w)||w<=g.nearPlane)return {};
    }else{
        const auto& a=g.axes[axis];
        double x=(a.unitEnd.u-g.pivot.u)*width,y=(a.unitEnd.v-g.pivot.v)*height;
        auto length=std::hypot(x,y);
        if(!std::isfinite(length)||length<3)return {};
        double pixels=(du*width*x+dv*height*y)/length;
        if(!std::isfinite(pixels))return {};
        if(tool==TransformTool::Rotate){
            double angle=std::clamp(pixels,-1440.,1440.)*.75;
            if(snap)angle=std::round(angle/15)*15;
            next.rotationDegrees[axis]+=angle;
            if(!std::isfinite(next.rotationDegrees[axis]))return {};
        }else if(tool==TransformTool::Scale){
            double factor=std::exp2(std::clamp(pixels/100.,-6.,6.));
            if(snap)factor=std::max(.1,std::round(factor*10)/10);
            next.scale[axis]*=factor;
            if(!std::isfinite(next.scale[axis])||next.scale[axis]==0)return {};
        }else return {};
    }
    return next;
}

}
