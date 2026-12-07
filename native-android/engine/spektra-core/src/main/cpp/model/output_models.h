#include "model/lab_json.h"
/* Fotufilm LabScanFinish / PrintPaperTables @b9049f3 (Apache-2.0, MUAStudio Inc.).
 * Modified: C++ port, Spektrafilm receiver calibration and frame timing adapter.
 * Source notices and scope: docs/OUTPUT_MODELS.md. */
#pragma once
#include "profiles/profile.h"
#include "profiles/json_min.h"
#include "model/color_output.h"
#include "model/gamut_compression.h"
#include "model/noritsu_tables.h"
#include "model/noritsu_operators.h"
#include "model/noritsu_advanced.h"
#include "model/noritsu_job_input.h"
#include "model/noritsu_positive.h"
#include "model/nikon_scan.h"
#include "model/negpy_scanner.h"
#include "model/nikon_virtual_calibration.h"
#include "model/receiver_acceleration.h"
#include "runtime/stage_timer.h"
#include "kernels/gaussian.h"
#include "kernels/parallel.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>
namespace spk { namespace outputs {
using RGB=std::array<double,3>;
inline double clamp(double x,double a=0,double b=1){return std::clamp(x,a,b);}
inline double curve(double x){auto soft=[](double v){return std::max(v,0.)+std::log1p(std::exp(-std::abs(v)));};return 3*clamp(.3*soft((x+1)/.3)-.3*soft((x-.2)/.3),0,1.2);}
inline double inverse(double y){double lo=-8,hi=8;for(int i=0;i<50;i++){double mid=(lo+hi)/2;if(curve(mid)<y)lo=mid;else hi=mid;}return (lo+hi)/2;}
inline RGB finish(RGB rgb,double strength=1,bool chromatic=true,double floor=0){
 strength=std::isfinite(strength)?clamp(strength):1;if(!strength)return rgb;
 RGB p={.822461969*rgb[0]+.177538031*rgb[1],.033194199*rgb[0]+.966805801*rgb[1],.017082631*rgb[0]+.072397441*rgb[1]+.910519929*rgb[2]};
 double Y=.2289746*p[0]+.6917385*p[1]+.0792869*p[2];if(Y<=1e-6)return rgb;
 double level=std::cbrt(Y),upper=clamp((level-.55)/.45),target=std::max(0.,level+strength*(.006*std::sin(M_PI*upper)-.019*clamp(1-level/.35))),gain=target*target*target/Y;
 for(double& v:p)v*=gain;double r=1.22494018*p[0]-.224940176*p[1],g=-.042056955*p[0]+1.04205695*p[1],b=-.019637555*p[0]-.078636046*p[1]+1.09827360*p[2];
 if(!chromatic)return {r,g,b};
 double l=std::cbrt(.4122214708*r+.5363325363*g+.0514459929*b),m=std::cbrt(.2119034982*r+.6806995451*g+.1073969566*b),s=std::cbrt(.0883024619*r+.2817188376*g+.6299787005*b);
 double L=.2104542553*l+.793617785*m-.0040720468*s,a=1.9779984951*l-2.428592205*m+.4505937099*s,B=.0259040371*l+.7827717662*m-.808675766*s;
 double onset=floor>0?clamp(std::log2(std::max(Y,1e-12)/floor)-.5):1,shadow=clamp((.70-L)/.40)*clamp((L-.04)/.16)*onset,neutral=L*std::exp(-std::hypot(a,B)/std::max(L,1e-3)/.1);
 a+=strength*neutral*shadow*-.045;B+=strength*neutral*shadow*-.033;
 double chroma=std::hypot(a,B),hue=std::atan2(B,a)*180/M_PI,hueGain=1,turn=0;
 const double corrections[][4]={{45,35,.97,2.3},{135,35,.89,5.5},{240,35,1.05,-6.4}};
 for(auto& c:corrections){double d=std::fmod(hue-c[0],360);if(d>180)d-=360;if(d< -180)d+=360;double weight=std::exp(-.5*std::pow(d/c[1],2));hueGain*=1+strength*(c[2]-1)*weight;turn+=strength*c[3]*weight;}
 double saturated=clamp((chroma-.08)/.12),fade=clamp(L/.25)*clamp((1-L)/.08)*(1-saturated*saturated*(3-2*saturated));chroma*=1+(hueGain-1)*fade;hue+=turn*fade;a=chroma*std::cos(hue*M_PI/180);B=chroma*std::sin(hue*M_PI/180);
 double ll=std::pow(L+.3963377774*a+.2158037573*B,3),mm=std::pow(L-.1055613458*a-.0638541728*B,3),ss=std::pow(L-.0894841775*a-1.291485548*B,3);
 return {4.0767416621*ll-3.3077115913*mm+.2309699292*ss,-1.2684380046*ll+2.6097574011*mm-.3413193965*ss,-.0041960863*ll-.7034186147*mm+1.707614701*ss};
}
inline thread_local double* frame_context_capture=nullptr;
struct Params {double frameScale=std::nan(""),frameShift=std::nan("");std::string mode="paper";bool automatic=true,slideAutomatic=false;double exposure=0,look=1;RGB keys={0,0,0};double contrast=1,black=0,white=1;noritsu::Controls noritsu;bool jobEnabled=false,local=false,sharp=false,hue=false,jobNormalize=false;std::shared_ptr<const noritsu::advanced::Job> job;};
inline Params read_params_uncached(const char* text){Params p;if(!text||!*text)return p;auto j=parse_lab_json(text);if(j->has("workflow")){auto route=j->at("workflow").as_string();if(route=="negative-clear"||route=="negative-print")return p;}if(!j->has("outputModel"))return p;auto& o=j->at("outputModel");if(!o.is_object())return p;
 if(o.has("mode")){auto s=o.at("mode").as_string();if(s!="paper"&&s!="negative"&&s!="digital"&&s!="auto-levels"&&s!="lab-scan"&&s!="noritsu-ls600"&&s!="nikon-scan"&&!negpy::is_mode(s))throw std::runtime_error("Unknown output model");p.mode=s;}
 auto num=[&](const char* key,double fallback,double low,double high){if(!o.has(key))return fallback;double v=o.at(key).as_number();if(!std::isfinite(v))throw std::runtime_error("Nonfinite output control");return clamp(v,low,high);};
 p.exposure=num("exposure",0,-6,6);p.look=num("look",1,0,1);p.keys={num("cyan",0,-1,1),num("magenta",0,-1,1),num("yellow",0,-1,1)};if(o.has("autoSetup")&&o.at("autoSetup").type==json::Type::Bool)p.automatic=o.at("autoSetup").boolean;
 p.frameScale=num("frameScale",std::nan(""),0,8);p.frameShift=num("frameShift",std::nan(""),-16,16);
 p.contrast=num("contrast",1,.5,2);p.black=num("blackPoint",0,-.05,.1);p.white=num("whitePoint",1,.5,1.5);
 p.noritsu.low=int(num("noritsuLow",100,0,300));p.noritsu.mid=int(num("noritsuMid",100,0,300));p.noritsu.high=int(num("noritsuHigh",100,0,300));p.noritsu.uo=int(num("noritsuUo",0,0,3));
 p.noritsu.gamma=num("noritsuGamma",1,.2,3);p.noritsu.saturation=num("noritsuSaturation",1,0,2);
 p.noritsu.gains={num("noritsuRed",1,.25,4),num("noritsuGreen",1,.25,4),num("noritsuBlue",1,.25,4)};
 auto flag=[&](const char* key){if(!o.has(key))return false;if(o.at(key).type!=json::Type::Bool)throw std::invalid_argument("Noritsu stage toggle must be Boolean");return o.at(key).boolean;};
 p.jobEnabled=flag("noritsuJobEnabled");p.local=flag("noritsuLocalContrast");p.sharp=flag("noritsuFilmSharp");p.hue=flag("noritsuHueSat");
 p.jobNormalize=flag("noritsuJobNormalize");p.slideAutomatic=flag("noritsuSlideAuto");
 if(j->has("noritsuJob")&&j->has("noritsuJobId"))throw std::invalid_argument("Noritsu: ambiguous job source");
 if(p.mode=="noritsu-ls600"&&p.jobEnabled){if(j->has("noritsuJobId"))p.job=noritsu::advanced::builtin_job(j->at("noritsuJobId").as_string());else {if(!j->has("noritsuJob"))throw std::invalid_argument("Noritsu: import original job parameters first");p.job=noritsu::advanced::read_job(j->at("noritsuJob"));}}
 return p;}

inline Params read_params(const char* text){
 if(!text||!*text)return {};
 static PreparedCache<std::string,Params> recipes(4);
 return *recipes.get(text,[&]{return std::make_shared<Params>(read_params_uncached(text));});
}

/** Operator tone AFTER receiver inversion/finish and BEFORE scanner optics/output
 * conversion. A monotonic S-curve pivots at 18% linear luminance and retains
 * neutral black/white endpoints, scaling all channels together. Endpoint
 * controls have disjoint bounds, so white never crosses black.
 * Defaults are an exact bypass, retaining all existing recipe pixels. */
inline RGB operator_tone(RGB value,const Params& p) {
 if(p.contrast==1 && p.black==0 && p.white==1)return value;
 if(p.contrast!=1) {
  const double Y=.2126*value[0]+.7152*value[1]+.0722*value[2];
  if(Y>1e-12 && Y<1-1e-12) {
   const double pivot=std::log(.18/.82);
   const double logit=p.contrast*std::log(Y/(1-Y))+(1-p.contrast)*pivot;
   const double target=1/(1+std::exp(-logit));
   const double gain=target/Y;
   for(double& c:value)c*=gain;
  }
 }
 if(p.black!=0 || p.white!=1)for(double& c:value)c=(c-p.black)/(p.white-p.black);
 return value;
}
// Generic receivers and the explicit Noritsu POSI control path accept slides.
// Negative-only hardware jobs/NegPy tables are retained but are not applied.
inline std::string positive_mode(const std::string& mode) {
 return mode=="lab-scan"||mode=="auto-levels"||mode=="noritsu-ls600"?mode:"digital";
}
inline bool positive_automatic(const Params& p) {
 return p.mode=="auto-levels"||(p.mode=="lab-scan"&&p.automatic)||(p.mode=="noritsu-ls600"&&p.slideAutomatic);
}
struct PositiveFrame {bool active=false;double scale=1,shift=0;};
inline thread_local PositiveFrame positive_frame;
struct PositiveFrameScope {
 PositiveFrame old=positive_frame;
 ~PositiveFrameScope(){positive_frame=old;}
};

// Adapter over the ORIGINAL positive spectral scan. No negative inversion,
// orange-base calibration, negative LUT or extra output gamma is applied.
struct PositiveScan {
 Params p;bool monochrome=false;
 // Rendering tiles run on workers with different TLS. Snapshot the canonical
 // frame on the owning thread before dispatch instead of re-metering each tile.
 PositiveFrame frame=positive_frame;
 double* capture=frame_context_capture;
 std::shared_ptr<const noritsu::PositiveOperator> noritsuPositive;
 explicit PositiveScan(Params value,bool bw=false):p(std::move(value)),monochrome(bw){if(p.mode=="noritsu-ls600"&&!monochrome)noritsuPositive=noritsu::positive_operator(p.noritsu);}
 bool needed()const {
  return (noritsuPositive&&noritsuPositive->active())||positive_automatic(p)||(p.mode=="lab-scan"&&p.look>0)||p.exposure!=0||
   p.keys!=RGB{0,0,0}||p.contrast!=1||p.black!=0||p.white!=1;
 }
 static std::array<double,9> inverse_matrix(const double* m) {
  const double det=m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+m[2]*(m[3]*m[7]-m[4]*m[6]);
  if(!std::isfinite(det)||std::abs(det)<1e-15)throw std::runtime_error("Slide scanner: singular output matrix");
  return {(m[4]*m[8]-m[5]*m[7])/det,(m[2]*m[7]-m[1]*m[8])/det,(m[1]*m[5]-m[2]*m[4])/det,
   (m[5]*m[6]-m[3]*m[8])/det,(m[0]*m[8]-m[2]*m[6])/det,(m[2]*m[3]-m[0]*m[5])/det,
   (m[3]*m[7]-m[4]*m[6])/det,(m[1]*m[6]-m[0]*m[7])/det,(m[0]*m[4]-m[1]*m[3])/det};
 }
 static RGB transform(const double* a,const double* b,RGB v) {
  RGB xyz{},out{};
  for(int c=0;c<3;c++)for(int k=0;k<3;k++)xyz[c]+=a[c*3+k]*v[k];
  for(int c=0;c<3;c++)for(int k=0;k<3;k++)out[c]+=b[c*3+k]*xyz[k];
  return out;
 }
 static void apply(double* image,int w,int h,spk_color_space cs,const ViewingIlluminant& viewing,void* context) {
  auto& self=*static_cast<PositiveScan*>(context);const auto& p=self.p;
  const size_t count=size_t(w)*h;
  const bool srgb=cs==SPK_CS_SRGB||cs==SPK_CS_LINEAR_SRGB;
  const auto from_output=inverse_matrix(viewing.xyz_to_rgb[cs]);
  const auto from_srgb=inverse_matrix(viewing.xyz_to_rgb[SPK_CS_SRGB]);
  auto read=[&](size_t i){RGB v{image[i*3],image[i*3+1],image[i*3+2]};return srgb?v:transform(from_output.data(),viewing.xyz_to_rgb[SPK_CS_SRGB],v);};
  auto luma=[](RGB v){return .2126*v[0]+.7152*v[1]+.0722*v[2];};
  double scale=1,shift=0;
  if(positive_automatic(p)) {
   if(std::isfinite(p.frameScale)&&std::isfinite(p.frameShift)){scale=p.frameScale;shift=p.frameShift;}
   else if(self.frame.active){scale=self.frame.scale;shift=self.frame.shift;}
   else {
    // Standard shared-luminance auto levels, not an OEM scanner calibration.
    // A flat frame is kept unchanged; no artificial contrast or per-channel WB.
    std::vector<double> levels;const size_t stride=std::max<size_t>(1,count/16384);
    for(size_t i=0;i<count;i+=stride){const double y=luma(read(i));if(std::isfinite(y))levels.push_back(y);}
    std::sort(levels.begin(),levels.end());
    if(!levels.empty()){
     const double low=levels[size_t((levels.size()-1)*.005)],high=levels[size_t((levels.size()-1)*.995)];
     if(high-low>1e-6){scale=std::min(8.,1./(high-low));shift=-low*scale;}
    }
   }
  }
  if(self.capture){self.capture[0]=scale;self.capture[1]=shift;return;}
  const RGB gain{std::exp2(p.exposure)*std::pow(10.,-.5*p.keys[0]),std::exp2(p.exposure)*std::pow(10.,-.5*p.keys[1]),std::exp2(p.exposure)*std::pow(10.,-.5*p.keys[2])};
  parallel_for(0,int(count),[&](int first,int last){for(int i=first;i<last;i++){
   auto value=read(i);
   if(scale!=1||shift!=0){const double y=luma(value);const double adjusted=std::max(0.,y*scale+shift);if(y>1e-12)for(double& c:value)c*=adjusted/y;}
   for(int c=0;c<3;c++)value[c]*=gain[c];
   if(p.mode=="lab-scan")value=finish(value,p.look,!self.monochrome);
   if(self.noritsuPositive)value=self.noritsuPositive->apply(value);
   value=operator_tone(value,p);
   if(!srgb)value=transform(from_srgb.data(),viewing.xyz_to_rgb[cs],value);
   for(int c=0;c<3;c++)image[i*3+c]=value[c];
  }});
 }
};

/** Read CMY densities through Fotufilm's 630/545/465 nm LED receiver, then invert
 * using its softplus scan curve. Calibration/timing is adapted to Spektrafilm. */
inline bool scan(const Profile& f,const Params& p,const float* density,int w,int h,float* result,double /* developed film gamma: not a receiver calibration */,spk_color_space cs,bool encoded,double blur,double usmSigma,double usmAmount,OutputGamutCompress gamut=OutputGamutCompress::kLegacyClip,double knee=0,double limit=1,double power=6,const Profile* nominal=nullptr,bool allowReceiverGpu=false,negpy::Cache* negpyCache=nullptr){
 if(p.mode=="paper"||p.mode=="negative"||f.is_positive())return false;
 ScopedStage receiverTiming(STG_SCAN);
 int count=w*h,n=f.n_samples;if(n<1)return false;
 if(negpy::is_mode(p.mode)){
  negpy::Options options;options.automatic=p.automatic;options.anchor=p.frameShift;options.exposure=p.exposure;options.keys=p.keys;
  options.allow_gpu=allowReceiverGpu;options.cache=negpyCache;options.meter_only=frame_context_capture!=nullptr;
  options.contrast=p.contrast;options.black=p.black;options.white=p.white;options.color_space=cs;options.encoded=encoded;
  options.blur=blur;options.usm_sigma=usmSigma;options.usm_amount=usmAmount;options.gamut=gamut;options.knee=knee;options.limit=limit;options.power=power;
  double anchor=negpy::scan(f,nominal,p.mode,density,w,h,result,options);
  if(frame_context_capture){frame_context_capture[0]=1;frame_context_capture[1]=anchor;}return true;
 }
 const bool useNoritsu=p.mode=="noritsu-ls600"&&!f.monochrome;
 std::vector<RGB> bands(n);double centers[]={630,545,465},widths[]={8.5,14,9.5};RGB sums={0,0,0};
 for(int i=0;i<n;i++)for(int c=0;c<3;c++){double value=std::exp(-.5*std::pow((f.wavelengths[i]-centers[c])/widths[c],2));if(!std::isfinite(f.base_density[i])||!std::isfinite(f.channel_density[i*3])||!std::isfinite(f.channel_density[i*3+1])||!std::isfinite(f.channel_density[i*3+2]))value=0;bands[i][c]=value;sums[c]+=value;}
 auto read=[&](RGB d){RGB energy={0,0,0};for(int i=0;i<n;i++){if(bands[i][0]+bands[i][1]+bands[i][2]==0)continue;double od=f.base_density[i];for(int k=0;k<3;k++)od+=d[k]*f.channel_density[i*3+k];double light=std::pow(10.,-od);for(int c=0;c<3;c++)energy[c]+=bands[i][c]*light;}for(int c=0;c<3;c++)energy[c]=std::log10(std::max(energy[c]/std::max(sums[c],1e-12),1e-12));return energy;};
 const bool gpuRead=allowReceiverGpu&&receiver_gpu_integral(f,density,count,result,bands,sums);
 auto pixel_read=[&](int i){if(!gpuRead)return read(RGB{density[i*3],density[i*3+1],density[i*3+2]});RGB energy;for(int c=0;c<3;c++)energy[c]=std::log10(std::max(double(result[i*3+c]),1e-12));return energy;};
 // Calibration describes the unedited stock, not the current developed frame.
 // Gamma, chemistry and base edits are already present in density/f. Repeating
 // them in the reference silently divides out film contrast and colour changes.
 auto nominal_reference=[&](){
  const Profile& anchor=nominal?*nominal:f;
  std::vector<RGB> weights(anchor.n_samples);RGB norm{};
  for(int i=0;i<anchor.n_samples;i++)for(int c=0;c<3;c++){
   double v=std::exp(-.5*std::pow((anchor.wavelengths[i]-centers[c])/widths[c],2));
   if(!std::isfinite(anchor.base_density[i])||!std::isfinite(anchor.channel_density[i*3])||!std::isfinite(anchor.channel_density[i*3+1])||!std::isfinite(anchor.channel_density[i*3+2]))v=0;
   weights[i][c]=v;norm[c]+=v;
  }
  std::array<RGB,3> references{};const double exposure[]={0,-.15,.15};
  for(int j=0;j<3;j++){
   RGB d{};for(int c=0;c<3;c++)d[c]=density_at(anchor,exposure[j],c,1);
   for(int i=0;i<anchor.n_samples;i++){
    if(weights[i][0]+weights[i][1]+weights[i][2]==0)continue;
    double od=anchor.base_density[i];for(int c=0;c<3;c++)od+=d[c]*anchor.channel_density[i*3+c];
    const double light=std::pow(10.,-od);for(int c=0;c<3;c++)references[j][c]+=weights[i][c]*light;
   }
   for(int c=0;c<3;c++)references[j][c]=std::log10(std::max(references[j][c]/std::max(norm[c],1e-12),1e-12));
  }
  return references;
 };
 const bool useNikon=p.mode=="nikon-scan"&&!f.monochrome;
 const bool useJob=useNoritsu&&p.jobEnabled;
 if(useNikon){
  // Never use a manually edited film base/chemistry as the neutral reference:
  // the calibration would otherwise remove the user's channel adjustments.
  const Profile& anchor=nominal?*nominal:f;
  const auto calibration=prepare_nikon_virtual_calibration(anchor,centers,widths);
  const auto& ref=calibration->ref;const auto& slope=calibration->slope;
  parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){auto v=pixel_read(i);for(int c=0;c<3;c++)result[i*3+c]=float((v[c]-ref[c])/slope[c]);}});
  double shift=0;
  if(p.automatic){std::vector<double> values;int step=std::max(1,count/16384);for(int i=0;i<count;i+=step)values.push_back((result[i*3]+result[i*3+1]+result[i*3+2])/3.);std::sort(values.begin(),values.end());shift=std::clamp(values[values.size()/2],-1.,1.);}
  if(std::isfinite(p.frameShift))shift=p.frameShift;
  if(frame_context_capture){frame_context_capture[0]=1;frame_context_capture[1]=shift;}
  // Immutable spectral anchors and color basis are cached. The neutral-axis
  // balance still uses THIS frame's automatic timing, with the original math.
  auto model_linear=[&](RGB q){RGB adapted{};for(int c=0;c<3;c++)for(int k=0;k<3;k++)adapted[c]+=calibration->basis[c][k]*q[k];return calibration->source_linear(adapted,shift);};
  nikon::NeutralAxisBalance balance;
  for(const auto& q:calibration->neutral_q)
   balance.add((q[0]+q[1]+q[2])/3.,model_linear(q));
  balance.prepare();
  parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){
   RGB q={result[i*3],result[i*3+1],result[i*3+2]};auto v=balance.apply(model_linear(q),(q[0]+q[1]+q[2])/3.);
   for(int c=0;c<3;c++)v[c]*=std::pow(2.,p.exposure)*std::pow(10.,-p.keys[c]*.5);
   v=operator_tone(v,p);for(int c=0;c<3;c++)result[i*3+c]=float(v[c]);
  }});
 }else if(useJob){
  if(!p.job)throw std::invalid_argument("Noritsu: missing job parameters");
  parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){auto value=pixel_read(i);for(int c=0;c<3;c++)result[i*3+c]=noritsu::density_code(c,value[c]);}});
  if(p.jobNormalize) {
   const auto target=noritsu::input::prepared(p.job);
   const auto anchors=nominal_reference();
   auto reference=anchors[0],low=anchors[1],high=anchors[2];
   RGB inputSlope;for(int c=0;c<3;c++){reference[c]=noritsu::density_code(c,reference[c]);inputSlope[c]=std::max(1.,std::abs(noritsu::density_code(c,high[c])-noritsu::density_code(c,low[c]))/.3);if(!std::isfinite(inputSlope[c]))throw std::runtime_error("Noritsu: invalid film reference");}
   parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++)for(int c=0;c<3;c++)result[i*3+c]=float(target->middle[c]+(result[i*3+c]-reference[c])*target->slope[c]/inputSlope[c]);});
  }
  noritsu::advanced::process(result,w,h,*p.job,p.local,p.sharp,p.hue);
  const noritsu::Operator op(p.noritsu);const bool active=p.noritsu.active();
  parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){RGB value;for(int c=0;c<3;c++)value[c]=result[i*3+c]*std::pow(2.,p.exposure)*std::pow(10.,-p.keys[c]*.5);if(active)value=op.apply(value);value=operator_tone(value,p);for(int c=0;c<3;c++)result[i*3+c]=value[c];}});
 }else{
 const auto anchors=nominal_reference();auto ref=anchors[0],low=anchors[1],high=anchors[2];
 if(useNoritsu)for(int c=0;c<3;c++){ref[c]=noritsu::density_code(c,ref[c]);low[c]=noritsu::density_code(c,low[c]);high[c]=noritsu::density_code(c,high[c]);}
 RGB slopes;for(int c=0;c<3;c++)slopes[c]=std::max(useNoritsu?1.:.05,std::abs((high[c]-low[c])/.3));
 parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){auto value=pixel_read(i);for(int c=0;c<3;c++)result[i*3+c]=useNoritsu?(noritsu::density_code(c,value[c])-ref[c])/slopes[c]:(ref[c]-value[c])/slopes[c];}});
 std::vector<double> stats;int stride=std::max(1,count/16384);for(int i=0;i<count;i+=stride)stats.push_back((result[i*3]+result[i*3+1]+result[i*3+2])/3.);std::sort(stats.begin(),stats.end());
 double median=stats[stats.size()/2],highValue=stats[std::min(stats.size()-1,size_t(stats.size()*.995))],middle=inverse(-std::log10(.18));bool automatic=p.mode=="auto-levels"||((p.mode=="lab-scan"||useNoritsu)&&p.automatic);
 double scale=automatic?clamp(1.2/std::max(.8,highValue-median),1,1.5):1,shift=automatic?std::min({0.,-median*.5,(middle-inverse(.08))-highValue*scale}):0;
 const bool useNoritsuOperators=useNoritsu&&p.noritsu.active();
 const noritsu::Operator noritsuOperator(useNoritsuOperators?p.noritsu:noritsu::Controls{});
 RGB noritsuGray{};
 if(useNoritsu){
  double whiteHeadroom=8;
  for(int c=0;c<3;c++){noritsuGray[c]=noritsu::response_input(c,.18);whiteHeadroom=std::min(whiteHeadroom,std::log10(noritsu::response_input(c,.98)/noritsuGray[c]));}
  scale=1;shift=automatic?std::min(-median,whiteHeadroom-highValue):0;
 }
 if(std::isfinite(p.frameScale))scale=p.frameScale;
 if(std::isfinite(p.frameShift))shift=p.frameShift;
 if(frame_context_capture){frame_context_capture[0]=scale;frame_context_capture[1]=shift;}
 parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){RGB value;for(int c=0;c<3;c++)value[c]=useNoritsu?noritsu::response(c,noritsuGray[c]*std::pow(10.,result[i*3+c]*scale+shift+p.exposure*std::log10(2.)-p.keys[c]*.5)):std::pow(10.,-curve(middle-(result[i*3+c]*scale+shift+p.exposure*std::log10(2.)-p.keys[c]*.5)));if(p.mode=="lab-scan")value=finish(value,p.look,!f.monochrome);if(useNoritsuOperators)value=noritsuOperator.apply(value);value=operator_tone(value,p);double gray=(value[0]+value[1]+value[2])/3;for(int c=0;c<3;c++)result[i*3+c]=f.monochrome?gray:value[c];}});
 }

 auto optics=[&](){
 if(blur>0)gaussian_blur(result,w,h,3,blur);if(usmSigma>0&&usmAmount>0&&!(useJob&&p.sharp)){std::vector<float> blurred(result,result+count*3);gaussian_blur(blurred.data(),w,h,3,usmSigma);for(int i=0;i<count*3;i++)result[i]+=usmAmount*(result[i]-blurred[i]);}
 };
 // sRGB D65 -> XYZ D50, then the engine's own output-space matrix and transfer.
 const double srgbToXYZ[]={.4360657428,.3851514688,.1430784544,.2224931918,.7168870538,.0606197905,.0139239045,.0970812857,.7140993584};
 const double adobeToXYZ[]={0.60892798724451913,0.20905353854062689,0.14621373920552333,0.31010729610234972,0.63117128488427909,0.05871454523345384,0.018905541977057749,0.05148877417082514,0.75473305413748026};
 const double* toXYZ=useNikon?adobeToXYZ:srgbToXYZ;

 // Gamut mapping is pointwise: bounded tiles avoid a second full float64 image.
 if(gamut!=OutputGamutCompress::kLegacyClip&&gamut!=OutputGamutCompress::kOff){
  const PreparedOutputGamut mapper(gamut,int(cs),knee,limit,power);
  constexpr int tile=4096;
  parallel_for_weighted(0,(count+tile-1)/tile,tile,[&](int first,int last){
   std::vector<double> linear;
   for(int block=first;block<last;block++){
   int start=block*tile;
   int n=std::min(tile,count-start);linear.assign(size_t(n)*3,0.);
   for(int i=0;i<n;i++){
    RGB xyz={0,0,0};for(int c=0;c<3;c++)for(int k=0;k<3;k++)xyz[c]+=toXYZ[c*3+k]*result[(start+i)*3+k];
    for(int c=0;c<3;c++)for(int k=0;k<3;k++)linear[i*3+c]+=kXYZ_to_RGB[cs][c*3+k]*xyz[k];
   }
   mapper.apply(linear.data(),n);
   for(int i=0;i<n*3;i++)result[start*3+i]=float(linear[i]);
   }
  });
  optics();
  parallel_for(0,count,[&](int begin,int end){for(int i=begin*3;i<end*3;i++)result[i]=clamp(encoded&&cs!=SPK_CS_LINEAR_SRGB?output_cctf_encode_bounded(cs,result[i]):result[i]);});
  return true;
 }
 optics();

 parallel_for(0,count,[&](int begin,int end){for(int i=begin;i<end;i++){RGB xyz={0,0,0},v={0,0,0};for(int c=0;c<3;c++)for(int k=0;k<3;k++)xyz[c]+=toXYZ[c*3+k]*result[i*3+k];for(int c=0;c<3;c++)for(int k=0;k<3;k++)v[c]+=kXYZ_to_RGB[cs][c*3+k]*xyz[k];for(int c=0;c<3;c++)result[i*3+c]=clamp(encoded&&cs!=SPK_CS_LINEAR_SRGB?output_cctf_encode_bounded(cs,v[c]):v[c]);}});
 return true;
}
}}
