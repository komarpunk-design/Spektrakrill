/* GPL-3.0-only. Film/receiver boundary invariants, not aesthetic targets. */
#include "model/output_models.h"
#include "spektra.h"
#include "model/experimental.h"
#include "gpu/vulkan_compute.h"
#include <filesystem>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace spk;
static const std::vector<std::string> modes={"digital","auto-levels","lab-scan","noritsu-ls600","nikon-scan","negpy-frontier","negpy-nikon-ls5000","negpy-pakon"};
static void require(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
static double difference(const std::vector<float>& a,const std::vector<float>& b){require(a.size()==b.size(),"shape");double d=0;for(size_t i=0;i<a.size();i++)d=std::max(d,std::abs(double(a[i])-b[i]));return d;}
static std::vector<float> densities(const Profile& f,double gamma=1){std::vector<float> d(33*3);for(int i=0;i<33;i++)for(int c=0;c<3;c++)d[i*3+c]=outputs::density_at(f,(i-16)*.025,c,gamma);return d;}
static std::vector<float> receive(const Profile& f,const Profile& nominal,const std::vector<float>& d,const outputs::Params& p,double gamma=1,spk_color_space cs=SPK_CS_LINEAR_SRGB,bool encoded=false,bool allowGpu=false){
 std::vector<float> out(d.size());require(outputs::scan(f,p,d.data(),int(d.size()/3),1,out.data(),gamma,cs,encoded,0,0,0,OutputGamutCompress::kOff,0,1,6,&nominal,allowGpu),"receiver "+p.mode);
 for(float v:out)require(std::isfinite(v)&&v>=0&&v<=1,"nonfinite/out-of-range "+f.stock+" "+p.mode);return out;
}
static std::vector<float> run(spk_engine* e,const spk_image& input,spk_params p,bool tap=false,bool preview=false){spk_image out{};auto s=tap?spk_simulate_tap(e,&input,&p,"film_density_cmy",&out):preview?spk_simulate_preview(e,&input,&p,&out):spk_simulate(e,&input,&p,&out);require(s==SPK_OK,std::string("engine: ")+spk_last_error_message());std::vector<float> v(out.data,out.data+size_t(out.width)*out.height*3);spk_image_free(&out);return v;}
int main(int argc,char**argv)try{
 if(argc!=2&&!(argc==3&&std::string(argv[2])=="--gpu"))return 2;const std::string assets=argv[1];
 if(argc==3){
  require(gpu::available(),"actual Vulkan required");double worst=0;int cases=0;
  const auto before=outputs::receiver_gpu_stats();
  for(const auto& id:{"kodak_portra_400","kodak_gold_200","negs_harman_phoenix_200"}){
   const auto nominal=load_profile_file(assets+"/profiles/"+id+".json");auto film=nominal;
   prepare_experimental_profile(film,R"({"filmBaseActive":true,"filmBaseScale":1.2})",true,1.6);
   const auto ramp=densities(nominal,1.6);std::vector<float> d(128*96*3);for(size_t i=0;i<d.size();i++)d[i]=ramp[i%ramp.size()];
   for(const auto& mode:modes){outputs::Params p;p.mode=mode;p.automatic=false;p.look=0;
    const auto expected=receive(film,nominal,d,p,1.6);
    const auto actual=receive(film,nominal,d,p,1.6,SPK_CS_LINEAR_SRGB,false,true);
    const double error=difference(expected,actual);worst=std::max(worst,error);require(error<2e-4,"CPU/GPU film transfer: "+std::string(id)+" "+mode);++cases;
   }
  }
  const auto after=outputs::receiver_gpu_stats();require(after.frames>before.frames,"no spectral receiver dispatched on Vulkan");
  std::cout<<"PASS CPU/GPU edited-stock receiver cases="<<cases<<" actual LED frames="<<after.frames-before.frames<<" worst_linear_error="<<worst<<'\n';return 0;
 }
int scanned=0,contracts=0,full=0,slides=0,transfers=0;
 // A receiver consumes ALREADY developed physical densities. It must not infer
 // and cancel the film gamma a second time, nor recalibrate away a base edit.
 for(const auto& id:{"kodak_portra_400","kodak_gold_200","negs_ilford_hp5_plus_6p5min"}){
  const auto nominal=load_profile_file(assets+"/profiles/"+id+".json");const auto d=densities(nominal);
  for(const auto& mode:modes){outputs::Params p;p.mode=mode;p.automatic=false;p.look=0;
   const auto baseline=receive(nominal,nominal,d,p);
   require(baseline==receive(nominal,nominal,d,p,1.6),"receiver cancels film gamma: "+std::string(id)+" "+mode);
   auto edited=nominal;for(auto& b:edited.base_density)b+=.15f;
   require(difference(baseline,receive(edited,nominal,d,p))>.01,"receiver cancels film base: "+std::string(id)+" "+mode);
   auto curveEdit=nominal;for(size_t i=0;i<curveEdit.density_curves.size();i++)curveEdit.density_curves[i]*=1.15f;
   require(baseline==receive(curveEdit,nominal,d,p),"reference depends on edited film curves: "+std::string(id)+" "+mode);
   for(int cs=0;cs<6;cs++){
    const auto linear=receive(nominal,nominal,d,p,1,spk_color_space(cs),false);
    const auto encoded=receive(nominal,nominal,d,p,1,spk_color_space(cs),true);
    for(size_t i=0;i<linear.size();i++){
     const double expected=cs==SPK_CS_LINEAR_SRGB?linear[i]:std::clamp(output_cctf_encode(spk_color_space(cs),linear[i]),0.,1.);
     require(std::abs(encoded[i]-expected)<2e-6,"output transfer not applied once: "+std::string(id)+" "+mode);}
    ++transfers;
   }
   ++contracts;
  }
 }
 // Exercise the normalized OEM input adapter too; the OEM job/tables themselves
 // are unmodified. At an unchanged density, UI gamma must not alter its result.
 {
  const auto f=load_profile_file(assets+"/profiles/kodak_portra_400.json");auto d=densities(f);
  auto p=outputs::read_params(R"({"noritsuJobId":"ls600-g0t1-neutral-v1","outputModel":{"mode":"noritsu-ls600","autoSetup":false,"noritsuJobEnabled":true,"noritsuJobNormalize":true}})");
  const auto v=receive(f,f,d,p);require(v==receive(f,f,d,p,1.6),"OEM normalized input cancels film gamma");
  auto edited=f;for(auto& b:edited.base_density)b+=.15f;require(difference(v,receive(edited,f,d,p))>.01,"OEM normalized input cancels base");++contracts;
 }
 // Every bundled negative stock reaches each receiver with its own spectra and
 // curves. No function is allowed to mutate an asset or substitute a stock.
 for(const auto& path:std::filesystem::directory_iterator(assets+"/profiles")){
  if(path.path().extension()!=".json")continue;std::ifstream in(path.path());std::stringstream text;text<<in.rdbuf();const auto j=json::parse(text.str());
  if(j->at("info").at("stage").as_string()!="filming"||j->at("info").at("type").as_string()!="negative")continue;
  const auto f=load_profile_file(path.path().string());const auto base=f.base_density,curves=f.density_curves;const auto d=densities(f);
  for(const auto& mode:modes){outputs::Params p;p.mode=mode;p.automatic=false;const auto out=receive(f,f,d,p);double lo=1,hi=0;for(size_t i=0;i<out.size();i+=3){const double y=.2126*out[i]+.7152*out[i+1]+.0722*out[i+2];lo=std::min(lo,y);hi=std::max(hi,y);}require(hi-lo>.001,"collapsed stock: "+f.stock+" "+mode);++scanned;}
  require(std::memcmp(base.data(),f.base_density.data(),base.size()*sizeof(float))==0&&std::memcmp(curves.data(),f.density_curves.data(),curves.size()*sizeof(float))==0,"receiver mutated stock: "+f.stock);
 }
 spk_engine* e=nullptr;require(spk_engine_create(assets.c_str(),&e)==SPK_OK,"create engine");struct Owner{spk_engine* e;~Owner(){spk_engine_destroy(e);}} owner{e};
 const int w=33,h=16;std::vector<float> pixels(w*h*3);for(int y=0;y<h;y++)for(int x=0;x<w;x++)for(int c=0;c<3;c++)pixels[(y*w+x)*3+c]=float(.18*std::exp2((x-16)/8.)*(y<8?1:(c==0?.8:c==1?1.1:.6)));spk_image input{pixels.data(),w,h,SPK_CS_PROPHOTO};
 spk_params p;spk_default_params(&p);p.scan_film=1;p.auto_exposure=0;p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=0;p.scanner_unsharp[0]=p.scanner_unsharp[1]=0;p.preview_max_size=64;p.output_color_space=SPK_CS_LINEAR_SRGB;p.output_cctf_encoding=0;p.output_gamut_compress=int(OutputGamutCompress::kOff);
 for(const auto& id:{"kodak_portra_400","kodak_gold_200","exp_kodak_portra_400","negs_harman_phoenix_200","negs_ilford_hp5_plus_6p5min","fujifilm_velvia_100"}){
  p.film_profile=id;const auto nominal=load_profile_file(assets+"/profiles/"+id+".json");
  for(bool edit:{false,true}){
   p.density_curve_gamma=edit?1.6f:1.f;std::vector<float> common;
   for(const auto& mode:modes){
    const std::string json=std::string(R"({"spectralMethod":"arctic2026beta04","filmBaseActive":)")+(edit?"true":"false")+R"(,"filmBaseScale":1.2,"outputModel":{"mode":")"+mode+R"(","autoSetup":false,"look":0}})";p.experimental_json=json.c_str();
    const auto density=run(e,input,p,true);if(common.empty())common=density;require(density==common,"scanner changed developed densities: "+std::string(id)+" "+mode);
    const auto actual=run(e,input,p);require(difference(actual,run(e,input,p,false,true))==0,"preview/export "+std::string(id)+" "+mode);
    if(!nominal.is_positive()){
     auto edited=nominal;prepare_experimental_profile(edited,json.c_str(),true,p.density_curve_gamma);
     const auto expected=receive(edited,nominal,density,outputs::read_params(json.c_str()),p.density_curve_gamma);
     require(difference(actual,expected)<2e-6,"engine did not pass nominal stock: "+std::string(id)+" "+mode);
    }
    ++full;
   }
  }
 }
 // All 19 slides stay positive, including when a negative-only OEM/NegPy model
 // is retained in the recipe. No inversion, negative LUT or second gamma.
 for(const auto& path:std::filesystem::directory_iterator(assets+"/profiles")){
  if(path.path().extension()!=".json")continue;const auto f=load_profile_file(path.path().string());if(!f.is_positive())continue;const auto id=path.path().stem().string();p.film_profile=id.c_str();p.density_curve_gamma=1;
  p.experimental_json=R"({"spectralMethod":"arctic2026beta04","outputModel":{"mode":"digital","autoSetup":false}})";const auto reference=run(e,input,p);
  for(const auto& mode:{"noritsu-ls600","nikon-scan","negpy-frontier","negpy-nikon-ls5000","negpy-pakon"}){const auto text=std::string(R"({"spectralMethod":"arctic2026beta04","outputModel":{"mode":")")+mode+R"(","autoSetup":false}})";p.experimental_json=text.c_str();require(reference==run(e,input,p),"slide inverted/negative profile applied: "+f.stock);++slides;}
 }
 std::cout<<"PASS receiver contracts="<<contracts<<" negative-stock receiver cases="<<scanned<<" full-pipeline cases="<<full<<" slide compatibility cases="<<slides<<" output-transfer cases="<<transfers<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
