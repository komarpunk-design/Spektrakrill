// GPL-3.0-only. Export slice corruption: real Vulkan plus injected readback damage.
#include "gpu/scan_integrity.h"
#include "gpu/blur_integrity.h"
#include "gpu/vulkan_compute.h"
#include "spektra.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace spk::gpu;
extern "C" void spk_test_damage_gpu_scan_slice(int);
static void check(bool value, const char* label) {
    if (!value) throw std::runtime_error(label);
    std::cout << "PASS " << label << '\n';
}
int main(int argc, char** argv) try {
    if(argc!=2) return 2;
    std::array<float,243> dye{}, cmf{};
    const float matrix[] = {1,0,0,0,1,0,0,0,1};
    // Independent coloured bands and density ramps: shifted/stale rows must
    // not accidentally match a constant neutral test lattice.
    for (int b=0;b<81;b++) {
        for(int c=0;c<3;c++) {
            dye[b*3+c] = b%3==c ? 1.f : .05f;
            cmf[b*3+c] = b%3==c ? 1.f/27.f : 0.f;
        }
    }
    constexpr uint32_t count=65535u*64u+7193u; // at least TWO real export slices
    std::vector<float> source(size_t(count)*3), out(source.size());
    for(uint32_t p=0;p<count;p++)for(int c=0;c<3;c++)
        source[size_t(p)*3+c]=.02f+float((p/503+c*31)%257)/130.f;
    for(bool encoded:{false,true}) {
        check(encoded ? scan_spectral(source.data(),out.data(),count,dye.data(),cmf.data(),matrix)
                      : scan_spectral_linear(source.data(),out.data(),count,dye.data(),cmf.data(),matrix),
              "real multi-slice Vulkan dispatch succeeds with integrity checks");
        check(scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "valid real GPU output passes the independent CPU slice reference");
        const auto pristine=out;
        std::fill(out.begin(),out.begin()+65536*3,0.f);
        check(!scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "black top band is rejected");
        out=pristine;
        std::fill(out.end()-65536*3,out.end(),0.f);
        check(!scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "black final band is rejected");
        out=pristine;
        std::copy(pristine.begin()+503*3,pristine.end(),out.begin());
        check(!scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "shifted image rows are rejected");
        out=pristine;out[size_t(32768)*3+1]+=.05f;
        check(!scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "wrong colour at an interior sample is rejected");
        out=pristine;scan_integrity::poison(out.data(),count);
        check(!scan_integrity::matches(source.data(),out.data(),count,dye.data(),cmf.data(),matrix,encoded),
              "unwritten/stale output canaries are rejected");
    }
    std::vector<uint32_t> indices;
    for(uint32_t n:{1u,2u,4095u,4096u,4097u,7193u}) {
        indices.clear();scan_integrity::samples(n,[&](uint32_t p){indices.push_back(p);});
        check(indices.front()==0&&indices.back()<n,"sample indices stay in a short last slice");
        check(std::find(indices.begin(),indices.end(),n-1)!=indices.end(),"last pixel is always checked");
    }
    // The preset's scan optics run AFTER the spectral integral. Check that
    // second possible source of shifted/black stripes before its in-place copy.
    constexpr int blurW=1351,blurH=1009;
    std::vector<float> sharp(size_t(blurW)*blurH*3);
    for(int y=0;y<blurH;y++)for(int x=0;x<blurW;x++)for(int c=0;c<3;c++)
        sharp[(size_t(y)*blurW+x)*3+c]=.1f+.6f*y/blurH+.1f*x/blurW+.01f*c;
    for(double sigmaValue:{.3,.7,2.9}) {
        const double sigma[]={sigmaValue,sigmaValue,sigmaValue};
        auto blurred=sharp;
        check(gaussian_blur_rgb_f32(blurred.data(),blurW,blurH,sigma),"actual GPU scanner blur passes its frame reference");
        check(blur_integrity::matches(sharp.data(),blurred.data(),blurW,blurH,sigma),"GPU blur agrees with independent FIR samples");
        std::fill(blurred.end()-blurW*120*3,blurred.end(),0.f);
        check(!blur_integrity::matches(sharp.data(),blurred.data(),blurW,blurH,sigma),"black strip after scanner optics is rejected");
    }
    spk_engine* engine=nullptr;
    check(spk_engine_create(argv[1],&engine)==SPK_OK,"production engine created");
    struct Owner {spk_engine* p;~Owner(){spk_engine_destroy(p);}} owner{engine};
    constexpr int width=3073,height=1469;
    source.resize(size_t(width)*height*3);
    for(int y=0;y<height;y++)for(int x=0;x<width;x++)for(int c=0;c<3;c++)
        source[(size_t(y)*width+x)*3+c]=.01f+.6f*float((x*13+y*3+c*53)%401)/401.f;
    spk_image input{source.data(),width,height,SPK_CS_PROPHOTO};
    spk_params p{};spk_default_params(&p);
    p.film_profile="fujifilm_provia_100f";p.print_profile="kodak_portra_endura";
    p.experimental_json=R"({"outputModel":{"mode":"digital"}})";
    p.scan_film=1;p.auto_exposure=p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=0;
    p.scanner_lens_blur=p.scanner_unsharp[0]=p.scanner_unsharp[1]=0;
    p.disable_buffer_memos=1;
    auto render=[&] {
        spk_image result{};
        check(spk_simulate(engine,&input,&p,&result)==SPK_OK,"export render succeeds");
        check(result.width==width&&result.height==height,"export keeps all source rows");
        std::vector<float> pixels(result.data,result.data+source.size());
        spk_image_free(&result);return pixels;
    };
    const auto cpu=render();p.gpu_export=1;
    (void)render(); // qualify the one-time on-device lattice before injecting a frame fault
    const auto before=spk_gpu_scan_frames();
    for(int slice:{0,1}) {
        spk_test_damage_gpu_scan_slice(slice);
        check(render()==cpu,"a damaged GPU stripe triggers a byte-exact WHOLE-frame CPU export");
        check(spk_gpu_scan_frames()==before,"a rejected slice is not published as a GPU frame");
    }
    (void)render();
    check(spk_gpu_scan_frames()>before,"GPU scanning recovers after the damaged frame");
    p.gpu_export=0;p.output_gamut_compress=4;
    p.scanner_lens_blur=.3f;p.scanner_unsharp[0]=p.scanner_unsharp[1]=.7f;
    const auto cpuOptics=render();p.gpu_export=1;
    spk_test_damage_gpu_scan_slice(1);
    check(render()==cpuOptics,"linear scan failure also keeps gamut, blur and sharpening on the CPU reference");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
