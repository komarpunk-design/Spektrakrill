/* GPL-3.0-only. Numerical optics and Android adapter orientation contracts. */
#include "optics_core.h"
#include <filesystem>
#include <fstream>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <chrono>
using namespace sfoptics;
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
std::vector<float> rotate(const std::vector<float>& src,int w,int h,int o){const int width=o>=5?h:w;std::vector<float> out(src.size());for(int y=0;y<h;y++)for(int x=0;x<w;x++){auto p=orient(x,y,w,h,o);for(int c=0;c<3;c++)out[(size_t(p.second)*width+size_t(p.first))*3+c]=src[(y*w+x)*3+c];}return out;}
double error(const std::vector<float>& a,const std::vector<float>& b){check(a.size()==b.size(),"shape");double worst=0;for(size_t i=0;i<a.size();i++){check(std::isfinite(a[i])&&std::isfinite(b[i]),"nonfinite pixel");worst=std::max(worst,std::abs(double(a[i])-b[i]));}return worst;}
int main(int argc,char**argv)try{
 if(argc!=3&&argc!=4)return 2;const std::filesystem::path temp=argv[2];std::filesystem::create_directories(temp);
 std::ofstream(temp/"fixture.xml")<<R"(<lensdatabase version="1"><mount><name>fixture</name></mount><camera><maker>Fixture</maker><model>Body</model><mount>fixture</mount><cropfactor>1</cropfactor></camera><lens><maker>Fixture</maker><model>Lens 12mm</model><mount>fixture</mount><cropfactor>1</cropfactor><aspect-ratio>1</aspect-ratio><type>rectilinear</type><calibration><distortion model="poly3" focal="12" k1="0.1"/><vignetting model="pa" focal="12" aperture="4" distance="1000" k1="-0.2" k2="0.02" k3="0"/></calibration></lens></lensdatabase>)";
 auto db=std::make_shared<Database>(temp.string());const auto cam=db->data.GetCameras()[0];const auto lens=db->data.GetLenses()[0];const auto cid=camera_key(*cam),lid=lens_key(*lens);
 if(argc==4){
  const int w=4200,h=6200;Plan full(db,cid,lid,12,4,1000,w,h,6,true,true,true);
  std::vector<float> source(size_t(w)*h*3),out(source.size());
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){const size_t i=(size_t(y)*w+x)*3;source[i]=.1f+.6f*x/(w-1);source[i+1]=.2f+.5f*y/(h-1);source[i+2]=1.5f;}
  const auto start=std::chrono::steady_clock::now();
  for(int y=0;y<full.canonicalHeight;y+=32)full.color_rows(source.data(),y,std::min(32,full.canonicalHeight-y));
  const auto afterColor=std::chrono::steady_clock::now();
  for(int y=0;y<full.canonicalHeight;y+=32)full.geometry_rows(source.data(),out.data(),y,std::min(32,full.canonicalHeight-y));
  const auto end=std::chrono::steady_clock::now();float peak=0;
  for(size_t i=0;i<out.size();i++){check(std::isfinite(out[i])&&out[i]>0,"full-resolution output is corrupt or has empty corners");peak=std::max(peak,out[i]);}
  check(peak>1.5f,"full-resolution HDR was clipped");
  std::cout<<"PASS full resolution="<<w<<"x"<<h<<" orientation=6 vignette_ms="<<std::chrono::duration<double,std::milli>(afterColor-start).count()<<" distortion_ms="<<std::chrono::duration<double,std::milli>(end-afterColor).count()<<" float_peak="<<peak<<'\n';return 0;
 }
 const int w=301,h=301;Plan direct(db,cid,lid,12,4,1000,w,h,1,true,true,false);check(direct.enabled==3,"both original calibrations enabled");
 float center[2],point[2];check(direct.modifier->ApplyGeometryDistortion(150,150,1,1,center),"center mapping");check(direct.modifier->ApplyGeometryDistortion(225,150,1,1,point),"off-axis mapping");check(std::abs(center[0]-150)<1e-3&&std::abs(center[1]-150)<1e-3,"optical center remains fixed");check(std::abs(point[0]-219.375)<1e-3&&std::abs(point[1]-150)<1e-3,"known original POLY3 result");
 std::vector<float> gradient(w*h*3);for(int y=0;y<h;y++)for(int x=0;x<w;x++){gradient[(y*w+x)*3]=x/300.f;gradient[(y*w+x)*3+1]=y/300.f;gradient[(y*w+x)*3+2]=2.f;}
 std::vector<float> geometric(gradient.size());direct.geometry_rows(gradient.data(),geometric.data(),0,h);check(std::abs(geometric[(150*w+225)*3]-219.375/300.)<1e-5,"RGB sampler uses Lensfun coordinates");check(geometric[(150*w+225)*3+2]>1.99,"float32 HDR is not clipped");
 std::vector<float> grey(w*h*3);for(int i=0;i<w*h;i++){grey[i*3]=.25f;grey[i*3+1]=.5f;grey[i*3+2]=2.f;}auto vignette=grey;direct.color_rows(vignette.data(),0,h);check(std::abs(vignette[(150*w+150)*3]-.25)<1e-6,"vignetting center gain one");check(vignette[0]>.25,"dark corners are compensated");for(int i=0;i<w*h;i++){check(std::abs(vignette[i*3+1]-vignette[i*3]*2)<1e-6,"vignetting preserves RGB chromaticity");check(std::abs(vignette[i*3+2]-vignette[i*3]*8)<1e-6,"HDR colour ratios preserved");}
 std::vector<float> corrected(gradient.size());auto common=gradient;direct.color_rows(common.data(),0,h);direct.geometry_rows(common.data(),corrected.data(),0,h);
 double worst=0;
 for(int o=1;o<=8;o++){
  auto oriented=rotate(gradient,w,h,o);Plan plan(db,cid,lid,12,4,1000,w,h,o,true,true,false);plan.color_rows(oriented.data(),0,h);std::vector<float> out(oriented.size());for(int y=0;y<h;y+=17)plan.geometry_rows(oriented.data(),out.data(),y,std::min(17,h-y));worst=std::max(worst,error(out,rotate(corrected,w,h,o)));check(worst<2e-6,"correction commutes with every EXIF orientation");
 }
 // A non-square image catches exchanged dimensions and asymmetric row indexing.
 for(int o=1;o<=8;o++){const int cw=401,ch=267,ow=o>=5?ch:cw,oh=o>=5?cw:ch;std::vector<float> src(cw*ch*3,1),base(src.size()),out(src.size());Plan a(db,cid,lid,12,4,1000,cw,ch,1,true,false,true);a.geometry_rows(src.data(),base.data(),0,ch);auto turned=rotate(src,cw,ch,o);Plan b(db,cid,lid,12,4,1000,ow,oh,o,true,false,true);b.geometry_rows(turned.data(),out.data(),0,ch);check(error(out,rotate(base,cw,ch,o))<1e-6,"portrait/landscape calibration agrees");for(float v:out)check(std::abs(v-1)<1e-6,"automatic scaling leaves no empty borders");}
 try{direct.geometry_rows(gradient.data(),gradient.data(),0,h);throw std::runtime_error("alias accepted");}catch(const std::invalid_argument&){}
 const auto unchanged=gradient;try{direct.color_rows(gradient.data(),h-2,3);throw std::runtime_error("invalid row range accepted");}catch(const std::invalid_argument&){}check(gradient==unchanged,"invalid request touched pixels");
 check(db->resolve("Unknown","Unknown","","","","").find("camera-not-found")!=std::string::npos,"unknown camera is not guessed");check(db->resolve("Fixture","Body","","Unknown","","").find("lens-not-found")!=std::string::npos,"unknown lens is not guessed");
 Plan noAperture(db,cid,lid,12,0,1000,w,h,1,true,true,true);check(noAperture.enabled==1,"missing aperture skips only vignetting");
 Database real(argv[1]);int cameras=0,lenses=0;for(auto p=real.data.GetCameras();p&&*p;++p)cameras++;for(auto p=real.data.GetLenses();p&&*p;++p)lenses++;check(cameras>=1000&&lenses>=1500,"complete official database loads");std::ofstream(temp/"cameras.json")<<real.cameras();
 const auto matched=real.resolve("FUJIFILM","X-T3","","XF18-55mmF2.8-4 R LM OIS","","");std::ofstream(temp/"fujifilm-match.json")<<matched;check(matched.find("\"matched\"")!=std::string::npos,"Fuji EXIF identifies its real profile");
 check(real.resolve("Nikon","D750","","","","").find("camera-not-found")==std::string::npos,"normalized Nikon body matches manufacturer-prefixed database");
 check(real.resolve("Canon","EOS R10","","","","").find("camera-not-found")==std::string::npos,"normalized Canon body matches manufacturer-prefixed database");
 std::cout<<"PASS original POLY3, vignetting, HDR/colour, 16 orientation cases, bands, auto crop, missing aperture, input bounds. Worst orientation error="<<worst<<" cameras="<<cameras<<" lenses="<<lenses<<" Fuji="<<matched<<'\n';
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
