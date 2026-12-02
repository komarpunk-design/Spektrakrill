// Test-only C bridge to the production scanner and public engine API.
#include "model/negpy_scanner.h"
#include "spektra.h"
#include "profiles/profile.h"
#include <algorithm>
#include <cstring>
extern "C" {
void negpy_curve(const char* mode,const float* input,float* output,int count,double anchor,double contrast){
 const auto& m=spk::negpy::model(mode);
 for(int i=0;i<count;i++){auto v=spk::negpy::render_normalized(m,input+3*i,anchor,contrast);for(int c=0;c<3;c++)output[3*i+c]=v[c];}
}
void negpy_tetra(const char* mode,const double* input,double* output,int count){
 for(int i=0;i<count;i++){auto v=spk::negpy::tetra(spk::negpy::model(mode),{input[3*i],input[3*i+1],input[3*i+2]});for(int c=0;c<3;c++)output[3*i+c]=v[c];}
}
double negpy_meter(const float* input,int w,int h){return spk::negpy::meter_anchor(input,w,h);}
int negpy_spectral(const char* profile,const char* mode,const float* density,int count,float* normalized,float* output){
 try{
  auto film=spk::load_profile_file(profile);spk::negpy::normalize_density(film,nullptr,density,count,normalized);
  spk::negpy::Options options;options.automatic=false;options.encoded=false;options.color_space=SPK_CS_ADOBE_RGB;
  spk::negpy::scan(film,nullptr,mode,density,count,1,output,options);return 0;
 }catch(...){return 1;}
}
int scanner_render(const char* assets,const float* input,int w,int h,const char* recipe,const char* stock,const char* paper,int preview,int encode,int cs,float* output,int* shape){
 spk_engine* engine=nullptr;int status=spk_engine_create(assets,&engine);if(status)return status;
 spk_params p;spk_default_params(&p);p.film_profile=stock;p.print_profile=paper;p.experimental_json=recipe;
 p.scan_film=1;p.grain_active=0;p.halation_active=0;p.dir_couplers_active=0;p.glare_active=0;
 p.auto_exposure=0;p.camera_diffusion_active=0;p.enlarger_diffusion_active=0;
 p.disable_buffer_memos=1;
 p.output_color_space=spk_color_space(cs);p.output_cctf_encoding=encode;p.preview_max_size=preview?preview:1024;
 p.scanner_lens_blur=0;p.scanner_unsharp[0]=0;p.scanner_unsharp[1]=0;
 spk_image in{const_cast<float*>(input),w,h,SPK_CS_PROPHOTO},out{};
 status=preview?spk_simulate_preview(engine,&in,&p,&out):spk_simulate(engine,&in,&p,&out);
 if(!status){std::copy(out.data,out.data+size_t(out.width)*out.height*3,output);shape[0]=out.width;shape[1]=out.height;spk_image_free(&out);}
 spk_engine_destroy(engine);return status;
}
int scanner_film_density(const char* assets,const float* input,int w,int h,const char* stock,float* output){
 spk_engine* engine=nullptr;int status=spk_engine_create(assets,&engine);if(status)return status;
 spk_params p;spk_default_params(&p);p.film_profile=stock;p.scan_film=1;
 p.grain_active=p.halation_active=p.dir_couplers_active=p.glare_active=p.auto_exposure=0;
 p.camera_diffusion_active=p.enlarger_diffusion_active=0;p.disable_buffer_memos=1;
 spk_image in{const_cast<float*>(input),w,h,SPK_CS_PROPHOTO},out{};
 status=spk_simulate_tap(engine,&in,&p,"film_density_cmy",&out);
 if(!status){std::copy(out.data,out.data+size_t(w)*h*3,output);spk_image_free(&out);}
 spk_engine_destroy(engine);return status;
}
}
