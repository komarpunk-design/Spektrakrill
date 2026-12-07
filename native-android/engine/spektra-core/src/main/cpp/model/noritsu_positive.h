/* GPLv3 adapter over original POSI numbers and MIT noritsu-tool operators.
 * This is a positive-film control path, NOT a recovered full OEM POSI job.
 * Neutral settings are an exact bypass of the original spectral positive.
 */
#pragma once
#include "model/noritsu_posi_data.h"
#include "model/noritsu_operators.h"
#include "runtime/prepared_cache.h"
#include <tuple>
namespace spk::noritsu {
class PositiveOperator {
 Controls controls;
 Operator tone;
 static Controls tone_controls(Controls c){c.uo=0;c.saturation=1;c.gains={1,1,1};return c;}
 static const std::array<double,4096>& encoding(){
  static const auto values=[]{
   std::array<double,4096> a{};
   // Original POSI S1 luminance coefficients, normalized only by the actual
   // white code. Equal-channel samples define the device's neutral encoding.
   for(int i=0;i<4096;i++)for(int c=0;c<3;c++)
    a[i]+=double(float(posi_data::matrix[c])*float(.0001f))*posi_data::film_lut[c][i];
   const double white=a.back();
   if(!(white>0))throw std::runtime_error("Noritsu POSI: invalid white code");
   for(double& v:a)v/=white;
   return a;
  }();return values;
 }
 public:
 explicit PositiveOperator(Controls c):controls(c),tone(tone_controls(c),true){}
 static double encode(double y){const auto& a=encoding();const double x=std::clamp(y,0.,1.)*4095;const int i=std::min(4094,int(x));return a[i]+(a[i+1]-a[i])*(x-i);}
 static double decode(double v){const auto& a=encoding();if(v<=0)return 0;if(v>=1)return 1;auto p=std::lower_bound(a.begin(),a.end(),v);int hi=int(p-a.begin()),lo=hi-1;return (lo+(v-a[lo])/(a[hi]-a[lo]))/4095.;}
 bool active()const {auto c=controls;c.uo=0;return c.active();}
 RGB apply(RGB value)const {
  if(!active())return value;
  if(controls.gamma!=1||controls.low!=100||controls.mid!=100||controls.high!=100){
   const double y=.2126*value[0]+.7152*value[1]+.0722*value[2];
   // Preserve the unrepresentable source toe and HDR headroom until the final
   // gamut/output stage; no hidden 12-bit quantization or early clipping.
   if(y>0&&y<1){const double code=encode(y);if(code>0){const double target=decode(tone.apply({code,code,code})[0]);for(double& c:value)c*=target/y;}}
  }
  const bool gain=std::any_of(controls.gains.begin(),controls.gains.end(),[](double c){return std::abs(c-1)>1e-4;});
  const bool sat=std::abs(controls.saturation-1)>1e-4;
  if(gain||sat){
   std::array<float,3> v{float(value[0]),float(value[1]),float(value[2])};
   if(gain)for(int c=0;c<3;c++)v[c]*=float(controls.gains[c]);
   // Same recovered float32 Y/Cb/Cr coefficients and arithmetic. Clipping is
   // deferred to the existing output stage for scene-linear/HDR compatibility.
   if(sat){const float y=.299f*v[0]+.587f*v[1]+.114f*v[2];float cb=(v[2]-y)*.564f,cr=(v[0]-y)*.713f;cb*=float(controls.saturation);cr*=float(controls.saturation);const float b=y+cb/.564f,r=y+cr/.713f,g=(y-.299f*r-.114f*b)/.587f;v={r,g,b};}
   value={v[0],v[1],v[2]};
  }
  return value;
 }
};
inline std::shared_ptr<const PositiveOperator> positive_operator(const Controls& c){
 using Key=std::tuple<int,int,int,double,double,double,double,double>;
 static PreparedCache<Key,PositiveOperator> cache(4);
 const Key key{c.low,c.mid,c.high,c.gamma,c.saturation,c.gains[0],c.gains[1],c.gains[2]};
 return cache.get(key,[&]{return std::make_shared<PositiveOperator>(c);});
}
}
