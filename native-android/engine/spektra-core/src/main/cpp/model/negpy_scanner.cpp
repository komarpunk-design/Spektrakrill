/* GPL-3.0-only. Exact NegPy 95003af print/LUT math; virtual spectral input
 * adaptation documented in docs/NEGPY_SCANNERS.md, not an OEM sensor model. */
#include "model/negpy_scanner.h"
#include "model/color_output.h"
#include "model/spectral.h"
#include "kernels/gaussian.h"
#include "kernels/parallel.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>
namespace spk::negpy {
#include "negpy_tables.inc"
thread_local double frame_anchor=std::numeric_limits<double>::quiet_NaN();
bool is_mode(const std::string& s){return s=="negpy-frontier"||s=="negpy-nikon-ls5000"||s=="negpy-pakon";}
const Model& model(const std::string& s){if(s=="negpy-frontier")return model_frontier;if(s=="negpy-nikon-ls5000")return model_nikon_scan;if(s=="negpy-pakon")return model_pakon;throw std::invalid_argument("Unknown NegPy scanner");}
RGB tetra(const Model& m,RGB e){
 int index[3];double t[3];for(int c=0;c<3;c++){double p=std::clamp(e[c]/m.e_max,0.,1.)*32;index[c]=std::min(int(p),31);t[c]=p-index[c];}
 auto at=[&](int a,int b,int c,int k){return m.table[(((index[0]+a)*33+index[1]+b)*33+index[2]+c)*3+k];};
 int order[3];
 auto set=[&](int a,int b,int c){order[0]=a;order[1]=b;order[2]=c;};
 if(t[0]>=t[1]){if(t[1]>=t[2])set(0,1,2);else if(t[0]>=t[2])set(0,2,1);else set(2,0,1);}
 else {if(t[2]>=t[1])set(2,1,0);else if(t[2]>=t[0])set(1,2,0);else set(1,0,2);}
 RGB result{};for(int k=0;k<3;k++){
  int offset[3]={};float previous=at(0,0,0,k);double value=previous;
  for(int j=0;j<3;j++){offset[order[j]]=1;float next=at(offset[0],offset[1],offset[2],k);float difference=next-previous;value+=t[order[j]]*double(difference);previous=next;}
  result[k]=value;
 }return result;
}
static double softplus(double x){return std::max(x,0.)+std::log1p(std::exp(-std::abs(x)));}
RGB render_normalized(const Model& m,const float input[3],double anchor,double contrast){
 const double grade=std::clamp(115./contrast,50.,180.);
 const double k=contrast==1?m.slope:std::clamp(m.slope*115./grade,2.,10.);
 const float slope=float(k),pivot=float(anchor-m.v_star/k);RGB density{};
 for(int c=0;c<3;c++){
  double v=double(slope)*(double(input[c])-double(pivot));
  v+=m.midtone*m.width*std::tanh((v-m.v_star)/m.width);
  const double lower=softplus(m.shoulder*v)/m.shoulder;
  density[c]=m.d_max-softplus(m.toe*(m.d_max-lower))/m.toe;
 }
 RGB value=m.table?tetra(m,density):RGB{std::pow(10.,-density[0]),std::pow(10.,-density[1]),std::pow(10.,-density[2])};for(double& c:value)c=double(float(std::clamp((c-m.black)/(1-m.black),0.,1.)));return value;
}
static float pair_sum(const float* a,size_t n){
 if(n<8){float sum=-0.f;for(size_t i=0;i<n;i++)sum+=a[i];return sum;}
 if(n>128){size_t half=n/2;half-=half%8;return pair_sum(a,half)+pair_sum(a+half,n-half);}
 float r[8];std::copy(a,a+8,r);size_t i=8;for(;i<n-n%8;i+=8)for(int j=0;j<8;j++)r[j]+=a[i+j];
 float sum=((r[0]+r[1])+(r[2]+r[3]))+((r[4]+r[5])+(r[6]+r[7]));for(;i<n;i++)sum+=a[i];return sum;
}
static double quantile(const std::vector<float>& sorted,double q){double pos=(sorted.size()-1)*q;size_t lo=size_t(pos),hi=std::min(lo+1,sorted.size()-1);return double(sorted[lo])+(double(sorted[hi])-sorted[lo])*(pos-lo);}
double meter_anchor(const float* input,int width,int height){
 std::vector<float> lum(size_t(width)*height);for(size_t i=0;i<lum.size();i++)lum[i]=(.2974f*input[i*3]+.6273f*input[i*3+1])+.0753f*input[i*3+2];
 const int block=8,hs=height/16*16,ws=width/16*16;std::vector<float> kept;
 if(hs&&ws){
  const int bh=hs/block,bw=ws/block;std::vector<float> means(size_t(bh)*bw);for(int by=0;by<bh;by++)for(int bx=0;bx<bw;bx++){float sum=0;for(int y=by*block;y<(by+1)*block;y++)sum+=pair_sum(lum.data()+y*width+bx*block,block);means[by*bw+bx]=sum/64.f;}
  const int sh=bh/2,sw=bw/2;std::vector<bool> active(size_t(sh)*sw);int count=0;
  for(int y=0;y<sh;y++)for(int x=0;x<sw;x++){float lo=INFINITY,hi=-INFINITY;for(int a=0;a<2;a++)for(int b=0;b<2;b++){float v=means[(y*2+a)*bw+x*2+b];lo=std::min(lo,v);hi=std::max(hi,v);}bool yes=hi-lo>.05f;active[y*sw+x]=yes;count+=yes;}
  if(double(count)/active.size()>=.05){kept.reserve(size_t(count)*256);for(int y=0;y<hs;y++)for(int x=0;x<ws;x++)if(active[(y/16)*sw+x/16])kept.push_back(lum[y*width+x]);}
 }
 if(kept.empty())kept=lum;auto sorted=kept;std::sort(sorted.begin(),sorted.end());double lo=quantile(sorted,.05),hi=quantile(sorted,.95);std::vector<float> inner;
 for(float v:kept)if(v>=lo&&v<=hi)inner.push_back(v);
 double measured=inner.empty()?.46:.5*(double(pair_sum(inner.data(),inner.size())/float(inner.size()))+.5*(lo+hi));
 return std::clamp(.46+.2*(measured-.46),.46-.12,.46+.12);
}
namespace {
struct Receiver {
 const Profile& film;const ViewingIlluminant& light=require_viewing_illuminant("D50");
 RGB log(const RGB& density)const{
  RGB xyz{};for(int i=0;i<film.n_samples;i++){
   double d=film.base_density[i];for(int c=0;c<3;c++)d+=density[c]*film.channel_density[i*3+c];
   if(!std::isfinite(d))continue;double t=std::pow(10.,-d)*light.spectrum[i]/light.normalization;
   for(int c=0;c<3;c++)xyz[c]+=t*kCieCmf1931[i][c];
  }
  RGB rgb{};for(int c=0;c<3;c++){double value=0;for(int k=0;k<3;k++)value+=light.xyz_to_rgb[SPK_CS_ADOBE_RGB][c*3+k]*xyz[k];float v=float(value);rgb[c]=double(float(std::log10(std::fmin(std::fmax(v,1e-6f),1.f))));}return rgb;
 }
};
static RGB dye_at(const Profile& f,double x){
 RGB result{};auto it=std::upper_bound(f.log_exposure.begin(),f.log_exposure.end(),x);size_t hi=it-f.log_exposure.begin();
 if(hi==0)hi=1;if(hi>=f.log_exposure.size())hi=f.log_exposure.size()-1;size_t lo=hi-1;
 double t=std::clamp((x-f.log_exposure[lo])/(f.log_exposure[hi]-f.log_exposure[lo]),0.,1.);
 for(int c=0;c<3;c++)result[c]=f.density_curves[lo*3+c]*(1-t)+f.density_curves[hi*3+c]*t;return result;
}
struct Calibration {
 std::vector<double> x[3],y[3];double span;
 explicit Calibration(const Profile& f){
  if(f.log_exposure.size()<2)throw std::runtime_error("NegPy: missing film sensitometry");Receiver receiver{f};
  RGB mid=receiver.log(dye_at(f,0)),low=receiver.log(dye_at(f,-.15)),high=receiver.log(dye_at(f,.15));
  span=std::abs((high[1]-low[1])/.3)*model_pakon.range;
  if(!std::isfinite(span)||span<1e-6)throw std::runtime_error("NegPy: flat stock calibration");
  for(int i=0;i<257;i++){
   double exposure=f.log_exposure.back()+(f.log_exposure.front()-f.log_exposure.back())*i/256.;RGB v=receiver.log(dye_at(f,exposure));double common=.46+(v[1]-mid[1])/span;
   for(int c=0;c<3;c++){if(!x[c].empty()&&v[c]<=x[c].back()+1e-9)continue;x[c].push_back(v[c]);y[c].push_back(common);}
  }
  for(int c=0;c<3;c++)if(x[c].size()<2)throw std::runtime_error("NegPy: invalid neutral axis");
 }
 RGB normalize(RGB value)const{
  for(int c=0;c<3;c++){auto it=std::upper_bound(x[c].begin(),x[c].end(),value[c]);size_t hi=std::clamp<size_t>(it-x[c].begin(),1,x[c].size()-1),lo=hi-1;value[c]=double(float(y[c][lo]+(value[c]-x[c][lo])*(y[c][hi]-y[c][lo])/(x[c][hi]-x[c][lo])));}return value;
 }
};
}
void normalize_density(const Profile& f,const Profile* nominal,const float* density,int count,float* result){
 if(f.n_samples!=81)throw std::runtime_error("NegPy: expected the 380-780nm spectral grid");
 const Calibration calibration(nominal?*nominal:f);const Receiver receiver{f};
 parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){RGB v=receiver.log({density[i*3],density[i*3+1],density[i*3+2]});v=calibration.normalize(v);for(int c=0;c<3;c++)result[i*3+c]=float(v[c]);}});
}
double scan(const Profile& f,const Profile* nominal,const std::string& mode,const float* density,int w,int h,float* result,const Options& options){
 Model m=model(mode);if(f.monochrome){m=model_pakon;m.table=nullptr;m.black=std::pow(10.,-m.d_max);}
 const Calibration calibration(nominal?*nominal:f);int count=w*h;
 normalize_density(f,nominal,density,count,result);
 double anchor=.46;if(options.automatic)anchor=std::isfinite(options.anchor)?options.anchor:std::isfinite(frame_anchor)?frame_anchor:meter_anchor(result,w,h);
 const auto& viewing=require_viewing_illuminant("D50");
 // NegPy's baked values are already LINEAR Adobe RGB/D65. No Nikon gamma here.
 const double* a=viewing.xyz_to_rgb[SPK_CS_ADOBE_RGB];
 const double det=a[0]*(a[4]*a[8]-a[5]*a[7])-a[1]*(a[3]*a[8]-a[5]*a[6])+a[2]*(a[3]*a[7]-a[4]*a[6]);
 const double adobe_xyz[]={(a[4]*a[8]-a[5]*a[7])/det,(a[2]*a[7]-a[1]*a[8])/det,(a[1]*a[5]-a[2]*a[4])/det,
  (a[5]*a[6]-a[3]*a[8])/det,(a[0]*a[8]-a[2]*a[6])/det,(a[2]*a[3]-a[0]*a[5])/det,
  (a[3]*a[7]-a[4]*a[6])/det,(a[1]*a[6]-a[0]*a[7])/det,(a[0]*a[4]-a[1]*a[3])/det};
 parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){
  float normalized[3];for(int c=0;c<3;c++)normalized[c]=float(result[i*3+c]+.2*options.keys[c]/calibration.span-options.exposure*std::log10(2.)/m.slope);
  RGB rgb=render_normalized(m,normalized,anchor,options.contrast);
  if(f.monochrome){double gray=.2974*rgb[0]+.6273*rgb[1]+.0753*rgb[2];rgb={gray,gray,gray};}
  if(options.black!=0||options.white!=1)for(double& v:rgb)v=(v-options.black)/(options.white-options.black);
  RGB xyz{},out{};for(int c=0;c<3;c++)for(int k=0;k<3;k++)xyz[c]+=adobe_xyz[c*3+k]*rgb[k];
  for(int c=0;c<3;c++)for(int k=0;k<3;k++)out[c]+=viewing.xyz_to_rgb[options.color_space][c*3+k]*xyz[k];for(int c=0;c<3;c++)result[i*3+c]=float(out[c]);
 }});
 if(options.gamut!=OutputGamutCompress::kLegacyClip&&options.gamut!=OutputGamutCompress::kOff){PreparedOutputGamut mapper(options.gamut,int(options.color_space),options.knee,options.limit,options.power);for(int i=0;i<count;i+=4096){int n=std::min(4096,count-i);std::vector<double> tile(size_t(n)*3);for(size_t k=0;k<tile.size();k++)tile[k]=result[i*3+k];mapper.apply(tile.data(),n);for(size_t k=0;k<tile.size();k++)result[i*3+k]=float(tile[k]);}}
 if(options.blur>0)gaussian_blur(result,w,h,3,options.blur);
 if(options.usm_sigma>0&&options.usm_amount>0){std::vector<float> blurred(result,result+count*3);gaussian_blur(blurred.data(),w,h,3,options.usm_sigma);for(int i=0;i<count*3;i++)result[i]+=float(options.usm_amount*(result[i]-blurred[i]));}
 // NegPy clips linear output before OETF. Matrix round-off can produce tiny
 // negatives even for Adobe RGB -> Adobe RGB; pow(negative, 1/gamma) is NaN.
 parallel_for(0,count,[&](int begin,int end){for(int i=begin*3;i<end*3;i++){double v=std::clamp(double(result[i]),0.,1.);if(options.encoded&&options.color_space!=SPK_CS_LINEAR_SRGB)v=output_cctf_encode(options.color_space,v);result[i]=float(std::clamp(v,0.,1.));}});
 return anchor;
}
}
