// GPL-3.0-only. Negative scanner context/caching/preview/export integration.
#include "spektra.h"
#include "profiles/json_min.h"
#include "runtime/stage_timer.h"
#include "runtime/memory_budget.h"
#include <vector>
#include <string>
#include <cmath>
#include <iostream>
#include <stdexcept>
static void check(bool ok,const char* label){if(!ok)throw std::runtime_error(label);std::cout<<"PASS "<<label<<'\n';}
int main(int argc,char** argv)try {
    if(argc!=2)return 2;
    spk_engine* engine=nullptr;check(spk_engine_create(argv[1],&engine)==SPK_OK,"engine created");
    struct Owner{spk_engine* p;~Owner(){spk_engine_destroy(p);}} owner{engine};
    constexpr int w=128,h=96;std::vector<float> pixels(w*h*3);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<3;++c)
        pixels[(y*w+x)*3+c]=.003f+.7f*float((x*13+y*3+c*17)%137)/137.f;
    spk_image input{pixels.data(),w,h,SPK_CS_PROPHOTO};
    spk_params p{};spk_default_params(&p);p.film_profile="kodak_portra_400";p.print_profile="kodak_portra_endura";
    p.scan_film=1;p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=p.auto_exposure=0;
    p.scanner_lens_blur=p.scanner_unsharp[0]=p.scanner_unsharp[1]=0;p.output_cctf_encoding=0;p.preview_max_size=w;
    const std::string base=R"({"outputModel":{"mode":"negpy-frontier"}})";
    auto meter=[&](spk_engine* e,const std::string& settings){p.experimental_json=settings.c_str();double value[2];check(spk_meter_scanner_context(e,&input,&p,value)==SPK_OK,"frame meter succeeds");return value[1];};
    spk_engine* fresh=nullptr;check(spk_engine_create(argv[1],&fresh)==SPK_OK,"independent engine created");
    const double expected=meter(fresh,base);
    check(meter(engine,R"({"outputModel":{"mode":"negpy-frontier","autoSetup":false}})")==.46,"disabled meter stays fixed");
    check(meter(engine,R"({"outputModel":{"mode":"negpy-frontier","frameShift":0.12}})")==.12,"explicit frame context is honored");
    check(meter(engine,base)==expected,"disabled/explicit contexts never poison automatic cache");
    spk_engine_destroy(fresh);
    auto render=[&](const std::string& settings,bool preview=false) {
        p.experimental_json=settings.c_str();spk_image output{};
        auto status=preview?spk_simulate_preview(engine,&input,&p,&output):spk_simulate(engine,&input,&p,&output);
        if(status!=SPK_OK)throw std::runtime_error(spk_last_error_message());
        std::vector<float> result(output.data,output.data+size_t(output.width)*output.height*3);
        spk_image_free(&output);char timings[16384];check(spk_stage_timings_json(timings,sizeof(timings))>0,"timings emitted");
        (void)spk::json::parse(timings);return result;
    };
    const auto reference=render(base);check(render(base,true)==reference,"equal-resolution preview/export are identical");
    for(const std::string& settings:{R"({"outputModel":{"mode":"negpy-frontier","exposure":0.4}})",R"({"outputModel":{"mode":"negpy-frontier","contrast":1.37}})",R"({"outputModel":{"mode":"negpy-pakon","cyan":0.15}})"}) {
        check(render(settings)!=reference,"scanner correction changes the image");
        const auto& stats=spk::stage_timing_snapshot();
        check(stats.operators[spk::STG_FILMING_EXPOSE].cache_hits>0&&stats.stages_ms[spk::STG_FILMING_EXPOSE]==0,"scanner edit skips filming");
        check(stats.operators[spk::STG_NEGPY_FRAME].cache_hits>0&&stats.operators[spk::STG_NEGPY_FRAME].cache_misses==0,"scanner edit reuses full-frame exposure");
        check(stats.operators[spk::STG_NEGPY_SPECTRAL].cache_hits>0,"scanner edit reuses normalized transmission");
    }
    const auto cache_domain = static_cast<size_t>(spk::memory::MemoryDomain::Cache);
    const auto before_trim = spk::memory::process_memory_budget().snapshot().domains[cache_domain].current_bytes;
    check(before_trim > 0, "processing buffers actually hold memory");
    check(spk_engine_release_processing_caches(engine)==SPK_OK, "CPU processing caches can be released");
    const auto after_trim = spk::memory::process_memory_budget().snapshot().domains[cache_domain].current_bytes;
    check(after_trim < before_trim, "reclaim returns cached bytes to RAW admission budget");
    std::cout << "CPU cache reclaim: " << before_trim << " -> " << after_trim << " bytes\n";
    check(render(base)==reference, "cache reclaim preserves exact pixels");
    check(spk::stage_timing_snapshot().operators[spk::STG_NEGPY_FRAME].cache_misses>0, "reclaim rebuilds canonical scanner context");
    check(render(base)==reference, "warm renders remain exact after reclaim");
    check(spk::stage_timing_snapshot().stages_ms[spk::STG_FILMING_EXPOSE]==0, "reclaim does not disable subsequent caching");
    check(spk_engine_release_processing_caches(nullptr)==SPK_ERR_BAD_ARGS, "null reclaim handle fails safely");
    pixels[0]+=.3f;const auto changed=render(base);
    check(changed!=reference,"in-place source mutation invalidates caches");
    check(spk::stage_timing_snapshot().operators[spk::STG_NEGPY_FRAME].cache_misses>0,"source mutation invalidates the frame meter");
    p.density_curve_gamma=1.2f;check(render(base)!=changed,"film development changes are preserved");
    check(spk::stage_timing_snapshot().stages_ms[spk::STG_FILMING_EXPOSE]>0,"film development invalidates filming cache");
    p.density_curve_gamma=1;
    check(render(base)==changed,"restoring film development restores the exact image");
    p.preview_max_size=64;
    auto small=render(base,true);check(small.size()==64*48*3,"interactive preview really uses smaller resolution");
    check(render(base).size()==w*h*3,"export retains full source resolution");
    check(spk::stage_timing_snapshot().stages_ms[spk::STG_FILMING_EXPOSE]==0,"draft and settled tiers retain separate film caches");
    // Grain knobs are not in the pregrain memo signature; the frame meter must
    // additionally fingerprint them, independently of scanner parameters.
    p.grain_active=1;p.grain_particle_area_um2=3.1f;(void)meter(engine,base);
    p.grain_particle_area_um2=7.3f;
    check(spk_engine_create(argv[1],&fresh)==SPK_OK,"fresh grain reference engine created");
    check(meter(engine,base)==meter(fresh,base),"grain settings invalidate the canonical meter");spk_engine_destroy(fresh);
    check(spk_engine_forget_profile(engine,p.film_profile)==SPK_OK,"profile invalidation succeeds");
    (void)render(base);
    check(spk::stage_timing_snapshot().operators[spk::STG_NEGPY_FRAME].cache_misses>0,"profile invalidation clears NegPy contexts too");
    p.grain_active=0;
    for (const char* mode : {"noritsu-ls600", "lab-scan"}) {
        const std::string settings=std::string("{\"outputModel\":{\"mode\":\"")+mode+"\"}}";
        const auto before=render(settings);
        check(spk_engine_release_processing_caches(engine)==SPK_OK, "legacy receiver cache release succeeds");
        check(render(settings)==before, "Noritsu/Lab Scan pixels stay identical after CPU reclaim");
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
