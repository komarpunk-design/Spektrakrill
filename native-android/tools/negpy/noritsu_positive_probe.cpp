/* GPLv3. POSI float-domain and unchanged-film regression, no hardware claim. */
#include "spektra.h"
#include "model/output_models.h"
#include "runtime/stage_timer.h"
#include <iostream>
#include <stdexcept>
#include <vector>
#include <cmath>
using namespace spk;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);std::cout<<"PASS "<<why<<'\n';}
static double delta(const std::vector<float>& a,const std::vector<float>& b){check(a.size()==b.size(),"equal dimensions");double e=0;for(size_t i=0;i<a.size();i++){if(!std::isfinite(a[i])||!std::isfinite(b[i]))throw std::runtime_error("nonfinite scan");e=std::max(e,std::abs(double(a[i])-b[i]));}return e;}
int main(int argc,char** argv)try{
 if(argc!=2)return 2;
 noritsu::Controls c;auto identity=noritsu::positive_operator(c);
 for(auto rgb:{noritsu::RGB{-.1,.18,2.4},noritsu::RGB{.00001,.00001,.00001}})check(identity->apply(rgb)==rgb,"neutral POSI is exact, with toe/negative/HDR values intact");
 c.uo=3;check(noritsu::positive_operator(c)==identity,"negative U/O does not alter POSI or its cache");
 for(double y=.001;y<1;y+=.0002)if(std::abs(noritsu::PositiveOperator::decode(noritsu::PositiveOperator::encode(y))-y)>=1e-12)throw std::runtime_error("POSI encode/decode mismatch");check(true,"POSI encoding is reversible in its calibrated domain");
 c.gamma=1.21;c.low=113;c.mid=107;c.high=94;auto tone=noritsu::positive_operator(c);const noritsu::RGB colour{.15,.3,.1};auto adjusted=tone->apply(colour);
 check(std::abs(adjusted[0]-colour[0])>1e-4,"positive tone controls are connected");check(std::abs(adjusted[0]/adjusted[1]-.5)<1e-12&&std::abs(adjusted[2]/adjusted[1]-1./3)<1e-12,"gradation preserves chromaticity");check(noritsu::positive_operator(c)==tone,"prepared gradation is cached");
 c={};c.gains={1.1,1,1};check(noritsu::positive_operator(c)->apply({2,1.8,1.6})[0]>2.19,"RGB gain does not prematurely clip highlights");
 spk_engine* engine=nullptr;check(spk_engine_create(argv[1],&engine)==SPK_OK,"engine ready");struct Owner{spk_engine* e;~Owner(){spk_engine_destroy(e);}} owner{engine};
 constexpr int w=256,h=192;std::vector<float> source(w*h*3);for(int y=0;y<h;y++)for(int x=0;x<w;x++){auto i=(y*w+x)*3;source[i]=.01f+.3f*x/(w-1);source[i+1]=.015f+.28f*y/(h-1);source[i+2]=.02f+.25f*(x+y)/(w+h-2);}
 spk_image input{source.data(),w,h,SPK_CS_PROPHOTO};spk_params p{};spk_default_params(&p);p.scan_film=1;p.auto_exposure=p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=0;p.scanner_lens_blur=p.scanner_unsharp[0]=p.scanner_unsharp[1]=0;p.output_cctf_encoding=0;p.output_color_space=SPK_CS_SRGB;p.preview_max_size=w;
 auto render=[&](const std::string& json,bool preview=false){p.experimental_json=json.c_str();spk_image out{};auto status=preview?spk_simulate_preview(engine,&input,&p,&out):spk_simulate(engine,&input,&p,&out);if(status!=SPK_OK)throw std::runtime_error(spk_last_error_message());std::vector<float> v(out.data,out.data+size_t(out.width)*out.height*3);spk_image_free(&out);return v;};
 for(const char* film:{"kodak_ektachrome_100","fujifilm_provia_100f","fujifilm_velvia_100","negs_fujifilm_velvia_50"}){
  p.film_profile=film;const auto physical=render("{}");
  check(physical==render(R"({"outputModel":{"mode":"noritsu-ls600"}})"),"neutral Noritsu POSI preserves the physical film scan exactly");
  check(physical==render(R"({"noritsuJobId":"ls600-g0t1-neutral-v1","outputModel":{"mode":"noritsu-ls600","noritsuJobEnabled":true,"noritsuJobNormalize":true,"noritsuLocalContrast":true,"noritsuFilmSharp":true,"noritsuHueSat":true,"noritsuUo":3}})"),"NEGA profile and U/O cannot leak into a slide");
  for(const char* control:{"noritsuGamma","noritsuLow","noritsuMid","noritsuHigh","noritsuSaturation","noritsuRed","noritsuGreen","noritsuBlue"}){
   const bool zone=std::string(control)=="noritsuLow"||std::string(control)=="noritsuMid"||std::string(control)=="noritsuHigh";
   const auto settings=std::string("{\"outputModel\":{\"mode\":\"noritsu-ls600\",\"")+control+"\":"+(zone?"120":"1.2")+"}}";
   check(delta(physical,render(settings))>1e-6,"each available POSI control changes the image");
  }
  const std::string settings=R"({"outputModel":{"mode":"noritsu-ls600","noritsuGamma":1.15,"noritsuLow":107,"noritsuSlideAuto":true,"noritsuSaturation":0.9,"exposure":-0.15}})";
  const auto full=render(settings);check(full==render(settings,true),"equal-size POSI preview/export agree");
  p.disable_buffer_memos=1;spk_set_band_render_limits(1,w*24);check(delta(full,render(settings))<2e-5,"POSI auto levels and tone are stable across export bands");spk_set_band_render_limits(16ll<<20,4ll<<20);p.disable_buffer_memos=0;
  double worst=0;const auto before=spk_gpu_scan_frames();for(int cs=0;cs<6;cs++)for(int encoded=0;encoded<2;encoded++){std::cout<<"CASE "<<film<<" cs="<<cs<<" encoded="<<encoded<<std::endl;p.output_color_space=spk_color_space(cs);p.output_cctf_encoding=encoded;auto cpu=render(settings);p.gpu_export=1;worst=std::max(worst,delta(cpu,render(settings)));p.gpu_export=0;}
  check(worst<5e-4,"POSI CPU/GPU agree in all output spaces/encodings");check(spk_gpu_scan_frames()>before,"POSI actually dispatches the Vulkan spectral scanner");check(spk::stage_timing_snapshot().operators[spk::STG_SCAN].gpu_passes>0,"operator diagnostics report the actual GPU scan");std::cout<<"POSI GPU "<<film<<" max_error="<<worst<<" frames="<<(spk_gpu_scan_frames()-before)<<'\n';p.output_color_space=SPK_CS_SRGB;p.output_cctf_encoding=0;
  const auto beforeGamma=render(settings);p.density_curve_gamma=1.3;check(delta(beforeGamma,render(settings))>.001,"POSI does not cancel developed film gamma");p.density_curve_gamma=1;
  render(settings);render(R"({"outputModel":{"mode":"noritsu-ls600","noritsuGamma":1.1}})");check(spk::stage_timing_snapshot().stages_ms[spk::STG_FILMING_EXPOSE]==0,"editing POSI controls reuses film simulation");
 }
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
