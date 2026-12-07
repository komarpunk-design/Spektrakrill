/* GPL-3.0-only. Calls Lensfun's original interpolation/optical models. */
#include "optics_core.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <limits>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
namespace sfoptics {
static std::string str(const char* x){return x?x:"";}
static std::string normalized(const std::string& value){std::string out;for(unsigned char c:value)if(c>=128||std::isalnum(c))out+=char(c<128?std::tolower(c):c);return out;}
static std::string maker_core(const std::string& value){auto out=normalized(value);bool changed=true;while(changed){changed=false;for(const std::string suffix:{"corporation","company","limited","coltd","gmbh","corp","inc","ltd"})if(out.size()>suffix.size()&&out.compare(out.size()-suffix.size(),suffix.size(),suffix)==0){out.resize(out.size()-suffix.size());changed=true;break;}}return out;}
static std::string body_key(const std::string& value,const std::string& make){auto out=normalized(value);const auto maker=maker_core(make);if(!maker.empty()&&out.rfind(maker,0)==0)out.erase(0,maker.size());return out;}
static std::string label(const char* make,const char* model){const auto m=str(make),n=str(model);return normalized(n).rfind(normalized(m),0)==0?n:m+" "+n;}
static std::vector<const lfCamera*> find_cameras(const lfDatabase& db,const std::string& make,const std::string& model){
 std::vector<const lfCamera*> out;const auto exact=db.FindCameras(make.c_str(),model.c_str());for(auto p=exact;p&&*p;++p)out.push_back(*p);lf_free(exact);
 if(out.empty())for(auto p=db.GetCameras();p&&*p;++p)if(maker_core(str((*p)->Maker))==maker_core(make)){
  if(body_key(model,make)==body_key(str((*p)->Model),str((*p)->Maker)))out.push_back(*p);
 }
 return out;
}

std::string quote(const std::string& v){std::string out="\"";for(unsigned char c:v){if(c=='"'||c=='\\'){out+='\\';out+=char(c);}else if(c<32){const char* h="0123456789abcdef";out+="\\u00";out+=h[c>>4];out+=h[c&15];}else out+=char(c);}return out+'"';}
std::string camera_key(const lfCamera& c){return str(c.Maker)+'\n'+str(c.Model)+'\n'+str(c.Variant);}
std::string lens_key(const lfLens& l){std::ostringstream s;s<<str(l.Maker)<<'\n'<<str(l.Model)<<'\n'<<std::setprecision(9)<<l.CropFactor<<'\n'<<(l.Mounts&&l.Mounts[0]?l.Mounts[0]:"");return s.str();}
Database::Database(const std::string& dir){if(!data.LoadDirectory(dir.c_str())||!data.GetCameras()||!data.GetLenses())throw std::runtime_error("Lensfun database could not be loaded");}
const lfCamera* Database::camera(const std::string& id)const{for(auto p=data.GetCameras();p&&*p;++p)if(camera_key(**p)==id)return *p;return nullptr;}
const lfLens* Database::lens(const std::string& id)const{for(auto p=data.GetLenses();p&&*p;++p)if(lens_key(**p)==id)return *p;return nullptr;}
std::string Database::cameras()const{std::string out="[";bool first=true;std::set<std::string> seen;for(auto p=data.GetCameras();p&&*p;++p){auto id=camera_key(**p);if(!seen.insert(id).second)continue;if(!first)out+=',';first=false;out+="{\"id\":"+quote(id)+",\"label\":"+quote(label((*p)->Maker,(*p)->Model)+(str((*p)->Variant).empty()?"":" · "+str((*p)->Variant)))+'}';}return out+']';}
std::string Database::lenses(const std::string& cameraId)const{std::lock_guard<std::mutex> guard(searchMutex);const auto cam=camera(cameraId);if(!cam)return "[]";const auto found=data.FindLenses(cam,nullptr,nullptr);std::string out="[";bool first=true;std::set<std::string> seen;for(auto p=found;p&&*p;++p){auto id=lens_key(**p);if(!seen.insert(id).second)continue;if(!first)out+=',';first=false;out+="{\"id\":"+quote(id)+",\"label\":"+quote(label((*p)->Maker,(*p)->Model))+'}';}lf_free(found);return out+']';}
std::string Database::resolve(const std::string& make,const std::string& model,const std::string& lensMake,const std::string& lensModel,const std::string& cameraId,const std::string& lensId)const{
 std::lock_guard<std::mutex> guard(searchMutex);
 const lfCamera* cam=cameraId.empty()?nullptr:camera(cameraId);std::string status="camera-not-found";
 if(cameraId.empty()&&!make.empty()&&!model.empty()){
  const auto found=find_cameras(data,make,model);if(found.size()==1)cam=found[0];else{cam=nullptr;if(found.size()>1)status="camera-ambiguous";}
 }
 if(!cam)return "{\"status\":"+quote(status)+'}';
 if(!cameraId.empty()&&!make.empty()&&!model.empty()){
  const auto actual=find_cameras(data,make,model);const bool mismatch=actual.size()==1&&camera_key(*actual[0])!=camera_key(*cam);
  if(mismatch)return "{\"status\":\"camera-mismatch\"}";
 }
 const lfLens* selected=nullptr;auto found=data.FindLenses(cam,lensMake.empty()?nullptr:lensMake.c_str(),lensModel.empty()?nullptr:lensModel.c_str());
 if((!found||!found[0])&&!lensMake.empty()&&!lensModel.empty()){lf_free(found);found=data.FindLenses(cam,nullptr,lensModel.c_str());}
 std::set<std::string> seen,exactNames;const lfLens* exactLens=nullptr;
 if(!lensId.empty()){
  const auto candidate=lens(lensId);
  if(candidate){const auto compatible=data.FindLenses(cam,candidate->Maker,candidate->Model);for(auto p=compatible;p&&*p;++p)if(lens_key(**p)==lensId)selected=*p;lf_free(compatible);}
 }else if(!lensModel.empty())for(auto p=found;p&&*p;++p){
  const auto key=lens_key(**p);seen.insert(key);selected=*p;
  if(normalized(str((*p)->Model))==normalized(lensModel)||normalized(str((*p)->Maker)+str((*p)->Model))==normalized(lensModel)){exactNames.insert(key);exactLens=*p;}
 }
 if(!lensId.empty()&&!lensModel.empty()&&found&&found[0]&&!found[1]&&selected&&lens_key(*found[0])!=lensId){lf_free(found);return "{\"status\":\"lens-mismatch\"}";}
 lf_free(found);if(lensId.empty()){if(exactNames.size()==1)selected=exactLens;else if(seen.size()!=1)selected=nullptr;}
 std::string result="{\"cameraId\":"+quote(camera_key(*cam))+",\"cameraName\":"+quote(label(cam->Maker,cam->Model));
 if(!selected)return result+",\"status\":"+quote(seen.size()>1?"lens-ambiguous":"lens-not-found")+'}';
 return result+",\"status\":\"matched\",\"lensId\":"+quote(lens_key(*selected))+",\"lensName\":"+quote(label(selected->Maker,selected->Model))+",\"minFocal\":"+std::to_string(selected->MinFocal)+",\"maxFocal\":"+std::to_string(selected->MaxFocal)+'}';
}
std::shared_ptr<Database> database(const std::string& path){static std::mutex lock;static std::string key;static std::shared_ptr<Database> cached;std::lock_guard<std::mutex> guard(lock);if(!cached||key!=path){auto next=std::make_shared<Database>(path);cached=next;key=path;}return cached;}
std::pair<double,double> orient(double x,double y,int w,int h,int o){switch(o){case 2:return {w-1-x,y};case 3:return {w-1-x,h-1-y};case 4:return {x,h-1-y};case 5:return {y,x};case 6:return {h-1-y,x};case 7:return {h-1-y,w-1-x};case 8:return {y,w-1-x};default:return {x,y};}}
Plan::Plan(std::shared_ptr<Database> db,const std::string& cameraId,const std::string& lensId,double focal,double aperture,double distance,int w,int h,int o,bool distortion,bool vignette,bool crop):database(std::move(db)),width(w),height(h),orientation(o){
 if(w<2||h<2||w>50000||h>50000||uint64_t(w)*h>uint64_t(std::numeric_limits<int>::max())/12||o<1||o>8)throw std::invalid_argument("Invalid Lensfun image geometry");
 if(!std::isfinite(focal)||focal<=0||focal>5000||!std::isfinite(aperture)||aperture<0||aperture>256||!std::isfinite(distance)||distance<=0||distance>100000)throw std::invalid_argument("Invalid optical capture parameters");
 const auto cam=database->camera(cameraId);const auto lens=database->lens(lensId);if(!cam||!lens)throw std::invalid_argument("Lensfun profile missing");
 if(lens->MinFocal>0&&lens->MaxFocal>=lens->MinFocal&&(focal<lens->MinFocal*.99||focal>lens->MaxFocal*1.01))throw std::invalid_argument("Focal length does not match the Lensfun profile");
 canonicalWidth=o>=5?h:w;canonicalHeight=o>=5?w:h;
 modifier=std::make_unique<lfModifier>(lens,cam->CropFactor,canonicalWidth,canonicalHeight);
 int requested=(distortion?LF_MODIFY_DISTORTION:0)|(vignette&&aperture>0?LF_MODIFY_VIGNETTING:0)|(distortion&&crop?LF_MODIFY_SCALE:0);
 const int actual=modifier->Initialize(lens,LF_PF_F32,float(focal),float(aperture),float(distance),distortion&&crop?0.f:1.f,lens->Type,requested,false);
 if(actual&LF_MODIFY_DISTORTION)enabled|=1;if(actual&LF_MODIFY_VIGNETTING)enabled|=2;
}
static void rows(int first,int count,int height){if(first<0||count<0||first>height||count>height-first)throw std::invalid_argument("Invalid Lensfun row range");}
void Plan::color_rows(float* image,int first,int count)const{
 rows(first,count,canonicalHeight);if(!(enabled&2))return;std::vector<float> gains(size_t(canonicalWidth)*3);
 for(int y=first;y<first+count;y++){
  std::fill(gains.begin(),gains.end(),1.f);if(!modifier->ApplyColorModification(gains.data(),0,float(y),canonicalWidth,1,LF_CR_3(RED,GREEN,BLUE),canonicalWidth*12))throw std::runtime_error("Lensfun vignetting correction failed");
  for(int x=0;x<canonicalWidth;x++){const auto p=orient(x,y,canonicalWidth,canonicalHeight,orientation);const size_t index=(size_t(p.second)*width+size_t(p.first))*3;for(int c=0;c<3;c++){const float gain=gains[size_t(x)*3+c];if(!std::isfinite(gain)||gain<0)throw std::runtime_error("Lensfun invalid vignetting gain");image[index+c]*=gain;}}
 }
}
void Plan::geometry_rows(const float* src,float* dst,int first,int count)const{
 rows(first,count,canonicalHeight);if(!(enabled&1))throw std::invalid_argument("Lensfun distortion is not enabled");if(src==dst)throw std::invalid_argument("Lensfun geometry cannot overwrite its source");std::vector<float> coordinates(size_t(canonicalWidth)*2);
 for(int y=first;y<first+count;y++){
  if(!modifier->ApplyGeometryDistortion(0,float(y),canonicalWidth,1,coordinates.data()))throw std::runtime_error("Lensfun distortion correction failed");
  for(int x=0;x<canonicalWidth;x++){
   auto source=orient(coordinates[x*2],coordinates[x*2+1],canonicalWidth,canonicalHeight,orientation);const auto target=orient(x,y,canonicalWidth,canonicalHeight,orientation);float* pixel=dst+(size_t(target.second)*width+size_t(target.first))*3;
   if(!std::isfinite(source.first)||!std::isfinite(source.second))throw std::runtime_error("Lensfun invalid correction coordinate");
   if(source.first<-.001||source.second<-.001||source.first>width-1+.001||source.second>height-1+.001){pixel[0]=pixel[1]=pixel[2]=0;continue;}
   const double sx=std::clamp(source.first,0.,double(width-1)),sy=std::clamp(source.second,0.,double(height-1));const int x0=int(sx),y0=int(sy),x1=std::min(x0+1,width-1),y1=std::min(y0+1,height-1);const double dx=sx-x0,dy=sy-y0;
   for(int c=0;c<3;c++){const double a=src[(size_t(y0)*width+x0)*3+c]*(1-dx)+src[(size_t(y0)*width+x1)*3+c]*dx;const double b=src[(size_t(y1)*width+x0)*3+c]*(1-dx)+src[(size_t(y1)*width+x1)*3+c]*dx;pixel[c]=float(a*(1-dy)+b*dy);}
  }
 }
}
}
