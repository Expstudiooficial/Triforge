#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
namespace triforge::mobile {
namespace detail {
struct DisplayGammaLut {
    std::array<std::uint16_t,256> decode{};
    std::array<std::uint8_t,65536> encode{};
    DisplayGammaLut(){
        for(unsigned i=0;i<decode.size();++i)decode[i]=static_cast<std::uint16_t>(
            std::lround(65535.0*std::pow(i/255.0,2.2)));
        for(unsigned i=0;i<encode.size();++i)encode[i]=static_cast<std::uint8_t>(
            std::lround(255.0*std::pow(i/65535.0,1.0/2.2)));
    }
};
// GL readback is bottom-up RGBA8 display space. Flip to the Android UI's
// top-down order and, for Ultra, resolve all 2x/3x/4x spatial samples in
// approximate linear display light. One-time LUT avoids millions of pow()
// calls. Rendered viewport is opaque, like the existing CPU path.
inline bool resolveGlesReadback(std::span<const std::uint8_t> source,int w,int h,int scale,
                                std::vector<std::uint8_t>& output){
    if(w<1||h<1||w>4096||h>4096||scale<1||scale>4||w%scale||h%scale||
       static_cast<std::size_t>(w)*h*4!=source.size())return false;
    const int ow=w/scale,oh=h/scale;
    output.resize(static_cast<std::size_t>(ow)*oh*4);
    if(scale==1){
        for(int y=0;y<h;++y)std::copy_n(source.data()+static_cast<std::size_t>(h-1-y)*w*4,
            static_cast<std::size_t>(w)*4,output.data()+static_cast<std::size_t>(y)*w*4);
        for(std::size_t i=3;i<output.size();i+=4)output[i]=255;
        return true;
    }
    static const DisplayGammaLut lut;
    const unsigned samples=scale*scale;
    for(int y=0;y<oh;++y)for(int x=0;x<ow;++x){
        unsigned rgb[3]{};
        for(int sy=0;sy<scale;++sy)for(int sx=0;sx<scale;++sx){
            const auto idx=(static_cast<std::size_t>(h-1-y*scale-sy)*w+x*scale+sx)*4;
            for(int c=0;c<3;++c)rgb[c]+=lut.decode[source[idx+c]];
        }
        const auto dest=(static_cast<std::size_t>(y)*ow+x)*4;
        for(int c=0;c<3;++c)output[dest+c]=lut.encode[(rgb[c]+samples/2)/samples];
        output[dest+3]=255;
    }
    return true;
}
}
}
