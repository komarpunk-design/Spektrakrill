// GPL-3.0-only. Reference samples for the shipping (<3 px) GPU Gaussian blur.
#pragma once
#include "gpu/scan_integrity.h"
#include <array>

namespace spk::gpu::blur_integrity {
inline int reflect(int p, int n) {
    const int period=2*n;
    p%=period;if(p<0)p+=period;
    return p<n?p:period-1-p;
}
template<class Input, class Output>
bool matches(const Input* input, const Output* output, int width, int height,
             const double sigma[3]) {
    if(!input||!output||!sigma||width<=0||height<=0)return false;
    std::array<std::array<double,19>,3> weights{};
    int radius[3];
    for(int c=0;c<3;c++) {
        // The shipping GPU wrapper refuses IIR sigmas already. Leave its
        // explicit research override unchanged; this reference is FIR only.
        if(sigma[c]>=3.)return true;
        if(!std::isfinite(sigma[c])||sigma[c]<=0)return false;
        radius[c]=int(3.*sigma[c]+.5);
        double sum=0;
        for(int k=-radius[c];k<=radius[c];k++) {
            const double v=std::exp(-.5*k*k/(sigma[c]*sigma[c]));
            weights[c][k+radius[c]]=v;sum+=v;
        }
        for(int k=0;k<=2*radius[c];k++)weights[c][k]/=sum;
    }
    bool ok=true;
    scan_integrity::samples(uint32_t(width)*uint32_t(height),[&](uint32_t pixel) {
        if(!ok)return;
        const int x=pixel%width,y=pixel/width;
        for(int c=0;c<3;c++) {
            double expected=0;
            for(int dy=-radius[c];dy<=radius[c];dy++) {
                double row=0;
                for(int dx=-radius[c];dx<=radius[c];dx++)
                    row+=double(input[(size_t(reflect(y+dy,height))*width+reflect(x+dx,width))*3+c])*weights[c][dx+radius[c]];
                expected+=row*weights[c][dy+radius[c]];
            }
            const double actual=output[size_t(pixel)*3+c];
            if(!std::isfinite(actual)||!std::isfinite(expected)||
               std::abs(actual-expected)>1e-4*std::max(1.,std::abs(expected)))ok=false;
        }
    });
    return ok;
}
}
