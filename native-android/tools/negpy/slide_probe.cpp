// GPLv3. Positive-film scan contract, compatibility and render/export regression.
#include "spektra.h"
#include "model/output_models.h"
#include "model/color_output.h"
#include "runtime/stage_timer.h"
#include <vector>
#include <string>
#include <iostream>
#include <stdexcept>
#include <cmath>
static void check(bool ok,const char* label){if(!ok)throw std::runtime_error(label);std::cout<<"PASS "<<label<<'\n';}
static double difference(const std::vector<float>& a,const std::vector<float>& b){check(a.size()==b.size(),"equal dimensions");double d=0;for(size_t i=0;i<a.size();i++)d=std::max(d,std::abs(double(a[i])-b[i]));return d;}
int main(int argc,char** argv)try{
 if(argc!=2)return 2;spk_engine* e=nullptr;check(spk_engine_create(argv[1],&e)==SPK_OK,"engine ready");
 struct Owner{spk_engine* e;~Owner(){spk_engine_destroy(e);}} owner{e};
 constexpr int w=640,h=480;std::vector<float> pixels(w*h*3);
 for(int y=0;y<h;y++)for(int x=0;x<w;x++)for(int c=0;c<3;c++)pixels[(y*w+x)*3+c]=.002f+.7f*x/(w-1);
 spk_image input{pixels.data(),w,h,SPK_CS_PROPHOTO};spk_params p{};spk_default_params(&p);
 p.scan_film=1;p.auto_exposure=p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=0;
 p.scanner_lens_blur=p.scanner_unsharp[0]=p.scanner_unsharp[1]=0;p.preview_max_size=w;p.output_cctf_encoding=0;p.output_color_space=SPK_CS_SRGB;
 auto render=[&](std::string json,bool preview=false){p.experimental_json=json.c_str();spk_image out{};auto status=preview?spk_simulate_preview(e,&input,&p,&out):spk_simulate(e,&input,&p,&out);if(status!=SPK_OK)throw std::runtime_error(spk_last_error_message());std::vector<float> value(out.data,out.data+size_t(out.width)*out.height*3);spk_image_free(&out);for(float v:value)if(!std::isfinite(v))throw std::runtime_error("nonfinite slide sample");return value;};
 for(const char* film:{"kodak_ektachrome_100","fujifilm_provia_100f","fujifilm_velvia_100","negs_fujifilm_velvia_50"}){
  std::cout<<"STOCK "<<film<<'\n';p.film_profile=film;
  const auto original=render("{}");
  const auto digital=render(R"({"outputModel":{"mode":"digital"}})");
  check(digital==original,"Digital slide is the unchanged spectral positive");
  const size_t middle=(h/2*w+w/2)*3;
  check(digital[middle]>digital[(h/2*w+w/5)*3],"slide keeps positive tonal orientation");
  const auto brighter=render(R"({"outputModel":{"mode":"digital","exposure":0.5}})");
  check(brighter[middle]>digital[middle],"slide EV changes brightness in the correct direction");
  const auto cyan=render(R"({"outputModel":{"mode":"digital","cyan":0.3}})");
  check(cyan[middle]<digital[middle],"CMY is connected without negative inversion");
  check(difference(digital,render(R"({"outputModel":{"mode":"digital","contrast":1.3}})"))>.001,"slide contrast is connected");
  for(const char* mode:{"noritsu-ls600","nikon-scan","negpy-frontier","negpy-nikon-ls5000","negpy-pakon"}){
   const auto compatible=render(std::string("{\"outputModel\":{\"mode\":\"")+mode+"\"}}");
   check(compatible==digital,"negative-only profile resolves to Digital on slides");
  }
  p.output_cctf_encoding=1;
  const auto encoded=render(R"({"outputModel":{"mode":"digital","exposure":0.5}})");
  for(size_t i=0;i<brighter.size();i+=3)for(int c=0;c<3;c++){
   double v=0;for(int k=0;k<3;k++)v+=spk::kRGB_to_RGB_CCTF[SPK_CS_SRGB][c*3+k]*brighter[i+k];
   const double expected=std::clamp(spk::output_cctf_encode(SPK_CS_SRGB,v),0.,1.);
   if(std::abs(encoded[i+c]-expected)>=2e-6)throw std::runtime_error("duplicate output encoding");
  }
  p.output_cctf_encoding=0;
  for(const char* mode:{"auto-levels","lab-scan"}){
   const auto json=std::string("{\"outputModel\":{\"mode\":\"")+mode+"\"}}";
   const auto full=render(json);
   check(difference(full,render(json,true))==0,"equal-size slide preview/export agree");
   p.disable_buffer_memos=1;spk_set_band_render_limits(1,w*24);
   check(difference(full,render(json))<2e-5,"auto slide levels are pinned across export bands");
   spk_set_band_render_limits(16ll<<20,4ll<<20);p.disable_buffer_memos=0;
  }
  const auto metered=render(R"({"outputModel":{"mode":"lab-scan"}})");
  const auto adjusted=render(R"({"outputModel":{"mode":"lab-scan","exposure":0.3}})");
  check(difference(metered,adjusted)>.001,"slide scan correction affects the result");
  check(spk::stage_timing_snapshot().stages_ms[spk::STG_FILMING_EXPOSE]==0,"slide scanner edit reuses film simulation and canonical levels");
  double max_gpu_error=0;const auto gpu_before=spk_gpu_scan_frames();
  for(int space=0;space<6;space++){
   p.output_color_space=spk_color_space(space);
   for(int encodedFlag=0;encodedFlag<2;encodedFlag++){
    p.output_cctf_encoding=encodedFlag;
    const std::string settings=R"({"outputModel":{"mode":"lab-scan","exposure":0.25,"cyan":0.1,"contrast":1.2}})";
    const auto cpu=render(settings);p.gpu_export=1;
    max_gpu_error=std::max(max_gpu_error,difference(cpu,render(settings)));
    p.gpu_export=0;
   }
  }
  check(max_gpu_error<5e-4,"positive CPU/GPU agree in all output spaces");
  std::cout<<"POSITIVE GPU "<<film<<" max_error="<<max_gpu_error<<" scan_frames="<<(spk_gpu_scan_frames()-gpu_before)<<'\n';
  check(spk_gpu_scan_frames()>gpu_before,"positive hook retains actual Vulkan spectral scanning");
  p.output_cctf_encoding=0;p.output_color_space=SPK_CS_SRGB;
 }
 // An un-clipped direct hook proves EV can recover highlights BEFORE the final output limit.
 auto profile=spk::require_viewing_illuminant("D50");spk::outputs::Params params;params.mode="digital";params.exposure=-1;
 spk::outputs::PositiveScan receiver(params);double high[]={1.8,1.8,1.8};
 spk::outputs::PositiveScan::apply(high,1,1,SPK_CS_SRGB,profile,&receiver);
 check(std::abs(high[1]-.9)<1e-12,"no early highlight clipping in the slide operator stage");
 return 0;
}catch(const std::exception& ex){std::cerr<<ex.what()<<'\n';return 1;}
