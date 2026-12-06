// GPL-3.0-only. Check resident dependencies, not just isolated GPU operators.
#include "gpu/vulkan_compute.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace spk::gpu;
static void check(bool value,const char* label) {
    if(!value)throw std::runtime_error(label);
    std::cout<<"PASS "<<label<<'\n';
}
int main() try {
    check(available(),"real Vulkan is available");
    for(auto shape:{std::pair<int,int>{128,96},{257,133},{63,97},{128,96}}) {
        const auto [w,h]=shape;
        std::vector<double> rgb(size_t(w)*h*3),blur(rgb.size()),expected(rgb.size()),output(rgb.size());
        for(size_t i=0;i<rgb.size();i++){rgb[i]=.4+(i%197)/400.;blur[i]=.2+(i%83)/500.;}
        for(int count:{1,2,3,4,7}) {
            FrameDiagnostics frame;FilmingStageDiagnostics stage;
            check(frame_open(rgb.data(),w,h,&frame),"open/resized resident frame");
            const double correction[]={.01,.02,.03};
            for(int n=0;n<count;n++)
                check(subtract_per_channel(nullptr,nullptr,w,h,correction,&stage)&&stage.resident,"resident dependency is executed");
            check(frame_close(output.data(),&frame),"read back latest resident output");
            double worst=0;
            for(size_t i=0;i<rgb.size();i++)worst=std::max(worst,std::abs(output[i]-(rgb[i]-count*correction[i%3])));
            check(worst<2e-6,"all consecutive corrections survive ping-pong swaps");
        }
        for(bool unsharp:{false,true}) {
            FrameDiagnostics frame;FilmingStageDiagnostics stage;
            check(frame_open(rgb.data(),w,h,&frame),"reopen frame without reallocation");
            const double correction[]={.01,.02,.03};
            check(subtract_per_channel(nullptr,nullptr,w,h,correction,&stage),"correction before mix");
            check(blend_mix(nullptr,blur.data(),nullptr,w,h,.7,unsharp,&stage)&&stage.resident,"resident mix/unsharp executes");
            check(subtract_per_channel(nullptr,nullptr,w,h,correction,&stage),"correction after mix");
            check(frame_close(output.data(),&frame),"close mixed frame");
            double worst=0;
            for(size_t i=0;i<rgb.size();i++){
                const double a=rgb[i]-correction[i%3];
                const double value=(unsharp?a+.7*(a-blur[i]):.3*a+.7*blur[i])-correction[i%3];
                worst=std::max(worst,std::abs(output[i]-value));
            }
            check(worst<2e-6,"mix/unsharp preserves preceding and following operations");
        }
        FrameDiagnostics frame;
        check(frame_open(rgb.data(),w,h,&frame),"frame for discard");
        frame_discard();check(!frame_active(w,h),"discard retires resident state");
    }
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
